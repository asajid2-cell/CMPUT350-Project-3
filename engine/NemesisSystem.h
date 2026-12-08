#pragma once

#include <cstdlib>
#include <vector>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "NemesisComponent.h"
#include "PathGrid.h"
#include "PlayerProfile.h"
#include "Scene.h"
#include "SystemManager.h"

namespace ECSEngine {

// Half the on-screen boss body, so shots can be launched from just outside it. Kept here next to the
// brain; main.cpp's kBossSize must agree (the sprite is drawn at twice this).
constexpr float kBossHalf = 80.0f;

// The layer boss shots are drawn on. The sprite batcher groups by layer, so this just needs to be
// one the arena uses; it matches the player/bullet layer so shots sit with the action.
constexpr int kLayerBossShot = 5;

// The nemesis brain. It drives one boss entity through a telegraph -> attack -> recover loop, with
// the attack it chooses shaped by the player's profile, its aim led by the movement predictor, and
// one live adaptation: it starts leading the way you keep dodging until you change it up.
//
// This is deliberately the flashy feature built from real parts. The boss:
//   - picks its favoured attack from the profile (air-time player -> ground slam, camper -> lunge,
//     straight-runner -> predictive volley),
//   - hovers toward the player (the arena is open, so it simply closes distance),
//   - fires a projectile toward a blend of the player's real position and the predictor's guess, so
//     a predictable player is led and a juking one slips the shot,
//   - telegraphs every attack with a windup, giving the player a window to read and dodge.
//
// It writes velocity and spawns projectiles; it does not resolve collisions. The collision system
// handles a projectile or the boss's body reaching the player.
template <typename... Components>
class NemesisSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("NemesisSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        // Find player and the boss once each.
        constexpr EntityID kNone = static_cast<EntityID>(-1);
        EntityID playerID = kNone, bossID = kNone;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            const auto tag = entities.template GetComponent<CollisionComponent>(id).mTag;
            if (tag == CollisionComponent::CollisionTag::PLAYER) playerID = id;
            if (tag == CollisionComponent::CollisionTag::BOSS) bossID = id;
        }
        if (playerID == kNone || bossID == kNone) return kContinue;
        if (!entities.template HasComponent<NemesisComponent>(bossID)) return kContinue;
        if (!entities.template HasComponent<LocationComponent>(playerID)) return kContinue;
        if (!entities.template HasComponent<LocationComponent>(bossID)) return kContinue;

        auto& nem = entities.template GetComponent<NemesisComponent>(bossID);
        // Once the fight is decided, stop driving it: the arena's rules system is taking the scene
        // down and a surprise volley on the last frame would be unfair.
        if (nem.fightOver) return kContinue;
        // Copy the boss position: spawning a projectile below adds components to the manager, which
        // can move the component arrays, so a reference held across a spawn would dangle.
        const Point2D bossLoc = entities.template GetComponent<LocationComponent>(bossID).loc;
        const Point2D playerPos = entities.template GetComponent<LocationComponent>(playerID).loc;

        // Feed the predictor every frame; it is the boss's read on where the player is going.
        nem.predictor.Observe(playerPos);

        // The live adaptation: watch which way the player keeps moving. A run held in one direction
        // for a while is a habit the boss can lean into; side-stepping the other way breaks it and
        // resets the streak. This is the one thing the boss learns mid-fight rather than from the
        // level profile.
        const float dx = playerPos.x - nem.lastPlayerX;
        nem.lastPlayerX = playerPos.x;
        const float dodgeDir = std::abs(dx) > 1.0f ? (dx < 0.0f ? -1.0f : 1.0f) : 0.0f;
        if (dodgeDir != 0.0f && dodgeDir == nem.lastDodgeDir) {
            ++nem.sameDodgeStreak;
        } else {
            nem.sameDodgeStreak = dodgeDir != 0.0f ? 1 : 0;
            nem.lastDodgeDir = dodgeDir;
        }

        // The very first frame: read the profile the game stashed on this component and choose a
        // favoured attack from it. This is the "built around how you played" moment. The rule lives
        // in NemesisComponent.h so it can be tested headless.
        if (nem.favouredAttack < 0) nem.favouredAttack = ChooseFavouredAttack(nem.tendencies);

