#include "rubix/net.hpp"
#include "rubix/serializer.hpp"
#include <arpa/inet.h>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>

namespace rubix {

std::string NetEndpoint::key() const {
    char ip[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof(ip));
    return std::string(ip) + ":" + std::to_string(ntohs(addr.sin_port));
}

UdpSocket::UdpSocket() = default;

UdpSocket::~UdpSocket() {
    close();
}

void UdpSocket::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

bool UdpSocket::bind(uint16_t port) {
    close();
    fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd_ < 0) return false;

    int reuse = 1;
    setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    fcntl(fd_, F_SETFL, O_NONBLOCK);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);
    if (::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        close();
        return false;
    }

    socklen_t len = sizeof(addr);
    if (getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
        boundPort_ = ntohs(addr.sin_port);
    }
    return true;
}

bool UdpSocket::openClient() {
    return bind(0);
}

bool UdpSocket::sendTo(const NetEndpoint& dest, PacketType type, const std::string& payload) {
    if (fd_ < 0) return false;
    std::string buf;
    buf.reserve(1 + payload.size());
    buf.push_back(static_cast<char>(type));
    buf.append(payload);
    ssize_t sent = ::sendto(fd_, buf.data(), buf.size(), 0,
        reinterpret_cast<const sockaddr*>(&dest.addr), sizeof(dest.addr));
    return sent == static_cast<ssize_t>(buf.size());
}

bool UdpSocket::sendToHost(const std::string& host, uint16_t port, PacketType type, const std::string& payload) {
    NetEndpoint ep{};
    ep.addr.sin_family = AF_INET;
    ep.addr.sin_port = htons(port);
    inet_pton(AF_INET, host.c_str(), &ep.addr.sin_addr);
    return sendTo(ep, type, payload);
}

bool UdpSocket::recv(NetPacket& out) {
    if (fd_ < 0) return false;
    char buf[65507];
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);
    ssize_t n = ::recvfrom(fd_, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
    if (n <= 0) return false;
    out.type = static_cast<PacketType>(static_cast<uint8_t>(buf[0]));
    out.payload.assign(buf + 1, static_cast<size_t>(n - 1));
    out.sender.addr = from;
    return true;
}

std::string encodeJoinRequest(uint64_t userId, const std::string& username, const AvatarAppearance& av) {
    std::ostringstream oss;
    oss << userId << "\n" << username << "\n" << PlaceSerializer::serializeAvatarJson(av);
    return oss.str();
}

bool decodeJoinRequest(const std::string& payload, uint64_t& userId, std::string& username, AvatarAppearance& av) {
    std::istringstream iss(payload);
    std::string idLine, avJson;
    if (!std::getline(iss, idLine)) return false;
    if (!std::getline(iss, username)) return false;
    std::getline(iss, avJson);
    try { userId = std::stoull(idLine); } catch (...) { return false; }
    av = PlaceSerializer::deserializeAvatarJson(avJson);
    return true;
}

std::string encodePlayerInput(uint64_t userId, const PlayerInput& in) {
    std::ostringstream oss;
    oss << userId << " " << in.moveX << " " << in.moveZ << " " << (in.jump ? 1 : 0) << " " << in.cameraYaw;
    return oss.str();
}

bool decodePlayerInput(const std::string& payload, uint64_t& userId, PlayerInput& in) {
    std::istringstream iss(payload);
    int j = 0;
    if (!(iss >> userId >> in.moveX >> in.moveZ >> j >> in.cameraYaw)) return false;
    in.jump = (j != 0);
    return true;
}

