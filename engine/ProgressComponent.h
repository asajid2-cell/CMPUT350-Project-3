#pragma once

#include <cmath>
#include <functional>

#include "CollisionComponent.h"
#include "EntityManager.h"
#include "LivesComponent.h"
#include "LocationComponent.h"
#include "ScoreComponent.h"
#include "Scene.h"
#include "SystemManager.h"

namespace ECSEngine {

// The level's win/lose rules. One entity carries this; ScoreSystem still writes the score, and this
// reads it to decide what the run is worth.
//
// The loop is: fill the kill quota by clearing zombies as you travel the level, then reach the exit
// on the right. Time running out or losing the last life ends the run as a loss. A run that reaches
// the exit with the quota full is a win, and the flags collected decide whether it was PERFECT.
struct ProgressComponent {
    // Kills needed before the exit opens. The level can field up to 90 zombies (15 spawners x 6) and
    // a straight run meets ~60, so 45 forces you to engage most of the horde rather than stroll past.
    // It sits below the top gun's rung (60): forty-five gets you to the boss, sixty earns the rifle.
    int killQuota = 45;      // kills needed before the exit opens
    float exitX = 0.0f;      // world x of the exit marker; reaching it with the quota full wins
    float secondsTotal = 300.0f;       // the whole run, a five-minute clock
    float secondsLeft = secondsTotal;  // counts down while the gameplay scene is on top
    int flagsTotal = 0;
    int flagsCollected = 0;

    bool won = false;
    bool lost = false;
    bool finished = false;   // the end has been reported and an end scene pushed
};

// Runs the clock and decides the outcome once, then asks the game to show the end scene through the
// callback it installed. Added after the collision and score passes, so it sees this frame's kills
// and this frame's life loss.
template <typename... Components>
class GameRulesSystem : public System<Components...> {
public:
    using OnEnd = std::function<void(EngineView<Components...>*, const ProgressComponent&)>;

    explicit GameRulesSystem(OnEnd onEnd) : mOnEnd(std::move(onEnd)) {}

    const std::string& GetName() const override {
        static std::string name("GameRulesSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        ProgressComponent* progress = nullptr;
        EntityID livesID = 0;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<ProgressComponent>(id))
                progress = &entities.template GetComponent<ProgressComponent>(id);
            if (entities.template HasComponent<LivesComponent>(id)) livesID = id;
        }
        if (progress == nullptr || progress->finished) return kContinue;

        // Score is the kill count. ScoreSystem already increments it on every kill.
        int kills = 0;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<ScoreComponent>(id)) {
                kills = entities.template GetComponent<ScoreComponent>(id).score;
                break;
            }
        }

        // Clock. Frame-rate independent enough at the fixed 30 fps the game runs at.
        progress->secondsLeft -= 1.0f / 30.0f;
        if (progress->secondsLeft < 0.0f) progress->secondsLeft = 0.0f;

        // Loss: time out or all lives gone.
        if (livesID != 0 && entities.template GetComponent<LivesComponent>(livesID).gameOver)
            progress->lost = true;
        if (progress->secondsLeft <= 0.0f) progress->lost = true;

        // Win: quota reached and the player has reached the exit on the right. Checked only when the
        // run has not already been lost, so a death on the last frame cannot also read as a win.
        if (!progress->lost && kills >= progress->killQuota) {
            for (const Entity& e : entities) {
                const EntityID id = e.GetID();
                if (!entities.IsValid(id)) continue;
                if (!entities.template HasComponent<CollisionComponent>(id)) continue;
                if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                    CollisionComponent::CollisionTag::PLAYER) continue;
                if (!entities.template HasComponent<LocationComponent>(id)) continue;
                if (entities.template GetComponent<LocationComponent>(id).loc.x >= progress->exitX)
                    progress->won = true;
                break;
            }
        }

        if (progress->won || progress->lost) {
            progress->finished = true;
            if (mOnEnd) mOnEnd(engine, *progress);
        }

        return kContinue;
    }

private:
    OnEnd mOnEnd;
};

}  // namespace ECSEngine
