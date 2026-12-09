#pragma once

#include "Scene.h"
#include "SystemManager.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "CameraComponent.h"
#include "CollisionComponent.h"
#include "CollisionUtil.h"
#include "ECSEngine.h"
#include "Entity.h"
#include "EntityManager.h"
#include "HitFlashComponent.h"
#include "InputComponent.h"
#include "LivesComponent.h"
#include "SpriteComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "NemesisComponent.h"
#include "ScoreComponent.h"
#include "SoundManager.h"
#include "SoundNames.h"
#include "ParticleComponent.h"
#include "ParticleSystem.h"
#include "ProgressComponent.h"

namespace ECSEngine {

// How hard a hit shakes, per unit of speed into the wall. Small enough that a walk into a wall is a
// nudge and a full-speed dash is a shove.
const float kShakePerSpeed = 0.3f;
const int kShakeFrames = 8;

// How much speed a loose object keeps after hitting a wall. Losing some on every bounce is what the
// assignment asks for, and it also stops a star rattling forever in a corner.
const float kStarBounceDamping = 0.72f;

// Below this speed a bouncing object stops instead of jittering against the wall forever.
const float kStarRestSpeed = 0.35f;

// How long the player's hit flash runs. At 30 fps this is about a third of a second -- long enough
// to read, short enough not to smear over the respawn.
const int kHitFlashFrames = 10;

// Grace window after a respawn, in frames. One second at 30 fps: just long enough to get moving
// before anything can hurt the player again, so a zombie that wandered onto the respawn spot cannot
// chain-kill them the instant they reappear.
const int kRespawnInvulnFrames = 30;

// Zombies within this distance of the respawn point are removed when the player respawns, so they
// reappear into a cleared platform rather than a crowd. A little wider than one tile so a zombie
// standing just where the player lands is cleared too.
const float kRespawnClearRadius = 260.0f;

// Runs after movement, so every box is already at its new position. Three passes:
//
//   1. statics  -- every dynamic collider against every static collider; the moving one is pushed
//                  back out along the shallower overlap axis and its side flags are set for the
//                  next frame.
//   2. damage   -- a zombie that reaches the player costs a life and the player respawns.
//   3. pairs    -- the dynamic pairs. A bullet and a zombie cancel and score; everything else
//                  trades velocity and rebounds.
//
// Resolution is O(dynamic * static) on purpose. The level has a fixed set of static tiles and only a
// handful of dynamic entities, so a broad phase would cost more than it saves.
template <typename... Components>
class CollisionSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("CollisionSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        // Splatters are queued by every pass below and created once the walks are done, because a
        // particle is a new entity and creating one mid-walk invalidates the iterator.
        std::vector<PendingEffect> effects;

        // Count down the post-respawn grace window before any damage is resolved this frame.
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<RespawnComponent>(id)) continue;
            auto& respawn = entities.template GetComponent<RespawnComponent>(id);
            if (respawn.invulnFrames > 0) --respawn.invulnFrames;
        }

        ResolveStatics(engine, entities, effects);
        ResolveHazards(entities, effects, engine);
        ResolvePlayerShots(entities, effects, engine);
        ResolvePlayerZombie(engine, entities, effects);
        ResolvePlayerCheckPoint(engine, entities);
        ResolveDynamicPairs(entities, effects, engine);
        CollectFlags(entities, effects);
        CullFallen(scene, entities);
        CullStrayShots(scene, entities);
        FlushEffects(entities, effects);

        return kContinue;
    }

