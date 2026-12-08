#pragma once

#include "Scene.h"
#include "SystemManager.h"

#include <cmath>
#include <random>
#include <vector>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "PathfindingSystem.h"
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


// Spawned actors draw in front of the level tiles but behind the HUD. The library keeps the layer
// number here rather than depending on the game's own constants, so it has to sit above every
// background layer the game uses (the game's near sky is 3, its world 4) and below the HUD.
const int kActorLayer = 5;

// A spawner the player is inside this radius stays dormant. Without it a spawner can materialise a
// zombie on top of the player and instakill them; with it, spawners the player is standing near are
// pushed out of range, so the player always gets room to fight whatever actually walked in.
constexpr float kSpawnerMinRadius = 360.0f;

// How long (in frames) a spawner's light stays SOLID after it fires, before returning to its idle
// blink. At 30 fps this is about two seconds, long enough to register "that is where it came from".
constexpr int kSpawnGlowFrames = 60;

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
    EntityID playerID{std::numeric_limits<size_t>::max()};
public:
    const std::string& GetName() const override {
        static std::string name("SpawnSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {

        if (playerID == std::numeric_limits<size_t>::max()) {
            auto& entities = scene->GetEntityManager();
            for (const auto& entity :entities) {
                if (entities.template HasComponent<CollisionComponent>(entity.GetID()) &&
                   entities.template GetComponent<CollisionComponent>(entity.GetID()).mTag == CollisionComponent::CollisionTag::PLAYER) {
                    playerID = entity.GetID();
                    break;
                }
            }
        }


        auto& entities = scene->GetEntityManager();

        struct PendingSpawn {
            Point2D at;
            SpriteID textureID;
            Point2D velocity;
        };
        std::vector<PendingSpawn> pending;
        assert(playerID != std::numeric_limits<size_t>::max());

        // Where the player is, so a proximity-gated spawner knows whether it is in range. Found
        // once per frame from the collider tagged PLAYER -- zombies also carry an InputComponent,
        // so the tag is the only thing that tells the two apart.
        Point2D playerPos{0.0f, 0.0f};
        bool havePlayer = false;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                CollisionComponent::CollisionTag::PLAYER) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            playerPos = entities.template GetComponent<LocationComponent>(id).loc;
            havePlayer = true;
            break;
        }

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<SpawnComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;

            auto& spawner = entities.template GetComponent<SpawnComponent>(id);
            const auto& loc = entities.template GetComponent<LocationComponent>(id);

            // Telegraph bookkeeping. glowFrames counts down the solid "just spawned" flash regardless;
            // active is recomputed below so the indicator knows whether this spot is live this frame.
            if (spawner.glowFrames > 0) --spawner.glowFrames;
            spawner.active = false;

            if (spawner.totalSpawns == 0) continue;  // exhausted

            // A gated spawner stays dormant until the player is within its radius. The timer does not
            // advance while dormant, so it still owes its full first interval when the player
            // arrives rather than firing the instant they enter range.
            if (spawner.activeRadius > 0.0f && havePlayer &&
                loc.loc.Distance(playerPos) > spawner.activeRadius)
                continue;

            // In range and armed: light it. Even the too-close hold below keeps it lit, so the player
            // can see the spot that is about to feed a zombie the moment they step off its safe ring.
            spawner.active = true;

            // Too close: do not drop a zombie in the player's face. The timer holds while the player
            // is within the safety radius, so the spawner re-arms once they have moved away instead of
            // firing the moment they enter and instakilling them.
            if (havePlayer && loc.loc.Distance(playerPos) < kSpawnerMinRadius) continue;

            if (++spawner.timeToNextSpawn >= spawner.timeBetweenSpawns) {
                spawner.timeToNextSpawn = 0;
                spawner.glowFrames = kSpawnGlowFrames;  // hold the light solid just after it fires
                if (spawner.totalSpawns > 0) --spawner.totalSpawns;  // -1 means unlimited

                std::uniform_real_distribution<float> angle(0.0f, 6.2831853f);
                const float theta = angle(zombieRng());
                constexpr auto speed = 2.0f;
                pending.push_back({{loc.loc.x, loc.loc.y},
                                   spawner.spawnTextureID,
                                   {std::cos(theta) * speed, std::sin(theta) * speed}});
            }
        }

        for (const PendingSpawn& spawn : pending) {
            const EntityID zombie = entities.CreateEntity("Zombie");



            using namespace SpriteUtilities;
            LocationComponent zombieLoc{spawn.at};
            MovementComponent zombieMove{spawn.velocity};
            float speedFactor = static_cast<float>(std::uniform_real_distribution<float>(1.8,3.5)(zombieRng()));
            zombieMove.maxRunVelocity /= speedFactor;
            // Air speed is fixed for every zombie and matches the number the pathfinder simulates its
            // jumps with (kZombieAirSpeed). Walking speed still varies for personality, but the air
            // speed must not: the jump decision is only safe if the arc it plans equals the arc it
            // flies. A randomized air speed is exactly what let zombies decide a jump was fine and
            // then fall short into the pit.
            zombieMove.maxAirVelocity = kZombieAirSpeed;
            // The zombie's walk animation lives in the same atlas as everything else. The sprites
            // are registered once per zombie, which is cheap: SpriteManager returns the existing id
            // when the same file and rectangle are registered again.
            // Paths come from SpriteUtilities as "/zombie/..."; the sprite manager needs the real
            // resource root in front of them.
            MovementAnimationComponent zombieAnimations =
                GetMovementAnimation(ResourceRoot() + zombiePath, engine->GetSpriteManager(),
                                     kZombiePixelSizeX, kZombiePixelSizeY,speedFactor);
            // The zombie's sprite is drawn at the zombie's own box and steps through that animation.
            SpriteComponent zombieSprite{zombieAnimations.GetStationarySprite(),
                                       {{0.0f, 0.0f}, kZombieSizeX, kZombieSizeY}, true,
                                       kActorLayer, {}};
            CollisionComponent zombieCollision{};
            zombieCollision.mTag = CollisionComponent::CollisionTag::ZOMBIE;
            GravityComponent playerGravity{{0.0f, 1.0f}};
            zombieCollision.collisionBox = {{0.0f, 0.0f}, kZombieSizeX, kZombieSizeY};

            InputComponent zombieInput;
            zombieInput.entity = zombie;
            zombieInput.BoundToKeyBoard = false;

            TimedInputComponent timedInput;
            timedInput.keydown.set(static_cast<size_t>(zombieMove.velocity.x < 0 ? LEFT_BIND : RIGHT_BIND));
            timedInput.timer = 20;

            entities.template AddComponent<MovementAnimationComponent>(zombie, zombieAnimations);
            entities.template AddComponent<LocationComponent>(zombie, zombieLoc);
            entities.template AddComponent<MovementComponent>(zombie, zombieMove);
            entities.template AddComponent<SpriteComponent>(zombie, zombieSprite);
            entities.template AddComponent<CollisionComponent>(zombie, zombieCollision);
            entities.template AddComponent<GravityComponent>(zombie, playerGravity);
            entities.template AddComponent<InputComponent>(zombie, zombieInput);
            entities.template AddComponent<TimedInputComponent>(zombie, timedInput);
            // A brain: the PathfindingSystem reads this to path the zombie toward the player. An
            // empty path is the "not yet planned" state, and the wander bits above drive it until
            // the player is in sight.
            PathFollowerComponent brain{};
            entities.template AddComponent<PathFollowerComponent>(zombie, brain);
        }

        CullDistant(scene, entities);

        return kContinue;
    }

private:
    // A zombie lives until it is shot or leaves the field. Without this, a zombie that walks out
    // past the map edges is never removed, so the entity list and the O(n^2) zombie-vs-zombie pass
    // grow for the whole session. "Left the field" is measured from the camera: once a zombie is
    // more than a full screen away it cannot be seen, so dropping it costs nothing.
    static void CullDistant(SceneView<Components...>* scene,
                            EntityManager<Components...>& entities) {
        const auto& window = scene->GetWindowManager();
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
            if (!entities.template HasComponent<MovementComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).staticEntity) continue;
            // Never cull the player. Zombies carry an InputComponent too, so the PLAYER tag is what
            // marks it -- an InputComponent test would exempt every zombie and cull nothing.
            if (entities.template GetComponent<CollisionComponent>(id).mTag ==
                CollisionComponent::CollisionTag::PLAYER) continue;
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
