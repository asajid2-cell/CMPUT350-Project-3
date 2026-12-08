// Headless check of the A* pathfinder over the real world.map. The engine library is always linked
// by this target, so this is where the path logic can be exercised without opening a window.
//
// It loads the same tile geometry the game loads, builds the PathGrid, and asserts that a route
// exists from near the player's start to the exit, that the route stays on standable cells, and
// that a walled-off goal yields no route. Exit code 0 means every check passed.

#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "PathGrid.h"

namespace {

// Mirrors BuildWorldGrid in platformer/main.cpp: the world map's solid symbols become grid walls.
ECSEngine::PathGrid LoadGrid(const std::string& file) {
    std::ifstream in(file);
    if (!in) {
        std::cerr << "cannot open " << file << "\n";
        std::exit(2);
    }
    std::string line;
    std::getline(in, line);  // version

    std::unordered_map<char, bool> solid;
    std::getline(in, line);
    while (line.substr(0, 3) != "map") {
        std::stringstream row{line};
        std::string sym;
        std::getline(row, sym, ' ');
        if (!sym.empty()) solid[sym[0]] = (sym[0] != 'F' && sym[0] != 'E' && sym[0] != 'S');
        std::getline(in, line);
    }

    std::array<float, 6> pts = {};
    std::stringstream header{line};
    std::string word;
    size_t i = 0;
    while (header >> word) {
        try {
            pts[i++] = std::stof(word);
        } catch (...) {
        }
    }
    const ECSEngine::Point2D origin{pts[0], pts[1]};
    const float tile = pts[2];
    const int cols = static_cast<int>(pts[4]);
    const int rows = static_cast<int>(pts[5]);

    std::vector<uint8_t> cells(static_cast<size_t>(cols) * static_cast<size_t>(rows), 0);
    for (int r = 0; r < rows; ++r) {
        std::getline(in, line);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        for (int c = 0; c < cols && c < static_cast<int>(line.size()); ++c) {
            const char s = line[static_cast<size_t>(c)];
            const auto found = solid.find(s);
            if (found != solid.end() && found->second)
                cells[static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)] = 1;
        }
    }

    ECSEngine::PathGrid grid;
    grid.Build(cols, rows, tile, origin, cells);
    return grid;
}

}  // namespace

int main() {
    const std::string path = std::string(RESOURCE_DIR) + "/world.map";
    const ECSEngine::PathGrid grid = LoadGrid(path);
    std::cout << "grid " << grid.Width() << "x" << grid.Height() << " tile " << grid.TileSize() << "\n";

    // Player start (kPlayerStartX = 384) and the exit at the far right, both snapped to the nearest
    // open cell. The hunter flies, so both are looked up on the open-air grid.
    int sc = 0, sr = 0, gr = 0, grr = 0;
    const bool startOk = grid.NearestOpen({384.0f, 700.0f}, sc, sr);
    const bool goalOk = grid.NearestOpen({9500.0f, 700.0f}, gr, grr);
    std::cout << "start (" << sc << "," << sr << ") ok=" << startOk << "  goal (" << gr << ","
              << grr << ") ok=" << goalOk << "\n";

    int failures = 0;
    if (!startOk || !goalOk) {
        std::cerr << "FAIL: could not find an open cell for start or goal\n";
        ++failures;
    } else {
        const auto route = grid.FindPath(sc, sr, gr, grr);
        std::cout << "route length " << route.size() << " cells\n";

        if (route.empty()) {
            std::cerr << "FAIL: no path from start to exit\n";
            ++failures;
        } else {
            if (route.front() != std::make_pair(sc, sr) || route.back() != std::make_pair(gr, grr)) {
                std::cerr << "FAIL: route does not run start -> goal\n";
                ++failures;
            }
            // Every cell on the route must be open floor-space the hunter can occupy.
            for (const auto& [c, r] : route) {
                if (!grid.IsOpen(c, r)) {
                    std::cerr << "FAIL: route cell " << c << "," << r << " is solid\n";
                    ++failures;
                    break;
                }
            }
            // Consecutive cells must be one step apart (the route is a real walk of the graph).
            for (size_t k = 1; k < route.size(); ++k) {
                const int dc = std::abs(route[k].first - route[k - 1].first);
                const int dr = std::abs(route[k].second - route[k - 1].second);
                if (dc > 1 || dr > 1 || (dc == 0 && dr == 0)) {
                    std::cerr << "FAIL: route jumps between cells at step " << k << "\n";
                    ++failures;
                    break;
                }
            }
            std::cout << "first hops:";
            for (size_t k = 0; k < route.size() && k < 8; ++k)
                std::cout << " (" << route[k].first << "," << route[k].second << ")";
            std::cout << "\n";
        }
    }

    // A goal inside a wall can never be open, so the path must be empty: proves FindPath refuses a
    // solid target instead of returning a nonsense route.
    int cc = 4, rr = 13;  // bottom spike row in world.map: solid
    while (rr > 0 && !grid.IsSolid(cc, rr)) --rr;
    if (grid.IsSolid(cc, rr)) {
        const auto none = grid.FindPath(sc, sr, cc, rr);
        std::cout << "walled-goal route length " << none.size() << " (expect 0)\n";
        if (!none.empty()) {
            std::cerr << "FAIL: expected no route to a solid goal cell\n";
            ++failures;
        }
    }

    std::cout << (failures == 0 ? "ALL CHECKS PASSED\n" : "CHECKS FAILED\n");
    return failures == 0 ? 0 : 1;
}
