#pragma once

#include <functional>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "LivesComponent.h"
#include "NemesisComponent.h"
#include "Scene.h"
#include "SystemManager.h"

namespace ECSEngine {

// Decides how the nemesis fight ends, from state the collision pass already wrote: the boss at zero
// health means the player won; the last life spent means the nemesis won. On a decision it calls the
// end callback once, which builds and pushes the end card and pops the arena - the same pattern the
// gameplay scene uses for its win/lose card.
template <typename... Components>
class NemesisArenaSystem : public System<Components...> {
public:
    using OnEnd = std::function<void(EngineView<Components...>*, bool won, int hitsLanded)>;

    explicit NemesisArenaSystem(OnEnd onEnd) : mOnEnd(std::move(onEnd)) {}

    const std::string& GetName() const override {
        static std::string name("NemesisArenaSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();
        NemesisComponent* nem = nullptr;
        int lives = -1;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<NemesisComponent>(id))
                nem = &entities.template GetComponent<NemesisComponent>(id);
            if (entities.template HasComponent<LivesComponent>(id))
                lives = entities.template GetComponent<LivesComponent>(id).lives;
        }
        if (nem == nullptr || nem->fightOver) return kContinue;

        const int remainingBossHp = nem->health;
        const int hits = nem->hitsLanded;
        // The boss entity is removed by the collision pass when its health hits zero, so a missing
        // boss (nem still points at its slot) reads as "health gone". The removal path sets health to
        // zero first, which is the signal we key on.
        if (remainingBossHp <= 0) {
            nem->fightOver = true;
            nem->won = true;
            if (mOnEnd) mOnEnd(engine, true, hits);
        } else if (lives == 0) {
            nem->fightOver = true;
            nem->won = false;
            if (mOnEnd) mOnEnd(engine, false, hits);
        }
        return kContinue;
    }

private:
    OnEnd mOnEnd;
};

}  // namespace ECSEngine
