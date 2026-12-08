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

    // Kept for callers that want the "standing on something" notion; unused by flying paths.
    bool IsStandable(int col, int row) const {
        if (!InBounds(col, row)) return false;
        return !IsSolid(col, row) && IsSolid(col, row + 1);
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

private:
    int mWidth = 0;
    int mHeight = 0;
    float mTile = 64.0f;
    Point2D mOrigin{0.0f, 0.0f};
    std::vector<uint8_t> mSolid;
};

inline void PathGrid::Build(int width, int height, float tileSize, const Point2D& origin,
                            const std::vector<uint8_t>& solid) {
    mWidth = width;
    mHeight = height;
    mTile = tileSize;
    mOrigin = origin;
    mSolid = solid;
    mSolid.resize(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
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

}  // namespace ECSEngine
