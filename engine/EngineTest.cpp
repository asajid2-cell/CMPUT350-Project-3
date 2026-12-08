// Headless checks for the pieces that need no window: the A* pathfinder over the real world.map, the
// player profiler, and the movement predictor. Exit code 0 means every check passed.

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "MovementPredictor.h"
#include "NemesisComponent.h"
#include "PathGrid.h"
#include "PlayerProfile.h"

namespace {

int gFailures = 0;
void Check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (!ok) ++gFailures;
}

// Mirrors BuildWorldGrid in platformer/main.cpp: the world map's solid symbols become grid walls.
ECSEngine::PathGrid LoadGrid(const std::string& file) {
    std::ifstream in(file);
    if (!in) {
        std::cerr << "cannot open " << file << "\n";
        std::exit(2);
    }
    std::string line;
    std::getline(in, line);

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

void TestPathGrid() {
    std::cout << "PathGrid\n";
    const ECSEngine::PathGrid grid = LoadGrid(std::string(RESOURCE_DIR) + "/world.map");
    Check(grid.Width() == 160 && grid.Height() == 14, "grid matches world.map dimensions");

    int sc = 0, sr = 0, gr = 0, grr = 0;
    const bool startOk = grid.NearestOpen({384.0f, 700.0f}, sc, sr);
    const bool goalOk = grid.NearestOpen({9500.0f, 700.0f}, gr, grr);
    Check(startOk && goalOk, "start and goal snap to open cells");

    const auto route = grid.FindPath(sc, sr, gr, grr);
    Check(!route.empty(), "A* finds a route across the map");
    if (!route.empty()) {
        Check(route.front() == std::make_pair(sc, sr), "route starts at the start cell");
        Check(route.back() == std::make_pair(gr, grr), "route ends at the goal cell");
        bool allOpen = true, allAdjacent = true;
        for (const auto& [c, r] : route)
            if (!grid.IsOpen(c, r)) allOpen = false;
        for (size_t k = 1; k < route.size(); ++k) {
            const int dc = std::abs(route[k].first - route[k - 1].first);
            const int dr = std::abs(route[k].second - route[k - 1].second);
            if (dc > 1 || dr > 1 || (dc == 0 && dr == 0)) allAdjacent = false;
        }
        Check(allOpen, "every route cell is open floor-space");
        Check(allAdjacent, "every route step is a single-cell move");
    }

    int cc = 4, rr = 13;
    while (rr > 0 && !grid.IsSolid(cc, rr)) --rr;
    Check(grid.FindPath(sc, sr, cc, rr).empty(), "no route to a solid goal cell");
}

void TestProfiler() {
    std::cout << "PlayerProfile\n";
    // A jumpy, dashing, long-range player.
    ECSEngine::PlayerProfile jumper;
    for (int f = 0; f < 300; ++f)  // 10 s at 30 fps
        jumper.ObserveFrame(1.0f / 30.0f, f % 15 == 0, f % 30 == 0, f % 2 == 0, 500.0f,
                            static_cast<float>(f) * 6.0f);
    const auto jt = jumper.Read();
    Check(jt.jumpiness > 0.5f, "a frequently jumping player reads as jumpy");
    Check(jt.dashiness > 0.5f, "a frequently dashing player reads as dashy");
    Check(jt.standoff > 0.5f, "keeping distance reads as a high standoff");
    Check(jt.airTime > 0.3f, "spending half the frames rising reads as high air time");

    // A grounded, close-range camper who barely moves.
    ECSEngine::PlayerProfile camper;
    for (int f = 0; f < 300; ++f)
        camper.ObserveFrame(1.0f / 30.0f, false, false, false, 120.0f, 100.0f);
    const auto ct = camper.Read();
    Check(ct.jumpiness < 0.05f && ct.dashiness < 0.05f, "a still player reads as not jumpy or dashy");
    Check(ct.standoff < 0.35f, "fighting up close reads as a low standoff");
    Check(ct.mobility < 0.05f, "standing still reads as low mobility");
}

void TestPredictor() {
    std::cout << "MovementPredictor\n";

    // A player running steadily to the right: the guess should lead to the right of where they are.
    ECSEngine::MovementPredictor rightRun;
    for (int f = 0; f <= 30; ++f) rightRun.Observe({static_cast<float>(f) * 10.0f, 0.0f});
    const auto rightGuess = rightRun.Predict(4.0f);
    Check(rightGuess.x > 300.0f, "a steady right run is predicted ahead to the right");
    Check(rightRun.Confidence() > 0.9f, "a perfectly straight run is high confidence");

    // A juking player who reverses direction: the predictor must trust them LESS than a straight
    // runner, so the boss's lead is weaker. The absolute number depends on how the window happens to
    // line up, so the property tested is the comparison, which is the real design intent.
    ECSEngine::MovementPredictor juke;
    for (int f = 0; f <= 15; ++f) juke.Observe({static_cast<float>(f) * 10.0f, 0.0f});   // run right
    for (int f = 15; f >= 0; --f) juke.Observe({static_cast<float>(f) * 10.0f, 0.0f});   // reverse
    Check(juke.Confidence() < rightRun.Confidence() - 0.2f,
          "a reversal is trusted less than a straight run (weak lead)");

    // A standing player has no trend to extrapolate.
    ECSEngine::MovementPredictor still;
    for (int f = 0; f <= 20; ++f) still.Observe({50.0f, 50.0f});
    const auto stillGuess = still.Predict(4.0f);
    Check(std::abs(stillGuess.x - 50.0f) < 0.001f && std::abs(stillGuess.y - 50.0f) < 0.001f,
          "a still player is predicted where they stand");
}

void TestFavouredAttack() {
    std::cout << "NemesisComponent\n";
    using T = ECSEngine::PlayerProfile::Tendencies;

    // A player who spends the level in the air gets the anti-air ground slam (0).
    T airy{0.0f, 0.0f, 0.8f, 0.0f, 0.5f};
    Check(ECSEngine::ChooseFavouredAttack(airy) == 0, "an airy player draws the ground slam");

    // A jumpy player, even without much air time, still reads as a jumper.
    T jumpy{0.7f, 0.0f, 0.0f, 0.0f, 0.5f};
    Check(ECSEngine::ChooseFavouredAttack(jumpy) == 0, "a jumpy player draws the ground slam");

    // A camper who keeps their distance gets the lunge (1).
    T camper{0.0f, 0.0f, 0.0f, 0.8f, 0.5f};
    Check(ECSEngine::ChooseFavouredAttack(camper) == 1, "a distant camper draws the lunge");

    // A player who barely moves gets the lunge even with no distance, from low mobility.
    T rooted{0.0f, 0.0f, 0.0f, 0.0f, 0.1f};
    Check(ECSEngine::ChooseFavouredAttack(rooted) == 1, "a rooted player draws the lunge");

    // A player who runs flat out in the open gets the predictive volley (2).
    T runner{0.1f, 0.1f, 0.1f, 0.1f, 0.9f};
    Check(ECSEngine::ChooseFavouredAttack(runner) == 2, "a straight runner draws the volley");
}

}  // namespace

int main() {
    TestPathGrid();
    TestProfiler();
    TestPredictor();
    TestFavouredAttack();
    std::cout << (gFailures == 0 ? "ALL CHECKS PASSED\n" : "CHECKS FAILED\n");
    return gFailures == 0 ? 0 : 1;
}