        // Enrage once the player has taken a few hits from it: bolder and quicker.
        if (!nem.enraged && nem.hitsLanded >= 3) nem.enraged = true;

        if (nem.attackCooldown > 0) --nem.attackCooldown;

        switch (nem.phase) {
            case NemesisComponent::Phase::Stalk: {
                // Hover toward the player, keeping a little air. The boss is flying, so its y is
                // pulled to a fixed height above the floor instead of falling with gravity.
                if (entities.template HasComponent<MovementComponent>(bossID)) {
                    auto& vel = entities.template GetComponent<MovementComponent>(bossID).velocity;
                    const Point2D toPlayer = playerPos - bossLoc;
                    const float dist = static_cast<float>(toPlayer.Distance({0, 0}));
                    const float speed = nem.enraged ? 6.0f : 4.0f;
                    // Close in but hold a little air above the player so it hovers menacingly rather
                    // than touching down: the fight is meant to be won with shots, not by ramming.
                    constexpr float kStrikeRange = 200.0f;
                    if (dist > kStrikeRange) {
                        const float len = std::max(1.0f, dist);
                        vel.x = toPlayer.x / len * speed;
                        vel.y = toPlayer.y / len * speed;
                    } else {
                        vel.x = 0.0f;
                        vel.y = 0.0f;
                    }
                    // Hold a hovering height so gravity does not drag it to the floor mid-stalk.
                    constexpr float kHoverY = 420.0f;
                    vel.y += (kHoverY - bossLoc.y) * 0.05f;
                }
                if (nem.attackCooldown == 0) {
                    nem.nextAttack = ChooseAttack(nem);
                    nem.phase = NemesisComponent::Phase::Windup;
                    nem.phaseTimer = nem.enraged ? 12 : 18;  // shorter tell when enraged
                }
                break;
            }
            case NemesisComponent::Phase::Windup: {
                if (entities.template HasComponent<MovementComponent>(bossID))
                    entities.template GetComponent<MovementComponent>(bossID).velocity = {0.0f, 0.0f};
                if (--nem.phaseTimer <= 0) {
                    // Write the whole state change to `nem` before firing: Fire adds entities, which
                    // may move the component arrays and invalidate this reference.
                    nem.phase = NemesisComponent::Phase::Recover;
                    nem.phaseTimer = nem.enraged ? 16 : 24;  // punishment window
                    const int attack = nem.nextAttack;
                    // A player who has held one direction for a while is led harder in that
                    // direction - the boss has learned the dodge. Change direction and the streak is
                    // gone, so the next shot stops over-committing. The lead is clamped so it stays a
                    // nudge, never future-sight.
                    const float habitLead = std::min(30.0f, static_cast<float>(nem.sameDodgeStreak) * 1.5f);
                    const Point2D aim = nem.predictor.Predict(12.0f);
                    const auto shotSprite = static_cast<SpriteID>(nem.shotSprite);
                    Fire(entities, bossID, bossLoc, aim, nem.lastDodgeDir, habitLead, attack, shotSprite);
                }
                break;
            }
            case NemesisComponent::Phase::Fire:
                // Fire is instant on the Windup->Recover transition; this state is a no-op frame.
                nem.phase = NemesisComponent::Phase::Recover;
                break;
            case NemesisComponent::Phase::Recover: {
                if (entities.template HasComponent<MovementComponent>(bossID))
                    entities.template GetComponent<MovementComponent>(bossID).velocity = {0.0f, 0.0f};
                if (--nem.phaseTimer <= 0) {
                    nem.phase = NemesisComponent::Phase::Stalk;
                    nem.attackCooldown = nem.enraged ? 18 : 30;
                }
                break;
            }
        }

        return kContinue;
    }

