#include "fluxer_connector.h"
#include "console_log.h"

extern "C"
{
#include "cjson.h"
}

#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cctype>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace
{
constexpr std::size_t kMaxQueueSize = 256;
constexpr std::size_t kMaxResponseSize = 1024 * 1024;
constexpr std::size_t kMaxGatewayPayload = 4 * 1024 * 1024;
constexpr const char* kDefaultApiUrl = "https://api.fluxer.app/v1";

struct HttpRequest
{
    std::uint64_t id = 0;
    std::string method;
    std::string path;
    std::string body;
    std::string filePath;
    std::string fileName;
};

std::atomic<bool> running{false};
std::atomic<bool> ready{false};
std::atomic<std::uint64_t> nextRequestId{1};
std::string botToken;
std::string apiBaseUrl;
std::thread gatewayThread;
std::thread requestThread;
std::mutex requestMutex;
std::condition_variable requestReady;
std::deque<HttpRequest> requests;
std::mutex gatewayCommandMutex;
std::deque<std::string> gatewayCommands;
std::mutex eventMutex;
std::deque<fluxer::Event> events;
std::once_flag curlInitFlag;
long long lastSequence = -1;
std::string sessionId;
std::string resumeGatewayUrl;
int configuredShardIndex = 0;
int configuredShardCount = 1;
int configuredIdentifyFlags = 0;

bool CurlSupportsProtocol(const char* wanted)
{
    const curl_version_info_data* info = curl_version_info(CURLVERSION_NOW);
    if (!info || !info->protocols) return false;
    for (const char* const* protocol = info->protocols; *protocol; ++protocol)
        if (std::string(*protocol) == wanted) return true;
    return false;
}

std::string JsonString(const cJSON* object, const char* key)
{
    const cJSON* value = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(value) && value->valuestring ? value->valuestring : "";
}

void PushEvent(fluxer::Event event)
{
    std::lock_guard<std::mutex> lock(eventMutex);
    if (events.size() >= kMaxQueueSize) events.pop_front();
    events.push_back(std::move(event));
}

void PushError(const std::string& message)
{
    fluxerlog::Error(message);
    fluxer::Event event;
    event.kind = fluxer::EventKind::Error;
    event.data = message;
    PushEvent(std::move(event));
}

size_t WriteBody(char* data, size_t size, size_t count, void* userdata)
{
    const size_t bytes = size * count;
    auto* body = static_cast<std::string*>(userdata);
    if (body->size() + bytes > kMaxResponseSize) return 0;
    body->append(data, bytes);
    return bytes;
}

std::string NormalizeApiUrl(std::string url)
{
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url.empty() ? kDefaultApiUrl : url;
}

bool IsAllowedMethod(const std::string& method)
{
    return method == "GET" || method == "POST" || method == "PUT" ||
        method == "PATCH" || method == "DELETE";
}

std::string Uppercase(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return value;
}

bool PerformHttp(const HttpRequest& request, long& statusCode, std::string& response)
{
    CURL* curl = curl_easy_init();
    if (!curl) return false;

    const std::string url = apiBaseUrl + (request.path.empty() || request.path.front() == '/' ? "" : "/") + request.path;
    const std::string authorization = "Authorization: Bot " + botToken;
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, authorization.c_str());
    if (request.filePath.empty())
        headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, "User-Agent: fluxer_connector/1.0 (VCMP)");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteBody);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 30000L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_mime* mime = nullptr;
    if (!request.filePath.empty())
    {
        mime = curl_mime_init(curl);
        curl_mimepart* payloadPart = curl_mime_addpart(mime);
        curl_mime_name(payloadPart, "payload_json");
        curl_mime_data(payloadPart, request.body.c_str(), CURL_ZERO_TERMINATED);
        curl_mime_type(payloadPart, "application/json");
        curl_mimepart* filePart = curl_mime_addpart(mime);
        curl_mime_name(filePart, "files[0]");
        curl_mime_filedata(filePart, request.filePath.c_str());
        if (!request.fileName.empty()) curl_mime_filename(filePart, request.fileName.c_str());
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
    }
    else if (!request.body.empty())
    {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(request.body.size()));
    }

    const CURLcode result = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);
    if (mime) curl_mime_free(mime);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return result == CURLE_OK;
}

