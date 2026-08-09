#include "squirrel_module.h"

#include "callbacks.h"
#include "console_log.h"
#include "fluxer_connector.h"
#include "vcmp/plugin_api.h"
#include "squirrel/SqImports.h"

extern "C"
{
#include "cjson.h"
}

#include <cctype>
#include <cstdio>
#include <limits>
#include <string>

namespace
{
constexpr uint32_t kSquirrelLoadedCommand = 0x7D6E22D8;
constexpr const char* kDefaultApiUrl = "https://api.fluxer.app/v1";

HSQAPI squirrelApi = nullptr;
HSQUIRRELVM squirrelVm = nullptr;

SQInteger ThrowArgumentError(HSQUIRRELVM vm, const char* message)
{
    return squirrelApi->throwerror(vm, message);
}

bool GetString(HSQUIRRELVM vm, SQInteger index, const char*& value)
{
    return SQ_SUCCEEDED(squirrelApi->getstring(vm, index, &value)) && value != nullptr;
}

SQInteger SqConnect(HSQUIRRELVM vm)
{
    const SQInteger count = squirrelApi->gettop(vm);
    const char* token = nullptr;
    const char* apiUrl = kDefaultApiUrl;
    if (count < 2 || !GetString(vm, 2, token))
        return ThrowArgumentError(vm, "Fluxer.Connect requires a bot token string");
    if (count >= 3 && !GetString(vm, 3, apiUrl))
        return ThrowArgumentError(vm, "Fluxer.Connect API URL must be a string");
    squirrelApi->pushbool(vm, fluxer::Connect(token, apiUrl) ? SQTrue : SQFalse);
    return 1;
}

SQInteger SqDisconnect(HSQUIRRELVM vm)
{
    fluxer::Disconnect();
    squirrelApi->pushbool(vm, SQTrue);
    return 1;
}

SQInteger PushRequestResult(HSQUIRRELVM vm, bool accepted, std::uint64_t requestId)
{
    if (accepted) squirrelApi->pushinteger(vm, static_cast<SQInteger>(requestId));
    else squirrelApi->pushbool(vm, SQFalse);
    return 1;
}

SQInteger SqSendMessage(HSQUIRRELVM vm)
{
    const char* channelId = nullptr;
    const char* content = nullptr;
    if (squirrelApi->gettop(vm) < 3 || !GetString(vm, 2, channelId) || !GetString(vm, 3, content))
        return ThrowArgumentError(vm, "Fluxer.SendMessage requires channelId and content strings");
    std::uint64_t requestId = 0;
    return PushRequestResult(vm, fluxer::QueueMessage(channelId, content, requestId), requestId);
}

SQInteger SqRequest(HSQUIRRELVM vm)
{
    const SQInteger count = squirrelApi->gettop(vm);
    const char* method = nullptr;
    const char* path = nullptr;
    const char* body = "";
    if (count < 3 || !GetString(vm, 2, method) || !GetString(vm, 3, path))
        return ThrowArgumentError(vm, "Fluxer.Request requires method and path strings");
    if (count >= 4 && !GetString(vm, 4, body))
        return ThrowArgumentError(vm, "Fluxer.Request body must be a JSON string");
    std::uint64_t requestId = 0;
    return PushRequestResult(vm, fluxer::QueueRequest(method, path, body, requestId), requestId);
}

SQInteger QueueVerb(HSQUIRRELVM vm, const char* method)
{
    const SQInteger count = squirrelApi->gettop(vm);
    const char* path = nullptr;
    const char* body = "";
    if (count < 2 || !GetString(vm, 2, path))
        return ThrowArgumentError(vm, "Fluxer HTTP method requires a path string");
    if (count >= 3 && !GetString(vm, 3, body))
        return ThrowArgumentError(vm, "Fluxer HTTP body must be a JSON string");
    std::uint64_t requestId = 0;
    return PushRequestResult(vm, fluxer::QueueRequest(method, path, body, requestId), requestId);
}

SQInteger SqGet(HSQUIRRELVM vm) { return QueueVerb(vm, "GET"); }
SQInteger SqPost(HSQUIRRELVM vm) { return QueueVerb(vm, "POST"); }
SQInteger SqPut(HSQUIRRELVM vm) { return QueueVerb(vm, "PUT"); }
SQInteger SqPatch(HSQUIRRELVM vm) { return QueueVerb(vm, "PATCH"); }
SQInteger SqDelete(HSQUIRRELVM vm) { return QueueVerb(vm, "DELETE"); }

SQInteger SqMultipart(HSQUIRRELVM vm)
{
    const SQInteger count = squirrelApi->gettop(vm);
    const char* method = nullptr;
    const char* path = nullptr;
    const char* payload = nullptr;
    const char* filePath = nullptr;
    const char* fileName = "";
    if (count < 5 || !GetString(vm, 2, method) || !GetString(vm, 3, path) ||
        !GetString(vm, 4, payload) || !GetString(vm, 5, filePath))
        return ThrowArgumentError(vm, "Fluxer.Multipart requires method, path, payload JSON and file path strings");
    if (count >= 6 && !GetString(vm, 6, fileName))
        return ThrowArgumentError(vm, "Fluxer.Multipart fileName must be a string");
    std::uint64_t requestId = 0;
    return PushRequestResult(vm, fluxer::QueueMultipartRequest(
        method, path, payload, filePath, fileName, requestId), requestId);
}

SQInteger SqSendPayload(HSQUIRRELVM vm)
{
    const char* channelId = nullptr;
    const char* payload = nullptr;
    if (squirrelApi->gettop(vm) < 3 || !GetString(vm, 2, channelId) || !GetString(vm, 3, payload))
        return ThrowArgumentError(vm, "Fluxer.SendPayload requires channelId and payload JSON strings");
    std::uint64_t requestId = 0;
    return PushRequestResult(vm, fluxer::QueueRequest("POST",
        "/channels/" + std::string(channelId) + "/messages", payload, requestId), requestId);
}

SQInteger SqEditMessage(HSQUIRRELVM vm)
{
    const char* channelId = nullptr;
    const char* messageId = nullptr;
    const char* payload = nullptr;
    if (squirrelApi->gettop(vm) < 4 || !GetString(vm, 2, channelId) ||
        !GetString(vm, 3, messageId) || !GetString(vm, 4, payload))
        return ThrowArgumentError(vm, "Fluxer.EditMessage requires channelId, messageId and payload JSON strings");
    std::uint64_t requestId = 0;
    return PushRequestResult(vm, fluxer::QueueRequest("PATCH", "/channels/" +
        std::string(channelId) + "/messages/" + messageId, payload, requestId), requestId);
}

SQInteger SqDeleteMessage(HSQUIRRELVM vm)
{
    const char* channelId = nullptr;
    const char* messageId = nullptr;
    if (squirrelApi->gettop(vm) < 3 || !GetString(vm, 2, channelId) || !GetString(vm, 3, messageId))
        return ThrowArgumentError(vm, "Fluxer.DeleteMessage requires channelId and messageId strings");
    std::uint64_t requestId = 0;
    return PushRequestResult(vm, fluxer::QueueRequest("DELETE", "/channels/" +
        std::string(channelId) + "/messages/" + messageId, "", requestId), requestId);
}

SQInteger SqGatewaySend(HSQUIRRELVM vm)
{
    SQInteger opcode = 0;
    const char* data = nullptr;
    if (squirrelApi->gettop(vm) < 3 || SQ_FAILED(squirrelApi->getinteger(vm, 2, &opcode)) || !GetString(vm, 3, data))
        return ThrowArgumentError(vm, "Fluxer.GatewaySend requires an opcode integer and data JSON string");
    squirrelApi->pushbool(vm, fluxer::QueueGatewayCommand(static_cast<int>(opcode), data) ? SQTrue : SQFalse);
    return 1;
}

SQInteger QueueGatewayOpcode(HSQUIRRELVM vm, int opcode, const char* error)
{
    const char* data = nullptr;
    if (squirrelApi->gettop(vm) < 2 || !GetString(vm, 2, data)) return ThrowArgumentError(vm, error);
    squirrelApi->pushbool(vm, fluxer::QueueGatewayCommand(opcode, data) ? SQTrue : SQFalse);
    return 1;
}

SQInteger SqSetPresence(HSQUIRRELVM vm) { return QueueGatewayOpcode(vm, 3, "Fluxer.SetPresence requires a JSON string"); }
SQInteger SqUpdateVoiceState(HSQUIRRELVM vm) { return QueueGatewayOpcode(vm, 4, "Fluxer.UpdateVoiceState requires a JSON string"); }
SQInteger SqRequestGuildMembers(HSQUIRRELVM vm) { return QueueGatewayOpcode(vm, 8, "Fluxer.RequestGuildMembers requires a JSON string"); }

SQInteger SqConfigureGateway(HSQUIRRELVM vm)
{
    SQInteger shardIndex = 0;
    SQInteger shardCount = 0;
    SQInteger flags = 0;
    const SQInteger count = squirrelApi->gettop(vm);
    if (count < 3 || SQ_FAILED(squirrelApi->getinteger(vm, 2, &shardIndex)) ||
        SQ_FAILED(squirrelApi->getinteger(vm, 3, &shardCount)))
        return ThrowArgumentError(vm, "Fluxer.ConfigureGateway requires shardIndex and shardCount integers");
    if (count >= 4 && SQ_FAILED(squirrelApi->getinteger(vm, 4, &flags)))
        return ThrowArgumentError(vm, "Fluxer.ConfigureGateway flags must be an integer");
    squirrelApi->pushbool(vm, fluxer::ConfigureGateway(
        static_cast<int>(shardIndex), static_cast<int>(shardCount), static_cast<int>(flags)) ? SQTrue : SQFalse);
    return 1;
}

SQInteger SqIsRunning(HSQUIRRELVM vm)
{
    squirrelApi->pushbool(vm, fluxer::IsRunning() ? SQTrue : SQFalse);
    return 1;
}

SQInteger SqIsReady(HSQUIRRELVM vm)
{
    squirrelApi->pushbool(vm, fluxer::IsReady() ? SQTrue : SQFalse);
    return 1;
}

void RegisterFunction(const char* name, SQFUNCTION function)
{
    squirrelApi->pushstring(squirrelVm, name, -1);
    squirrelApi->newclosure(squirrelVm, function, 0);
    squirrelApi->setnativeclosurename(squirrelVm, -1, name);
    squirrelApi->newslot(squirrelVm, -3, SQFalse);
}

void AddStringField(const char* name, const std::string& value)
{
    squirrelApi->pushstring(squirrelVm, name, -1);
    squirrelApi->pushstring(squirrelVm, value.c_str(), static_cast<SQInteger>(value.size()));
    squirrelApi->newslot(squirrelVm, -3, SQFalse);
}

void AddBoolField(const char* name, bool value)
{
    squirrelApi->pushstring(squirrelVm, name, -1);
    squirrelApi->pushbool(squirrelVm, value ? SQTrue : SQFalse);
    squirrelApi->newslot(squirrelVm, -3, SQFalse);
}

void AddIntegerField(const char* name, SQInteger value)
{
    squirrelApi->pushstring(squirrelVm, name, -1);
    squirrelApi->pushinteger(squirrelVm, value);
    squirrelApi->newslot(squirrelVm, -3, SQFalse);
}

void PushJsonValue(const cJSON* value)
{
    if (!value || cJSON_IsNull(value)) squirrelApi->pushnull(squirrelVm);
    else if (cJSON_IsBool(value)) squirrelApi->pushbool(squirrelVm, cJSON_IsTrue(value) ? SQTrue : SQFalse);
    else if (cJSON_IsString(value)) squirrelApi->pushstring(squirrelVm,
        value->valuestring ? value->valuestring : "", -1);
    else if (cJSON_IsNumber(value))
    {
        const double number = value->valuedouble;
        if (number >= static_cast<double>(std::numeric_limits<SQInteger>::min()) &&
            number <= static_cast<double>(std::numeric_limits<SQInteger>::max()))
        {
            const auto integer = static_cast<SQInteger>(number);
            if (static_cast<double>(integer) == number)
            {
                squirrelApi->pushinteger(squirrelVm, integer);
                return;
            }
        }
        squirrelApi->pushfloat(squirrelVm, static_cast<SQFloat>(number));
    }
    else if (cJSON_IsArray(value))
    {
        squirrelApi->newarray(squirrelVm, 0);
        const cJSON* child = nullptr;
        cJSON_ArrayForEach(child, value)
        {
            PushJsonValue(child);
            squirrelApi->arrayappend(squirrelVm, -2);
        }
    }
    else if (cJSON_IsObject(value))
    {
        squirrelApi->newtable(squirrelVm);
        const cJSON* child = nullptr;
        cJSON_ArrayForEach(child, value)
        {
            squirrelApi->pushstring(squirrelVm, child->string ? child->string : "", -1);
            PushJsonValue(child);
            squirrelApi->newslot(squirrelVm, -3, SQFalse);
        }
    }
    else squirrelApi->pushnull(squirrelVm);
}

void PushParsedJson(const std::string& json)
{
    cJSON* value = cJSON_Parse(json.c_str());
    if (!value) { squirrelApi->pushnull(squirrelVm); return; }
    PushJsonValue(value);
    cJSON_Delete(value);
}

bool BeginHandler(const char* name, SQInteger& originalTop)
{
    if (!squirrelApi || !squirrelVm) return false;
    originalTop = squirrelApi->gettop(squirrelVm);
    squirrelApi->pushroottable(squirrelVm);
    squirrelApi->pushstring(squirrelVm, name, -1);
    if (SQ_FAILED(squirrelApi->get(squirrelVm, -2)))
    {
        squirrelApi->settop(squirrelVm, originalTop);
        return false;
    }
    squirrelApi->push(squirrelVm, -2);
    return true;
}

void EndHandler(SQInteger originalTop, SQInteger parameterCount)
{
    squirrelApi->call(squirrelVm, parameterCount + 1, SQFalse, SQTrue);
    squirrelApi->settop(squirrelVm, originalTop);
}

void CallMessageHandler(const fluxer::Event& event)
{
    SQInteger top = 0;
    if (!BeginHandler("onFluxerMessage", top)) return;
    squirrelApi->newtable(squirrelVm);
    AddStringField("ID", event.id);
    AddStringField("ChannelID", event.channelId);
    AddStringField("GuildID", event.guildId);
    AddStringField("AuthorID", event.authorId);
    AddStringField("AuthorName", event.authorName);
    AddBoolField("AuthorBot", event.authorIsBot);
    AddStringField("Content", event.content);
    AddStringField("Raw", event.data);
    EndHandler(top, 1);
}

void CallGatewayHandler(const fluxer::Event& event)
{
    SQInteger top = 0;
    if (!BeginHandler("onFluxerEvent", top)) return;
    squirrelApi->pushstring(squirrelVm, event.name.c_str(), static_cast<SQInteger>(event.name.size()));
    squirrelApi->pushstring(squirrelVm, event.data.c_str(), static_cast<SQInteger>(event.data.size()));
    EndHandler(top, 2);
}

std::string EventCallbackName(const std::string& eventName)
{
    std::string result = "onFluxer";
    bool uppercase = true;
    for (unsigned char character : eventName)
    {
        if (character == '_') { uppercase = true; continue; }
        result.push_back(uppercase ? static_cast<char>(std::toupper(character))
            : static_cast<char>(std::tolower(character)));
        uppercase = false;
    }
    return result;
}

void CallStructuredGatewayHandlers(const fluxer::Event& event)
{
    SQInteger top = 0;
    if (BeginHandler("onFluxerDispatch", top))
    {
        squirrelApi->newtable(squirrelVm);
        AddStringField("Name", event.name);
        AddIntegerField("Sequence", static_cast<SQInteger>(event.sequence));
        AddStringField("Raw", event.data);
        squirrelApi->pushstring(squirrelVm, "Data", -1);
        PushParsedJson(event.data);
        squirrelApi->newslot(squirrelVm, -3, SQFalse);
        EndHandler(top, 1);
    }

    // READY has its own richer callback table, produced by CallReadyHandler.
    if (event.name == "READY") return;
    const std::string callback = EventCallbackName(event.name);
    if (BeginHandler(callback.c_str(), top))
    {
        PushParsedJson(event.data);
        EndHandler(top, 1);
    }
}

void CallReadyHandler(const fluxer::Event& event)
{
    SQInteger top = 0;
    if (!BeginHandler("onFluxerReady", top)) return;
    squirrelApi->newtable(squirrelVm);
    AddStringField("UserID", event.authorId);
    AddStringField("Username", event.authorName);
    AddStringField("Raw", event.data);
    EndHandler(top, 1);
}

void CallResponseHandler(const fluxer::Event& event)
{
    SQInteger top = 0;
    if (!BeginHandler("onFluxerResponse", top)) return;
    squirrelApi->newtable(squirrelVm);
    AddIntegerField("RequestID", static_cast<SQInteger>(event.requestId));
    AddIntegerField("StatusCode", static_cast<SQInteger>(event.statusCode));
    AddStringField("Route", event.name);
    AddStringField("Body", event.data);
    squirrelApi->pushstring(squirrelVm, "Data", -1);
    PushParsedJson(event.data);
    squirrelApi->newslot(squirrelVm, -3, SQFalse);
    EndHandler(top, 1);
}

void CallStringHandler(const char* name, const std::string& value)
{
    SQInteger top = 0;
    if (!BeginHandler(name, top)) return;
    squirrelApi->pushstring(squirrelVm, value.c_str(), static_cast<SQInteger>(value.size()));
    EndHandler(top, 1);
}
}

