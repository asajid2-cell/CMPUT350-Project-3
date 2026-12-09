#pragma once

#include "Scene.h"
#include "SystemManager.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "CollisionComponent.h"
#include "ECSEngine.h"
#include "Entity.h"
#include "InputComponent.h"
#include "Keyboard.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "ScoreComponent.h"
#include "SoundManager.h"
#include "SoundNames.h"
#include "SpriteComponent.h"
#include "WeaponUpgrade.h"
#include "WindowManager.h"

namespace ECSEngine {

// Speeds are in world units per frame at the fixed step the systems use, not per second.
//
// Horizontal movement is a ramp, not a snap: the player accelerates toward kMaxRunVelocity and the
// system only clamps the result. These are the tuning constants the assignment lets us choose, so
// they sit together in one block instead of being scattered through the system body.
const float kMaxRunVelocity = 15;
// Slower than the run, and slower than the dash. Capping the air speed separately is what keeps a
// wide gap out of jump range: the jump arc is unchanged but it does not carry as far.
const float kMaxAirVelocity = 8;
const float kDashVelocity = 50;
// The vertical component of a dash is gentler than the horizontal one. Tuned against the real frame
// physics (see dashsim): with the burst's leftover rise zeroed at the end, 16 covers about 1.75 tiles
// straight up - a controlled boost, a touch under a full jump's 2.08 tiles, rather than the huge
// launch a raw speed produced. The horizontal part is unchanged.
const float kDashVelocityY = 16;

// A straight-up dash uses this instead, so it reaches roughly half a tile higher (about 2.25 tiles)
// and clears the few tight ledges that were just out of reach. Only the pure vertical dash uses it;
// a diagonal keeps kDashVelocityY, so its normalised direction and height are unchanged, and the
// horizontal dash is untouched.
const float kDashVelocityYStraight = 20;
const float kJumpVelocity = 15;
const float kGroundRunAcceleration = 5;
const float kAirRunAcceleration = 4;
const float kDashInterval = 30;  // frames; the game steps at 30 fps, so this is once a second

// How many frames one dash lasts. At the dash speed this carries about six tiles, which is enough
// for the wide spike corridor but further than any jump reaches.
const int kDashFrames = 8;

// A wall jump throws the player up and away from the wall at the same time. The sideways part is
// what makes it possible to climb between two facing walls, which the first spike corridor needs.
const float kWallJumpPushX = 12.0f;

// Releasing jump while still rising cuts the rise to this fraction, so a tap is a hop and a hold is
// a full jump. Not zero: a dead stop feels like the game ate the input.
const float kJumpCutMultiplier = 0.35f;

// One frame of the player's intent, read out of the input bitset. The system builds this so the
// behaviour reads in words instead of bit indices.
struct InputState {
    bool left = false;
    bool right = false;
    bool up = false;
    bool down = false;
    bool jump = false;
    bool dash = false;
};

// Stand-in for an entity that has no collision component, so the rest of the system can read the
// contact flags without a branch at every use.
inline const CollisionComponent sNoCollision{};

template <typename... Components>
class InputSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("InputSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        // A click turns into a bullet, and CreateEntity appends to the entity vector. Doing that
        // inside the walk below invalidates the iterator the walk is holding, which is the "vector
        // iterators incompatible" assert -- it only fires when the append happens to reallocate, so
        // it looked random. Collect the clickers first, fire after the walk.
        std::vector<EntityID> clicked;
        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<InputComponent>(id)) continue;
            if (!entities.template HasComponent<MovementComponent>(id)) continue;
            if (entities.template HasComponent<ClickComponent>(id)) clicked.push_back(id);
        }
        for (const EntityID id : clicked) HandleClick(id, engine, scene);

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;                        // skip the gaps removals leave
            if (!entities.template HasComponent<InputComponent>(id)) continue;
            if (!entities.template HasComponent<MovementComponent>(id)) continue;

            auto& input = entities.template GetComponent<InputComponent>(id);
            auto& movement = entities.template GetComponent<MovementComponent>(id);

            const InputState state = ReadInput(input);

            const auto& collision = entities.template HasComponent<CollisionComponent>(id)
                                        ? entities.template GetComponent<CollisionComponent>(id)
                                        : sNoCollision;
            const bool onGround = collision.onGround;
            const float accel = onGround ? kGroundRunAcceleration : kAirRunAcceleration;

            // Touching the ground clears the no-repeat wall-jump rule, so the next wall is fair game.
            if (onGround) input.lastWallSide = 0;

            float& vx = movement.velocity.x;

            if (input.dashTimer > 0) {
                // Mid-dash: hold the burst speed along the stored direction (any of eight) and ignore
                // the arrow keys. Gravity is switched off for the same frames, so the dash is a
                // straight lunge rather than an arc.
                --input.dashTimer;
                movement.velocity.x = input.dashDir * kDashVelocity;
                // A pure vertical dash (no horizontal component) gets the taller burst; a diagonal
                // keeps the normal vertical speed, so only straight up/down changed.
                const float dashY = (input.dashDir == 0.0f) ? kDashVelocityYStraight : kDashVelocityY;
                movement.velocity.y = input.dashDirY * dashY;
                if (input.dashTimer == 0) {
                    // Burst over: bleed most of the burst speed and kill the vertical part outright.
                    // Otherwise a left-over upward velocity keeps climbing under the weak rising
                    // gravity long after the dash, so a tiny vertical dash still launched the player
                    // several tiles. Zeroing it makes the dash cover exactly its burst and no more.
                    movement.velocity.x *= 0.3f;
                    movement.velocity.y = 0.0f;
                }
                ++input.lastDash;
            } else {
                // Arrow keys drive horizontal velocity whether or not we are airborne. Letting go
                // bleeds the speed off instead of stopping dead, which is what makes the movement
                // feel like a ramp rather than a toggle. Air speed is capped lower than ground
                // speed, so a jump covers less ground than the run that launched it.
                const float maxSpeed = onGround ? movement.maxRunVelocity : movement.maxAirVelocity;
                if (state.left && !state.right) {
                    vx = std::max(vx - accel, -maxSpeed);
                } else if (state.right && !state.left) {
                    vx = std::min(vx + accel, maxSpeed);
                } else if (vx > 0) {
                    vx = std::max(vx - accel, 0.0f);
                } else if (vx < 0) {
                    vx = std::min(vx + accel, 0.0f);
                }

                // Dash is edge triggered -- the key must go down this frame and not last frame --
                // and rate limited so it can only fire once per kDashInterval frames.
                const bool dashPressed = state.dash && !ReadKeys(input.lastKeydown).dash;
                if (dashPressed && input.lastDash >= kDashInterval) {
                    // Eight-directional dash: aim it along whatever the player is holding. A diagonal
                    // is normalised so it is not faster than a straight dash, and with no direction
                    // held it falls back to the way the player is already moving (or, at a dead stop,
                    // to the right) so the dash always goes somewhere.
                    float ax = (state.right ? 1.0f : 0.0f) - (state.left ? 1.0f : 0.0f);
                    float ay = (state.down ? 1.0f : 0.0f) - (state.up ? 1.0f : 0.0f);
                    if (ax == 0.0f && ay == 0.0f) ax = vx < 0.0f ? -1.0f : 1.0f;
                    const float len = std::sqrt(ax * ax + ay * ay);
                    ax /= len;
                    ay /= len;
                    input.dashDir = ax;
                    input.dashDirY = ay;
                    input.dashTimer = kDashFrames;
                    movement.velocity.x = ax * kDashVelocity;
                    movement.velocity.y = ay * kDashVelocity;
                    if (entities.template HasComponent<GravityComponent>(id))
                        entities.template GetComponent<GravityComponent>(id).disabledTimer = kDashFrames;
                    input.lastDash = 0;
                    Play(engine, SoundName::kDash);
                } else {
                    ++input.lastDash;
                }
            }

            // Jump is edge triggered. Three cases, all reading last frame's contact flags because
            // this frame's are not decided until the collision system runs:
            //   on the ground              -> a normal jump
            //   against a wall, airborne   -> a wall jump, up and away from that wall
            //   in the air, nothing there  -> no jump at all
            const bool jumpPressed = state.jump && !ReadKeys(input.lastKeydown).jump;
            if (jumpPressed && onGround) {
                movement.velocity.y = -kJumpVelocity;
                input.lastWallSide = 0;
                Play(engine, SoundName::kJump);
            } else if (jumpPressed && (collision.onLeftWall || collision.onRightWall)) {
                // Push away from whichever side we are touching. If both flags are set the shaft is
                // narrow enough that we touch both walls at once; the arrow key the player holds
                // picks the direction out, and with neither held we push off the opposite wall from
                // the last jump so mashing still alternates instead of climbing one side.
                float away = 0.0f;
                if (collision.onLeftWall && collision.onRightWall) {
                    if (state.right) away = 1.0f;
                    else if (state.left) away = -1.0f;
                    else away = input.lastWallSide == 0 ? -1.0f : -static_cast<float>(input.lastWallSide);
                } else if (collision.onLeftWall) {
                    away = 1.0f;
                } else {
                    away = -1.0f;
                }

                // The wall being pushed off: pushing right means the wall was on the left.
                const int side = (away > 0.0f) ? -1 : 1;
                // A wall jump has to alternate surfaces (or follow a landing). Otherwise one wall can
                // be climbed by mashing jump, which makes the dash-only corridor passable by jumping.
                if (input.lastWallSide != side) {
                    movement.velocity.y = -kJumpVelocity;
                    movement.velocity.x = away * kWallJumpPushX;
                    input.lastWallSide = side;
                    Play(engine, SoundName::kJump);
                }
            }

            // Jump-cut: letting go of jump while still rising kills most of the rise. This is what
            // turns one jump button into a range of jump heights -- a tap clears a tile, a hold
            // clears four.
            const bool jumpReleased = !state.jump && ReadKeys(input.lastKeydown).jump;
            if (jumpReleased && movement.velocity.y < 0) {
                movement.velocity.y *= kJumpCutMultiplier;
            }

            input.lastKeydown = input.keydown;
        }

        return kContinue;
    }