double RetryAfter(const std::string& response)
{
    cJSON* json = cJSON_Parse(response.c_str());
    if (!json) return 1.0;
    const cJSON* value = cJSON_GetObjectItemCaseSensitive(json, "retry_after");
    const double seconds = cJSON_IsNumber(value) ? value->valuedouble : 1.0;
    cJSON_Delete(json);
    return std::max(0.05, std::min(seconds, 60.0));
}

void RunRequests()
{
    while (running)
    {
        HttpRequest request;
        {
            std::unique_lock<std::mutex> lock(requestMutex);
            requestReady.wait(lock, [] { return !running.load() || !requests.empty(); });
            if (!running && requests.empty()) return;
            request = std::move(requests.front());
            requests.pop_front();
        }

        long status = 0;
        std::string response;
        bool completed = false;
        for (int attempt = 0; running && attempt < 4; ++attempt)
        {
            response.clear();
            if (!PerformHttp(request, status, response)) break;
            if (status != 429) { completed = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(
                static_cast<long long>(RetryAfter(response) * 1000.0)));
        }

        fluxer::Event event;
        event.kind = fluxer::EventKind::Response;
        event.requestId = request.id;
        event.statusCode = status;
        event.data = response;
        event.name = request.method + " " + request.path;
        PushEvent(std::move(event));
        if (!completed)
            PushError("Fluxer REST request failed: " + request.method + " " + request.path);
    }
}

bool DiscoverGateway(std::string& gatewayUrl)
{
    HttpRequest request;
    request.method = "GET";
    request.path = "/gateway/bot";
    long status = 0;
    std::string response;
    if (!PerformHttp(request, status, response) || status < 200 || status >= 300)
    {
        PushError("Could not discover the Fluxer gateway (HTTP " + std::to_string(status) + ").");
        return false;
    }
    cJSON* json = cJSON_Parse(response.c_str());
    if (!json) return false;
    gatewayUrl = JsonString(json, "url");
    cJSON_Delete(json);
    return !gatewayUrl.empty();
}

bool SendWebSocket(CURL* socket, const std::string& payload)
{
    size_t sentTotal = 0;
    while (running && sentTotal < payload.size())
    {
        size_t sent = 0;
        const CURLcode result = curl_ws_send(socket, payload.data() + sentTotal,
            payload.size() - sentTotal, &sent, 0, CURLWS_TEXT);
        if (result == CURLE_AGAIN)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        if (result != CURLE_OK) return false;
        sentTotal += sent;
    }
    return sentTotal == payload.size();
}

std::string PrintJson(const cJSON* value)
{
    if (!value) return "null";
    char* printed = cJSON_PrintUnformatted(value);
    if (!printed) return "null";
    std::string result(printed);
    cJSON_free(printed);
    return result;
}

void HandleDispatch(const cJSON* root, const std::string& raw)
{
    const std::string eventName = JsonString(root, "t");
    const cJSON* data = cJSON_GetObjectItemCaseSensitive(root, "d");

    fluxer::Event generic;
    generic.kind = fluxer::EventKind::Gateway;
    generic.name = eventName;
    generic.data = PrintJson(data);
    const cJSON* sequenceValue = cJSON_GetObjectItemCaseSensitive(root, "s");
    if (cJSON_IsNumber(sequenceValue)) generic.sequence = static_cast<long long>(sequenceValue->valuedouble);
    PushEvent(std::move(generic));

    if (eventName == "READY")
    {
        ready = true;
        sessionId = JsonString(data, "session_id");
        const std::string resumeUrl = JsonString(data, "resume_gateway_url");
        if (!resumeUrl.empty()) resumeGatewayUrl = resumeUrl;
        fluxer::Event event;
        event.kind = fluxer::EventKind::Ready;
        event.data = PrintJson(data);
        const cJSON* user = data ? cJSON_GetObjectItemCaseSensitive(data, "user") : nullptr;
        if (cJSON_IsObject(user))
        {
            event.authorId = JsonString(user, "id");
            event.authorName = JsonString(user, "global_name");
            if (event.authorName.empty()) event.authorName = JsonString(user, "username");
        }
        PushEvent(std::move(event));
    }
    else if (eventName == "MESSAGE_CREATE" && cJSON_IsObject(data))
    {
        fluxer::Event event;
        event.kind = fluxer::EventKind::Message;
        event.data = PrintJson(data);
        event.id = JsonString(data, "id");
        event.channelId = JsonString(data, "channel_id");
        event.guildId = JsonString(data, "guild_id");
        event.content = JsonString(data, "content");
        const cJSON* author = cJSON_GetObjectItemCaseSensitive(data, "author");
        if (cJSON_IsObject(author))
        {
            event.authorId = JsonString(author, "id");
            event.authorName = JsonString(author, "global_name");
            if (event.authorName.empty()) event.authorName = JsonString(author, "username");
            event.authorIsBot = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(author, "bot"));
        }
        PushEvent(std::move(event));
    }
    (void)raw;
}

