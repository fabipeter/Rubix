#include "rubix/datamodel.hpp"
#include "rubix/luau_vm.hpp"
#include "rubix/net.hpp"
#include "rubix/physics.hpp"
#include "rubix/serializer.hpp"
#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>
#include <unordered_map>

using namespace rubix;

namespace {
std::atomic<bool> gRunning{true};
void handleSignal(int) { gRunning.store(false); }

struct ClientPeer {
    uint64_t userId = 0;
    std::string username;
    NetEndpoint endpoint;
    PlayerInput lastInput;
    std::chrono::steady_clock::time_point lastSeen;
};
} // namespace

int main(int argc, char** argv) {
    uint16_t port = 53640;
    std::string placePath;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc) port = static_cast<uint16_t>(std::stoi(argv[++i]));
        else if (arg == "--place" && i + 1 < argc) placePath = argv[++i];
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    auto dm = std::make_shared<DataModel>();
    if (!placePath.empty()) {
        std::string err;
        if (!PlaceSerializer::loadFromFile(placePath, *dm, &err)) {
            std::cerr << "[RCCService] Failed to load place '" << placePath << "': " << err << "\n";
            dm->createDefaultBaseplate();
        } else {
            std::cout << "[RCCService] Loaded place: " << dm->placeName << " (" << dm->workspace->getParts().size() << " parts)\n";
        }
    } else {
        dm->createDefaultBaseplate();
        std::cout << "[RCCService] Loaded default Baseplate\n";
    }

    PhysicsWorld physics(dm);
    LuauVM vm(dm);
    vm.setLogCallback([](LogLevel lvl, const std::string& msg) {
        const char* tag = lvl == LogLevel::Error ? "ERR" : (lvl == LogLevel::Warn ? "WARN" : "LUAU");
        std::cout << "[" << tag << "] " << msg << std::endl;
    });
    vm.startAllScripts();

    UdpSocket sock;
    if (!sock.bind(port)) {
        std::cerr << "[RCCService] Failed to bind UDP port " << port << "\n";
        return 1;
    }
    std::cout << "[RCCService] Listening on UDP 0.0.0.0:" << sock.boundPort() << std::endl;

    std::unordered_map<std::string, ClientPeer> peers;
    uint64_t tick = 0;
    const float dt = 1.0f / 60.0f;

    while (gRunning.load()) {
        auto frameStart = std::chrono::steady_clock::now();

        // 1. Drain incoming UDP packets
        NetPacket pkt;
        while (sock.recv(pkt)) {
            std::string epKey = pkt.sender.key();
            auto now = std::chrono::steady_clock::now();

            if (pkt.type == PacketType::JoinRequest) {
                uint64_t uid = 0;
                std::string uname;
                AvatarAppearance av;
                if (decodeJoinRequest(pkt.payload, uid, uname, av)) {
                    auto player = dm->players->addPlayer(uid, uname, av);
                    physics.respawnPlayer(player);
                    peers[epKey] = ClientPeer{uid, uname, pkt.sender, {}, now};
                    std::cout << "[RCCService] Player joined: " << uname << " (id=" << uid << ") from " << epKey << std::endl;
                    sock.sendTo(pkt.sender, PacketType::JoinAccept, std::to_string(uid) + "\n" + dm->placeName);
                }
            } else if (pkt.type == PacketType::PlayerInput) {
                uint64_t uid = 0;
                PlayerInput in;
                if (decodePlayerInput(pkt.payload, uid, in)) {
                    auto it = peers.find(epKey);
                    if (it != peers.end()) {
                        it->second.lastInput = in;
                        it->second.lastSeen = now;
                    }
                }
            } else if (pkt.type == PacketType::ChatMessage) {
                uint64_t uid = 0;
                std::string uname, text;
                if (decodeChat(pkt.payload, uid, uname, text)) {
                    std::cout << "[Chat] " << uname << ": " << text << std::endl;
                    for (const auto& [k, peer] : peers) {
                        sock.sendTo(peer.endpoint, PacketType::ChatMessage, pkt.payload);
                    }
                }
            } else if (pkt.type == PacketType::Leave) {
                auto it = peers.find(epKey);
                if (it != peers.end()) {
                    std::cout << "[RCCService] Player left: " << it->second.username << std::endl;
                    dm->players->removePlayer(it->second.userId);
                    peers.erase(it);
                }
            } else if (pkt.type == PacketType::Ping) {
                sock.sendTo(pkt.sender, PacketType::Pong, pkt.payload);
            }
        }

        // 2. Apply inputs & step authoritative physics + Luau VM
        for (const auto& [k, peer] : peers) {
            if (auto pl = dm->players->getPlayerById(peer.userId)) {
                physics.applyPlayerInput(pl, peer.lastInput, dt);
            }
        }
        physics.step(dt);
        vm.step(dt);
        ++tick;

        // 3. Replicate world snapshot at 20Hz
        if (tick % 3 == 0 && !peers.empty()) {
            WorldSnapshotData snap;
            snap.tick = tick;
            snap.clockTime = dm->lighting->clockTime;
            for (const auto& p : dm->workspace->getParts()) {
                snap.parts.push_back({p->id(), p->name(), p->position, p->size, p->rotation, p->color, p->transparency, p->isKillBrick});
            }
            for (const auto& pl : dm->players->getPlayers()) {
                snap.players.push_back({pl->userId, pl->name(), pl->position, pl->yaw, pl->health, pl->animPhase, pl->avatar});
            }
            std::string encoded = encodeWorldSnapshot(snap);
            for (const auto& [k, peer] : peers) {
                sock.sendTo(peer.endpoint, PacketType::WorldSnapshot, encoded);
            }
        }

        // 4. Prune timed-out peers (15s)
        auto now = std::chrono::steady_clock::now();
        for (auto it = peers.begin(); it != peers.end();) {
            if (std::chrono::duration_cast<std::chrono::seconds>(now - it->second.lastSeen).count() > 15) {
                std::cout << "[RCCService] Player timed out: " << it->second.username << std::endl;
                dm->players->removePlayer(it->second.userId);
                it = peers.erase(it);
            } else {
                ++it;
            }
        }

        auto elapsed = std::chrono::steady_clock::now() - frameStart;
        auto target = std::chrono::microseconds(16667);
        if (elapsed < target) {
            std::this_thread::sleep_for(target - elapsed);
        }
    }

    vm.stopAll();
    std::cout << "[RCCService] Shutdown complete.\n";
    return 0;
}