private:
    // Play a registered sound if the game set it up. Guarding on HasSound keeps the engine usable
    // without audio: a test harness that never registers sounds still runs, it just stays silent.
    static void Play(EngineView<Components...>* engine, const char* name) {
        auto& sounds = engine->GetSoundManager();
        if (sounds.HasSound(name)) sounds.GetSound(name).play();
    }

    // Two schemes are live at once so either hand works: WASD for movement, arrows also move, and
    // jump and dash each sit on a letter and a nearby key. Holding a direction only needs one of its
    // keys down, so W and Up are the same intent.
    static InputState ReadInput(const InputComponent& input) {
        return ReadKeys(input.keydown);
    }

    // Same mapping, applied to last frame's bits. The jump and dash edges must be measured with the
    // same combined predicate as this frame's state: with Space held, testing the raw Z bit on the
    // previous frame would read "not pressed" every frame and the jump would re-fire continuously.
    static InputState ReadKeys(const std::bitset<sf::Keyboard::ScancodeCount>& keys) {
        InputState s;
        s.left  = keys.test(Key::A) || keys.test(Key::Left);
        s.right = keys.test(Key::D) || keys.test(Key::Right);
        s.up    = keys.test(Key::W) || keys.test(Key::Up);
        s.down  = keys.test(Key::S) || keys.test(Key::Down);
        s.jump  = keys.test(Key::Space) || keys.test(Key::Z) || s.up;
        s.dash  = keys.test(Key::LShift) || keys.test(Key::C);
        return s;
    }

    void HandleClick(const EntityID& ID, EngineView<Components...>* engine,
                     SceneView<Components...>* scene) {
        // Entities are the scene's, and so is the camera: the scene owns the view centre and scale
        // that the gameplay camera system drives. Converting the click through the ENGINE's manager
        // uses a camera that never moves (the engine's copy is only the starting point), so every
        // shot was aimed as if the camera sat at the origin. Use the scene's manager.
        auto& entityManager = scene->GetEntityManager();
        if (!entityManager.template HasComponent<ClickComponent>(ID)) return;

        ClickComponent& clickComponent = entityManager.template GetComponent<ClickComponent>(ID);
        if (clickComponent.isClicked && !clickComponent.wasClicked) {
            // The gun is whatever the kill count has bought. Read the score fresh on every click, so
            // an upgrade applies to the very next shot with no weapon state to keep in sync.
            int kills = 0;
            for (const Entity& e : entityManager) {
                const EntityID id = e.GetID();
                if (!entityManager.template HasComponent<ScoreComponent>(id)) continue;
                kills = entityManager.template GetComponent<ScoreComponent>(id).score;
                break;
            }
            const WeaponSpec& gun = WeaponForKills(kills);

            const Point2D target = scene->GetWindowManager().WindowToWorld(clickComponent.mPosition);
            LocationComponent origin = entityManager.template GetComponent<LocationComponent>(ID);
            origin.loc += {0.0f, 10.0f};

            // Aim once, then fan the volley around that line. A one-round gun fires straight down the
            // aim; wider tiers spread their rounds evenly across the fan, so a two-round burst puts
            // one to each side of the aim and a three-round spray adds the centre.
            const float aimX = target.x - origin.loc.x;
            const float aimY = target.y - origin.loc.y;
            const float aimAngle = std::atan2(aimY, aimX);
            const float halfSpread = gun.spread * 3.14159265f / 180.0f * 0.5f;

            engine->GetSoundManager().Play(SoundName::kGunShot);

            for (int round = 0; round < gun.bullets; ++round) {
                float offset = 0.0f;
                if (gun.bullets > 1) {
                    // -1 at the first round, +1 at the last, 0 in the middle of an odd volley.
                    const float centred = (static_cast<float>(round) - (gun.bullets - 1) * 0.5f) /
                                          ((gun.bullets - 1) * 0.5f);
                    offset = centred * halfSpread;
                }
                const float angle = aimAngle + offset;

                CollisionComponent bulletCollision{};
                bulletCollision.mTag = CollisionComponent::BULLET;
                bulletCollision.staticEntity = false;
                bulletCollision.doesDamage = true;
                bulletCollision.onCeiling = bulletCollision.onLeftWall = bulletCollision.onGround =
                    bulletCollision.onRightWall = false;
                bulletCollision.collisionBox = {{0.0f, 0.0f}, gun.bulletSize, gun.bulletSize};
                bulletCollision.damage = gun.damage;  // this tier's round, for the boss fight

                MovementComponent bulletMovement{Vector2D{std::cos(angle), std::sin(angle)} * gun.speed};
                SpriteComponent bulletSprite{clickComponent.bulletID,
                                             {{0.0f, 0.0f}, gun.bulletSize, gun.bulletSize}, true, 5, {}};

                auto newBullet = entityManager.CreateEntity("Bullet");
                entityManager.template AddComponent<LocationComponent>(newBullet, origin);
                entityManager.template AddComponent<CollisionComponent>(newBullet, bulletCollision);
                entityManager.template AddComponent<MovementComponent>(newBullet, bulletMovement);
                entityManager.template AddComponent<SpriteComponent>(newBullet, bulletSprite);
            }
        }

        clickComponent.wasClicked = clickComponent.isClicked;
    }

    
};

}  // namespace ECSEngine