bool HandleGatewayPayload(CURL* socket, const std::string& payload,
    long long& sequence, long long& heartbeatInterval, std::chrono::steady_clock::time_point& nextHeartbeat)
{
    cJSON* root = cJSON_Parse(payload.c_str());
    if (!root) return true;
    const cJSON* opcodeValue = cJSON_GetObjectItemCaseSensitive(root, "op");
    const int opcode = cJSON_IsNumber(opcodeValue) ? opcodeValue->valueint : -1;
    const cJSON* sequenceValue = cJSON_GetObjectItemCaseSensitive(root, "s");
    if (cJSON_IsNumber(sequenceValue)) sequence = static_cast<long long>(sequenceValue->valuedouble);

    bool keepConnection = true;
    if (opcode == 10)
    {
        const cJSON* data = cJSON_GetObjectItemCaseSensitive(root, "d");
        const cJSON* interval = data ? cJSON_GetObjectItemCaseSensitive(data, "heartbeat_interval") : nullptr;
        heartbeatInterval = cJSON_IsNumber(interval) ? interval->valueint : 41250;
        nextHeartbeat = std::chrono::steady_clock::now() + std::chrono::milliseconds(heartbeatInterval);
        cJSON* identify = cJSON_CreateObject();
        const bool canResume = !sessionId.empty() && lastSequence >= 0;
        cJSON_AddNumberToObject(identify, "op", canResume ? 6 : 2);
        cJSON* identifyData = cJSON_AddObjectToObject(identify, "d");
        cJSON_AddStringToObject(identifyData, "token", botToken.c_str());
        if (canResume)
        {
            cJSON_AddStringToObject(identifyData, "session_id", sessionId.c_str());
            cJSON_AddNumberToObject(identifyData, "seq", static_cast<double>(lastSequence));
        }
        else
        {
        cJSON* properties = cJSON_AddObjectToObject(identifyData, "properties");
#ifdef _WIN32
        cJSON_AddStringToObject(properties, "os", "windows");
#else
        cJSON_AddStringToObject(properties, "os", "linux");
#endif
        cJSON_AddStringToObject(properties, "browser", "fluxer_connector");
        cJSON_AddStringToObject(properties, "device", "fluxer_connector");
        cJSON_AddNumberToObject(identifyData, "flags", configuredIdentifyFlags);
        if (configuredShardCount > 1)
        {
            cJSON* shard = cJSON_AddArrayToObject(identifyData, "shard");
            cJSON_AddItemToArray(shard, cJSON_CreateNumber(configuredShardIndex));
            cJSON_AddItemToArray(shard, cJSON_CreateNumber(configuredShardCount));
        }
        }
        keepConnection = SendWebSocket(socket, PrintJson(identify));
        cJSON_Delete(identify);
    }
    else if (opcode == 0)
    {
        lastSequence = sequence;
        HandleDispatch(root, payload);
    }
    else if (opcode == 1)
    {
        keepConnection = SendWebSocket(socket, "{\"op\":1,\"d\":" +
            (sequence >= 0 ? std::to_string(sequence) : "null") + "}");
    }
    else if (opcode == 7 || opcode == 9)
    {
        if (opcode == 9)
        {
            const cJSON* resumable = cJSON_GetObjectItemCaseSensitive(root, "d");
            if (!cJSON_IsTrue(resumable))
            {
                sessionId.clear();
                resumeGatewayUrl.clear();
                lastSequence = -1;
            }
        }
        keepConnection = false;
    }
    else if (opcode == 12)
    {
        PushError("Fluxer gateway returned an error: " + PrintJson(cJSON_GetObjectItemCaseSensitive(root, "d")));
    }
    cJSON_Delete(root);
    return keepConnection;
}

