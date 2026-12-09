#pragma once

#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "PathfindingSystem.h"
#include "Scene.h"
#include "SystemManager.h"
#include <SFML/Window/Keyboard.hpp>

namespace ECSEngine {

// An in-app test pilot, switched on only when the AUTOPLAY environment variable is set. It drives the
// player through the player's OWN InputComponent key bits and ClickComponent - the exact path a human
// uses - and never touches the operating system's keyboard or mouse. That means running a test never
// sends synthetic input to the developer's desktop: no stray clicks, no keys landing in other windows.
//
// Behaviour is deliberately simple: shoot the nearest zombie when one is in range, back away from a
// zombie that gets too close, and otherwise walk forward, jumping when a wall stops it. It exists to
// exercise the enemy AI across the map, not to play well.
template <typename... Components>
class AutoplaySystem : public System<Components...> {
public:
    static bool Enabled() {
        static const bool on = std::getenv("AUTOPLAY") != nullptr;
        return on;
    }

    const std::string& GetName() const override {
        static std::string name("AutoplaySystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        if (!Enabled()) return kContinue;
        auto& entities = scene->GetEntityManager();

        // Find the player: the collider tagged PLAYER that also has input, a click (the gun) and a body.
        EntityID player = std::numeric_limits<EntityID>::max();
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                CollisionComponent::CollisionTag::PLAYER) continue;
            if (!entities.template HasComponent<InputComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            player = id;
            break;
        }
        if (player == std::numeric_limits<EntityID>::max()) return kContinue;

        auto& input = entities.template GetComponent<InputComponent>(player);
        auto& movement = entities.template GetComponent<MovementComponent>(player);
        const auto& playerLoc = entities.template GetComponent<LocationComponent>(player).loc;
        const bool onGround = entities.template HasComponent<CollisionComponent>(player)
                                  ? entities.template GetComponent<CollisionComponent>(player).onGround
                                  : false;

        // A target is a zombie (pathfollower brain) or the boss. In the arena there are no zombies,
        // so without the second case the pilot would stand still and never fire a shot.
        EntityID nearestZombie = std::numeric_limits<EntityID>::max();
        Point2D nearestLoc{0.0f, 0.0f};
        float nearestDist = 1.0e18f;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            const bool isZombie = entities.template HasComponent<PathFollowerComponent>(id);
            const bool isBoss = entities.template HasComponent<CollisionComponent>(id) &&
                                entities.template GetComponent<CollisionComponent>(id).mTag ==
                                    CollisionComponent::CollisionTag::BOSS;
            if (!isZombie && !isBoss) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            const Point2D zl = entities.template GetComponent<LocationComponent>(id).loc;
            const float d = static_cast<float>(playerLoc.Distance(zl));
            if (d < nearestDist) {
                nearestDist = d;
                nearestLoc = zl;
                nearestZombie = id;
            }
        }

        // Clear the movement keys; the choice below sets whichever we want held this frame.
        input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::A));
        input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::D));
        input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Space));

        const bool threat = nearestZombie != std::numeric_limits<EntityID>::max() && nearestDist < 700.0f;
        const bool tooClose = threat && nearestDist < 250.0f;

        int wantDir = 1;  // default: advance to the right
        if (threat) {
            // Aim the gun at the zombie by writing the click into the player's own ClickComponent. It
            // alternates every other frame so the InputSystem sees the click as a fresh press each
            // time and actually fires, instead of latching on a click that is already down.
            if (entities.template HasComponent<ClickComponent>(player)) {
                auto& click = entities.template GetComponent<ClickComponent>(player);
                const Point2D aim = scene->GetWindowManager().WorldToWindow(
                    Point2D{nearestLoc.x + 32.0f, nearestLoc.y + 58.0f});
                click.mPosition = aim;
                click.isClicked = (mFireTick % 2) == 0;
            }
            ++mFireTick;
            // Back away from a zombie that is right on top of us.
            if (tooClose) wantDir = nearestLoc.x > playerLoc.x ? -1 : 1;
        } else if (entities.template HasComponent<ClickComponent>(player)) {
            // Not shooting: make sure the click is released so the next real threat fires cleanly.
            entities.template GetComponent<ClickComponent>(player).isClicked = false;
        }

        input.keydown.set(static_cast<size_t>(wantDir > 0 ? sf::Keyboard::Scancode::D
                                                          : sf::Keyboard::Scancode::A));

        // Jump when a wall has stopped our forward progress: holding a direction but going nowhere on
        // the ground means something solid is in the way, so hop it.
        if (onGround && std::abs(movement.velocity.x) < 0.5f) ++mBlocked;
        else mBlocked = 0;
        if (mBlocked > 6) {
            input.keydown.set(static_cast<size_t>(sf::Keyboard::Scancode::Space));
            mBlocked = 0;
        }

        return kContinue;
    }

private:
    int mFireTick = 0;
    int mBlocked = 0;
};

}  // namespace ECSEngine