std::string encodeWorldSnapshot(const WorldSnapshotData& snap) {
    std::ostringstream oss;
    oss << snap.tick << " " << snap.clockTime << " " << snap.parts.size() << " " << snap.players.size() << "\n";
    for (const auto& p : snap.parts) {
        oss << p.id << " "
            << p.position.x << " " << p.position.y << " " << p.position.z << " "
            << p.size.x << " " << p.size.y << " " << p.size.z << " "
            << p.rotation.x << " " << p.rotation.y << " " << p.rotation.z << " "
            << p.color.r << " " << p.color.g << " " << p.color.b << " "
            << p.transparency << " " << (p.isKillBrick ? 1 : 0) << " " << p.name << "\n";
    }
    for (const auto& pl : snap.players) {
        oss << pl.userId << " "
            << pl.position.x << " " << pl.position.y << " " << pl.position.z << " "
            << pl.yaw << " " << pl.health << " " << pl.animPhase << " "
            << pl.avatar.headColor.r << " " << pl.avatar.headColor.g << " " << pl.avatar.headColor.b << " "
            << pl.avatar.torsoColor.r << " " << pl.avatar.torsoColor.g << " " << pl.avatar.torsoColor.b << " "
            << pl.avatar.leftLegColor.r << " " << pl.avatar.leftLegColor.g << " " << pl.avatar.leftLegColor.b << " "
            << pl.avatar.hatColor.r << " " << pl.avatar.hatColor.g << " " << pl.avatar.hatColor.b << " "
            << pl.avatar.hatType << " " << pl.username << "\n";
    }
    return oss.str();
}

bool decodeWorldSnapshot(const std::string& payload, WorldSnapshotData& snap) {
    std::istringstream iss(payload);
    size_t partCount = 0, playerCount = 0;
    if (!(iss >> snap.tick >> snap.clockTime >> partCount >> playerCount)) return false;
    std::string dummy;
    std::getline(iss, dummy);

    snap.parts.clear();
    snap.parts.reserve(partCount);
    for (size_t i = 0; i < partCount; ++i) {
        std::string line;
        if (!std::getline(iss, line)) break;
        std::istringstream ls(line);
        ReplicatedPartState p;
        int kb = 0;
        if (ls >> p.id
               >> p.position.x >> p.position.y >> p.position.z
               >> p.size.x >> p.size.y >> p.size.z
               >> p.rotation.x >> p.rotation.y >> p.rotation.z
               >> p.color.r >> p.color.g >> p.color.b
               >> p.transparency >> kb) {
            p.isKillBrick = (kb != 0);
            std::getline(ls >> std::ws, p.name);
            snap.parts.push_back(std::move(p));
        }
    }

    snap.players.clear();
    snap.players.reserve(playerCount);
    for (size_t i = 0; i < playerCount; ++i) {
        std::string line;
        if (!std::getline(iss, line)) break;
        std::istringstream ls(line);
        ReplicatedPlayerState pl;
        if (ls >> pl.userId
               >> pl.position.x >> pl.position.y >> pl.position.z
               >> pl.yaw >> pl.health >> pl.animPhase
               >> pl.avatar.headColor.r >> pl.avatar.headColor.g >> pl.avatar.headColor.b
               >> pl.avatar.torsoColor.r >> pl.avatar.torsoColor.g >> pl.avatar.torsoColor.b
               >> pl.avatar.leftLegColor.r >> pl.avatar.leftLegColor.g >> pl.avatar.leftLegColor.b
               >> pl.avatar.hatColor.r >> pl.avatar.hatColor.g >> pl.avatar.hatColor.b
               >> pl.avatar.hatType) {
            pl.avatar.leftArmColor = pl.avatar.headColor;
            pl.avatar.rightArmColor = pl.avatar.headColor;
            pl.avatar.rightLegColor = pl.avatar.leftLegColor;
            std::getline(ls >> std::ws, pl.username);
            snap.players.push_back(std::move(pl));
        }
    }
    return true;
}

std::string encodeChat(uint64_t userId, const std::string& username, const std::string& text) {
    std::ostringstream oss;
    oss << userId << "\n" << username << "\n" << text;
    return oss.str();
}

bool decodeChat(const std::string& payload, uint64_t& userId, std::string& username, std::string& text) {
    std::istringstream iss(payload);
    std::string idLine;
    if (!std::getline(iss, idLine)) return false;
    if (!std::getline(iss, username)) return false;
    std::getline(iss, text);
    try { userId = std::stoull(idLine); } catch (...) { return false; }
    return true;
}

} // namespace rubix
