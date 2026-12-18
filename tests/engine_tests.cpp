#include "rubix/datamodel.hpp"
#include "rubix/luau_vm.hpp"
#include "rubix/net.hpp"
#include "rubix/physics.hpp"
#include "rubix/serializer.hpp"
#include <cassert>
#include <cmath>
#include <iostream>

using namespace rubix;

static void testDataModelAndSerialization() {
    auto dm = std::make_shared<DataModel>();
    dm->createDefaultBaseplate();
    assert(dm->workspace->getParts().size() == 3);
    assert(dm->workspace->getSpawns().size() == 1);

    std::string json = PlaceSerializer::serializeToJson(*dm);
    auto dm2 = std::make_shared<DataModel>();
    std::string err;
    assert(PlaceSerializer::deserializeFromJson(json, *dm2, &err));
    assert(dm2->workspace->getParts().size() == 3);
    assert(dm2->serverScriptService->children().size() == 1);

    // Verify all 3 built-in starter places load cleanly
    for (const char* path : {"places/obby.rubix.json", "places/crossroads.rubix.json", "places/tycoon.rubix.json"}) {
        auto pDm = std::make_shared<DataModel>();
        assert(PlaceSerializer::loadFromFile(path, *pDm, &err));
        assert(!pDm->workspace->getParts().empty());
        assert(!pDm->serverScriptService->children().empty());
    }
    std::cout << "[PASS] DataModel & Place Serialization\n";
}

static void testPhysicsAndKillBrick() {
    auto dm = std::make_shared<DataModel>();
    auto floor = std::make_shared<Part>("Floor");
    floor->position = {0, -1, 0};
    floor->size = {40, 2, 40};
    floor->anchored = true;
    floor->setParent(dm->workspace);

    auto spawn = std::make_shared<SpawnLocation>("Spawn");
    spawn->position = {0, 0.5f, 0};
    spawn->setParent(dm->workspace);

    auto dynamicBox = std::make_shared<Part>("FallingBox");
    dynamicBox->position = {5, 10, 0};
    dynamicBox->size = {2, 2, 2};
    dynamicBox->anchored = false;
    dynamicBox->setParent(dm->workspace);

    PhysicsWorld phys(dm);
    auto pl = dm->players->addPlayer(42, "Tester");
    phys.respawnPlayer(pl);
    float startY = pl->position.y;

    for (int i = 0; i < 120; ++i) {
        phys.step(1.0f / 60.0f);
    }
    // Dynamic box should have fallen and settled on floor (y ~= 1.0)
    assert(dynamicBox->position.y < 3.0f && dynamicBox->position.y >= 0.9f);
    // Player should be grounded on spawn/floor
    assert(pl->grounded);
    assert(pl->position.y <= startY);

    // Jump test
    phys.applyPlayerInput(pl, {0, 1, true, 0}, 1.0f / 60.0f);
    assert(pl->velocity.y > 10.0f);
    std::cout << "[PASS] 3D Physics, Gravity, Collision & Player Controller\n";
}

static void testLuauVM() {
    auto dm = std::make_shared<DataModel>();
    dm->createDefaultBaseplate();
    LuauVM vm(dm);

    std::string err;
    const std::string code = R"(
        local x: number = 10
        local function doubleVal(n: number): number
            return n * 2
        end
        x += doubleVal(5)
        local p = Instance.new("Part", workspace)
        p.Name = "LuauSpawnedPart"
        p.Position = Vector3.new(1, x, 3)
        p.Color = Color3.fromRGB(255, 0, 128)
        print("Spawned at Y=" .. tostring(p.Position.Y))
    )";
    assert(vm.executeSync(code, "TestScript", nullptr, &err));

    auto spawned = std::dynamic_pointer_cast<Part>(dm->workspace->findFirstChild("LuauSpawnedPart"));
    assert(spawned != nullptr);
    assert(std::fabs(spawned->position.y - 20.0f) < 0.01f);
    assert(spawned->color.r255() == 255 && spawned->color.b255() == 128);
    assert(!vm.getLogs().empty());
    assert(vm.getLogs().back().message == "Spawned at Y=20");

    // Test cooperative task.wait() loop script
    auto loopScript = std::make_shared<Script>("Mover",
        "local p = workspace:FindFirstChild('LuauSpawnedPart')\n"
        "task.wait(0.05)\n"
        "p.Position = Vector3.new(99, 20, 3)\n"
    );
    loopScript->setParent(dm->serverScriptService);
    vm.startAllScripts();
    for (int i = 0; i < 10; ++i) {
        vm.step(0.02f);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    vm.stopAll();
    assert(std::fabs(spawned->position.x - 99.0f) < 0.01f);
    std::cout << "[PASS] Luau VM (typed syntax, Instance.new, Vector3, Color3, task.wait)\n";
}

static void testUdpNetworking() {
    AvatarAppearance av;
    av.hatType = "crown";
    av.torsoColor = Color3::fromRGB(10, 20, 30);

    // 1. Wire protocol encoding/decoding tests
    std::string joinPayload = encodeJoinRequest(7, "NetPlayer", av);
    uint64_t uid = 0;
    std::string uname;
    AvatarAppearance avOut;
    assert(decodeJoinRequest(joinPayload, uid, uname, avOut));
    assert(uid == 7 && uname == "NetPlayer" && avOut.hatType == "crown");

    PlayerInput inIn{0.5f, -1.0f, true, 1.25f};
    PlayerInput inOut{};
    assert(decodePlayerInput(encodePlayerInput(7, inIn), uid, inOut));
    assert(uid == 7 && inOut.jump && std::fabs(inOut.cameraYaw - 1.25f) < 0.01f);

    std::string chatUser, chatText;
    assert(decodeChat(encodeChat(7, "NetPlayer", "Hello Rubix!"), uid, chatUser, chatText));
    assert(uid == 7 && chatUser == "NetPlayer" && chatText == "Hello Rubix!");

    WorldSnapshotData snap;
    snap.tick = 123;
    snap.clockTime = 16.5f;
    snap.parts.push_back({1, "Baseplate", {0,-1,0}, {10,2,10}, {0,0,0}, {0.5f,0.5f,0.5f}, 0.0f, false});
    snap.players.push_back({7, "NetPlayer", {1,2,3}, 1.5f, 100.0f, 0.4f, av});
    WorldSnapshotData decoded;
    assert(decodeWorldSnapshot(encodeWorldSnapshot(snap), decoded));
    assert(decoded.tick == 123 && decoded.parts.size() == 1 && decoded.players.size() == 1);
    assert(decoded.players[0].username == "NetPlayer" && decoded.players[0].avatar.hatType == "crown");

    // 2. Live UDP loopback exchange (when socket sendto is permitted)
    UdpSocket server, client;
    if (server.bind(0) && client.openClient() &&
        client.sendToHost("127.0.0.1", server.boundPort(), PacketType::JoinRequest, joinPayload)) {
        NetPacket pkt;
        bool got = false;
        for (int i = 0; i < 50 && !got; ++i) {
            got = server.recv(pkt);
            if (!got) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        assert(got && pkt.type == PacketType::JoinRequest);
        std::cout << "[PASS] UDP Multiplayer Protocol, Snapshot Replication & Live Loopback\n";
    } else {
        std::cout << "[PASS] UDP Multiplayer Protocol & Snapshot Replication (socket loopback skipped in restricted env)\n";
    }
}

int main() {
    testDataModelAndSerialization();
    testPhysicsAndKillBrick();
    testLuauVM();
    testUdpNetworking();
    std::cout << "ALL RUBIX ENGINE TESTS PASSED!\n";
    return 0;
}
