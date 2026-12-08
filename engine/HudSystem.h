#pragma once

#include <cmath>
#include <string>

#include "EntityManager.h"
#include "LocationComponent.h"
#include "ProgressComponent.h"
#include "Scene.h"
#include "ScoreComponent.h"
#include "SystemManager.h"
#include "TextDraw.h"
#include "WindowManager.h"
#include <SFML/Graphics/Font.hpp>
#include <SFML/Graphics/RectangleShape.hpp>

namespace ECSEngine {

// Draws the run's status as screen-space shapes and text, over everything the scene has drawn:
//   - a kill-quota bar across the top, filling as the score climbs toward the quota
//   - the time left, top centre
//   - flags collected, top right
//   - a "REACH THE EXIT" prompt once the quota is full
//
// Kept separate from ScoreSystem (which drives the digit sprites) because a bar and a countdown read
// better than more digits, and this way the rules live in one place.
template <typename... Components>
class HudSystem : public System<Components...> {
public:
    HudSystem(const sf::Font& font) : mFont(font) {}

    const std::string& GetName() const override {
        static std::string name("HudSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();
        auto& window = scene->GetWindowManager();
        const Rect bounds = window.GetWindowBounds();

        const ProgressComponent* progress = nullptr;
        int kills = 0;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<ProgressComponent>(id))
                progress = &entities.template GetComponent<ProgressComponent>(id);
            if (entities.template HasComponent<ScoreComponent>(id))
                kills = entities.template GetComponent<ScoreComponent>(id).score;
        }
        if (progress == nullptr) return kContinue;

        // --- kill quota bar, top centre ---
        const float barW = 420.0f;
        const float barH = 18.0f;
        const float barX = (bounds.width - barW) * 0.5f;
        const float barY = 18.0f;

        sf::RectangleShape back({barW, barH});
        back.setPosition({barX, barY});
        back.setFillColor(sf::Color(0, 0, 0, 140));
        back.setOutlineColor(sf::Color(255, 255, 255, 90));
        back.setOutlineThickness(2.0f);
        window.GetWindow()->draw(back);

        const float filled = progress->killQuota > 0
                                 ? std::min(1.0f, static_cast<float>(kills) /
                                                      static_cast<float>(progress->killQuota))
                                 : 0.0f;
        sf::RectangleShape fill({barW * filled, barH});
        fill.setPosition({barX, barY});
        // Turns gold once the quota is met, so "the exit is open" is legible at a glance.
        fill.setFillColor(filled >= 1.0f ? sf::Color(255, 214, 92) : sf::Color(190, 60, 50));
        window.GetWindow()->draw(fill);

        DrawText(window, mFont, {std::to_string(kills) + " / " + std::to_string(progress->killQuota),
                                 bounds.width * 0.5f, barY + barH + 4.0f, 16,
                                 sf::Color(235, 225, 205), true});

        // --- timer, top centre under the bar ---
        const int total = static_cast<int>(progress->secondsLeft + 0.5f);
        const std::string clock = std::to_string(total / 60) + ":" +
                                  (total % 60 < 10 ? "0" : "") + std::to_string(total % 60);
        // Red in the last 30 seconds.
        DrawText(window, mFont, {clock, bounds.width * 0.5f, barY + barH + 26.0f, 22,
                                 total <= 30 ? sf::Color(255, 110, 90) : sf::Color(235, 225, 205),
                                 true});

        // --- flags, top right ---
        DrawText(window, mFont,
                 {"FLAGS " + std::to_string(progress->flagsCollected) + "/" +
                      std::to_string(progress->flagsTotal),
                  bounds.width - 150.0f, 22.0f, 22, sf::Color(120, 220, 255), false});

        // --- exit prompt once the gate is open ---
        if (filled >= 1.0f)
            DrawText(window, mFont, {"QUOTA FULL - REACH THE EXIT!", bounds.width * 0.5f,
                                     prompt_y(bounds), 22, sf::Color(255, 214, 92), true});

        return kContinue;
    }

private:
    // Vertical spot just above the bottom edge for the exit prompt.
    static float prompt_y(const Rect& bounds) { return bounds.height - 46.0f; }

    const sf::Font& mFont;
};

}  // namespace ECSEngine
