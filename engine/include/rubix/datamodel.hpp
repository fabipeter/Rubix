#pragma once

#include "rubix/math.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace rubix {

class Instance;
using InstancePtr = std::shared_ptr<Instance>;
using InstanceWeakPtr = std::weak_ptr<Instance>;

struct SignalConnection {
    uint64_t id = 0;
    std::function<void()> disconnectFn;
    void disconnect() {
        if (disconnectFn) {
            disconnectFn();
            disconnectFn = nullptr;
        }
    }
};

template <typename... Args>
class Signal {
public:
    using Callback = std::function<void(Args...)>;

    SignalConnection connect(Callback cb) {
        uint64_t id = ++nextId_;
        slots_.push_back({id, std::move(cb)});
        return SignalConnection{id, [this, id]() { disconnect(id); }};
    }

    void disconnect(uint64_t id) {
        slots_.erase(std::remove_if(slots_.begin(), slots_.end(),
            [id](const Slot& s) { return s.id == id; }), slots_.end());
    }

    void fire(Args... args) {
        auto copy = slots_; // safe if callback disconnects
        for (auto& slot : copy) {
            if (slot.cb) slot.cb(args...);
        }
    }

    void clear() { slots_.clear(); }

private:
    struct Slot {
        uint64_t id;
        Callback cb;
    };
    uint64_t nextId_ = 0;
    std::vector<Slot> slots_;
};

enum class PartShape : uint8_t {
    Block = 0,
    Ball = 1,
    Cylinder = 2
};

enum class PartMaterial : uint8_t {
    Plastic = 0,
    SmoothPlastic = 1,
    Metal = 2,
    Neon = 3,
    Grass = 4,
    Wood = 5,
    Glass = 6
};

class Instance : public std::enable_shared_from_this<Instance> {
public:
    explicit Instance(std::string className, std::string name = "");
    virtual ~Instance() = default;

    uint64_t id() const { return id_; }
    void setId(uint64_t id) { id_ = id; }

    const std::string& className() const { return className_; }
    const std::string& name() const { return name_; }
    void setName(const std::string& n) { name_ = n; }

    InstancePtr parent() const { return parent_.lock(); }
    void setParent(const InstancePtr& newParent);

    const std::vector<InstancePtr>& children() const { return children_; }
    InstancePtr findFirstChild(const std::string& childName, bool recursive = false) const;
    InstancePtr findFirstChildOfClass(const std::string& cls) const;
    std::vector<InstancePtr> getDescendants() const;

    virtual InstancePtr clone() const;
    void destroy();

    bool isA(const std::string& cls) const {
        return className_ == cls || cls == "Instance";
    }

    Signal<InstancePtr> childAdded;
    Signal<InstancePtr> childRemoved;

protected:
    static std::atomic<uint64_t> sNextId_;
    uint64_t id_;
    std::string className_;
    std::string name_;
    InstanceWeakPtr parent_;
    std::vector<InstancePtr> children_;
};

class Folder : public Instance {
public:
    explicit Folder(const std::string& name = "Folder") : Instance("Folder", name) {}
    InstancePtr clone() const override;
};

class Model : public Instance {
public:
    explicit Model(const std::string& name = "Model") : Instance("Model", name) {}
    InstancePtr clone() const override;
};

class Part : public Instance {
public:
    explicit Part(const std::string& name = "Part");

    Vec3 position{0, 2, 0};
    Vec3 size{4, 1, 4};
    Vec3 rotation{0, 0, 0}; // degrees
    Vec3 velocity{0, 0, 0};
    Color3 color = Color3::fromRGB(163, 162, 165);
    float transparency = 0.0f;
    bool anchored = true;
    bool canCollide = true;
    PartShape shape = PartShape::Block;
    PartMaterial material = PartMaterial::Plastic;
    bool isKillBrick = false;

    Signal<InstancePtr> touched;

    AABB worldAABB() const {
        Vec3 half = size * 0.5f;
        return {position - half, position + half};
    }

    InstancePtr clone() const override;
};

class SpawnLocation : public Part {
public:
    explicit SpawnLocation(const std::string& name = "SpawnLocation");
    InstancePtr clone() const override;
};

