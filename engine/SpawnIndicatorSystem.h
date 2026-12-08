#pragma once

#include <cmath>
#include <cstdint>

#include "Scene.h"
#include "SystemManager.h"

#include "EntityManager.h"
#include "LocationComponent.h"
#include "SpawnComponent.h"
#include "WindowManager.h"
#include <SFML/Graphics/CircleShape.hpp>
#include <SFML/Graphics/Color.hpp>

namespace ECSEngine {

// Draws a small light on top of every armed spawner so a spawn is telegraphed instead of a surprise:
//   - armed and counting down -> blinks quickly (something is about to come from here)
//   - just fired             -> solid and bright for a moment (that is where it came from)
//   - dormant / exhausted     -> dark
// It draws directly rather than through an atlas sprite: it is a dynamic glow whose colour and blink
// change every frame, which a packed texture cannot express cheaply.
template <typename... Components>
class SpawnIndicatorSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("SpawnIndicatorSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();
        auto& window = scene->GetWindowManager();
        auto* target = window.GetWindow().get();
        ++mFrame;

        const float tile = 64.0f;  // spawner tiles are one world tile; the light sits on their face

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<SpawnComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;

            const auto& spawner = entities.template GetComponent<SpawnComponent>(id);
            const auto& loc = entities.template GetComponent<LocationComponent>(id);

            // Pick the colour/alpha for this frame.
            sf::Color colour = sf::Color::Transparent;
            if (spawner.glowFrames > 0) {
                colour = sf::Color(255, 120, 40, 230);  // solid burning orange just after a spawn
            } else if (spawner.active) {
                // Blink: bright for the first half of each ~0.5 s cycle, dim in the second half.
                const bool bright = (mFrame % 16) < 8;
                colour = bright ? sf::Color(255, 210, 80, 235) : sf::Color(255, 210, 80, 60);
            }
            if (colour.a == 0) continue;

            // The spawner location is the tile's top-left in world space; place the light near the top
            // of the tile, centred, and convert to screen space through the camera.
            const Point2D lightWorld{loc.loc.x + tile * 0.5f, loc.loc.y + tile * 0.28f};
            const Point2D lightScreen = window.WorldToWindow(lightWorld);

            const float radius = tile * 0.14f /
                                 (window.GetWorldScale() > 0.0f ? window.GetWorldScale() : 1.0f);
            sf::CircleShape dot(radius);
            // A soft halo: a brighter core inside a translucent ring.
            sf::CircleShape halo(radius * 1.8f);
            halo.setOrigin({radius * 1.8f, radius * 1.8f});
            halo.setPosition({lightScreen.x, lightScreen.y});
            halo.setFillColor(sf::Color(colour.r, colour.g, colour.b,
                                        static_cast<uint8_t>(colour.a / 3)));
            target->draw(halo);

            dot.setOrigin({radius, radius});
            dot.setPosition({lightScreen.x, lightScreen.y});
            dot.setFillColor(colour);
            target->draw(dot);
        }

        return kContinue;
    }

private:
    long long mFrame = 0;
};

}  // namespace ECSEngine
