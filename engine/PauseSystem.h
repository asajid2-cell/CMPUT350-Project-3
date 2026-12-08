#pragma once

#include <functional>
#include <memory>
#include <string>

#include "Scene.h"
#include "SystemManager.h"
#include "TextDraw.h"
#include "WindowManager.h"
#include <SFML/Graphics/Font.hpp>
#include <SFML/Window/Keyboard.hpp>

namespace ECSEngine {

// Lives in the gameplay scene. Watches Escape and, on the press edge, builds and pushes the pause
// scene through the builder the game installed. Push is deferred by AddScene, so this is safe to
// call from inside the scene's own frame.
template <typename... Components>
class PauseTriggerSystem : public System<Components...> {
public:
    using BuildPause = std::function<std::shared_ptr<SceneView<Components...>>(EngineView<Components...>*)>;

    explicit PauseTriggerSystem(BuildPause build) : mBuild(std::move(build)) {}

    const std::string& GetName() const override {
        static std::string name("PauseTriggerSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* /*scene*/) override {
        const bool down = sf::Keyboard::isKeyPressed(sf::Keyboard::Scancode::Escape);
        if (down && !mWasDown) engine->AddScene(mBuild(engine));
        mWasDown = down;
        return kContinue;
    }

private:
    BuildPause mBuild;
    bool mWasDown = false;
};

// The pause scene. Opaque: it covers the game with a dark card and a prompt, so nothing of the
// frozen level shows through and there is no half-drawn frame to reason about. Escape or Q closes
// it, which pops back to the game underneath. A click also resumes.
template <typename... Components>
class PauseSceneSystem : public System<Components...> {
public:
    PauseSceneSystem(const sf::Font& font, const sf::Font& bigFont) : mFont(font), mBigFont(bigFont) {}

    const std::string& GetName() const override {
        static std::string name("PauseSceneSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& window = scene->GetWindowManager();
        const Rect bounds = window.GetWindowBounds();

        // Full-screen dim, then the prompt card.
        sf::RectangleShape dim({bounds.width, bounds.height});
        dim.setFillColor(sf::Color(0, 0, 0, 170));
        window.GetWindow()->draw(dim);

        const float cardW = 460.0f;
        const float cardH = 200.0f;
        const sf::FloatRect card{{(bounds.width - cardW) * 0.5f, 250.0f}, {cardW, cardH}};
        DrawPanel(window, card, sf::Color(20, 14, 8, 230));

        DrawText(window, mBigFont, {"PAUSED", 0.0f, 290.0f, 52, sf::Color(255, 236, 200), true});
        DrawText(window, mFont, {"ESC or Q to resume", 0.0f, 385.0f, 24,
                                 sf::Color(255, 210, 120), true});

        // Close on the Escape/Q press edge, or on a click. Edge-triggered so the Escape that opened
        // the pause does not immediately close it on the next frame.
        const bool closeDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Scancode::Escape) ||
                               sf::Keyboard::isKeyPressed(sf::Keyboard::Scancode::Q);

        auto& entities = scene->GetEntityManager();
        bool clicked = false;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<ClickComponent>(id)) continue;
            const auto& click = entities.template GetComponent<ClickComponent>(id);
            if (click.isClicked && !click.wasClicked) clicked = true;
            entities.template GetComponent<ClickComponent>(id).wasClicked = click.isClicked;
        }

        if ((closeDown && !mCloseWasDown) || clicked) engine->PopScene();
        mCloseWasDown = closeDown;

        return kContinue;
    }

private:
    const sf::Font& mFont;
    const sf::Font& mBigFont;
    // Starts true: the Escape that opened the pause is still held on the first frame here, and the
    // edge that closes it must wait for a fresh press.
    bool mCloseWasDown = true;
};

}  // namespace ECSEngine