private:
    // Pick the attack. The favoured move dominates, with occasional variety so it does not read as a
    // loop. 60% favoured, 40% the other two.
    static int ChooseAttack(const NemesisComponent& nem) {
        const int roll = std::rand() % 10;
        if (roll < 6) return nem.favouredAttack;
        return std::rand() % 3;
    }

    // The actual attack. Each spawns a projectile aimed the way its style implies. `aim` is the
    // predictor's guess for where the player will be, already sampled before any spawn.
    static void Fire(EntityManager<Components...>& entities, EntityID /*bossID*/, const Point2D& bossLoc,
                     const Point2D& aim, float habitDir, float habitLead, int attack,
                     SpriteID shotSprite) {
        // Where the boss thinks the player will be: the predictor's guess, nudged further along the
        // direction the player keeps holding. This is the "one read" - juke and it is wrong.
        Point2D target = aim;
        target.x += habitDir * habitLead;

        // Shots leave from just outside the boss's own body, not its centre: a projectile spawned on
        // top of the boss is inside its hitbox for a frame and the collision pass would spend it
        // chipping the boss's own health. The boss sprite is 160 wide, so a muzzle a little past its
        // half-diagonal clears it in every direction.
        const Point2D centre{bossLoc.x + kBossHalf, bossLoc.y + kBossHalf};
        constexpr float kMuzzle = 110.0f;
        const auto muzzle = [&](const Point2D& dir) {
            const Point2D d = NormalizeDir(dir);
            return Point2D{centre.x + d.x * kMuzzle, centre.y + d.y * kMuzzle};
        };

        switch (attack) {
            case 0: {  // Ground slam: orbs rain down onto the player's predicted spot, punishing a
                       // player who camps the air where side-steps are slow. They fall from above, so
                       // the dodge is to move out from under them.
                const Point2D top{target.x, bossLoc.y - 260.0f};
                const Point2D c{0.0f, 9.0f};
                SpawnProjectile(entities, top, c, 8, shotSprite);
                SpawnProjectile(entities, {top.x - 40.0f, top.y - 30.0f}, c, 8, shotSprite);
                SpawnProjectile(entities, {top.x + 40.0f, top.y - 30.0f}, c, 8, shotSprite);
                break;
            }
            case 1: {  // Lunge: a fast, heavy shot straight at the player's predicted spot.
                const Point2D dir = NormalizeDir(target - bossLoc);
                SpawnProjectile(entities, muzzle(dir), dir * 14.0f, 12, shotSprite);
                break;
            }
            case 2:
            default: {  // Volley: a spread aimed at the prediction - punishes running straight.
                const Point2D dir = NormalizeDir(target - bossLoc);
                SpawnProjectile(entities, muzzle(dir), dir * 10.0f, 7, shotSprite);
                Point2D left = dir, right = dir;
                Rotate(left, -0.22f);
                Rotate(right, 0.22f);
                SpawnProjectile(entities, muzzle(left), left * 10.0f, 7, shotSprite);
                SpawnProjectile(entities, muzzle(right), right * 10.0f, 7, shotSprite);
                break;
            }
        }
    }

    static Point2D NormalizeDir(const Point2D& v) {
        const float len = std::max(0.0001f, static_cast<float>(v.Distance({0, 0})));
        return {v.x / len, v.y / len};
    }

    static void Rotate(Point2D& v, float radians) {
        const float c = std::cos(radians), s = std::sin(radians);
        const float x = v.x * c - v.y * s;
        const float y = v.x * s + v.y * c;
        v.x = x;
        v.y = y;
    }

    // Spawns a projectile the collision system already knows how to damage the player with: the
    // BULLET tag, aimed along velocity at the given size, drawn with the boss's shot sprite so it can
    // actually be seen and dodged.
    static void SpawnProjectile(EntityManager<Components...>& entities, const Point2D& at,
                                const Point2D& velocity, float size, SpriteID shotSprite) {
        const EntityID bullet = entities.CreateEntity("nemesis-shot");
        LocationComponent loc{at};
        MovementComponent move{velocity};
        CollisionComponent col{};
        col.mTag = CollisionComponent::CollisionTag::BULLET;
        col.doesDamage = true;
        col.hostile = true;  // hurts the player on contact; the player's own shots are not hostile
        col.collisionBox = {{0.0f, 0.0f}, size, size};
        SpriteComponent sprite{shotSprite, {{0.0f, 0.0f}, size, size}, true, kLayerBossShot, ""};
        entities.template AddComponent<LocationComponent>(bullet, loc);
        entities.template AddComponent<MovementComponent>(bullet, move);
        entities.template AddComponent<CollisionComponent>(bullet, col);
        entities.template AddComponent<SpriteComponent>(bullet, sprite);
    }
};

}  // namespace ECSEngine