class Humanoid : public Instance {
public:
    explicit Humanoid(const std::string& name = "Humanoid") : Instance("Humanoid", name) {}
    float health = 100.0f;
    float maxHealth = 100.0f;
    float walkSpeed = 16.0f;
    float jumpPower = 24.0f;
    bool grounded = false;

    Signal<> died;
    void takeDamage(float amount);
    InstancePtr clone() const override;
};

struct AvatarAppearance {
    Color3 headColor = Color3::fromRGB(245, 205, 48);
    Color3 torsoColor = Color3::fromRGB(13, 105, 172);
    Color3 leftArmColor = Color3::fromRGB(245, 205, 48);
    Color3 rightArmColor = Color3::fromRGB(245, 205, 48);
    Color3 leftLegColor = Color3::fromRGB(75, 151, 75);
    Color3 rightLegColor = Color3::fromRGB(75, 151, 75);
    std::string hatType = "none"; // none, top_hat, crown, visor, halo
    Color3 hatColor = Color3::fromRGB(230, 50, 50);
};

class Player : public Instance {
public:
    explicit Player(uint64_t userId = 1, const std::string& username = "Player");

    uint64_t userId = 1;
    std::string displayName;
    AvatarAppearance avatar;
    std::shared_ptr<Model> character;
    std::unordered_map<std::string, double> leaderstats;

    // Live character state (for multiplayer & physics)
    Vec3 position{0, 5, 0};
    Vec3 velocity{0, 0, 0};
    float yaw = 0.0f;
    float health = 100.0f;
    bool grounded = false;
    float animPhase = 0.0f;

    InstancePtr clone() const override;
};

class Script : public Instance {
public:
    explicit Script(const std::string& name = "Script", std::string source = "");
    std::string source;
    bool disabled = false;
    InstancePtr clone() const override;
};

class RemoteEvent : public Instance {
public:
    explicit RemoteEvent(const std::string& name = "RemoteEvent") : Instance("RemoteEvent", name) {}
    Signal<std::shared_ptr<Player>, std::string> onServerEvent;
    Signal<std::string> onClientEvent;
    InstancePtr clone() const override;
};

class Lighting : public Instance {
public:
    Lighting() : Instance("Lighting", "Lighting") {}
    float clockTime = 14.0f; // 0..24
    float brightness = 1.0f;
    Color3 ambient = Color3::fromRGB(110, 120, 135);
    Color3 skyColor = Color3::fromRGB(115, 178, 240);
    float fogEnd = 400.0f;
};

class Workspace : public Instance {
public:
    Workspace() : Instance("Workspace", "Workspace") {}
    float gravity = 65.0f;

    std::vector<std::shared_ptr<Part>> getParts() const;
    std::vector<std::shared_ptr<SpawnLocation>> getSpawns() const;
    std::shared_ptr<Part> raycast(const Vec3& origin, const Vec3& dir, float maxDist = 500.0f, float* outDist = nullptr) const;
};

class PlayersService : public Instance {
public:
    PlayersService() : Instance("Players", "Players") {}
    std::shared_ptr<Player> addPlayer(uint64_t userId, const std::string& username, const AvatarAppearance& avatar = {});
    void removePlayer(uint64_t userId);
    std::shared_ptr<Player> getPlayerById(uint64_t userId) const;
    std::vector<std::shared_ptr<Player>> getPlayers() const;

    Signal<std::shared_ptr<Player>> playerAdded;
    Signal<std::shared_ptr<Player>> playerRemoving;
};

class RunService : public Instance {
public:
    RunService() : Instance("RunService", "RunService") {}
    Signal<float> heartbeat;
};

class DataModel : public Instance {
public:
    DataModel();

    std::shared_ptr<Workspace> workspace;
    std::shared_ptr<PlayersService> players;
    std::shared_ptr<Lighting> lighting;
    std::shared_ptr<Folder> replicatedStorage;
    std::shared_ptr<Folder> serverScriptService;
    std::shared_ptr<Folder> starterGui;
    std::shared_ptr<RunService> runService;

    std::string placeName = "Untitled Place";
    std::string placeDescription = "A Rubix 3D Experience";
    uint64_t placeId = 0;

    InstancePtr getService(const std::string& serviceName) const;
    static InstancePtr createInstance(const std::string& className);

    void createDefaultBaseplate();
    void clearWorkspace();
};

} // namespace rubix
