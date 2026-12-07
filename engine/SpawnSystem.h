#pragma once

#include <cmath>
#include <random>
#include <vector>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "ScoreComponent.h"
#include "EntitySpecs.h"
#include "AnimationComponent.h"
#include "SpriteComponent.h"
#include "SpawnComponent.h"
#include <SFML/Window/Keyboard.hpp>

// FIXME: These variables are duplicated from main.cpp

namespace ECSEngine {

// A spawned zombie: 32 units across, worth one point, thrown at a fixed speed in a random direction.


constexpr size_t kSpawnLimit{5};

// One shared generator. Seeded from random_device so runs differ, which is fine here: nothing about
// the game's correctness depends on the zombie directions.
inline std::mt19937& zombieRng() {
    static std::mt19937 gen{std::random_device{}()};
    return gen;
}

// Walks every spawner, counts its timer down, and once it fires builds a zombie entity. New entities
// are created after the scan, never during it, because CreateEntity can reallocate the entity
// storage while we are iterating it.
template <typename... Components>
class SpawnSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("SpawnSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine) override {
        auto& entities = engine->GetEntityManager();

        struct PendingSpawn {
            Point2D at;
            SpriteID textureID;
            Point2D velocity;
            EntityID spawnerID;
        };
        std::vector<PendingSpawn> pending;

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<SpawnComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;

            auto& spawner = entities.template GetComponent<SpawnComponent>(id);
            const auto& loc = entities.template GetComponent<LocationComponent>(id);

            if (spawner.totalSpawns == 0) continue;  // exhausted

            if (++spawner.timeToNextSpawn >= spawner.timeBetweenSpawns) {
                spawner.timeToNextSpawn = 0;
                if (spawner.totalSpawns > 0) --spawner.totalSpawns;  // -1 means unlimited

                std::uniform_real_distribution<float> angle(0.0f, 6.2831853f);
                const float theta = angle(zombieRng());
                constexpr auto speed = 2.0f;
                pending.push_back({{loc.loc.x, loc.loc.y},
                                   spawner.spawnTextureID,
                                   {std::cos(theta) * speed, std::sin(theta) * speed}, id});
            }
        }

        for (const PendingSpawn& spawn : pending) {
            const EntityID zombie = entities.CreateEntity("Zombie");

            // FIXME: These are copied from main.cpp.

            using namespace SpriteUtilities;
            LocationComponent zombieLoc{spawn.at};
            MovementComponent zombieMove{spawn.velocity};
            // The zombie's sprite reuses the spawner's texture and is drawn at the zombie's own box.
            SpriteComponent zombieSprite{spawn.textureID,
                                       {{0.0f, 0.0f}, kPlayerSizeX , kPlayerSizeY}, true};
            CollisionComponent zombieCollision{.mTag = CollisionComponent::CollisionTag::ZOMBIE};
            GravityComponent playerGravity{{0.0f, 1.0f}};
            // FIXME: Name.
            zombieCollision.collisionBox = {{0.0f, 0.0f}, kPlayerSizeX, kPlayerSizeY};

            InputComponent zombieInput;
            zombieInput.entity = zombie;
            zombieInput.BoundToKeyBoard = false;

            FromSpawnComponent zombieOrigin{spawn.spawnerID};

            TimedInputComponent timedInput;
            timedInput.keydown.set(static_cast<size_t>(zombieMove.velocity.x < 0 ? sf::Keyboard::Scancode::Left : sf::Keyboard::Scancode::Right));
            timedInput.timer = 50;

        std::string gResourcePath = "assets";
        const std::string zombiePath = gResourcePath + "/zombie";
        const std::string stationaryPath = zombiePath + "/stationary.png";

        auto& spriteManager = engine->GetSpriteManager();
        auto GetAnimations = [&zombiePath, &spriteManager](const std::string& direction) -> Animation {
            auto first = spriteManager.RegisterTexture(zombiePath + direction + "/1.png", {{0.0f,0.0f}, kZombiePixelSizeX, kZombiePixelSizeY});
            auto second = spriteManager.RegisterTexture(zombiePath + direction + "/2.png", {{0.0f,0.0f}, kZombiePixelSizeX, kZombiePixelSizeY});
            return {first,second};
        };

        auto& entityManager = engine->GetEntityManager();
        SpriteID stationarySprite = engine->GetSpriteManager().RegisterTexture(
            stationaryPath,
            Rect{Point2D{0.0f, 0.0f}, kZombiePixelSizeX, kZombiePixelSizeY});
            

        MovementAnimationComponent playerAnimations(GetAnimations("/Left"),GetAnimations("/Right"), stationarySprite,2);


            entities.template AddComponent<MovementAnimationComponent>(zombie,playerAnimations);
            entities.template AddComponent<LocationComponent>(zombie, zombieLoc);
            entities.template AddComponent<MovementComponent>(zombie, zombieMove);
            entities.template AddComponent<SpriteComponent>(zombie, zombieSprite);
            entities.template AddComponent<CollisionComponent>(zombie, zombieCollision);
            entities.template AddComponent<GravityComponent>(zombie, playerGravity);
            entities.template AddComponent<InputComponent>(zombie, zombieInput);
            entities.template AddComponent<FromSpawnComponent>(zombie,zombieOrigin);
            entities.template AddComponent<TimedInputComponent>(zombie, timedInput);
        }

        Cullzombies(engine, entities);

        return kContinue;
    }

private:
    // A zombie lives until it is collected or leaves the field. Without this, a zombie that bounces out
    // past the map edges is never removed, so the entity list and the O(n^2) zombie-vs-zombie pass grow
    // for the whole session. "Left the field" is measured from the camera: once a zombie is more than a
    // full screen away it cannot be seen, so dropping it costs nothing.
    static void Cullzombies(EngineView<Components...>* engine,
                          EntityManager<Components...>& entities) {
        const auto& window = engine->GetWindowManager();
        const Point2D centre = window.GetWorldCenter();
        const float scale = window.GetWorldScale();
        const Rect view = window.GetWindowBounds();
        const float reachX = view.width * scale;
        const float reachY = view.height * scale;

        std::vector<EntityID> gone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (entities.template HasComponent<InputComponent>(id)) continue;  // the player
            if (!entities.template HasComponent<MovementComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).staticEntity) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;

            const Point2D loc = entities.template GetComponent<LocationComponent>(id).loc;
            if (std::abs(loc.x - centre.x) > reachX || std::abs(loc.y - centre.y) > reachY)
                gone.push_back(id);
        }

        // Removed after the scan, for the same reason spawning is: RemoveEntity can hand the slot
        // straight back to the next caller.
        for (EntityID id : gone) entities.RemoveEntity(id);
    }
};

}  // namespace ECSEngine
