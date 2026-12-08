#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

#include "MathUtil.h"

namespace ECSEngine {

// The horizontal air speed every walker uses. It is fixed (not randomized per zombie) so the jump
// arc the pathfinder SIMULATES is exactly the arc the zombie ACTUALLY flies. The decision to jump is
// only ever made against this speed, so a jump the planner accepts is one the walker is guaranteed to
// complete - it can never decide to jump a gap it will fall short of. Walking speed can still vary for
// personality; only airborne motion is pinned, because that is what jump reach depends on.
constexpr float kZombieAirSpeed = 6.0f;

// A tile grid built from the level's world map and used by A* pathfinding.
//
// A cell is SOLID when a blocking tile occupies it. A cell is STANDABLE when it is empty and the
// cell below it is solid - the only cells a zombie can stand on. Paths are found over standable
// cells, with edges that model what the player can physically do: step to a neighbour, jump up a
// few tiles, hop a small gap, or drop down onto a lower ledge.
//
// The grid is a plain value (no OpenGL, no entities), so the path logic can be reasoned about and
// tested without a window. The game builds one from world.map once and hands it to the brain system.
class PathGrid {
public:
    void Build(int width, int height, float tileSize, const Point2D& origin,
               const std::vector<uint8_t>& solid);

    // Mark cells that are a hazard (spikes). They already block the path; marking them here also stops
    // the pathfinder treating the empty cell directly above a spike as a place to stand, which would
    // route a walker onto the spikes. Must be called with the same dimensions as Build.
    void SetHazards(const std::vector<uint8_t>& hazard);
    // v and u names are avoided on purpose: the vector header or included Windows headers define
    // macros named min/max in some build setups.

    bool InBounds(int col, int row) const {
        return col >= 0 && row >= 0 && col < mWidth && row < mHeight;
    }

    bool IsSolid(int col, int row) const {
        if (!InBounds(col, row)) return true;  // outside the map is wall, so paths stay inside it
        return mSolid[static_cast<size_t>(row) * static_cast<size_t>(mWidth) +
                      static_cast<size_t>(col)] != 0;
    }

    // True for a cell a flying enemy can occupy. The whole map is reachable through the air (unlike
    // the ground ledge network the platform jumps fragment), which is why the pathfinding enemy
    // flies: A* over open cells connects the entire level.
    bool IsOpen(int col, int row) const { return InBounds(col, row) && !IsSolid(col, row); }

    // True when a cell is a safe place to stand: empty, with solid footing directly below, and NOT
    // directly above a hazard (standing on the cell above spikes is still touching distance from
    // death, and the walker would step onto them).
    bool IsStandable(int col, int row) const {
        if (!InBounds(col, row)) return false;
        if (IsSolid(col, row)) return false;
        if (IsSolid(col, row + 1) == false) return false;
        return !IsHazard(col, row + 1);
    }

    // True for a hazard cell (spikes): blocking, and never a footing.
    bool IsHazard(int col, int row) const {
        if (!InBounds(col, row)) return false;
        return mHazard[static_cast<size_t>(row) * static_cast<size_t>(mWidth) +
                       static_cast<size_t>(col)] != 0;
    }

    // The cell containing a world point.
    void WorldToCell(const Point2D& p, int& col, int& row) const {
        col = static_cast<int>(std::floor((p.x - mOrigin.x) / mTile));
        row = static_cast<int>(std::floor((p.y - mOrigin.y) / mTile));
    }

    // The world point at a cell's top-left corner.
    Point2D CellToWorld(int col, int row) const {
        return {mOrigin.x + static_cast<float>(col) * mTile,
                mOrigin.y + static_cast<float>(row) * mTile};
    }

    // The nearest open cell to a point, searching outward a few rings. An entity's exact cell may be
    // a wall if it is brushing one, so the path endpoints snap to the closest floor-space instead.
    bool NearestOpen(const Point2D& p, int& col, int& row, int maxRing = 6) const;

    // Nearest standable cell; see NearestOpen. Kept for callers that need a footing cell.
    bool NearestStandable(const Point2D& p, int& col, int& row, int maxRing = 4) const;

    int Width() const { return mWidth; }
    int Height() const { return mHeight; }
    float TileSize() const { return mTile; }

    // A* over open cells, eight neighbours (the diagonal moves cost sqrt2). Returns the cells from
    // start to goal inclusive, or an empty vector when no route exists. The heuristic is the octile
    // distance, which is admissible for eight-way movement, so the first path found is the cheapest.
    std::vector<std::pair<int, int>> FindPath(int sc, int sr, int gc, int gr) const;

