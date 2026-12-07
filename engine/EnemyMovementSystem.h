#pragma once

#include "Entity.h"
#include "InputComponent.h"
#include <cassert>
#include <vector>
#include "SystemManager.h"
namespace ECSEngine {

// Straight integration: position moves by velocity. No collision here -- the collision system runs
// after this and pushes anything that ended up inside a wall back out.
template <typename... Components>
class EnemyMovementSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("EnemyMovementSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        // Entities live on the scene, not the engine: the engine only owns shared resources.
        auto& entities = scene->GetEntityManager();
        std::vector<EntityID> RemoveQueue;


        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<TimedInputComponent>(id)) continue;
            assert(entities.template HasComponent<InputComponent>(id));

            TimedInputComponent& timedInput = entities.template GetComponent<TimedInputComponent>(id);
            InputComponent& input = entities.template GetComponent<InputComponent>(id);

            input.lastKeydown = input.keydown;
            input.keydown = timedInput.keydown;

            if (timedInput.timer == 0) {
                input.keydown ^= timedInput.keydown & input.keydown;
                RemoveQueue.push_back(id);
                continue;
            }

            timedInput.timer += -1;


        }

        for (const auto& id : RemoveQueue) entities.template RemoveComponent<TimedInputComponent>(id);

        return kContinue;
    }
};

}  // namespace ECSEngine
