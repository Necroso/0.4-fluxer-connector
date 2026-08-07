#pragma once

#include <cstdint>
#include <string>

namespace fluxer
{
enum class EventKind
{
    Gateway,
    Ready,
    Message,
    Response,
    Error,
    Disconnected
};

struct Event
{
    EventKind kind = EventKind::Gateway;
    std::string name;
    std::string data;
    std::string id;
    std::string channelId;
    std::string guildId;
    std::string authorId;
    std::string authorName;
    bool authorIsBot = false;
    std::string content;
    std::uint64_t requestId = 0;
    long statusCode = 0;
    long long sequence = -1;
};

bool Connect(const std::string& token, const std::string& apiUrl);
void Disconnect();
bool QueueMessage(const std::string& channelId, const std::string& content, std::uint64_t& requestId);
bool QueueRequest(const std::string& method, const std::string& path,
    const std::string& body, std::uint64_t& requestId);
bool QueueMultipartRequest(const std::string& method, const std::string& path,
    const std::string& payloadJson, const std::string& filePath,
    const std::string& fileName, std::uint64_t& requestId);
bool QueueGatewayCommand(int opcode, const std::string& dataJson);
bool ConfigureGateway(int shardIndex, int shardCount, int identifyFlags);
bool PollEvent(Event& event);
bool IsRunning();
bool IsReady();
}