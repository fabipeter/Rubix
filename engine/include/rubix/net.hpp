#pragma once

#include "rubix/datamodel.hpp"
#include "rubix/physics.hpp"
#include <cstdint>
#include <netinet/in.h>
#include <string>
#include <vector>

namespace rubix {

enum class PacketType : uint8_t {
    JoinRequest = 1,
    JoinAccept = 2,
    PlayerInput = 3,
    WorldSnapshot = 4,
    ChatMessage = 5,
    Leave = 6,
    Ping = 7,
    Pong = 8
};

struct NetEndpoint {
    sockaddr_in addr{};
    std::string key() const;
};

struct NetPacket {
    PacketType type = PacketType::Ping;
    std::string payload;
    NetEndpoint sender;
};

class UdpSocket {
public:
    UdpSocket();
    ~UdpSocket();

    bool bind(uint16_t port);
    bool openClient();
    uint16_t boundPort() const { return boundPort_; }

    bool sendTo(const NetEndpoint& dest, PacketType type, const std::string& payload);
    bool sendToHost(const std::string& host, uint16_t port, PacketType type, const std::string& payload);
    bool recv(NetPacket& out);
    void close();

private:
    int fd_ = -1;
    uint16_t boundPort_ = 0;
};

struct ReplicatedPartState {
    uint64_t id = 0;
    std::string name;
    Vec3 position;
    Vec3 size;
    Vec3 rotation;
    Color3 color;
    float transparency = 0.0f;
    bool isKillBrick = false;
};

struct ReplicatedPlayerState {
    uint64_t userId = 0;
    std::string username;
    Vec3 position;
    float yaw = 0.0f;
    float health = 100.0f;
    float animPhase = 0.0f;
    AvatarAppearance avatar;
};

struct WorldSnapshotData {
    uint64_t tick = 0;
    float clockTime = 14.0f;
    std::vector<ReplicatedPartState> parts;
    std::vector<ReplicatedPlayerState> players;
};

// Compact wire encoders/decoders
std::string encodeJoinRequest(uint64_t userId, const std::string& username, const AvatarAppearance& av);
bool decodeJoinRequest(const std::string& payload, uint64_t& userId, std::string& username, AvatarAppearance& av);

std::string encodePlayerInput(uint64_t userId, const PlayerInput& in);
bool decodePlayerInput(const std::string& payload, uint64_t& userId, PlayerInput& in);

std::string encodeWorldSnapshot(const WorldSnapshotData& snap);
bool decodeWorldSnapshot(const std::string& payload, WorldSnapshotData& snap);

std::string encodeChat(uint64_t userId, const std::string& username, const std::string& text);
bool decodeChat(const std::string& payload, uint64_t& userId, std::string& username, std::string& text);

} // namespace rubix
