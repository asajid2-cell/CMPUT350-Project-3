#pragma once

#include <string>

#include "EntityManager.h"
#include "LivesComponent.h"
#include "NemesisComponent.h"
#include "Scene.h"
#include "SystemManager.h"
#include "TextDraw.h"
#include "WindowManager.h"
#include <SFML/Graphics/Font.hpp>
#include <SFML/Graphics/RectangleShape.hpp>

namespace ECSEngine {

// The nemesis fight's HUD: a health bar for the boss across the top, its name, and a line telling the
// player what the boss has read about them ("it knows you jump"). Drawn as screen-space shapes and
// text over the arena.
template <typename... Components>
class NemesisHudSystem : public System<Components...> {
public:
    NemesisHudSystem(const sf::Font& font, const sf::Font& bigFont) : mFont(font), mBigFont(bigFont) {}

    const std::string& GetName() const override {
        static std::string name("NemesisHudSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();
        auto& window = scene->GetWindowManager();
        const Rect bounds = window.GetWindowBounds();

        const NemesisComponent* nem = nullptr;
        int lives = -1;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<NemesisComponent>(id))
                nem = &entities.template GetComponent<NemesisComponent>(id);
            if (entities.template HasComponent<LivesComponent>(id))
                lives = entities.template GetComponent<LivesComponent>(id).lives;
        }
        if (nem == nullptr) return kContinue;

        // Boss health bar, top centre - the classic arrangement.
        const float barW = 520.0f, barH = 22.0f;
        const float barX = (bounds.width - barW) * 0.5f, barY = 30.0f;
        sf::RectangleShape back({barW, barH});
        back.setPosition({barX, barY});
        back.setFillColor(sf::Color(0, 0, 0, 150));
        back.setOutlineColor(sf::Color(255, 90, 70, 160));
        back.setOutlineThickness(2.0f);
        window.GetWindow()->draw(back);

        const float frac = nem->maxHealth > 0
                               ? std::max(0.0f, static_cast<float>(nem->health) / nem->maxHealth)
                               : 0.0f;
        sf::RectangleShape fill({barW * frac, barH});
        fill.setPosition({barX, barY});
        fill.setFillColor(nem->enraged ? sf::Color(220, 40, 40) : sf::Color(190, 70, 60));
        window.GetWindow()->draw(fill);

        DrawText(window, mFont, {nem->name, bounds.width * 0.5f, barY - 22.0f, 20,
                                 sf::Color(255, 210, 190), true});
        DrawText(window, mFont, {std::to_string(std::max(0, nem->health)) + " HP",
                                 bounds.width * 0.5f, barY + barH + 2.0f, 14,
                                 sf::Color(235, 225, 205), true});

        // What it read about you - the nemesis flavour, on screen so the mechanic is legible.
        DrawText(window, mFont, {ReadLine(*nem), bounds.width * 0.5f, barY + barH + 22.0f, 15,
                                 sf::Color(120, 200, 255), true});

        // Lives reminder, top left, in the same spot the player knows from the level.
        if (lives >= 0)
            DrawText(window, mFont, {"LIVES " + std::to_string(std::max(0, lives)), 24.0f, 30.0f, 20,
                                     sf::Color(235, 225, 205), false});

        // Fight over banners.
        if (nem->health <= 0)
            DrawText(window, mBigFont, {"NEMESIS FELLED", bounds.width * 0.5f, bounds.height * 0.42f,
                                        52, sf::Color(255, 214, 92), true});
        else if (lives == 0)
            DrawText(window, mBigFont, {"THE NEMESIS WINS", bounds.width * 0.5f,
                                        bounds.height * 0.42f, 52, sf::Color(255, 90, 70), true});

        return kContinue;
    }

private:
    // A one-line read of the profile the boss formed, so the player can see what it learned.
    static std::string ReadLine(const NemesisComponent& nem) {
        const auto& t = nem.tendencies;
        if (t.airTime > 0.4f || t.jumpiness > 0.5f) return "it knows you like to jump";
        if (t.standoff > 0.6f) return "it knows you keep your distance";
        if (t.mobility < 0.25f) return "it knows you hold your ground";
        return "it has been watching how you move";
    }

    const sf::Font& mFont;
    const sf::Font& mBigFont;
};

}  // namespace ECSEngine
