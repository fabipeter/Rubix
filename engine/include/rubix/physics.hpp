#pragma once

#include "rubix/datamodel.hpp"

namespace rubix {

struct PlayerInput {
    float moveX = 0.0f; // -1..1 (A/D)
    float moveZ = 0.0f; // -1..1 (W/S)
    bool jump = false;
    float cameraYaw = 0.0f; // radians
};

class PhysicsWorld {
public:
    explicit PhysicsWorld(std::shared_ptr<DataModel> dm);

    void step(float dt);
    void applyPlayerInput(const std::shared_ptr<Player>& player, const PlayerInput& input, float dt);
    void respawnPlayer(const std::shared_ptr<Player>& player);

private:
    std::shared_ptr<DataModel> dm_;
    void stepParts(float dt);
    void stepPlayers(float dt);
    void resolvePartCollisions(const std::shared_ptr<Part>& a, const std::shared_ptr<Part>& b);
    void resolvePlayerAgainstParts(const std::shared_ptr<Player>& player, const std::vector<std::shared_ptr<Part>>& parts);
};

} // namespace rubix
