#pragma once

#include <vector>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "PathGrid.h"
#include "Scene.h"
#include "SystemManager.h"
#include <SFML/Window/Keyboard.hpp>

namespace ECSEngine {

// How close, in world units, a flyer has to be to a path cell before it steers at the next one.
constexpr float kNodeReachSq = 20.0f * 20.0f;

// How far, in world units, a flyer can see the player before it switches from wandering to hunting.
constexpr float kSightRange = 1100.0f;

// Flight speed while following a path, in world units per frame at the fixed 30 fps step.
constexpr float kFlySpeed = 4.5f;

// Ground wander speed, matching what the spawner's timed input used to produce.
constexpr float kWanderSpeed = 2.0f;

// Frames between fresh A* plans. The path is a straight shot through open cells, so replanning often
// is cheap, but a crowd does not need a new one every frame.
constexpr int kReplanFrames = 15;

// Per-flyer pathfinding state. Added to any entity that should hunt the player through the level.
struct PathFollowerComponent {
    std::vector<std::pair<int, int>> path;  // cells start-first, from the flyer to the player
    size_t next = 0;                        // index of the cell the flyer is steering toward
    int recomputeCooldown = 0;              // frames until the next plan
};

// The hunter brain. While the player is far, the entity wanders on its own (the spawner's timed
// input drives that, exactly as before). Once the player is in sight, it asks A* for a route through
// the level's open cells and flies that route to the player - so it climbs over platforms and around
// walls instead of being stuck on one ledge. This is the A* feature: the same enemy that used to
// drift past a pit now crosses the whole map to reach you.
//
// It runs before GravitySystem and MovementSystem and only writes velocity. While it is flying it
// switches gravity off; when it gives up the chase it restores the fall and wanders normally.
template <typename... Components>
class PathfindingSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("PathfindingSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        Point2D playerPos{0.0f, 0.0f};
        bool havePlayer = false;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                CollisionComponent::CollisionTag::PLAYER) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            playerPos = entities.template GetComponent<LocationComponent>(id).loc;
            havePlayer = true;
            break;
        }
        if (!havePlayer) return kContinue;

        int playerCol = 0, playerRow = 0;
        const bool playerOnGrid = mGrid.NearestOpen(playerPos, playerCol, playerRow);

        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<PathFollowerComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            if (!entities.template HasComponent<MovementComponent>(id)) continue;

            auto& loc = entities.template GetComponent<LocationComponent>(id).loc;
            auto& move = entities.template GetComponent<MovementComponent>(id);
            auto& brain = entities.template GetComponent<PathFollowerComponent>(id);

            // The wander direction the spawner gave this entity: a timed input bit that says left or
            // right. It is the pre-pathfinding behaviour and it still runs when nothing is hunting.
            float wanderX = kWanderSpeed;
            if (entities.template HasComponent<TimedInputComponent>(id)) {
                const auto& timed = entities.template GetComponent<TimedInputComponent>(id);
                const bool right =
                    timed.keydown.test(static_cast<size_t>(sf::Keyboard::Scancode::Right)) ||
                    timed.keydown.test(static_cast<size_t>(sf::Keyboard::Scancode::D));
                wanderX = right ? kWanderSpeed : -kWanderSpeed;
            } else if (move.velocity.x < 0) {
                wanderX = -kWanderSpeed;
            }

            const float distance = static_cast<float>(loc.Distance(playerPos));
            if (distance > kSightRange || !playerOnGrid) {
                // Not hunting: wander, restore gravity, and forget the path.
                move.velocity.x = wanderX;
                brain.path.clear();
                brain.next = 0;
                if (entities.template HasComponent<GravityComponent>(id))
                    entities.template GetComponent<GravityComponent>(id).disabledTimer = 0;
                continue;
            }

            if (brain.recomputeCooldown > 0) --brain.recomputeCooldown;
            const bool needPath = brain.path.empty() || brain.next >= brain.path.size() ||
                                  brain.recomputeCooldown == 0;
            if (needPath) {
                int fc = 0, fr = 0;
                if (mGrid.NearestOpen(loc, fc, fr))
                    brain.path = mGrid.FindPath(fc, fr, playerCol, playerRow);
                brain.next = 0;
                brain.recomputeCooldown = kReplanFrames;
            }

            if (brain.path.empty() || brain.next >= brain.path.size()) {
                // Already on the player's cell: fly straight in for the last stretch.
                const Point2D toPlayer = playerPos - loc;
                move.velocity = toPlayer * (kFlySpeed / std::max(1.0f, static_cast<float>(toPlayer.Distance({0,0}))));
            } else {
                const auto [nc, nr] = brain.path[brain.next];
                const Point2D node = mGrid.CellToWorld(nc, nr);
                const Point2D toNode = node - loc;
                if (toNode.x * toNode.x + toNode.y * toNode.y <= kNodeReachSq) {
                    ++brain.next;
                } else {
                    const float len = std::max(1.0f, static_cast<float>(toNode.Distance({0, 0})));
                    move.velocity = toNode * (kFlySpeed / len);
                }
            }

            // Flying: switch gravity off so the hunter holds its line through the air. The collision
            // system still resolves it against solid tiles, so it cannot pass through walls.
            if (entities.template HasComponent<GravityComponent>(id))
                entities.template GetComponent<GravityComponent>(id).disabledTimer = 2;
        }

        return kContinue;
    }

    void SetGrid(PathGrid grid) { mGrid = std::move(grid); }

private:
    PathGrid mGrid;
};

}  // namespace ECSEngine
