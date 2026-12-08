#pragma once

#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Scene.h"
#include "SystemManager.h"
#include "TextDraw.h"
#include "WindowManager.h"
#include <SFML/Graphics/Font.hpp>
#include <SFML/Window/Keyboard.hpp>

namespace ECSEngine {

// The front-end scene: a title and a prompt, drawn as text. Its system listens for the start key,
// and when it fires it asks the engine to build and push the gameplay scene through the callback
// the game installed -- so this file never has to know what a level is.
//
// The build scene is a std::function so the menu is reusable: the game hands it the one function
// that constructs a fresh gameplay scene, and the menu just calls it. Push is deferred through the
// engine's AddScene, which already waits until the end of the frame to reorder the stack.
template <typename... Components>
class MenuSceneSystem : public System<Components...> {
public:
    using BuildGameplay = std::function<std::shared_ptr<SceneView<Components...>>(EngineView<Components...>*)>;

    MenuSceneSystem(const sf::Font& font, const sf::Font& bigFont, BuildGameplay build)
        : mFont(font), mBigFont(bigFont), mBuild(std::move(build)) {}

    const std::string& GetName() const override {
        static std::string name("MenuSceneSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& window = scene->GetWindowManager();
        const Rect bounds = window.GetWindowBounds();

        // Backdrop: the sky colour, then a card behind the title.
        const float cardW = 620.0f;
        const float cardH = 300.0f;
        const sf::FloatRect card{{(bounds.width - cardW) * 0.5f, 150.0f}, {cardW, cardH}};
        DrawPanel(window, card, sf::Color(20, 14, 8, 180));

        DrawText(window, mBigFont,
                 {"NIGHT OF THE HORDE", 0.0f, 208.0f, 42, sf::Color(255, 236, 200), true});
        DrawText(window, mFont, {"Survive the spikes and the dead.", 0.0f, 290.0f, 24,
                                 sf::Color(230, 220, 200), true});
        DrawText(window, mFont, {"ENTER / click to begin", 0.0f, 350.0f, 28,
                                 sf::Color(255, 210, 120), true});
        DrawText(window, mFont, {"WASD or arrows to move   SPACE to jump   SHIFT to dash", 0.0f, 405.0f,
                                 18, sf::Color(200, 190, 175), true});

        // Start on Enter (edge) or a click anywhere. Edge so holding Enter does not re-trigger.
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

        const bool startDown = StartPressed();
        if (startDown && !mStartWasDown) clicked = true;  // press edge
        mStartWasDown = startDown;

        if (clicked) {
            // Deferred: AddScene pushes onto a list the engine drains between frames, so building
            // the gameplay scene here cannot disturb the running stack.
            engine->AddScene(mBuild(engine));
            // Pop the menu so the game becomes the top scene once it is added this same frame.
            engine->PopScene();
        }

        return kContinue;
    }

private:
    bool StartPressed() const {
        // Headless/CI runs set AUTOPLAY, which means "start the level and let the in-app pilot drive".
        // Pressing start straight away lets a test harness reach the world without any OS-level input
        // injection, which is unreliable inside a virtual display.
        if (std::getenv("AUTOPLAY") != nullptr) return true;
        // The engine writes key bits into the scene's input entities, but a menu has no entity to
        // hold them. Read the key directly here -- this is the one place a scene may poll SFML,
        // because it owns no player and so has nothing in the ECS to read.
        return sf::Keyboard::isKeyPressed(sf::Keyboard::Scancode::Enter) ||
               sf::Keyboard::isKeyPressed(sf::Keyboard::Scancode::Space);
    }

    const sf::Font& mFont;
    const sf::Font& mBigFont;
    BuildGameplay mBuild;
    bool mStartWasDown = false;  // last frame's start-key state, for the press edge
};

}  // namespace ECSEngine
