#pragma once
#include <cstdio>
#include <cstdlib>

#include <vector>

#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "PathGrid.h"
#include "Scene.h"
#include "SystemManager.h"
#include <SFML/Window/Keyboard.hpp>

namespace ECSEngine {

// How close, in pixels, the walker's feet have to be to a path cell's centre before it aims at the next
// cell.
constexpr float kNodeReachSq = 24.0f * 24.0f;

// How far, in world units, a walker can see the player before it switches from wandering to hunting.
constexpr float kSightRange = 1100.0f;

// Frames between fresh A* plans.
constexpr int kReplanFrames = 15;

// Ground wander speed is produced by the InputSystem itself (it ramps velocity toward the run cap), so
// the brain only has to choose a direction; no speed constant is needed here.

// Per-walker pathfinding state. Added to any entity that should hunt the player.
struct PathFollowerComponent {
    std::vector<std::pair<int, int>> path;  // footing cells start-first, from the walker to the player
    size_t next = 0;                        // index of the cell being steered toward
    int recomputeCooldown = 0;              // frames until the next plan
    int jumpCooldown = 0;                   // frames before it may press jump again
    bool jumping = false;                   // true while rising, so jump is HELD (no jump-cut)
    int jumpDir = 1;                        // horizontal direction committed at takeoff; held all arc
    int stuckFrames = 0;                    // frames held at a ledge it cannot cross; drives the back-off
    int patrolDir = 1;                      // which way it paces when the player is unreachable
};

// The walker brain. While the player is far, the entity wanders on its own (the spawner's timed input
// drives that, exactly as before). Once the player is in sight, it asks A* for a route over the
// level's footing cells (see PathGrid::FindGroundPath) and then drives the SAME InputSystem the player
// uses: it presses left/right to steer toward the next footing, and presses jump for one frame when the
// next footing is higher. Gravity, the jump arc and collision all come from the normal movement path,
// so the walker jumps and falls like everything else instead of floating.
//
// It runs before the InputSystem and only writes the entity's key bits. It never touches velocity.
template <typename... Components>
class PathfindingSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("PathfindingSystem");
        return name;
    }

    // Turn on a per-zombie state line on stderr, one every 15 frames, by setting PF_DEBUG in the
    // environment. Off by default so a normal run stays quiet; when a chase looks wrong, this is the
    // window into exactly what each walker is deciding and where it is.
    static bool DebugOn() {
        static const bool on = std::getenv("PF_DEBUG") != nullptr;
        return on;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();

        Point2D playerPos{0.0f, 0.0f};
        bool havePlayer = false;
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CollisionComponent>(id)) continue;
            if (entities.template GetComponent<CollisionComponent>(id).mTag !=
                CollisionComponent::CollisionTag::PLAYER) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            playerPos = entities.template GetComponent<LocationComponent>(id).loc;
            havePlayer = true;
            break;
        }
        if (!havePlayer) return kContinue;

        // The player's location is its sprite's top-left; its feet are one body-height below, and that
        // is the footing A* should route to. Using the top-left would aim the path at a cell above the
        // player, so walkers would stop short or hang at a ledge.
        int playerCol = 0, playerRow = 0;
        const Point2D playerFeet{playerPos.x + mBodyWidth * 0.5f, playerPos.y + mPlayerHeight};
        const bool playerOnGrid = mGrid.NearestStandable(playerFeet, playerCol, playerRow);

        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<PathFollowerComponent>(id)) continue;
            if (!entities.template HasComponent<LocationComponent>(id)) continue;
            if (!entities.template HasComponent<InputComponent>(id)) continue;

            const auto& loc = entities.template GetComponent<LocationComponent>(id).loc;
            auto& input = entities.template GetComponent<InputComponent>(id);
            auto& brain = entities.template GetComponent<PathFollowerComponent>(id);

            if (brain.jumpCooldown > 0) --brain.jumpCooldown;

            // Drive the entity's key bits. Left/right steer; Space jumps. The InputSystem (which runs
            // right after this) turns these into velocity through exactly the player's movement code,
            // so the walker accelerates, falls and arcs like the player does.
            const auto setWalk = [&](float dir) {
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Left));
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::A));
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Right));
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::D));
                if (dir > 0.0f)
                    input.keydown.set(static_cast<size_t>(sf::Keyboard::Scancode::D));
                else if (dir < 0.0f)
                    input.keydown.set(static_cast<size_t>(sf::Keyboard::Scancode::A));
            };

            const float distance = static_cast<float>(loc.Distance(playerPos));
            if (distance > kSightRange || !playerOnGrid) {
                // Not hunting: forget the path and leave left/right to the spawner/AI wander behaviour
                // that already ran this frame. Writing nothing here keeps the two brains from fighting.
                // Jump is released so a press from the last hunting frame does not linger.
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Space));
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Z));
                brain.path.clear();
                brain.next = 0;
                continue;
            }

            if (brain.recomputeCooldown > 0) --brain.recomputeCooldown;
            const bool needPath = brain.path.empty() || brain.next >= brain.path.size() ||
                                  brain.recomputeCooldown == 0;
            if (needPath) {
                int fc = 0, fr = 0;
                // Snap the walker to the footing nearest its feet: its location is the sprite's
                // top-left, so its feet are one body-height below.
                const Point2D feet{loc.x + mBodyWidth * 0.5f, loc.y + mBodyHeight};
                if (mGrid.NearestStandable(feet, fc, fr))
                    brain.path = mGrid.FindGroundPath(fc, fr, playerCol, playerRow);
                (void)fc;
                (void)fr;

                // The path's first cell is the footing the walker is standing on. Steering at it
                // after a replan would point the walker back the way it came, which is the
                // forward-then-snap-back oscillation. Start at the next cell instead.
                brain.next = brain.path.size() > 1 ? 1 : brain.path.size();
                brain.recomputeCooldown = kReplanFrames;
            }

            const Point2D centre{loc.x + mBodyWidth * 0.5f, loc.y + mBodyHeight};

            if (brain.path.empty() || brain.next >= brain.path.size()) {
                // No route to the player. Either we are already on the player's footing (walk straight
                // at them), or the player is on a platform this walker's jump reach cannot cross. The
                // map is fixed, so A* has already given the best answer - re-planning cannot connect
                // these platforms. Rather than freeze, pace the reachable platform: walk, turning at
                // the lip so we never step into a gap or onto a spike. It keeps moving and looking
                // alive instead of standing stuck for the rest of the level.
                int here = 0, herer = 0;
                mGrid.NearestStandable(centre, here, herer);
                const bool sameFooting = (here == playerCol && herer == playerRow);
                if (sameFooting) {
                    setWalk(playerPos.x < loc.x ? -1.0f : 1.0f);
                } else {
                    const int ahead = here + brain.patrolDir;
                    if (!mGrid.IsStandable(ahead, herer)) brain.patrolDir = -brain.patrolDir;
                    setWalk(static_cast<float>(brain.patrolDir));
                }
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Space));
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Z));
                continue;
            }

            // Steer toward the next footing. Walk horizontally; the vertical change is handled by the
            // engine: jumping is a key press, dropping is simply walking off the edge. A standable
            // cell (c, r) is empty with solid directly under it, so a walker standing in it has its
            // feet at the BOTTOM of that cell (the top of the cell below), not at the top. Compare
            // body centre to cell centre so the direction and the "arrived" test agree.
            const auto [nc, nr] = brain.path[brain.next];
            const Point2D node = mGrid.CellToWorld(nc, nr);
            const Point2D nodeFeet{node.x + mGrid.TileSize() * 0.5f, node.y + mGrid.TileSize()};

            const float dx = nodeFeet.x - centre.x;
            const bool higher = nodeFeet.y < centre.y - 4.0f;
            const bool grounded = entities.template HasComponent<CollisionComponent>(id)
                                      ? entities.template GetComponent<CollisionComponent>(id).onGround
                                      : true;

            // Where the walker is standing now. A jump is needed only when the next cell is higher, or
            // when the cell directly ahead has no footing (a real pit). Deciding this from the actual
            // cell ahead - not from how many columns away the target node is - is what stops the
            // walker jumping every cooldown tick on flat ground, which looked like random hopping.
            int curCol = 0, curRow = 0;
            mGrid.NearestStandable(centre, curCol, curRow);
            const int facing = dx < 0.0f ? -1 : 1;

            // Jump rule: jump only to cross onto a DIFFERENT platform, and only once standing at the
            // ledge edge. Concretely: grounded, at the edge of the current cell in the direction we
            // are heading, with no footing directly ahead (a real gap or a higher ledge wall), and the
            // next path cell is not the one we are already on. This is higher OR lower - a walk-off
            // "drop" is not reliable (walking off a ledge carries momentum forward and overshoots the
            // lower platform into the pit), so the walker must jump to reach a lower platform too.
            // Walking across flat footing never has "no footing ahead", so it stops hopping in place.
            const bool pitAhead = !mGrid.IsStandable(curCol + facing, curRow);
            const float cellEdgeX = (facing > 0)
                                        ? static_cast<float>(curCol + 1) * mGrid.TileSize()
                                        : static_cast<float>(curCol) * mGrid.TileSize();
            // The exact frame to jump is decided by simulating the arc from where the walker ACTUALLY
            // is right now. If jumping this frame lands it on ANY safe footing, jump; otherwise do not.
            // It asks "does this arc land on ground I can stand on", NOT "does it hit one exact cell":
            // demanding an exact cell meant a walker, whose body is a few pixels off the cell centre the
            // plan assumed, refused to jump and froze at the lip forever. Same position -> same answer,
            // so it is deterministic, and it never accepts a jump that ends on a spike or in the void.
            // It only fires at a real gap (pit ahead), never on flat footing.
            const bool atEdge = std::abs(centre.x - cellEdgeX) < mGrid.TileSize() * 0.6f;
            // Feed the sim the walker's real forward speed so a running jump is measured as the longer
            // leap it actually is. If it is moving away from the gap it counts as zero.
            const float realVx = entities.template HasComponent<MovementComponent>(id)
                                     ? entities.template GetComponent<MovementComponent>(id).velocity.x
                                     : 0.0f;
            const float takeoffVx = (realVx * static_cast<float>(facing) > 0.0f) ? realVx : 0.0f;
            const bool arcLands = pitAhead && mGrid.JumpLandsSafelyFrom(centre, facing, takeoffVx);
            const bool needJump = grounded && brain.jumpCooldown == 0 && arcLands;

            // SAFETY: the walker must never walk itself off a ledge it cannot jump across. If there is
            // a pit directly ahead and jumping this frame would NOT reach footing, stop at the edge and
            // wait instead of continuing into the gap. This is the invariant the user cares about: a
            // zombie may stand at a ledge unable to cross, but it must never step off and die. When it
            // reaches the edge and the arc does reach (arcLands), needJump fires and it leaps instead.
            const bool wouldWalkOff = grounded && pitAhead && !arcLands && atEdge;
            if (wouldWalkOff) {
                // It cannot cross from here and must not walk into the pit. But it must also not
                // freeze here forever. After a short hold, back away from the lip - only onto real
                // footing, never toward the gap - and re-plan, so it either finds a different way
                // across or at least keeps moving instead of being stuck for the rest of the level.
                ++brain.stuckFrames;
                const int back = curCol - facing;
                const bool canBack = mGrid.IsStandable(back, curRow);
                if (canBack && brain.stuckFrames > 20) {
                    setWalk(-static_cast<float>(facing));  // retreat onto the cell behind
                    brain.stuckFrames = 0;
                    brain.path.clear();
                    brain.next = 0;
                    brain.recomputeCooldown = 6;
                } else {
                    setWalk(0.0f);  // hold at the edge rather than walk into the pit
                }
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Space));
                input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Z));
                continue;
            }
            brain.stuckFrames = 0;  // moving freely again
            (void)higher;

            if (DebugOn()) {
                static int f = 0;
                if (++f % 10 == 0) {
                    // Count every live walker so the log shows attrition: if this number collapses
                    // while the player is standing still, zombies are dying to spikes on their own.
                    int live = 0;
                    for (const Entity& e : entities)
                        if (entities.IsValid(e.GetID()) &&
                            entities.template HasComponent<PathFollowerComponent>(e.GetID()))
                            ++live;
                    std::fprintf(stderr,
                                 "[PF] id=%llu feet=%.0f,%.0f cell=%d,%d dist=%.0f path=%zu next=%zu "
                                 "tgt=%d,%d gnd=%d pit=%d edge=%d jump=%d vy=%.0f LIVE=%d\n",
                                 static_cast<unsigned long long>(id), centre.x, centre.y, curCol,
                                 curRow, distance, brain.path.size(), brain.next, nc, nr,
                                 grounded ? 1 : 0, pitAhead ? 1 : 0, atEdge ? 1 : 0,
                                 needJump ? 1 : 0,
                                 entities.template HasComponent<MovementComponent>(id)
                                     ? entities.template GetComponent<MovementComponent>(id).velocity.y
                                     : 0.0f,
                                 live);
                }
            }

            // Horizontal steering. While airborne we HOLD the direction committed at takeoff and do
            // NOT recompute it from the node. Recomputing mid-air is what made a walker that had
            // overshot the node's x turn around in the air ("shimmy backwards"), lose its forward
            // speed, and fall short into the pit: the jump arc only lands where it was tested to land
            // if the air steering matches the tested direction. On the ground we steer freely.
            if (brain.jumping) {
                setWalk(static_cast<float>(brain.jumpDir));
            } else {
                setWalk(dx < 0.0f ? -1.0f : 1.0f);
            }

            // Jump control. The InputSystem has a jump-cut: releasing jump while still rising kills
            // most of the rise (35%), which turns a full leap into a tiny hop that lands a tile short.
            // So HOLD jump for the whole ascent, and release only once the walker stops rising. The
            // takeoff is a single edge press; after that the key stays down while it climbs.
            // A jump is in progress from takeoff until the walker is grounded again (not merely until
            // it stops rising): if the jump is released at the apex the jump-cut is avoided, but more
            // importantly a mid-air second "jump" press must never fire. Only a grounded walker begins
            // one, and only a grounded walker clears the flag.
            if (brain.jumping && grounded) brain.jumping = false;
            if (needJump && grounded && !brain.jumping) {
                brain.jumping = true;                // begin the leap: press this frame
                brain.jumpDir = facing;              // HOLD this way for the whole arc, never flip
                brain.jumpCooldown = 18;             // long enough to cover a whole jump arc
            }

            input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Space));
            input.keydown.reset(static_cast<size_t>(sf::Keyboard::Scancode::Z));
            if (brain.jumping) {
                // HELD through the whole airborne arc. Because this system runs every frame before the
                // InputSystem, the bit is fresh-down each frame, so even if the InputSystem saw a
                // release for any reason it never records a jump-cut (which would shrink the rise to
                // 35% and land the walker a tile short). Cleared the frame it touches down.
                input.keydown.set(static_cast<size_t>(sf::Keyboard::Scancode::Space));
            }

            // Advance when we reach the node OR have passed it horizontally while on its row - so a
            // walker that overshoots a waypoint keeps going instead of turning back to touch it
            // exactly (that reversal was the visible back-and-forth).
            const float ddx = centre.x - nodeFeet.x;
            const float ddy = centre.y - nodeFeet.y;
            const bool reached = ddx * ddx + ddy * ddy <= kNodeReachSq;
            const bool onRow = std::abs(ddy) < mGrid.TileSize() * 0.75f;
            const bool passed = onRow && ((facing > 0 && centre.x >= nodeFeet.x) ||
                                          (facing < 0 && centre.x <= nodeFeet.x));
            if (reached || passed) ++brain.next;
        }

        return kContinue;
    }

    void SetGrid(PathGrid grid) { mGrid = std::move(grid); }

    // The walker body's size in world units, so its centre and feet can be located from its sprite
    // corner.
    void SetBodySize(float width, float height) { mBodyWidth = width; mBodyHeight = height; }

    // The player's body height, so its footing can be found the same way.
    void SetPlayerHeight(float height) { mPlayerHeight = height; }

private:
    PathGrid mGrid;
    float mBodyWidth = 64.0f;      // matches the zombie sprite width; main sets it explicitly
    float mBodyHeight = 116.0f;    // matches the zombie sprite height; main sets it explicitly
    float mPlayerHeight = 116.0f;  // matches the player sprite height; main sets it explicitly
};

}  // namespace ECSEngine
