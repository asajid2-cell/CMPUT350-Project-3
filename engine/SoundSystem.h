#pragma once

#include "Scene.h"
#include "SystemManager.h"
#include "SoundComponent.h"
#include "ECSEngine.h"


namespace ECSEngine {

// Straight integration: position moves by velocity. No collision here -- the collision system runs
// after this and pushes anything that ended up inside a wall back out.
template <typename... Components>
class SoundSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("SoundSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        return kContinue;
    }
};

}  // namespace ECSEngine
