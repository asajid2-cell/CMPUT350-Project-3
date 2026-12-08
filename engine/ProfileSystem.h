#pragma once

#include <memory>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "PlayerProfile.h"
#include "Scene.h"
#include "SystemManager.h"
#include <SFML/Window/Keyboard.hpp>

namespace ECSEngine {

// Watches the player during the level and folds each frame into a shared PlayerProfile, which the
// nemesis reads when the arena opens. It observes only - it never changes the game - so it is safe
// to leave running and easy to reason about.
//
// Jump and dash presses are taken from the key edge (down this frame, not last), the same bits the
// input system reads, so the count matches what the player actually did. Distance is measured to the
// nearest zombie, and the player's x tracks how wide a strip they roam.
template <typename... Components>
class ProfileSystem : public System<Components...> {
public:
    explicit ProfileSystem(std::shared_ptr<PlayerProfile> profile) : mProfile(std::move(profile)) {}

    const std::string& GetName() const override {
        static std::string name("ProfileSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        if (!mProfile) return kContinue;
        auto& entities = scene->GetEntityManager();

        constexpr EntityID kNone = static_cast<EntityID>(-1);
        EntityID playerID = kNone;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<CollisionComponent>(id) &&
                entities.template GetComponent<CollisionComponent>(id).mTag ==
                    CollisionComponent::CollisionTag::PLAYER) {
                playerID = id;
                break;
            }
        }
        if (playerID == kNone) return kContinue;
        if (!entities.template HasComponent<LocationComponent>(playerID)) return kContinue;

        const Point2D pos = entities.template GetComponent<LocationComponent>(playerID).loc;
        const bool rising = entities.template HasComponent<MovementComponent>(playerID) &&
                            entities.template GetComponent<MovementComponent>(playerID).velocity.y < -0.5f;

        bool jumped = false, dashed = false;
        if (entities.template HasComponent<InputComponent>(playerID)) {
            const auto& input = entities.template GetComponent<InputComponent>(playerID);
            const auto down = [&](sf::Keyboard::Scancode a, sf::Keyboard::Scancode b) {
                const size_t sa = static_cast<size_t>(a), sb = static_cast<size_t>(b);
                const bool now = input.keydown.test(sa) || input.keydown.test(sb);
                const bool before = input.lastKeydown.test(sa) || input.lastKeydown.test(sb);
                return now && !before;
            };
            jumped = down(sf::Keyboard::Scancode::Space, sf::Keyboard::Scancode::Z);
            dashed = down(sf::Keyboard::Scancode::LShift, sf::Keyboard::Scancode::C);
        }

        // Distance to the nearest zombie, so the profile knows if the player fights close or keeps
        // away.
        float nearest = -1.0f;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                CollisionComponent::CollisionTag::ZOMBIE) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            const float d = static_cast<float>(
                entities.template GetComponent<LocationComponent>(id).loc.Distance(pos));
            if (nearest < 0.0f || d < nearest) nearest = d;
        }

        mProfile->ObserveFrame(1.0f / 30.0f, jumped, dashed, rising, nearest, pos.x);
        return kContinue;
    }

private:
    std::shared_ptr<PlayerProfile> mProfile;
};

}  // namespace ECSEngine
