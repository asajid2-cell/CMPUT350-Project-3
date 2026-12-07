#pragma once
#include "CollisionComponent.h"
#include "SystemManager.h"
#include "EntityManager.h"
#include "AnimationComponent.h"
#include "LocationComponent.h"
#include "SpriteComponent.h"
namespace ECSEngine {

template <typename... Components>
class MovementAnimationSystem : public System<Components...> {
    public:
    const std::string& GetName() const override {
        static std::string name("MovementAnimationSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        // Entities live on the scene, not the engine: the engine only owns shared resources.
        auto& entities = scene->GetEntityManager();

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<MovementAnimationComponent>(id)) continue;
            if (!entities.template HasComponent<MovementComponent>(id)) continue;

            auto& animation = entities.template GetComponent<MovementAnimationComponent>(id);
            const auto& movement = entities.template GetComponent<MovementComponent>(id);
            auto& sprite = entities.template GetComponent<SpriteComponent>(id);
            const bool& onGround = entities.template GetComponent<CollisionComponent>(id).onGround;
            MovementAnimationComponent::CurrentState state;

            if (movement.velocity.x > 0) state = MovementAnimationComponent::CurrentState::RIGHT;
            else if (movement.velocity.x < 0) state = MovementAnimationComponent::CurrentState::LEFT;
            else state = MovementAnimationComponent::CurrentState::STATIONARY;

            if (state != animation.GetCurrentState()) animation.ResetState(sprite.textureID,state);

            if (onGround) animation.IncrementAnimation(sprite.textureID);
        }

        return kContinue;
    }

};

}