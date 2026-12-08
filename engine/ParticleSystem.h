#pragma once

#include <cmath>
#include <random>
#include <vector>

#include "CollisionComponent.h"
#include "EntityManager.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "ParticleComponent.h"
#include "Scene.h"
#include "SpriteComponent.h"
#include "SpriteManager.h"
#include "SystemManager.h"

namespace ECSEngine {

// Ages every particle, shrinks its sprite and removes it at the end of its life.
//
// Motion is not here: a particle is spawned with ordinary Movement and Gravity components, so
// MovementSystem and GravitySystem already move it with the same code that moves the player. That is
// the "use existing systems to update motion" route the assignment offers, and it means a particle
// obeys the same physics as everything else -- it arcs, it falls, and it settles on the floor.
//
// Runs before SpriteSystem so the shrink this frame is what gets drawn.
template <typename... Components>
class ParticleSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("ParticleSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        // Collect first, remove after: RemoveEntity during the walk is the same iterator hazard the
        // input system had.
        std::vector<EntityID> expired;

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<ParticleComponent>(id)) continue;

            auto& particle = entities.template GetComponent<ParticleComponent>(id);
            if (--particle.framesLeft <= 0) {
                expired.push_back(id);
                continue;
            }

            // Shrink toward nothing as the life runs out, so a chip fades in size instead of popping
            // off. The sprite keeps the same top-left, which reads as the chip settling.
            if (!entities.template HasComponent<SpriteComponent>(id)) continue;
            auto& sprite = entities.template GetComponent<SpriteComponent>(id);
            const float fraction = particle.totalFrames > 0
                                       ? static_cast<float>(particle.framesLeft) /
                                             static_cast<float>(particle.totalFrames)
                                       : 0.0f;
            sprite.bounds.width = particle.baseWidth * fraction;
            sprite.bounds.height = particle.baseHeight * fraction;
        }

        for (const EntityID id : expired) entities.RemoveEntity(id);
        return kContinue;
    }
};

// Spawning helpers. A system that wants an effect calls these; the caller keeps nothing, because
// ParticleSystem owns their lifetime from that point.
namespace Particles {

// One shared generator. Effects are decoration, so a seed from random_device is fine: nothing about
// the game's correctness depends on where a chip lands.
inline std::mt19937& Rng() {
    static std::mt19937 gen{std::random_device{}()};
    return gen;
}

inline float RandRange(float low, float high) {
    std::uniform_real_distribution<float> dist(low, high);
    return dist(Rng());
}

// Packs one small solid block per colour and returns their ids. A splatter is a handful of these
// picking at random, so no effect needs an art file -- the colour list is the whole "asset".
inline std::vector<SpriteID> MakeBlockPalette(SpriteManager& sprites, int size,
                                              const std::vector<sf::Color>& colours) {
    std::vector<SpriteID> ids;
    ids.reserve(colours.size());
    for (const sf::Color& colour : colours) ids.push_back(sprites.RegisterBlock(size, size, colour));
    return ids;
}

// Throw `count` particles outward from `origin`. Each gets a random direction, a random speed in
// [speedLow, speedHigh), a short life, and a random colour from `palette`. `upBias` is added to the
// vertical velocity so a burst arcs up and then falls under GravitySystem instead of all sagging.
template <typename... Components>
inline void Spray(EntityManager<Components...>& entities, const std::vector<SpriteID>& palette,
                  const Point2D& origin, int count, float speedLow, float speedHigh, float upBias,
                  int lifeFrames, float baseSize, int layer) {
    if (palette.empty()) return;

    std::uniform_int_distribution<size_t> pickColour(0, palette.size() - 1);

    for (int i = 0; i < count; ++i) {
        ParticleComponent particle{};
        particle.framesLeft = particle.totalFrames = lifeFrames;
        particle.baseWidth = baseSize;
        particle.baseHeight = baseSize;

        SpriteComponent sprite{palette[pickColour(Rng())], {{0.0f, 0.0f}, baseSize, baseSize}, true,
                               layer, {}};
        LocationComponent location{{origin.x - baseSize * 0.5f, origin.y - baseSize * 0.5f}};

        const float theta = RandRange(0.0f, 6.2831853f);
        const float speed = RandRange(speedLow, speedHigh);
        MovementComponent movement{{std::cos(theta) * speed, std::sin(theta) * speed - upBias}};
        GravityComponent gravity{{0.0f, 1.0f}};

        const EntityID particleID = entities.CreateEntity("particle");
        entities.template AddComponent<ParticleComponent>(particleID, particle);
        entities.template AddComponent<SpriteComponent>(particleID, sprite);
        entities.template AddComponent<LocationComponent>(particleID, location);
        entities.template AddComponent<MovementComponent>(particleID, movement);
        entities.template AddComponent<GravityComponent>(particleID, gravity);
    }
}

}  // namespace Particles

}  // namespace ECSEngine