private:
    // Play a registered sound if the game set one up. See the note in InputSystem: guarding on
    // HasSound keeps the systems runnable without audio.
    static void Play(EngineView<Components...>* engine, const char* name) {
        auto& sounds = engine->GetSoundManager();
        if (sounds.HasSound(name)) sounds.GetSound(name).play();
    }

    // Find the entity holding the effect palettes, if the game set one up. Null when the game has no
    // particles, in which case every emitter below is a no-op and the systems still run.
    static ParticleStylesComponent* FindStyles(EntityManager<Components...>& entities) {
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<ParticleStylesComponent>(id))
                return &entities.template GetComponent<ParticleStylesComponent>(id);
        }
        return nullptr;
    }

    // Emit one splatter at a world point. Every caller runs inside a walk of the entity list, and
    // Spray creates entities, so the call is deferred to after the frame's walks -- this just records
    // the request. `kind` picks which palette the styles component contributes.
    enum class Effect { Blood, Spark, Dust };
    struct PendingEffect { Effect kind; Point2D at; };

    static void Emit(std::vector<PendingEffect>& pending, Effect kind, const Point2D& at) {
        pending.push_back({kind, at});
    }

    // Emit at the centre of a collider's world box, which is where a splatter should read from.
    static Point2D CentreOf(EntityManager<Components...>& entities, EntityID id) {
        const Rect box = CollisionUtil::WorldBox(
            entities.template GetComponent<CollisionComponent>(id),
            entities.template GetComponent<LocationComponent>(id));
        return box.center();
    }

    // Turn the queued splatters into particles. Safe here: no walk is live.
    static void FlushEffects(EntityManager<Components...>& entities,
                             const std::vector<PendingEffect>& pending) {
        if (pending.empty()) return;
        ParticleStylesComponent* styles = FindStyles(entities);
        if (styles == nullptr) return;

        for (const PendingEffect& effect : pending) {
            const std::vector<size_t>* palette = nullptr;
            float speedLow = 2.0f, speedHigh = 5.0f, upBias = 0.0f, baseSize = 5.0f;
            int count = 12, life = 24;
            switch (effect.kind) {
                case Effect::Blood:
                    palette = &styles->blood; speedLow = 1.5f; speedHigh = 4.5f; upBias = 2.0f;
                    baseSize = 5.0f; count = 14; life = 26; break;
                case Effect::Spark:
                    palette = &styles->spark; speedLow = 3.0f; speedHigh = 7.0f; upBias = 1.0f;
                    baseSize = 3.0f; count = 8; life = 14; break;
                case Effect::Dust:
                    palette = &styles->dust; speedLow = 0.5f; speedHigh = 2.0f; upBias = 1.5f;
                    baseSize = 4.0f; count = 8; life = 18; break;
            }
            if (palette->empty()) continue;
            Particles::Spray(entities, *palette, effect.at, count, speedLow, speedHigh, upBias, life,
                             baseSize, styles->layer);
        }
    }
    // Resolves collision between a HUMAN player and a checkpoint
    static void ResolvePlayerCheckPoint(EngineView<Components...>* engine, EntityManager<Components...>& entities) {
        std::vector<EntityID> gone;
        constexpr EntityID kNone = std::numeric_limits<EntityID>::max();
        EntityID playerID = kNone;

        for (const Entity& entity : entities) { // finding the ID of the player
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<CollisionComponent>(id) &&
                entities.template GetComponent<CollisionComponent>(id).mTag ==
                    CollisionComponent::CollisionTag::PLAYER) {
                playerID = id;
                break;
            }
        }

        assert(playerID != kNone && "Unable to find player entity");
        const auto& playerCol = entities.template GetComponent<CollisionComponent>(playerID);
        const auto& playerLoc = entities.template GetComponent<LocationComponent>(playerID);

        for (auto& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id) ||
                entities.template GetComponent<CollisionComponent>(id).mTag !=
                    CollisionComponent::CollisionTag::CHECKPOINT) continue; // iterating through each checkpoint and checking for collision
            const auto& checkPointCol = entities.template GetComponent<CollisionComponent>(id);
            const auto& checkPointLoc = entities.template GetComponent<LocationComponent>(id);

            const auto& playerBox = CollisionUtil::WorldBox(playerCol,playerLoc);
            const auto& checkPointBox = CollisionUtil::WorldBox(checkPointCol,checkPointLoc);
            if (CollisionUtil::Overlaps(playerBox,checkPointBox)) {
                entities.template GetComponent<RespawnComponent>(playerID).loc = entities.template GetComponent<RespawnComponent>(id).loc;
                entities.RemoveEntity(id);
                entities.template GetComponent<DialogueComponent>(playerID).SpawnLine(engine->GetSoundManager());

            }
        }





    }

    // Push every dynamic collider out of every static one, then set its contact flags.
    static void ResolveStatics(EngineView<Components...>* engine,
                               EntityManager<Components...>& entities,
                               std::vector<PendingEffect>& effects) {
        for (const Entity& moverEntity : entities) {
            const EntityID moverID = moverEntity.GetID();
            if (!entities.IsValid(moverID)) continue;

            if (!entities.template HasComponent<CollisionComponent>(moverID)) continue;
            if (!entities.template HasComponent<LocationComponent>(moverID)) continue;



            

            auto& mover = entities.template GetComponent<CollisionComponent>(moverID);

            switch(mover.mTag) {
                case CollisionComponent::CollisionTag::PLAYER:
                case CollisionComponent::CollisionTag::ZOMBIE:
                case CollisionComponent::CollisionTag::BOSS:
                    ResolveHumanStaticCollision(moverID,entities, engine, effects);
                    break;
                case CollisionComponent::CollisionTag::BULLET:
                    ResolveBulletStaticCollision(moverID, entities, engine,effects);
                    break;
                case CollisionComponent::CollisionTag::UNSPECIFIED:
                case CollisionComponent::CollisionTag::CHECKPOINT:
                // FLAG and EXIT have no static resolution of their own: a flag is collected and an
                // exit is read by the rules, both in later passes, so a mover that is one of them
                // simply has nothing to do here.
                case CollisionComponent::CollisionTag::FLAG:
                case CollisionComponent::CollisionTag::EXIT:
                    break;
            }


    }
    }   

    // A zombie that runs off the edge of the map keeps falling forever, sliding down the outside of
    // the level while its sprite stays on screen -- the "zombies walk off and never die" behaviour.
    // Anything that falls a full screen below the camera is out of the world, so remove it. Measured
    // from the camera rather than a fixed y so it works at any zoom or scroll.
    static void CullFallen(SceneView<Components...>* scene, EntityManager<Components...>& entities) {
        const auto& window = scene->GetWindowManager();
        const float fallLimit = window.GetWorldCenter().y + window.GetWindowBounds().height *
                                                            window.GetWorldScale();

        std::vector<EntityID> gone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).staticEntity) continue;
            // Never the player, and never the boss: the player because a death is a respawn, the boss
            // because when it is knocked off the arena it must stay for the fight to continue.
            const auto tag = entities.template GetComponent<CollisionComponent>(id).mTag;
            if (tag == CollisionComponent::CollisionTag::PLAYER ||
                tag == CollisionComponent::CollisionTag::BOSS)
                continue;

            if (entities.template GetComponent<LocationComponent>(id).loc.y > fallLimit)
                gone.push_back(id);
        }
        for (EntityID id : gone) KillSpawned(entities, id);
    }

    // A boss shot that flies up or sideways off the arena never falls, so CullFallen never sees it and
    // it would live forever, slowly filling the entity list. Remove any projectile that has left the
    // window by more than a screen on any side. Screens are measured from the camera so this works at
    // any scroll or zoom, and only BULLETs are swept - the player and boss are never removed here.
    static void CullStrayShots(SceneView<Components...>* scene, EntityManager<Components...>& entities) {
        const auto& window = scene->GetWindowManager();
        const Point2D centre = window.GetWorldCenter();
        const float halfW = window.GetWindowBounds().width * window.GetWorldScale() * 0.5f;
        const float halfH = window.GetWindowBounds().height * window.GetWorldScale() * 0.5f;
        const float margin = 1024.0f;  // a full screen of slack before a shot is considered lost

        std::vector<EntityID> gone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                CollisionComponent::CollisionTag::BULLET)
                continue;
            const Point2D loc = entities.template GetComponent<LocationComponent>(id).loc;
            if (loc.x < centre.x - halfW - margin || loc.x > centre.x + halfW + margin ||
                loc.y < centre.y - halfH - margin || loc.y > centre.y + halfH + margin)
                gone.push_back(id);
        }
        for (EntityID id : gone) KillSpawned(entities, id);
    }

    // Optional pickups: any flag the player is touching is collected -- it counts toward the run's
    // flag total, sparks, and is removed. Flags never block movement, so this only reads overlap.
    static void CollectFlags(EntityManager<Components...>& entities,
                             std::vector<PendingEffect>& effects) {
        constexpr EntityID kNone = std::numeric_limits<EntityID>::max();
        EntityID playerID = kNone;
        EntityID progressID = kNone;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<CollisionComponent>(id) &&
                entities.template GetComponent<CollisionComponent>(id).mTag ==
                    CollisionComponent::PLAYER)
                playerID = id;
            if (entities.template HasComponent<ProgressComponent>(id)) progressID = id;
        }
        if (playerID == kNone) return;

        const Rect playerBox = CollisionUtil::WorldBox(
            entities.template GetComponent<CollisionComponent>(playerID),
            entities.template GetComponent<LocationComponent>(playerID));

        std::vector<EntityID> taken;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                CollisionComponent::FLAG) continue;

            const Rect flagBox = CollisionUtil::WorldBox(
                entities.template GetComponent<CollisionComponent>(id),
                entities.template GetComponent<LocationComponent>(id));
            if (CollisionUtil::Overlaps(playerBox, flagBox)) taken.push_back(id);
        }

        for (const EntityID id : taken) {
            Emit(effects, Effect::Spark, CentreOf(entities, id));
            if (progressID != kNone)
                ++entities.template GetComponent<ProgressComponent>(progressID).flagsCollected;
            // A flag is also a safe point: grabbing it makes the spot you grabbed it from your respawn
            // point, exactly like a checkpoint. Using the player's own position (not the flag tile,
            // which floats above the platform) means a respawn lands on solid footing where you
            // actually stood, not in mid-air.
            if (entities.template HasComponent<RespawnComponent>(playerID) &&
                entities.template HasComponent<LocationComponent>(playerID)) {
                entities.template GetComponent<RespawnComponent>(playerID).loc =
                    entities.template GetComponent<LocationComponent>(playerID).loc;
            }
            entities.RemoveEntity(id);
        }
    }

    // Add the points for a kill to the score holder, if there is one.
    static void AwardKill(EntityManager<Components...>& entities) {
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<ScoreComponent>(id)) continue;
            entities.template GetComponent<ScoreComponent>(id).score += kScorePoints;
            return;
        }
    }

    // Anything that touches a hazard tile (the spike bed) dies. The player pays a life and respawns;
    // a zombie is simply removed. Bullets are ignored so a shot that lands on the spikes does not
    // score. This runs after ResolveStatics, so the contact flags are already settled.
    static void ResolveHazards(EntityManager<Components...>& entities,
                               std::vector<PendingEffect>& effects, EngineView<Components...>* engineView) {
        // Collect first, then act: removing an entity while iterating the sparse set would invalidate
        // the walk.
        std::vector<EntityID> killedZombies;
        bool playerHit = false;

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;

            const auto& col = entities.template GetComponent<CollisionComponent>(id);
            if (col.staticEntity) continue;
            const bool isPlayer = col.mTag == CollisionComponent::PLAYER;
            const bool isZombie = col.mTag == CollisionComponent::ZOMBIE;
            if (!isPlayer && !isZombie) continue;  // bullets pass through spikes

            // Still in the post-respawn grace window: the player cannot be hurt by spikes either, so
            // a respawn next to the spike bed is not a second death.
            if (isPlayer && entities.template HasComponent<RespawnComponent>(id) &&
                entities.template GetComponent<RespawnComponent>(id).invulnFrames > 0)
                continue;

            const Rect body = CollisionUtil::WorldBox(
                col, entities.template GetComponent<LocationComponent>(id));

            for (const Entity& tile : entities) {
                const EntityID tileID = tile.GetID();
                if (tileID == id) continue;
                if (!entities.IsValid(tileID)) continue;
                if (!entities.template HasComponent<CollisionComponent>(tileID)) continue;
                if (!entities.template HasComponent<LocationComponent>(tileID)) continue;

                const auto& tileCol = entities.template GetComponent<CollisionComponent>(tileID);
                if (!tileCol.hazard) continue;

                const Rect tileBox = CollisionUtil::WorldBox(
                    tileCol, entities.template GetComponent<LocationComponent>(tileID));
                if (!CollisionUtil::Overlaps(body, tileBox)) continue;

                if (isPlayer) playerHit = true;
                else killedZombies.push_back(id);
                break;  // one hazard tile is enough
            }
        }

        for (const EntityID zombie : killedZombies) {
            Emit(effects, Effect::Blood, CentreOf(entities, zombie));
            KillSpawned(entities, zombie);
        }

        if (playerHit) {
            // A splatter marks where the player got caught before being sent back to spawn.
            for (const Entity& entity : entities) {
                const EntityID id = entity.GetID();
                if (!entities.IsValid(id)) continue;
                if (entities.template HasComponent<CollisionComponent>(id) &&
                    entities.template GetComponent<CollisionComponent>(id).mTag ==
                        CollisionComponent::PLAYER) {
                    Emit(effects, Effect::Blood, CentreOf(entities, id));
                    break;
                }
            }
            LoseLife(entities,engineView);
        }
    }

    // Take one life and put the player back at its respawn point, stopped. At zero lives the player
    // stops moving and stops taking input, so the last frame holds still. Shared by the hazard and
    // zombie passes so both deaths behave identically.
    static void LoseLife(EntityManager<Components...>& entities, EngineView<Components...>* engine) {
        constexpr EntityID kNone = std::numeric_limits<EntityID>::max();
        EntityID playerID = kNone;
        EntityID livesID = kNone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<CollisionComponent>(id) &&
                entities.template GetComponent<CollisionComponent>(id).mTag ==
                    CollisionComponent::PLAYER)
                playerID = id;
            if (entities.template HasComponent<LivesComponent>(id)) livesID = id;
        }

        if (playerID == kNone || livesID == kNone) return;
        // The voice line plays only once we know there is a player to own it: GetComponent indexes
        // the sparse array with the id, and kNone (the max size_t) would read out of bounds.
        entities.template GetComponent<DialogueComponent>(playerID).DeathLine(engine->GetSoundManager());

        auto& lives = entities.template GetComponent<LivesComponent>(livesID);
        if (lives.gameOver) return;

        --lives.lives;

        // Kick the hit flash. The shader draws white for a few frames and fades, which is the only
        // feedback that the hit landed once the player has already been teleported back to spawn.
        if (entities.template HasComponent<HitFlashComponent>(playerID)) {
            auto& flash = entities.template GetComponent<HitFlashComponent>(playerID);
            flash.framesLeft = flash.totalFrames = kHitFlashFrames;
        }

        if (entities.template HasComponent<RespawnComponent>(playerID))
            entities.template GetComponent<LocationComponent>(playerID).loc =
                entities.template GetComponent<RespawnComponent>(playerID).loc;
        if (entities.template HasComponent<MovementComponent>(playerID))
            entities.template GetComponent<MovementComponent>(playerID).velocity = {0.0f, 0.0f};

        // Clear the platform the player is reappearing on and open a grace window, so respawning
        // beside a zombie is not an instant second death. The zombies removed here are not counted as
        // kills; a wipe from the player's own gun is the only thing that pays.
        if (entities.template HasComponent<RespawnComponent>(playerID)) {
            const Point2D spawn =
                entities.template GetComponent<RespawnComponent>(playerID).loc;
            entities.template GetComponent<RespawnComponent>(playerID).invulnFrames =
                kRespawnInvulnFrames;

            std::vector<EntityID> cleared;
            for (const Entity& entity : entities) {
                const EntityID id = entity.GetID();
                if (!entities.IsValid(id)) continue;
                if (!entities.template HasComponent<CollisionComponent>(id)) continue;
                const auto& col = entities.template GetComponent<CollisionComponent>(id);
                if (col.mTag != CollisionComponent::CollisionTag::ZOMBIE) continue;
                if (!entities.template HasComponent<LocationComponent>(id)) continue;
                const Point2D body = entities.template GetComponent<LocationComponent>(id).loc;
                if ((body.x - spawn.x) * (body.x - spawn.x) +
                        (body.y - spawn.y) * (body.y - spawn.y) <=
                    kRespawnClearRadius * kRespawnClearRadius)
                    cleared.push_back(id);
            }
            for (const EntityID id : cleared) KillSpawned(entities, id);
        }

        if (lives.lives <= 0) {
            lives.lives = 0;
            lives.gameOver = true;
            if (entities.template HasComponent<MovementComponent>(playerID))
                entities.template GetComponent<MovementComponent>(playerID).velocity = {0.0f, 0.0f};
            if (entities.template HasComponent<InputComponent>(playerID))
                entities.template GetComponent<InputComponent>(playerID).BoundToKeyBoard = false;
            if (entities.template HasComponent<ClickComponent>(playerID))
                entities.template RemoveComponent<ClickComponent>(playerID);
        }

        if (entities.template HasComponent<SpriteComponent>(lives.digitID))
            entities.template GetComponent<SpriteComponent>(lives.digitID).textureID =
                lives.digitTextureID[lives.lives];
    }

    // Remove a spawned actor. Its spawner's budget is spent for good: a kill does not hand the spot
    // another spawn, so the quota cannot be farmed from one place (the proximity gate plus the
    // budget is what forces a traverse). The id may already be dead -- a shot can queue the same
    // zombie twice -- so the removal is guarded.
    static void KillSpawned(EntityManager<Components...>& entities, EntityID id) {
        if (!entities.IsValid(id)) return;
        entities.RemoveEntity(id);
    }

    // A hostile projectile that reaches the player costs a life and is spent, the same one-shot rule
    // a zombie contact follows. Only BULLETs flagged hostile hurt: the player's own shots carry the
    // BULLET tag but are never hostile, so they pass through the player untouched.
    static void ResolvePlayerShots(EntityManager<Components...>& entities,
                                   std::vector<PendingEffect>& effects,
                                   EngineView<Components...>* engine) {
        constexpr EntityID kNone = std::numeric_limits<EntityID>::max();
        EntityID playerID = kNone, livesID = kNone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<CollisionComponent>(id) &&
                entities.template GetComponent<CollisionComponent>(id).mTag ==
                    CollisionComponent::CollisionTag::PLAYER)
                playerID = id;
            if (entities.template HasComponent<LivesComponent>(id)) livesID = id;
        }
        if (playerID == kNone || livesID == kNone) return;
        if (entities.template GetComponent<LivesComponent>(livesID).gameOver) return;
        if (!entities.template HasComponent<LocationComponent>(playerID)) return;
        // Still in the post-respawn grace window: a hostile shot sitting at the spawn point must not
        // cost a life either. The hazard and zombie passes already honour this; shots have to match.
        if (entities.template HasComponent<RespawnComponent>(playerID) &&
            entities.template GetComponent<RespawnComponent>(playerID).invulnFrames > 0)
            return;

        const Rect playerBox = CollisionUtil::WorldBox(
            entities.template GetComponent<CollisionComponent>(playerID),
            entities.template GetComponent<LocationComponent>(playerID));

        EntityID hitShot = kNone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (id == playerID) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            const auto& col = entities.template GetComponent<CollisionComponent>(id);
            if (col.mTag != CollisionComponent::CollisionTag::BULLET || !col.hostile) continue;
            const Rect shotBox = CollisionUtil::WorldBox(
                col, entities.template GetComponent<LocationComponent>(id));
            if (CollisionUtil::Overlaps(playerBox, shotBox)) {
                hitShot = id;
                break;  // one hit per frame
            }
        }
        if (hitShot == kNone) return;

        Emit(effects, Effect::Blood, CentreOf(entities, playerID));
        // Credit the boss with the hit it landed, the same counter body contact feeds. This is what
        // drives its enrage and what the loss card reports back to the player.
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<NemesisComponent>(id))
                ++entities.template GetComponent<NemesisComponent>(id).hitsLanded;
        }
        KillSpawned(entities, hitShot);
        LoseLife(entities, engine);
    }

    // A zombie that reaches the player costs a life. The player goes back to the spot stored on its
    // RespawnComponent and the zombie is removed, so one contact costs exactly one life instead of
    // draining every life in the same frame while the two boxes stay overlapped.
    static void ResolvePlayerZombie(EngineView<Components...>* engine,
                                    EntityManager<Components...>& entities,
                                    std::vector<PendingEffect>& effects) {
        constexpr EntityID kNone = std::numeric_limits<EntityID>::max();

        // Find the player and the lives holder once, outside the pair loop. The lives holder also
        // tells us a game over already happened, in which case more contact means nothing.
        EntityID playerID = kNone;
        EntityID livesID = kNone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (entities.template HasComponent<CollisionComponent>(id) &&
                entities.template GetComponent<CollisionComponent>(id).mTag ==
                    CollisionComponent::CollisionTag::PLAYER)
                playerID = id;
            if (entities.template HasComponent<LivesComponent>(id)) livesID = id;
        }
        if (playerID == kNone || livesID == kNone) return;
        if (entities.template GetComponent<LivesComponent>(livesID).gameOver) return;
        if (!entities.template HasComponent<LocationComponent>(playerID)) return;

        const Rect playerBox = CollisionUtil::WorldBox(
            entities.template GetComponent<CollisionComponent>(playerID),
            entities.template GetComponent<LocationComponent>(playerID));

        // Post-respawn grace window: contact does nothing, so the player cannot be chain-killed while
        // they get their bearings back at the spawn point.
        if (entities.template HasComponent<RespawnComponent>(playerID) &&
            entities.template GetComponent<RespawnComponent>(playerID).invulnFrames > 0)
            return;

        EntityID hitZombie = kNone;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (id == playerID) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            const auto& col = entities.template GetComponent<CollisionComponent>(id);
            // A zombie or the boss: both hurt the player on contact. The boss is not removed on the
            // hit (that would end the fight) - it just costs a life and knocks the player back.
            if (col.mTag != CollisionComponent::CollisionTag::ZOMBIE &&
                col.mTag != CollisionComponent::CollisionTag::BOSS)
                continue;
            if (col.staticEntity) continue;

            const Rect zombieBox = CollisionUtil::WorldBox(
                col, entities.template GetComponent<LocationComponent>(id));
            if (CollisionUtil::Overlaps(playerBox, zombieBox)) {
                hitZombie = id;
                break;  // one hit per frame
            }
        }
        if (hitZombie == kNone) return;

        // Contact costs exactly one life and removes the zombie, so the two boxes cannot keep draining
        // lives frame after frame. LoseLife does the respawn, the game-over freeze and the HUD digit.
        // The splatter is emitted where the player stood, since the hit is on the player, not the
        // zombie that vanishes.
        Emit(effects, Effect::Blood, CentreOf(entities, playerID));
        const auto& hitCol = entities.template GetComponent<CollisionComponent>(hitZombie);
        const bool isBoss = hitCol.mTag == CollisionComponent::CollisionTag::BOSS;
        if (isBoss) {
            // The boss survives contact: it counts a hit landed, which drives its enrage. The two
            // bodies are separated by LoseLife's respawn teleport just below, so there is no need to
            // throw the player back here.
            if (entities.template HasComponent<NemesisComponent>(hitZombie))
                ++entities.template GetComponent<NemesisComponent>(hitZombie).hitsLanded;
        } else {
            KillSpawned(entities, hitZombie);
        }
        LoseLife(entities, engine);
        engine->GetSoundManager().Play(SoundName::kBodyHit);

        (void)engine;
    }

    // Two loose objects that run into each other. The assignment leaves the exact behaviour open,
    // so this is an elastic swap: they push apart along the line between their centres and trade
    // velocity along that line. Bouncing off each other is more interesting to watch than passing
    // through, and it keeps the field from collapsing into a pile.
    static void ResolveDynamicPairs(EntityManager<Components...>& entities,
                                    std::vector<PendingEffect>& effects, EngineView<Components...>* engineView) {
        std::vector<EntityID> bouncers;
        std::vector<EntityID> RemoveQueue;

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            if (!entities.template HasComponent<MovementComponent>(id)) continue;
            //if (entities.template HasComponent<InputComponent>(id)) continue;  // the player handles itself
            if (entities.template GetComponent<CollisionComponent>(id).staticEntity) continue;
            bouncers.push_back(id);
        }

        for (size_t i = 0; i < bouncers.size(); ++i) {
            for (size_t j = i + 1; j < bouncers.size(); ++j) {
                const EntityID aID = bouncers[i];
                const EntityID bID = bouncers[j];

                const auto& aCol = entities.template GetComponent<CollisionComponent>(aID);
                const auto& bCol = entities.template GetComponent<CollisionComponent>(bID);
                const auto& aLoc = entities.template GetComponent<LocationComponent>(aID);
                const auto& bLoc = entities.template GetComponent<LocationComponent>(bID);

                const auto& aTag = aCol.mTag;
                const auto& bTag = bCol.mTag;



                const Rect aBox = CollisionUtil::WorldBox(aCol, aLoc);
                const Rect bBox = CollisionUtil::WorldBox(bCol, bLoc);
                if (!CollisionUtil::Overlaps(aBox, bBox)) continue;

                if ((aTag == CollisionComponent::PLAYER && bTag == CollisionComponent::BULLET) || 
                    (aTag == CollisionComponent::BULLET && bTag == CollisionComponent::PLAYER)) 
                    continue;

                if ((aTag == CollisionComponent::ZOMBIE) && (bTag == CollisionComponent::ZOMBIE)) continue;

                // Reaching the player is damage, not a bounce; ResolvePlayerZombie handles it, and
                // excluding the pair here stops the player being flung off the zombie's velocity. The
                // boss is the same: contact costs a life and knocks the player back, it is not a
                // two-body bounce.
                if ((aTag == CollisionComponent::PLAYER && bTag == CollisionComponent::ZOMBIE) ||
                    (aTag == CollisionComponent::ZOMBIE && bTag == CollisionComponent::PLAYER) ||
                    (aTag == CollisionComponent::PLAYER && bTag == CollisionComponent::BOSS) ||
                    (aTag == CollisionComponent::BOSS && bTag == CollisionComponent::PLAYER))
                    continue;

                if ((aTag == CollisionComponent::ZOMBIE && bTag == CollisionComponent::BULLET) ||
                    (aTag == CollisionComponent::BULLET && bTag == CollisionComponent::ZOMBIE)) {
                        // A clean kill is the only way to score: the shot and the zombie both go,
                        // and the kill is worth kScorePoints. Either may already be queued (a shot
                        // can touch two zombies in one frame), so KillSpawned ignores a dead id.
                        // The splatter goes where the zombie was.
                        AwardKill(entities);
                        {   // Play the Kill voicelines when a player shoots a zombie
                            auto& dialogue = entities.template GetComponentStorage<DialogueComponent>();
                            if (dialogue.size() > 0) dialogue[0].KillLine(engineView->GetSoundManager());
                            // This is a really terrible way of seeing of we have a dialogue component
                            // Currently other ways would require first searching for the players entityID
                            // So that we can querey for that players DialogueComponent
                            // Tbf Im too tired to fix this atm..
                        }

                        Emit(effects, Effect::Blood,
                             CentreOf(entities, aTag == CollisionComponent::ZOMBIE ? aID : bID));
                        RemoveQueue.push_back(aTag == CollisionComponent::ZOMBIE ? aID : bID);
                        RemoveQueue.push_back(aTag == CollisionComponent::BULLET ? aID : bID);

                        continue;
                }

                // A shot into the boss chips its health; the bullet is spent but the boss stays. This
                // is the only way to beat the nemesis, so the bullet must not bounce off it. The boss
                // entity itself is NOT removed here: the arena's rules system reads it at zero health
                // to decide the fight is won, and it can only do that while the entity still exists.
                // Health is clamped at zero so it cannot go negative while the card comes up.
                if ((aTag == CollisionComponent::BOSS && bTag == CollisionComponent::BULLET) ||
                    (aTag == CollisionComponent::BULLET && bTag == CollisionComponent::BOSS)) {
                    const EntityID bossID = aTag == CollisionComponent::BOSS ? aID : bID;
                    const EntityID shotID = aTag == CollisionComponent::BULLET ? aID : bID;
                    // Only the player's own shots hurt the boss. The boss's hostile shots share the
                    // BULLET tag, so without this guard its own volley could chip its health if a
                    // stray shot drifted back through its body.
                    if (!entities.template GetComponent<CollisionComponent>(shotID).hostile &&
                        entities.template HasComponent<NemesisComponent>(bossID)) {
                        auto& nem = entities.template GetComponent<NemesisComponent>(bossID);
                        // The round carries the damage of the gun that fired it, so the better gun the
                        // player earned during the level hits harder here. Fall back to a minimum of 1
                        // so a shot with no stamp still does something rather than nothing.
                        const int hit = std::max(1, entities.template GetComponent<CollisionComponent>(shotID).damage);
                        nem.health = std::max(0, nem.health - hit);
                    }
                    Emit(effects, Effect::Blood, CentreOf(entities, bossID));
                    RemoveQueue.push_back(shotID);
                    continue;
                }

                const Point2D depth = CollisionUtil::Penetration(aBox, bBox);

                // Separate along the shallower axis, moving both half of the overlap each.
                auto& aLocMut = entities.template GetComponent<LocationComponent>(aID);
                auto& bLocMut = entities.template GetComponent<LocationComponent>(bID);
                if (std::abs(depth.x) < std::abs(depth.y)) {
                    aLocMut.loc.x += depth.x * 0.5f;
                    bLocMut.loc.x -= depth.x * 0.5f;
                } else {
                    aLocMut.loc.y += depth.y * 0.5f;
                    bLocMut.loc.y -= depth.y * 0.5f;
                }

                // Trade the velocity along the axis they were separated on, damped, so the two
                // stars rebound off one another rather than merging.
                auto& aVel = entities.template GetComponent<MovementComponent>(aID).velocity;
                auto& bVel = entities.template GetComponent<MovementComponent>(bID).velocity;
                if (std::abs(depth.x) < std::abs(depth.y)) {
                    std::swap(aVel.x, bVel.x);
                    aVel.x *= kStarBounceDamping;
                    bVel.x *= kStarBounceDamping;
                } else {
                    std::swap(aVel.y, bVel.y);
                    aVel.y *= kStarBounceDamping;
                    bVel.y *= kStarBounceDamping;
                }
            }
        }

        for (const auto& id : RemoveQueue) KillSpawned(entities, id);
    }

    static void AddShake(EntityManager<Components...>& entities, EntityID mover,
                         const Point2D& hitVelocity) {
        if (!entities.template HasComponent<MovementComponent>(mover)) return;
        if (!entities.template HasComponent<CameraShake>(mover)) return;

        const float speed =
            std::sqrt(hitVelocity.x * hitVelocity.x + hitVelocity.y * hitVelocity.y);
        if (speed < 0.01f) return;

        auto& shake = entities.template GetComponent<CameraShake>(mover);
        shake.frameLimit = kShakeFrames;
        shake.offset = {-hitVelocity.x * kShakePerSpeed, -hitVelocity.y * kShakePerSpeed};
    }

    static void ResolveBulletStaticCollision(const EntityID& bulletID,
                                             EntityManager<Components...>& entities, EngineView<Components...>* engine,
                                             std::vector<PendingEffect>& effects) {
        const LocationComponent& bulletLoc = entities.template GetComponent<LocationComponent>(bulletID);
        const CollisionComponent& bulletCol = entities.template GetComponent<CollisionComponent>(bulletID);
        
        const auto bulletCollisionBox = CollisionUtil::WorldBox(bulletCol, bulletLoc);

        for (const auto& staticEntity : entities) {
            const EntityID staticEntityID = staticEntity.GetID();
            if (staticEntityID == bulletID) continue;
                if (!entities.IsValid(staticEntityID)) continue;
                if (!entities.template HasComponent<CollisionComponent>(staticEntityID)) continue;
                if (!entities.template HasComponent<LocationComponent>(staticEntityID)) continue;

                const auto& staticLoc = entities.template GetComponent<LocationComponent>(staticEntityID);
                const auto& staticCol = entities.template GetComponent<CollisionComponent>(staticEntityID);

                if (!staticCol.staticEntity) continue; // only care about bullets collision w/ static entities like tiles.

                const auto& staticCollisionBox = CollisionUtil::WorldBox(staticCol, staticLoc);

                if (CollisionUtil::Overlaps(bulletCollisionBox, staticCollisionBox)) {
                    // Spark where the shot struck, then the shot is gone.
                    Emit(effects, Effect::Spark, CentreOf(entities, bulletID));
                    engine->GetSoundManager().Play( SoundName::kImpact);
                    entities.RemoveEntity(bulletID);
                    return;
                }
        }

    }



    static void ResolveHumanStaticCollision(const EntityID& moverID, EntityManager<Components...>& entities, EngineView<Components...>* engine, std::vector<PendingEffect>& effects) {

        auto& mover = entities.template GetComponent<CollisionComponent>(moverID);
        if (mover.staticEntity) return;

            // The player owns an InputComponent; every other mover is a loose object (a star), which
            // bounces and does not make a footstep when it settles.
            const bool isPlayer = mover.mTag == CollisionComponent::CollisionTag::PLAYER || mover.mTag == CollisionComponent::CollisionTag::ZOMBIE;

            // Where we were before this frame's resolve. A "hit" is a transition from no contact to
            // contact, so all four have to be read before the flags are cleared. Without the edges the
            // shake re-fires every frame the player leans into a wall, because the input system
            // re-applies the velocity each frame.
            const bool wasOnGround = mover.onGround;
            const bool wasOnCeiling = mover.onCeiling;
            const bool wasOnLeftWall = mover.onLeftWall;
            const bool wasOnRightWall = mover.onRightWall;

            mover.onGround = false;
            mover.onCeiling = false;
            mover.onLeftWall = false;
            mover.onRightWall = false;

            auto& moverLoc = entities.template GetComponent<LocationComponent>(moverID);

            // A mover with no velocity cannot be resolved meaningfully; the bounce and shake below
            // both need one. MovementSystem moved every mover by exactly its velocity this frame,
            // so subtracting it recovers the box the tile loop started from.
            if (!entities.template HasComponent<MovementComponent>(moverID)) return;
            auto& velocity = entities.template GetComponent<MovementComponent>(moverID).velocity;
            const Point2D startTopLeft = mover.collisionBox.topLeft + (moverLoc.loc - velocity);



            for (const Entity& tileEntity : entities) {
                const EntityID tileID = tileEntity.GetID();
                if (tileID == moverID) continue;
                if (!entities.IsValid(tileID)) continue;
                if (!entities.template HasComponent<CollisionComponent>(tileID)) continue;
                if (!entities.template HasComponent<LocationComponent>(tileID)) continue;

                const auto& tile = entities.template GetComponent<CollisionComponent>(tileID);

                if (!tile.staticEntity) continue;

                const auto& tileLoc = entities.template GetComponent<LocationComponent>(tileID);

                const Rect moverBox = CollisionUtil::WorldBox(mover, moverLoc);
                const Rect tileBox = CollisionUtil::WorldBox(tile, tileLoc);
                if (!CollisionUtil::Overlaps(moverBox, tileBox)) continue;


                // Overlaps() counts a shared edge as a collision -- that is what keeps a resting
                // collider grounded. But a zero overlap on one axis is only a *touch*, not
                // penetration: a tile flush against our side must not be resolved vertically, and
                // one under our feet must not be resolved sideways. Without this split, pressing
                // into a stacked-tile wall resolves along a tile seam, pushes the player up and
                // flags it on-ground, so it floats there.
                const float overlapX =
                    std::min(moverBox.topLeft.x + moverBox.width, tileBox.topLeft.x + tileBox.width) -
                    std::max(moverBox.topLeft.x, tileBox.topLeft.x);
                const float overlapY =
                    std::min(moverBox.topLeft.y + moverBox.height, tileBox.topLeft.y + tileBox.height) -
                    std::max(moverBox.topLeft.y, tileBox.topLeft.y);
                if (overlapX <= 0.0f && overlapY <= 0.0f) continue;  // corner touch, nothing to resolve

                // Who bounces and who stops? The player stops against a wall; a loose object (star)
                // ricochets and loses speed rather than sticking to it.
                constexpr bool bounces = false;

                const auto old_vel = velocity; // velocity prior to detecting the collision

                const Point2D depth = CollisionUtil::Penetration(moverBox, tileBox);

                // A zero overlap on one axis is a flush touch, so resolve on that axis. A shared
                // edge must not count as a face crossing, or sliding up a stacked-tile wall would
                // read every seam above the mover as a ceiling.
                bool horizontal;
                if (overlapY > 0.0f && overlapX <= 0.0f) {
                    horizontal = true;   // flush against a side face
                } else if (overlapX > 0.0f && overlapY <= 0.0f) {
                    horizontal = false;  // standing on / under it
                } else {
                    // Buried on both axes because the mover is pressed into a wall while moving
                    // vertically: it clips the next tile up by only a few units while the wall face
                    // is deeper. Which axis to push on cannot be read off the depths -- the seam
                    // overlap is sometimes the smaller one and sometimes the larger -- so use where
                    // the mover started. A box that began entirely to one side came in through that
                    // side (a shared side edge counts, since a flush mover is already touching), and
                    // a side scrape wins: resolving sideways keeps the rise and leaves the wall.
                    // Otherwise a strict top/bottom crossing is a landing or a ceiling bump.
                    const float startRight = startTopLeft.x + moverBox.width;
                    const float startBottom = startTopLeft.y + moverBox.height;
                    const bool cameFromSide = startRight <= tileBox.topLeft.x ||
                                              startTopLeft.x >= tileBox.topLeft.x + tileBox.width;
                    const bool cameFromEnd = startBottom < tileBox.topLeft.y ||
                                             startTopLeft.y > tileBox.topLeft.y + tileBox.height;
                    if (cameFromSide) horizontal = true;
                    else if (cameFromEnd) horizontal = false;
                    else horizontal = std::abs(depth.x) < std::abs(depth.y);  // already inside
                }
                if (horizontal) {
                    moverLoc.loc.x += depth.x;
                    // Which side the tile is on decides the flag. The sign of depth.x is useless for
                    // a flush contact (it is zero), so read the geometry: a tile entirely to one side
                    // is a wall on that side. A real overlap (tile straddling us) falls back to depth.
                    const bool tileOnLeft = tileBox.topLeft.x + tileBox.width <= moverBox.topLeft.x;
                    const bool tileOnRight = tileBox.topLeft.x >= moverBox.topLeft.x + moverBox.width;
                    const bool wallOnLeft = tileOnLeft ? true : tileOnRight ? false : (depth.x > 0.0f);
                    if (wallOnLeft) {
                        mover.onLeftWall = true;
                        if (!wasOnLeftWall && old_vel.x < 0) AddShake(entities, moverID, old_vel);
                    } else {
                        mover.onRightWall = true;
                        if (!wasOnRightWall && old_vel.x > 0) AddShake(entities, moverID, old_vel);
                    }

                    // Reflect off the vertical face, keeping a fraction of the speed. Stopping dead
                    // would make a spawned star die on the first wall it met.
                    velocity.x = bounces ? -velocity.x * kStarBounceDamping : 0.0f;
                } else {
                    moverLoc.loc.y += depth.y;
                    const bool tileAbove = tileBox.topLeft.y + tileBox.height <= moverBox.topLeft.y;
                    const bool tileBelow = tileBox.topLeft.y >= moverBox.topLeft.y + moverBox.height;
                    const bool groundBelow = tileBelow ? true : tileAbove ? false : (depth.y <= 0.0f);
                    if (groundBelow) {
                        mover.onGround = true;
                        if (!wasOnGround && old_vel.y > 0) AddShake(entities, moverID, old_vel);
                    } else {
                        mover.onCeiling = true;
                        if (!wasOnCeiling && old_vel.y < 0) AddShake(entities, moverID, old_vel);
                    }

                    velocity.y = bounces ? -velocity.y * kStarBounceDamping : 0.0f;
                }

                // A bouncer that has slowed to a crawl is parked on the wall it hit, so zero it
                // rather than let it twitch against the surface every frame.
                if (bounces && std::abs(velocity.x) < kStarRestSpeed &&
                    std::abs(velocity.y) < kStarRestSpeed) {
                    velocity = {0.0f, 0.0f};
                }
            }

            // Landing is an edge: off the ground last frame and on it now. Played once per mover,
            // after every tile is considered -- inside the tile loop it fires again for each floor
            // tile the player overlaps. Only the player lands audibly; a settling star does not.
            if (isPlayer && !wasOnGround && mover.onGround) {
                Play(engine, SoundName::kLand);
                // A small dust puff under the feet. Emitted at the player's box centre; the burst's
                // upward bias puts most of it just above the floor.
                Emit(effects, Effect::Dust, CentreOf(entities, moverID));
            }
    }
};

}  // namespace ECSEngine