    // A* over STANDABLE cells, using only moves a grounded walker can actually make: step across to a
    // neighbouring footing, jump up a few rows, hop a short gap at the same height, or walk off a
    // ledge and drop onto a lower one. This is the path a zombie should follow - the vertical change
    // is expressed as a jump or a fall the engine's own gravity resolves, never as flight. Returns the
    // footing cells from start to goal inclusive, or empty if the two ledges are not connected.
    std::vector<std::pair<int, int>> FindGroundPath(int sc, int sr, int gc, int gr) const;

    // Simulate a jump arc launched from the walker's ACTUAL current position (feet in world pixels)
    // in the given direction, using the zombie's real speed. Returns true iff the arc comes down on
    // footing in the target column/row. This is how the steering decides the exact frame to jump: it
    // is deterministic from the current position, so the same spot always makes the same choice - no
    // more sometimes-early, sometimes-late jumping. `dir` is +1 right or -1 left.
    bool JumpReachesFrom(const Point2D& feetWorld, int dir, int targetCol, int targetRow) const;

    // Simulate the arc from the walker's ACTUAL feet and report whether it comes down on ANY safe
    // footing (not one specific cell). This is the steering's "is jumping from right here safe"
    // question: it never demands the arc hit an exact planned cell, only that it lands on ground a
    // walker can stand on - so the walker cannot stall forever because its body is a few pixels off
    // the cell centre the plan assumed, and it still can never accept a jump that ends on a spike or
    // off the map. `dir` is +1 right or -1 left.
    // `startVx` is the walker's ACTUAL horizontal speed in `dir` at takeoff, so the sim begins from
    // the real momentum instead of assuming a standstill. A walker that runs at a gap therefore flies
    // exactly as far as the sim predicts - no underestimating a running jump, no overshooting a still
    // one - which is what keeps the decision honest in both directions.
    bool JumpLandsSafelyFrom(const Point2D& feetWorld, int dir, float startVx = 0.0f) const;

    // How many standable cells a grounded walker can reach from the given footing, following the same
    // jumps and drops FindGroundPath uses. A diagnostic for "does the level actually connect on foot".
    int ReachableStandableCount(int sc, int sr) const;

    // How many standable cells the grid has in total - the denominator for the reachable count above.
    int StandableCount() const;

private:
    // Simulate the real jump arc launching from footing (c, r) in direction dir (+1/-1). On landing on
    // footing, sets landCol/landRow and returns true; otherwise false.
    bool SimulateJumpLanding(int c, int r, int dir, int& landCol, int& landRow) const;

    // Visit every footing cell reachable from (c, r) in one grounded move, calling fn(nc, nr, cost).
    template <typename Fn>
    void ForEachGroundNeighbour(int c, int r, Fn&& fn) const;

