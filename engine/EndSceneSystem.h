#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ProgressComponent.h"
#include "Scene.h"
#include "SystemManager.h"
#include "TextDraw.h"
#include "WindowManager.h"
#include <SFML/Graphics/Font.hpp>
#include <SFML/Window/Keyboard.hpp>

namespace ECSEngine {

// The win/lose card. It is handed a fixed snapshot of the run -- the score, the flags, whether the
// player won -- because the gameplay scene is popped the moment this appears and its entities are
// gone. A copy of the numbers is all it needs to draw.
//
// ENTER or a click asks the engine to build a fresh run through the builder the game installed,
// which is the same reset path the menu uses.
template <typename... Components>
class EndSceneSystem : public System<Components...> {
public:
    struct Result {
        bool won = false;
        int kills = 0;
        int quota = 0;
        int flags = 0;
        int flagsTotal = 0;
        float secondsUsed = 0.0f;
        // When set, this card is the nemesis outcome rather than the level run: the title and body
        // change to the boss fight, so the arena can reuse the same scene.
        bool nemesis = false;
        int nemesisHits = 0;  // hits the boss landed, for a "it beat you N times" line
    };

    using OnRestart = std::function<std::shared_ptr<SceneView<Components...>>(EngineView<Components...>*)>;

    EndSceneSystem(Result result, const sf::Font& font, const sf::Font& bigFont, OnRestart restart)
        : mResult(result), mFont(font), mBigFont(bigFont), mRestart(std::move(restart)) {}

    const std::string& GetName() const override {
        static std::string name("EndSceneSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& window = scene->GetWindowManager();
        const Rect bounds = window.GetWindowBounds();

        const float cardW = 640.0f;
        const float cardH = 340.0f;
        const sf::FloatRect card{{(bounds.width - cardW) * 0.5f, 150.0f}, {cardW, cardH}};
        DrawPanel(window, card, sf::Color(20, 14, 8, 220));

        const sf::Color title = mResult.won ? sf::Color(255, 224, 120) : sf::Color(230, 90, 80);
        const std::string heading = mResult.nemesis
                                        ? (mResult.won ? "NEMESIS FELLED" : "THE RIVAL PREVAILS")
                                        : (mResult.won ? "YOU ESCAPED" : "YOU DIED");
        DrawText(window, mBigFont, {heading, 0.0f, 195.0f, 52, title, true});

        // The kill line reads as progress even on a loss, so a level run never feels empty. The
        // nemesis card has no kill quota, so it shows how many hits the boss landed instead.
        if (!mResult.nemesis) {
            const std::string kills = "Kills  " + std::to_string(mResult.kills) + " / " +
                                      std::to_string(mResult.quota);
            DrawText(window, mFont, {kills, 0.0f, 280.0f, 26, sf::Color(235, 225, 205), true});
        }

        if (mResult.nemesis) {
            const std::string hits = "It landed " + std::to_string(mResult.nemesisHits) +
                                     (mResult.nemesisHits == 1 ? " hit" : " hits");
            DrawText(window, mFont, {hits, 0.0f, 320.0f, 26, sf::Color(235, 225, 205), true});
        } else {
            const std::string flags = "Flags  " + std::to_string(mResult.flags) + " / " +
                                      std::to_string(mResult.flagsTotal);
            DrawText(window, mFont, {flags, 0.0f, 320.0f, 26, sf::Color(235, 225, 205), true});
        }

        // PERFECT only when every flag was taken and the run was won -- a reason to replay.
        if (mResult.won && mResult.flagsTotal > 0 && mResult.flags == mResult.flagsTotal)
            DrawText(window, mBigFont, {"PERFECT RUN", 0.0f, 388.0f, 30, sf::Color(120, 255, 150),
                                        true});

        DrawText(window, mFont, {"ENTER / click to play again", 0.0f, 440.0f, 24,
                                 sf::Color(255, 210, 120), true});

        // Restart on the ENTER press edge, or a click.
        const bool enterDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Scancode::Enter);
        bool clicked = false;
        auto& entities = scene->GetEntityManager();
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<ClickComponent>(id)) continue;
            const auto& click = entities.template GetComponent<ClickComponent>(id);
            if (click.isClicked && !click.wasClicked) clicked = true;
            entities.template GetComponent<ClickComponent>(id).wasClicked = click.isClicked;
        }

        if ((enterDown && !mEnterWasDown) || clicked) {
            // Replace the end card with a fresh run.
            engine->AddScene(mRestart(engine));
            engine->PopScene();
        }
        mEnterWasDown = enterDown;

        return kContinue;
    }

private:
    Result mResult;
    const sf::Font& mFont;
    const sf::Font& mBigFont;
    OnRestart mRestart;
    bool mEnterWasDown = false;
};

}  // namespace ECSEngine
