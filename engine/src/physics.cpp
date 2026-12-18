#include "rubix/physics.hpp"
#include <algorithm>
#include <cmath>

namespace rubix {

PhysicsWorld::PhysicsWorld(std::shared_ptr<DataModel> dm) : dm_(std::move(dm)) {}

void PhysicsWorld::respawnPlayer(const std::shared_ptr<Player>& player) {
    auto spawns = dm_->workspace->getSpawns();
    if (!spawns.empty()) {
        auto& s = spawns[player->userId % spawns.size()];
        player->position = {s->position.x, s->position.y + s->size.y * 0.5f + 3.2f, s->position.z};
    } else {
        player->position = {0.0f, 6.0f, 0.0f};
    }
    player->velocity = {0.0f, 0.0f, 0.0f};
    player->health = 100.0f;
    player->grounded = false;
}

void PhysicsWorld::applyPlayerInput(const std::shared_ptr<Player>& player, const PlayerInput& input, float dt) {
    (void)dt;
    float walkSpeed = 18.0f;
    float jumpPower = 27.0f;

    float sinY = std::sin(input.cameraYaw);
    float cosY = std::cos(input.cameraYaw);

    // Forward along -cos/sin relative to camera
    Vec3 forward{-sinY, 0.0f, -cosY};
    Vec3 right{cosY, 0.0f, -sinY};

    Vec3 moveDir = forward * input.moveZ + right * input.moveX;
    float len = moveDir.length();
    if (len > 1e-4f) {
        moveDir = moveDir / len;
        player->velocity.x = moveDir.x * walkSpeed;
        player->velocity.z = moveDir.z * walkSpeed;
        player->yaw = std::atan2(moveDir.x, moveDir.z);
        player->animPhase += dt * 10.0f;
    } else {
        // Smooth friction stop
        player->velocity.x *= 0.72f;
        player->velocity.z *= 0.72f;
    }

    if (input.jump && player->grounded) {
        player->velocity.y = jumpPower;
        player->grounded = false;
    }
}

void PhysicsWorld::step(float dt) {
    if (dt <= 0.0f) return;
    float clampedDt = std::min(dt, 0.05f);
    stepParts(clampedDt);
    stepPlayers(clampedDt);
    dm_->runService->heartbeat.fire(clampedDt);
}

void PhysicsWorld::stepParts(float dt) {
    auto parts = dm_->workspace->getParts();
    float g = dm_->workspace->gravity;

    for (auto& p : parts) {
        if (!p->anchored) {
            p->velocity.y -= g * dt;
            p->position += p->velocity * dt;
            if (p->position.y < -150.0f) {
                p->destroy();
            }
        }
    }

    // Simple AABB collisions between dynamic and static/dynamic parts
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!parts[i]->canCollide) continue;
        for (size_t j = i + 1; j < parts.size(); ++j) {
            if (!parts[j]->canCollide) continue;
            if (parts[i]->anchored && parts[j]->anchored) continue;
            resolvePartCollisions(parts[i], parts[j]);
        }
    }
}

void PhysicsWorld::resolvePartCollisions(const std::shared_ptr<Part>& a, const std::shared_ptr<Part>& b) {
    AABB boxA = a->worldAABB();
    AABB boxB = b->worldAABB();
    if (!boxA.intersects(boxB)) return;

    float overlapX = std::min(boxA.max.x, boxB.max.x) - std::max(boxA.min.x, boxB.min.x);
    float overlapY = std::min(boxA.max.y, boxB.max.y) - std::max(boxA.min.y, boxB.min.y);
    float overlapZ = std::min(boxA.max.z, boxB.max.z) - std::max(boxA.min.z, boxB.min.z);

    Vec3 normal{0, 0, 0};
    float depth = 0.0f;
    if (overlapY <= overlapX && overlapY <= overlapZ) {
        depth = overlapY;
        normal.y = (a->position.y < b->position.y) ? -1.0f : 1.0f;
    } else if (overlapX <= overlapZ) {
        depth = overlapX;
        normal.x = (a->position.x < b->position.x) ? -1.0f : 1.0f;
    } else {
        depth = overlapZ;
        normal.z = (a->position.z < b->position.z) ? -1.0f : 1.0f;
    }

    if (!a->anchored && b->anchored) {
        a->position += normal * depth;
        if (normal.y > 0.5f && a->velocity.y < 0.0f) {
            a->velocity.y = -a->velocity.y * 0.25f;
            if (std::fabs(a->velocity.y) < 0.5f) a->velocity.y = 0.0f;
            a->velocity.x *= 0.9f;
            a->velocity.z *= 0.9f;
        }
    } else if (a->anchored && !b->anchored) {
        b->position -= normal * depth;
        if (normal.y < -0.5f && b->velocity.y < 0.0f) {
            b->velocity.y = -b->velocity.y * 0.25f;
            if (std::fabs(b->velocity.y) < 0.5f) b->velocity.y = 0.0f;
            b->velocity.x *= 0.9f;
            b->velocity.z *= 0.9f;
        }
    } else if (!a->anchored && !b->anchored) {
        a->position += normal * (depth * 0.5f);
        b->position -= normal * (depth * 0.5f);
    }

    a->touched.fire(b);
    b->touched.fire(a);
}

void PhysicsWorld::stepPlayers(float dt) {
    auto parts = dm_->workspace->getParts();
    auto players = dm_->players->getPlayers();
    float g = dm_->workspace->gravity;

    for (auto& pl : players) {
        pl->velocity.y -= g * dt;
        pl->position += pl->velocity * dt;
        pl->grounded = false;

        resolvePlayerAgainstParts(pl, parts);

        // Fall into void -> respawn
        if (pl->position.y < -60.0f || pl->health <= 0.0f) {
            respawnPlayer(pl);
        }
    }
}

void PhysicsWorld::resolvePlayerAgainstParts(const std::shared_ptr<Player>& player, const std::vector<std::shared_ptr<Part>>& parts) {
    // R6 Character collision box: width 2.0, height 5.0, depth 1.4
    const Vec3 halfSize{1.0f, 2.5f, 0.7f};

    for (const auto& part : parts) {
        AABB pBox{player->position - halfSize, player->position + halfSize};
        AABB bBox = part->worldAABB();
        if (!pBox.intersects(bBox)) continue;

        part->touched.fire(player);

        if (part->isKillBrick) {
            player->health = 0.0f;
            continue;
        }

        if (!part->canCollide) continue;

        float overlapX = std::min(pBox.max.x, bBox.max.x) - std::max(pBox.min.x, bBox.min.x);
        float overlapY = std::min(pBox.max.y, bBox.max.y) - std::max(pBox.min.y, bBox.min.y);
        float overlapZ = std::min(pBox.max.z, bBox.max.z) - std::max(pBox.min.z, bBox.min.z);

        if (overlapY <= overlapX && overlapY <= overlapZ) {
            if (player->position.y >= part->position.y) {
                player->position.y += overlapY;
                if (player->velocity.y < 0.0f) player->velocity.y = 0.0f;
                player->grounded = true;
            } else {
                player->position.y -= overlapY;
                if (player->velocity.y > 0.0f) player->velocity.y = 0.0f;
            }
        } else if (overlapX <= overlapZ) {
            if (player->position.x >= part->position.x) {
                player->position.x += overlapX;
            } else {
                player->position.x -= overlapX;
            }
            player->velocity.x = 0.0f;
        } else {
            if (player->position.z >= part->position.z) {
                player->position.z += overlapZ;
            } else {
                player->position.z -= overlapZ;
            }
            player->velocity.z = 0.0f;
        }
    }
}

} // namespace rubix