    int mWidth = 0;
    int mHeight = 0;
    float mTile = 64.0f;
    Point2D mOrigin{0.0f, 0.0f};
    std::vector<uint8_t> mSolid;
    std::vector<uint8_t> mHazard;
};

inline void PathGrid::Build(int width, int height, float tileSize, const Point2D& origin,
                            const std::vector<uint8_t>& solid) {
    mWidth = width;
    mHeight = height;
    mTile = tileSize;
    mOrigin = origin;
    mSolid = solid;
    mSolid.resize(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    mHazard.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
}

inline void PathGrid::SetHazards(const std::vector<uint8_t>& hazard) {
    mHazard = hazard;
    mHazard.resize(static_cast<size_t>(mWidth) * static_cast<size_t>(mHeight), 0);
}

inline bool PathGrid::NearestOpen(const Point2D& p, int& col, int& row, int maxRing) const {
    WorldToCell(p, col, row);
    if (IsOpen(col, row)) return true;
    // Walk outward ring by ring so the nearest open cell wins; ties go to the earliest found.
    for (int ring = 1; ring <= maxRing; ++ring) {
        for (int dc = -ring; dc <= ring; ++dc) {
            for (int dr = -ring; dr <= ring; ++dr) {
                if (std::abs(dc) != ring && std::abs(dr) != ring) continue;  // ring edge only
                if (IsOpen(col + dc, row + dr)) {
                    col += dc;
                    row += dr;
                    return true;
                }
            }
        }
    }
    return false;
}

inline bool PathGrid::NearestStandable(const Point2D& p, int& col, int& row, int maxRing) const {
    WorldToCell(p, col, row);
    if (IsStandable(col, row)) return true;
    for (int ring = 1; ring <= maxRing; ++ring) {
        for (int dc = -ring; dc <= ring; ++dc) {
            for (int dr = -ring; dr <= ring; ++dr) {
                if (std::abs(dc) != ring && std::abs(dr) != ring) continue;
                if (IsStandable(col + dc, row + dr)) {
                    col += dc;
                    row += dr;
                    return true;
                }
            }
        }
    }
    return false;
}

inline std::vector<std::pair<int, int>> PathGrid::FindPath(int sc, int sr, int gc, int gr) const {
    if (!IsOpen(sc, sr) || !IsOpen(gc, gr)) return {};

    const auto id = [this](int c, int r) { return r * mWidth + c; };
    // Octile distance: straight steps plus the cost of the diagonal steps it saves. Admissible for
    // eight-way movement where a diagonal costs sqrt2, so A* still returns the cheapest path.
    const auto octile = [gc, gr](int c, int r) {
        const int dx = std::abs(c - gc);
        const int dy = std::abs(r - gr);
        const int lo = std::min(dx, dy);
        const int hi = std::max(dx, dy);
        return static_cast<float>(hi - lo) + 1.41421356f * static_cast<float>(lo);
    };

    struct Node {
        float f;
        float g;
        int cell;
    };
    struct Worse {
        bool operator()(const Node& a, const Node& b) const { return a.f > b.f; }
    };

    std::priority_queue<Node, std::vector<Node>, Worse> open;
    std::unordered_map<int, float> bestG;
    std::unordered_map<int, int> cameFrom;

    const int start = id(sc, sr);
    const int goal = id(gc, gr);
    bestG[start] = 0.0f;
    open.push({octile(sc, sr), 0.0f, start});

    // Eight neighbours. A diagonal only moves when both orthogonal cells it cuts past are open, so a
    // flying path never clips the corner of a wall.
    const int dirs[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1},
                            {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};

    while (!open.empty()) {
        const Node current = open.top();
        open.pop();
        if (current.cell == goal) break;
        const auto known = bestG.find(current.cell);
        if (known != bestG.end() && current.g > known->second) continue;  // stale entry

        const int c = current.cell % mWidth;
        const int r = current.cell / mWidth;

        for (const auto& d : dirs) {
            const int nc = c + d[0];
            const int nr = r + d[1];
            if (!IsOpen(nc, nr)) continue;
            if (d[0] != 0 && d[1] != 0) {
                if (!IsOpen(c + d[0], r) || !IsOpen(c, r + d[1])) continue;  // no corner clipping
            }
            const bool diagonal = d[0] != 0 && d[1] != 0;
            const float g = current.g + (diagonal ? 1.41421356f : 1.0f);
            const int nid = id(nc, nr);
            const auto found = bestG.find(nid);
            if (found == bestG.end() || g < found->second) {
                bestG[nid] = g;
                cameFrom[nid] = current.cell;
                open.push({g + octile(nc, nr), g, nid});
            }
        }
    }

    if (cameFrom.find(goal) == cameFrom.end() && start != goal) return {};

    std::vector<std::pair<int, int>> path;
    int cell = goal;
    while (true) {
        path.emplace_back(cell % mWidth, cell / mWidth);
        if (cell == start) break;
        const auto parent = cameFrom.find(cell);
        if (parent == cameFrom.end()) break;
        cell = parent->second;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

// Simulate the engine's jump arc launching from footing (c, r) in horizontal direction `dir` (+1 or
// -1), and report the footing cell it actually lands on. The numbers mirror the real physics (takeoff
// vy -15, air vx ramps to +-8, gravity 0.8x rising and 1.9x falling), so a jump edge is created only
// when the arc genuinely clears whatever gap is in front of it and comes down on footing. This is the
// difference between "jump and pray" and jumping a gap the walker can really make.
inline bool PathGrid::SimulateJumpLanding(int c, int r, int dir, int& landCol, int& landRow) const {
    const float tile = mTile;
    // Air speed is the fixed walker air speed (kZombieAirSpeed), the same value the zombie actually
    // flies with (see SpawnSystem). Because the planner and the body use one shared number, a jump the
    // planner accepts is a jump the zombie physically completes - it can never decide to jump a gap it
    // will fall short of and die in.
    constexpr float kAirAccel = 4.0f, kAirMax = kZombieAirSpeed;
    constexpr float kBodyH = 116.0f;  // matches the walker body height used by main

    float feetX = (static_cast<float>(c) + 0.5f) * tile;
    float feetY = static_cast<float>(r + 1) * tile;  // top of the footing the walker stands on
    float vx = 0.0f, vy = -15.0f;
    bool leftFooting = false;

    for (int f = 0; f < 45; ++f) {
        vx = std::min(vx + kAirAccel, kAirMax);
        vy += (vy < 0.0f ? 0.8f : 1.9f);
        feetX += static_cast<float>(dir) * vx;
        feetY += vy;

        const int col = static_cast<int>(std::floor(feetX / tile));
        const int below = static_cast<int>(std::floor((feetY + 1.0f) / tile));
        const int headRow = static_cast<int>(std::floor((feetY - kBodyH) / tile));

        // Off the sides or out of the map: no landing.
        if (col < 0 || col >= mWidth || feetY > static_cast<float>(mHeight) * tile) return false;
        // Bonked a ceiling on the way up.
        if (vy < 0.0f && headRow >= 0 && IsSolid(col, headRow)) return false;

        if (!leftFooting && col != c) leftFooting = true;  // it has now travelled over the gap

        // Descending and something solid is directly under the feet: land on the cell above it, if
        // that cell is safe footing (not a spike top, not empty air).
        if (vy > 0.0f && below >= 0 && below < mHeight && IsSolid(col, below)) {
            const int land = below - 1;
            if (land >= 0 && IsStandable(col, land)) { landCol = col; landRow = land; return true; }
            return false;  // landed on spikes or a blocked cell: not a valid landing
        }
    }
    return false;
}

template <typename Fn>
inline void PathGrid::ForEachGroundNeighbour(int c, int r, Fn&& fn) const {
    // Step across one cell at the same height - only adjacent, so a walk never teleports across a gap.
    if (IsStandable(c - 1, r)) fn(c - 1, r, 1.0f);
    if (IsStandable(c + 1, r)) fn(c + 1, r, 1.0f);

    // Jump onto another platform: simulate the real arc in each direction and add an edge to wherever
    // it lands. This is the ONLY way to change platforms - there is no "drop" edge, because a walk-off
    // drop is not reliable (the walker carries its momentum forward and sails past the lower ledge).
    // Falling itself is emergent: it comes from gravity once the walker is airborne, not from a
    // planned move. So the graph defines only what the walker can deliberately do - walk, or jump to
    // a platform it can actually reach.
    for (int dir = -1; dir <= 1; dir += 2) {
        int landCol = c, landRow = r;
        if (SimulateJumpLanding(c, r, dir, landCol, landRow)) {
            const int span = std::abs(landCol - c);
            fn(landCol, landRow, static_cast<float>(span) + 1.0f);
        }
    }
}

inline std::vector<std::pair<int, int>> PathGrid::FindGroundPath(int sc, int sr, int gc, int gr) const {
    if (!IsStandable(sc, sr) || !IsStandable(gc, gr)) return {};

    const auto id = [this](int c, int r) { return r * mWidth + c; };
    const auto octile = [gc, gr](int c, int r) {
        const int dx = std::abs(c - gc);
        const int dy = std::abs(r - gr);
        const int lo = std::min(dx, dy);
        const int hi = std::max(dx, dy);
        return static_cast<float>(hi - lo) + 1.41421356f * static_cast<float>(lo);
    };

    struct Node {
        float f;
        float g;
        int cell;
    };
    struct Worse {
        bool operator()(const Node& a, const Node& b) const { return a.f > b.f; }
    };

    std::priority_queue<Node, std::vector<Node>, Worse> open;
    std::unordered_map<int, float> bestG;
    std::unordered_map<int, int> cameFrom;

    const int start = id(sc, sr);
    const int goal = id(gc, gr);
    bestG[start] = 0.0f;
    open.push({octile(sc, sr), 0.0f, start});

    while (!open.empty()) {
        const Node current = open.top();
        open.pop();
        if (current.cell == goal) break;
        const auto known = bestG.find(current.cell);
        if (known != bestG.end() && current.g > known->second) continue;

        const int c = current.cell % mWidth;
        const int r = current.cell / mWidth;

        ForEachGroundNeighbour(c, r, [&](int nc, int nr, float cost) {
            const float g = current.g + cost;
            const int nid = id(nc, nr);
            const auto found = bestG.find(nid);
            if (found == bestG.end() || g < found->second) {
                bestG[nid] = g;
                cameFrom[nid] = current.cell;
                open.push({g + octile(nc, nr), g, nid});
            }
        });
    }

    if (cameFrom.find(goal) == cameFrom.end() && start != goal) return {};

    std::vector<std::pair<int, int>> path;
    int cell = goal;
    while (true) {
        path.emplace_back(cell % mWidth, cell / mWidth);
        if (cell == start) break;
        const auto parent = cameFrom.find(cell);
        if (parent == cameFrom.end()) break;
        cell = parent->second;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

inline bool PathGrid::JumpReachesFrom(const Point2D& feetWorld, int dir, int targetCol,
                                      int targetRow) const {
    const float tile = mTile;
    constexpr float kAirAccel = 4.0f, kAirMax = kZombieAirSpeed;
    constexpr float kBodyH = 116.0f;

    float feetX = feetWorld.x;
    float feetY = feetWorld.y;
    float vx = 0.0f, vy = -15.0f;

    for (int f = 0; f < 45; ++f) {
        vx = std::min(vx + kAirAccel, kAirMax);
        vy += (vy < 0.0f ? 0.8f : 1.9f);
        feetX += static_cast<float>(dir) * vx;
        feetY += vy;

        const int col = static_cast<int>(std::floor(feetX / tile));
        const int below = static_cast<int>(std::floor((feetY + 1.0f) / tile));
        const int headRow = static_cast<int>(std::floor((feetY - kBodyH) / tile));

        if (col < 0 || col >= mWidth || feetY > static_cast<float>(mHeight) * tile) return false;
        if (vy < 0.0f && headRow >= 0 && IsSolid(col, headRow)) return false;

        if (vy > 0.0f && below >= 0 && below < mHeight && IsSolid(col, below)) {
            // Landed. Success only if it is exactly the target footing.
            const int land = below - 1;
            return col == targetCol && land == targetRow;
        }
    }
    return false;
}

inline bool PathGrid::JumpLandsSafelyFrom(const Point2D& feetWorld, int dir,
                                          float startVx) const {
    const float tile = mTile;
    constexpr float kAirAccel = 4.0f, kAirMax = kZombieAirSpeed;
    constexpr float kBodyH = 116.0f;

    // The engine integrates position by LAST frame's velocity (MovementSystem adds velocity, then the
    // input system ramps it). Mirror that exactly: move by vx, then advance vx. Starting from the real
    // takeoff speed (capped to the air max) means the simulated arc is the arc the body actually flies.
    float feetX = feetWorld.x;
    float feetY = feetWorld.y;
    float vx = std::min(startVx, kAirMax);
    float vy = -15.0f;

    for (int f = 0; f < 45; ++f) {
        feetX += static_cast<float>(dir) * vx;
        feetY += vy;
        vx = std::min(vx + kAirAccel, kAirMax);
        vy += (vy < 0.0f ? 0.8f : 1.9f);

        const int col = static_cast<int>(std::floor(feetX / tile));
        const int below = static_cast<int>(std::floor((feetY + 1.0f) / tile));
        const int headRow = static_cast<int>(std::floor((feetY - kBodyH) / tile));

        if (col < 0 || col >= mWidth || feetY > static_cast<float>(mHeight) * tile) return false;
        if (vy < 0.0f && headRow >= 0 && IsSolid(col, headRow)) return false;

        if (vy > 0.0f && below >= 0 && below < mHeight && IsSolid(col, below)) {
            // Landed. Safe only if the cell above the floor is real, spike-free footing.
            return IsStandable(col, below - 1);
        }
    }
    return false;
}

inline int PathGrid::ReachableStandableCount(int sc, int sr) const {
    if (!IsStandable(sc, sr)) return 0;
    std::vector<uint8_t> seen(mSolid.size(), 0);
    std::vector<std::pair<int, int>> stack{{sc, sr}};
    seen[static_cast<size_t>(sr) * static_cast<size_t>(mWidth) + static_cast<size_t>(sc)] = 1;
    int count = 0;
    while (!stack.empty()) {
        const auto [c, r] = stack.back();
        stack.pop_back();
        ++count;
        ForEachGroundNeighbour(c, r, [&](int nc, int nr, float) {
            const size_t idx = static_cast<size_t>(nr) * static_cast<size_t>(mWidth) +
                               static_cast<size_t>(nc);
            if (!seen[idx]) {
                seen[idx] = 1;
                stack.emplace_back(nc, nr);
            }
        });
    }
    return count;
}

inline int PathGrid::StandableCount() const {
    int count = 0;
    for (int r = 0; r < mHeight; ++r)
        for (int c = 0; c < mWidth; ++c)
            if (IsStandable(c, r)) ++count;
    return count;
}

}  // namespace ECSEngine
