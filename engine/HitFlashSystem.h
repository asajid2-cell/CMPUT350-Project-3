#pragma once

#include "EntityManager.h"
#include "HitFlashComponent.h"
#include "Scene.h"
#include "SystemManager.h"

namespace ECSEngine {

// Counts each flash down and recomputes its strength, so the sprite system only has to read the
// value. Runs before SpriteSystem: strength is set here and consumed in the draw pass that follows.
template <typename... Components>
class HitFlashSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("HitFlashSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<HitFlashComponent>(id)) continue;

            auto& flash = entities.template GetComponent<HitFlashComponent>(id);
            if (flash.framesLeft <= 0) {
                flash.flashStrength = 0.0f;
                continue;
            }
            // Strength runs from 1 on the first frame to 0 on the last, so the flash fades rather
            // than cutting off.
            --flash.framesLeft;
            flash.flashStrength = flash.totalFrames > 0
                                      ? static_cast<float>(flash.framesLeft) /
                                            static_cast<float>(flash.totalFrames)
                                      : 0.0f;
        }

        return kContinue;
    }
};

}  // namespace ECSEngine