namespace fluxerplugin
{
bool AttachToSquirrel()
{
    if (!PluginFunctions) return false;
    const int32_t pluginId = PluginFunctions->FindPlugin("SQHost2");
    if (pluginId < 0)
    {
        fluxerlog::Error("Unable to locate SQHost2.");
        return false;
    }
    std::size_t exportCount = 0;
    const void** exports = PluginFunctions->GetPluginExports(pluginId, &exportCount);
    if (!exports || exportCount == 0) return false;
    SquirrelImports* imports = *reinterpret_cast<SquirrelImports**>(const_cast<void**>(exports));
    if (!imports || !imports->GetSquirrelAPI || !imports->GetSquirrelVM) return false;
    HSQAPI* api = imports->GetSquirrelAPI();
    HSQUIRRELVM* vm = imports->GetSquirrelVM();
    if (!api || !*api || !vm || !*vm) return false;
    squirrelApi = *api;
    squirrelVm = *vm;

    const SQInteger originalTop = squirrelApi->gettop(squirrelVm);
    squirrelApi->pushroottable(squirrelVm);
    squirrelApi->pushstring(squirrelVm, "Fluxer", -1);
    squirrelApi->deleteslot(squirrelVm, -2, SQFalse);
    squirrelApi->pushstring(squirrelVm, "Fluxer", -1);
    squirrelApi->newtable(squirrelVm);
    RegisterFunction("Connect", SqConnect);
    RegisterFunction("Disconnect", SqDisconnect);
    RegisterFunction("SendMessage", SqSendMessage);
    RegisterFunction("SendPayload", SqSendPayload);
    RegisterFunction("EditMessage", SqEditMessage);
    RegisterFunction("DeleteMessage", SqDeleteMessage);
    RegisterFunction("Request", SqRequest);
    RegisterFunction("Get", SqGet);
    RegisterFunction("Post", SqPost);
    RegisterFunction("Put", SqPut);
    RegisterFunction("Patch", SqPatch);
    RegisterFunction("Delete", SqDelete);
    RegisterFunction("Multipart", SqMultipart);
    RegisterFunction("GatewaySend", SqGatewaySend);
    RegisterFunction("SetPresence", SqSetPresence);
    RegisterFunction("UpdateVoiceState", SqUpdateVoiceState);
    RegisterFunction("RequestGuildMembers", SqRequestGuildMembers);
    RegisterFunction("ConfigureGateway", SqConfigureGateway);
    RegisterFunction("IsRunning", SqIsRunning);
    RegisterFunction("IsReady", SqIsReady);
    const bool registered = SQ_SUCCEEDED(squirrelApi->newslot(squirrelVm, -3, SQFalse));
    squirrelApi->settop(squirrelVm, originalTop);
    // if (registered) fluxerlog::Info("Squirrel API registered.");
    return registered;
}

void DispatchFluxerEvents()
{
    fluxer::Event event;
    while (fluxer::PollEvent(event))
    {
        switch (event.kind)
        {
        case fluxer::EventKind::Gateway:
            CallGatewayHandler(event);
            CallStructuredGatewayHandlers(event);
            break;
        case fluxer::EventKind::Ready: CallReadyHandler(event); break;
        case fluxer::EventKind::Message: CallMessageHandler(event); break;
        case fluxer::EventKind::Response: CallResponseHandler(event); break;
        case fluxer::EventKind::Error: CallStringHandler("onFluxerError", event.data); break;
        case fluxer::EventKind::Disconnected: CallStringHandler("onFluxerDisconnect", ""); break;
        }
    }
}

void DetachFromSquirrel()
{
    squirrelVm = nullptr;
    squirrelApi = nullptr;
}

uint8_t HandlePluginCommand(uint32_t commandIdentifier)
{
    if (commandIdentifier == kSquirrelLoadedCommand)
        return AttachToSquirrel() ? 1 : 0;
    return 1;
}
}