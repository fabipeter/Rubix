#include "rubix/datamodel.hpp"
#include <algorithm>

namespace rubix {

std::atomic<uint64_t> Instance::sNextId_{1};

Instance::Instance(std::string className, std::string name)
    : id_(sNextId_.fetch_add(1)),
      className_(std::move(className)),
      name_(name.empty() ? className_ : std::move(name)) {}

void Instance::setParent(const InstancePtr& newParent) {
    auto self = shared_from_this();
    if (auto oldParent = parent_.lock()) {
        if (oldParent == newParent) return;
        auto& ch = oldParent->children_;
        ch.erase(std::remove(ch.begin(), ch.end(), self), ch.end());
        oldParent->childRemoved.fire(self);
    }
    parent_ = newParent;
    if (newParent) {
        newParent->children_.push_back(self);
        newParent->childAdded.fire(self);
    }
}

InstancePtr Instance::findFirstChild(const std::string& childName, bool recursive) const {
    for (const auto& c : children_) {
        if (c->name() == childName) return c;
    }
    if (recursive) {
        for (const auto& c : children_) {
            if (auto found = c->findFirstChild(childName, true)) return found;
        }
    }
    return nullptr;
}

InstancePtr Instance::findFirstChildOfClass(const std::string& cls) const {
    for (const auto& c : children_) {
        if (c->className() == cls) return c;
    }
    return nullptr;
}

std::vector<InstancePtr> Instance::getDescendants() const {
    std::vector<InstancePtr> out;
    for (const auto& c : children_) {
        out.push_back(c);
        auto sub = c->getDescendants();
        out.insert(out.end(), sub.begin(), sub.end());
    }
    return out;
}

InstancePtr Instance::clone() const {
    auto copy = std::make_shared<Instance>(className_, name_);
    for (const auto& c : children_) {
        auto cc = c->clone();
        cc->setParent(copy);
    }
    return copy;
}

void Instance::destroy() {
    auto childrenCopy = children_;
    for (auto& c : childrenCopy) {
        c->destroy();
    }
    setParent(nullptr);
}

InstancePtr Folder::clone() const {
    auto copy = std::make_shared<Folder>(name_);
    for (const auto& c : children_) {
        c->clone()->setParent(copy);
    }
    return copy;
}

InstancePtr Model::clone() const {
    auto copy = std::make_shared<Model>(name_);
    for (const auto& c : children_) {
        c->clone()->setParent(copy);
    }
    return copy;
}

Part::Part(const std::string& name) : Instance("Part", name) {}

InstancePtr Part::clone() const {
    auto copy = std::make_shared<Part>(name_);
    copy->position = position;
    copy->size = size;
    copy->rotation = rotation;
    copy->velocity = velocity;
    copy->color = color;
    copy->transparency = transparency;
    copy->anchored = anchored;
    copy->canCollide = canCollide;
    copy->shape = shape;
    copy->material = material;
    copy->isKillBrick = isKillBrick;
    for (const auto& c : children_) {
        c->clone()->setParent(copy);
    }
    return copy;
}

SpawnLocation::SpawnLocation(const std::string& name) : Part(name) {
    className_ = "SpawnLocation";
    size = {6.0f, 1.0f, 6.0f};
    color = Color3::fromRGB(163, 162, 165);
    anchored = true;
}

InstancePtr SpawnLocation::clone() const {
    auto copy = std::make_shared<SpawnLocation>(name_);
    copy->position = position;
    copy->size = size;
    copy->rotation = rotation;
    copy->color = color;
    copy->transparency = transparency;
    copy->anchored = anchored;
    copy->canCollide = canCollide;
    return copy;
}

void Humanoid::takeDamage(float amount) {
    if (health <= 0.0f) return;
    health = std::max(0.0f, health - amount);
    if (health <= 0.0f) {
        died.fire();
    }
}

InstancePtr Humanoid::clone() const {
    auto copy = std::make_shared<Humanoid>(name_);
    copy->health = health;
    copy->maxHealth = maxHealth;
    copy->walkSpeed = walkSpeed;
    copy->jumpPower = jumpPower;
    return copy;
}

Player::Player(uint64_t uid, const std::string& username)
    : Instance("Player", username), userId(uid), displayName(username) {}

InstancePtr Player::clone() const {
    auto copy = std::make_shared<Player>(userId, name_);
    copy->displayName = displayName;
    copy->avatar = avatar;
    return copy;
}

Script::Script(const std::string& name, std::string src)
    : Instance("Script", name), source(std::move(src)) {}

InstancePtr Script::clone() const {
    auto copy = std::make_shared<Script>(name_, source);
    copy->disabled = disabled;
    return copy;
}

InstancePtr RemoteEvent::clone() const {
    return std::make_shared<RemoteEvent>(name_);
}

std::vector<std::shared_ptr<Part>> Workspace::getParts() const {
    std::vector<std::shared_ptr<Part>> out;
    for (const auto& inst : getDescendants()) {
        if (auto p = std::dynamic_pointer_cast<Part>(inst)) {
            out.push_back(p);
        }
    }
    return out;
}

std::vector<std::shared_ptr<SpawnLocation>> Workspace::getSpawns() const {
    std::vector<std::shared_ptr<SpawnLocation>> out;
    for (const auto& inst : getDescendants()) {
        if (auto s = std::dynamic_pointer_cast<SpawnLocation>(inst)) {
            out.push_back(s);
        }
    }
    return out;
}

std::shared_ptr<Part> Workspace::raycast(const Vec3& origin, const Vec3& dir, float maxDist, float* outDist) const {
    Vec3 normDir = dir.normalized();
    float closest = maxDist;
    std::shared_ptr<Part> hitPart = nullptr;
    for (const auto& p : getParts()) {
        float t = 0.0f;
        if (p->worldAABB().rayIntersect(origin, normDir, t)) {
            if (t >= 0.0f && t < closest) {
                closest = t;
                hitPart = p;
            }
        }
    }
    if (hitPart && outDist) *outDist = closest;
    return hitPart;
}

std::shared_ptr<Player> PlayersService::addPlayer(uint64_t userId, const std::string& username, const AvatarAppearance& avatar) {
    if (auto existing = getPlayerById(userId)) return existing;
    auto p = std::make_shared<Player>(userId, username);
    p->avatar = avatar;
    p->setParent(shared_from_this());
    playerAdded.fire(p);
    return p;
}

void PlayersService::removePlayer(uint64_t userId) {
    if (auto p = getPlayerById(userId)) {
        playerRemoving.fire(p);
        p->destroy();
    }
}

std::shared_ptr<Player> PlayersService::getPlayerById(uint64_t userId) const {
    for (const auto& c : children_) {
        if (auto p = std::dynamic_pointer_cast<Player>(c)) {
            if (p->userId == userId) return p;
        }
    }
    return nullptr;
}

std::vector<std::shared_ptr<Player>> PlayersService::getPlayers() const {
    std::vector<std::shared_ptr<Player>> out;
    for (const auto& c : children_) {
        if (auto p = std::dynamic_pointer_cast<Player>(c)) out.push_back(p);
    }
    return out;
}

DataModel::DataModel() : Instance("DataModel", "Game") {
    workspace = std::make_shared<Workspace>();
    players = std::make_shared<PlayersService>();
    lighting = std::make_shared<Lighting>();
    replicatedStorage = std::make_shared<Folder>("ReplicatedStorage");
    serverScriptService = std::make_shared<Folder>("ServerScriptService");
    starterGui = std::make_shared<Folder>("StarterGui");
    runService = std::make_shared<RunService>();
}

InstancePtr DataModel::getService(const std::string& serviceName) const {
    if (serviceName == "Workspace") return workspace;
    if (serviceName == "Players") return players;
    if (serviceName == "Lighting") return lighting;
    if (serviceName == "ReplicatedStorage") return replicatedStorage;
    if (serviceName == "ServerScriptService") return serverScriptService;
    if (serviceName == "StarterGui") return starterGui;
    if (serviceName == "RunService") return runService;
    return nullptr;
}

InstancePtr DataModel::createInstance(const std::string& className) {
    if (className == "Part") return std::make_shared<Part>();
    if (className == "SpawnLocation") return std::make_shared<SpawnLocation>();
    if (className == "Folder") return std::make_shared<Folder>();
    if (className == "Model") return std::make_shared<Model>();
    if (className == "Script") return std::make_shared<Script>();
    if (className == "Humanoid") return std::make_shared<Humanoid>();
    if (className == "RemoteEvent") return std::make_shared<RemoteEvent>();
    return std::make_shared<Instance>(className);
}

void DataModel::createDefaultBaseplate() {
    clearWorkspace();
    auto baseplate = std::make_shared<Part>("Baseplate");
    baseplate->position = {0.0f, -1.0f, 0.0f};
    baseplate->size = {128.0f, 2.0f, 128.0f};
    baseplate->color = Color3::fromRGB(91, 154, 76);
    baseplate->anchored = true;
    baseplate->material = PartMaterial::Grass;
    baseplate->setParent(workspace);

    auto spawn = std::make_shared<SpawnLocation>("SpawnLocation");
    spawn->position = {0.0f, 0.5f, 0.0f};
    spawn->color = Color3::fromRGB(205, 205, 210);
    spawn->setParent(workspace);

    auto demoBlock = std::make_shared<Part>("NeonPillar");
    demoBlock->position = {10.0f, 4.0f, -8.0f};
    demoBlock->size = {4.0f, 8.0f, 4.0f};
    demoBlock->color = Color3::fromRGB(0, 170, 255);
    demoBlock->material = PartMaterial::Neon;
    demoBlock->anchored = true;
    demoBlock->setParent(workspace);

    auto script = std::make_shared<Script>("WelcomeScript",
        "-- Rubix Luau Script\n"
        "local pillar = workspace:FindFirstChild(\"NeonPillar\")\n"
        "print(\"Rubix Baseplate initialized!\")\n"
        "local t = 0\n"
        "while true do\n"
        "    task.wait(0.05)\n"
        "    t = t + 0.05\n"
        "    if pillar then\n"
        "        pillar.Position = Vector3.new(10, 4 + math.sin(t * 2) * 1.5, -8)\n"
        "    end\n"
        "end\n"
    );
    script->setParent(serverScriptService);
}

void DataModel::clearWorkspace() {
    auto ch = workspace->children();
    for (auto& c : ch) c->destroy();
    auto sc = serverScriptService->children();
    for (auto& c : sc) c->destroy();
}

} // namespace rubix