void RunGatewayConnection(const std::string& baseGatewayUrl)
{
    const std::string separator = baseGatewayUrl.find('?') == std::string::npos ? "?" : "&";
    const std::string url = baseGatewayUrl + separator + "v=1&encoding=json";
    CURL* socket = curl_easy_init();
    if (!socket) return;
    curl_easy_setopt(socket, CURLOPT_URL, url.c_str());
    curl_easy_setopt(socket, CURLOPT_CONNECT_ONLY, 2L);
    curl_easy_setopt(socket, CURLOPT_TIMEOUT_MS, 30000L);
    curl_easy_setopt(socket, CURLOPT_NOSIGNAL, 1L);
    const CURLcode connected = curl_easy_perform(socket);
    if (connected != CURLE_OK)
    {
        PushError(std::string("Fluxer gateway connection failed: ") + curl_easy_strerror(connected));
        curl_easy_cleanup(socket);
        return;
    }

    std::string frame;
    long long sequence = lastSequence;
    long long heartbeatInterval = 0;
    auto nextHeartbeat = std::chrono::steady_clock::time_point::max();
    while (running)
    {
        char buffer[16384];
        size_t received = 0;
        const curl_ws_frame* metadata = nullptr;
        const CURLcode result = curl_ws_recv(socket, buffer, sizeof(buffer), &received, &metadata);
        if (result == CURLE_OK)
        {
            if (metadata && (metadata->flags & CURLWS_CLOSE)) break;
            frame.append(buffer, received);
            if (frame.size() > kMaxGatewayPayload)
            {
                PushError("Fluxer gateway payload exceeded the 4 MiB limit.");
                break;
            }
            if (metadata && metadata->bytesleft == 0)
            {
                if (!HandleGatewayPayload(socket, frame, sequence, heartbeatInterval, nextHeartbeat)) break;
                frame.clear();
            }
        }
        else if (result != CURLE_AGAIN)
        {
            PushError(std::string("Fluxer gateway receive failed: ") + curl_easy_strerror(result));
            break;
        }

        const auto now = std::chrono::steady_clock::now();
        if (heartbeatInterval > 0 && now >= nextHeartbeat)
        {
            if (!SendWebSocket(socket, "{\"op\":1,\"d\":" +
                (sequence >= 0 ? std::to_string(sequence) : "null") + "}")) break;
            nextHeartbeat = now + std::chrono::milliseconds(heartbeatInterval);
        }
        {
            std::lock_guard<std::mutex> lock(gatewayCommandMutex);
            while (!gatewayCommands.empty())
            {
                if (!SendWebSocket(socket, gatewayCommands.front())) break;
                gatewayCommands.pop_front();
            }
        }
        if (result == CURLE_AGAIN) std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    ready = false;
    curl_easy_cleanup(socket);
}

void RunGateway()
{
    while (running)
    {
        std::string gatewayUrl = resumeGatewayUrl;
        if (!gatewayUrl.empty() || DiscoverGateway(gatewayUrl)) RunGatewayConnection(gatewayUrl);
        if (!running) break;
        for (int i = 0; running && i < 50; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    fluxer::Event event;
    event.kind = fluxer::EventKind::Disconnected;
    PushEvent(std::move(event));
}
}

namespace fluxer
{
bool Connect(const std::string& token, const std::string& apiUrl)
{
    if (token.empty()) return false;
    if (running) Disconnect();
    std::call_once(curlInitFlag, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    if (!CurlSupportsProtocol("ws") || !CurlSupportsProtocol("wss"))
    {
        PushError("This libcurl build has no WebSocket support. Reinstall curl with the 'websockets' feature.");
        return false;
    }
    botToken = token;
    apiBaseUrl = NormalizeApiUrl(apiUrl);
    ready = false;
    sessionId.clear();
    resumeGatewayUrl.clear();
    lastSequence = -1;
    running = true;
    try
    {
        requestThread = std::thread(RunRequests);
        gatewayThread = std::thread(RunGateway);
    }
    catch (...)
    {
        running = false;
        requestReady.notify_all();
        if (requestThread.joinable()) requestThread.join();
        if (gatewayThread.joinable()) gatewayThread.join();
        botToken.clear();
        return false;
    }
    return true;
}

void Disconnect()
{
    if (!running.exchange(false)) return;
    requestReady.notify_all();
    if (gatewayThread.joinable()) gatewayThread.join();
    if (requestThread.joinable()) requestThread.join();
    ready = false;
    {
        std::lock_guard<std::mutex> lock(requestMutex);
        requests.clear();
    }
    {
        std::lock_guard<std::mutex> lock(gatewayCommandMutex);
        gatewayCommands.clear();
    }
    botToken.clear();
}

bool QueueRequest(const std::string& methodValue, const std::string& path,
    const std::string& body, std::uint64_t& requestId)
{
    const std::string method = Uppercase(methodValue);
    if (!running || !IsAllowedMethod(method) || path.empty() || path.front() != '/') return false;
    HttpRequest request;
    request.id = nextRequestId.fetch_add(1);
    request.method = method;
    request.path = path;
    request.body = body;
    requestId = request.id;
    std::lock_guard<std::mutex> lock(requestMutex);
    if (requests.size() >= kMaxQueueSize) return false;
    requests.push_back(std::move(request));
    requestReady.notify_one();
    return true;
}

bool QueueMessage(const std::string& channelId, const std::string& content, std::uint64_t& requestId)
{
    if (channelId.empty() || content.empty()) return false;
    cJSON* json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "content", content.c_str());
    const std::string body = PrintJson(json);
    cJSON_Delete(json);
    return QueueRequest("POST", "/channels/" + channelId + "/messages", body, requestId);
}

bool QueueMultipartRequest(const std::string& methodValue, const std::string& path,
    const std::string& payloadJson, const std::string& filePath,
    const std::string& fileName, std::uint64_t& requestId)
{
    const std::string method = Uppercase(methodValue);
    if (!running || !IsAllowedMethod(method) || path.empty() || path.front() != '/' || filePath.empty()) return false;
    cJSON* validation = cJSON_Parse(payloadJson.c_str());
    if (!validation) return false;
    cJSON_Delete(validation);
    HttpRequest request;
    request.id = nextRequestId.fetch_add(1);
    request.method = method;
    request.path = path;
    request.body = payloadJson;
    request.filePath = filePath;
    request.fileName = fileName;
    requestId = request.id;
    std::lock_guard<std::mutex> lock(requestMutex);
    if (requests.size() >= kMaxQueueSize) return false;
    requests.push_back(std::move(request));
    requestReady.notify_one();
    return true;
}

bool QueueGatewayCommand(int opcode, const std::string& dataJson)
{
    if (!running || !ready || opcode < 0) return false;
    cJSON* data = cJSON_Parse(dataJson.c_str());
    if (!data) return false;
    cJSON* payload = cJSON_CreateObject();
    cJSON_AddNumberToObject(payload, "op", opcode);
    cJSON_AddItemToObject(payload, "d", data);
    std::string encoded = PrintJson(payload);
    cJSON_Delete(payload);
    std::lock_guard<std::mutex> lock(gatewayCommandMutex);
    if (gatewayCommands.size() >= kMaxQueueSize) return false;
    gatewayCommands.push_back(std::move(encoded));
    return true;
}

bool ConfigureGateway(int shardIndex, int shardCount, int identifyFlags)
{
    if (running || shardCount < 1 || shardIndex < 0 || shardIndex >= shardCount || identifyFlags < 0) return false;
    configuredShardIndex = shardIndex;
    configuredShardCount = shardCount;
    configuredIdentifyFlags = identifyFlags;
    return true;
}

bool PollEvent(Event& event)
{
    std::lock_guard<std::mutex> lock(eventMutex);
    if (events.empty()) return false;
    event = std::move(events.front());
    events.pop_front();
    return true;
}

bool IsRunning() { return running; }
bool IsReady() { return ready; }
}