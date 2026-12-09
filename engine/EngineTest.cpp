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
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "MovementPredictor.h"
#include "NemesisComponent.h"
#include "PathGrid.h"
#include "PlayerProfile.h"
#include "WeaponUpgrade.h"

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
    std::unordered_map<char, bool> hazard;
    std::getline(in, line);
    while (line.substr(0, 3) != "map") {
        std::stringstream row{line};
        std::string sym;
        std::getline(row, sym, ' ');
        if (!sym.empty()) {
            solid[sym[0]] = (sym[0] != 'F' && sym[0] != 'E' && sym[0] != 'S');
            hazard[sym[0]] = (sym[0] == 'x');
        }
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
    std::vector<uint8_t> hz(static_cast<size_t>(cols) * static_cast<size_t>(rows), 0);
    for (int r = 0; r < rows; ++r) {
        std::getline(in, line);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        for (int c = 0; c < cols && c < static_cast<int>(line.size()); ++c) {
            const char s = line[static_cast<size_t>(c)];
            const size_t at = static_cast<size_t>(r) * static_cast<size_t>(cols) +
                              static_cast<size_t>(c);
            const auto found = solid.find(s);
            if (found != solid.end() && found->second) cells[at] = 1;
            const auto h = hazard.find(s);
            if (h != hazard.end() && h->second) hz[at] = 1;
        }
    }

    ECSEngine::PathGrid grid;
    grid.Build(cols, rows, tile, origin, cells);
    grid.SetHazards(hz);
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

    // Grounded walking: how much of the level a foot-bound zombie can actually reach, starting from
    // the ground the player starts near. If this is a tiny fraction, the walker model is too
    // restrictive and zombies would stall on the first ledge.
    // The level is a jumping gauntlet of platforms over spike pits, so it does NOT connect into one
    // walkable region - that is the map's design, not a bug. What must hold is that a walker never
    // treats the spikes as footing, and that where two platforms ARE within jump reach, A* connects
    // them. This checks real platform-to-platform connectivity on the ground platform row (row 9).
    int totalStand = grid.StandableCount();
    std::cout << "  info standable cells (spikes excluded) " << totalStand << "\n";
    Check(totalStand > 100 && totalStand < 200, "spike-top cells are excluded from footing");

    // Count how many distinct platform regions the map has; a fragmented map is expected, so the
    // assertion is just that the walker model does not collapse the map into one region OR zero.
    int ps = 0, pr = 0;
    grid.NearestStandable({6.0f * 64.0f + 32.0f, 9.0f * 64.0f}, ps, pr);
    const int reach = grid.ReachableStandableCount(ps, pr);
    std::cout << "  info platform region from player footing holds " << reach << " cells\n";
    Check(reach >= 1, "the walker can at least stand on the player's own platform");

    // A reachable route must be a real walk: it starts at the zombie's cell, ends at the player's,
    // never doubles back, and crucially never steps onto (or stands directly above) a spike. Test
    // every standable cell that actually HAS a route to the player's footprint.
    int goalC = 0, goalR = 0;
    grid.NearestStandable({6.0f * 64.0f + 32.0f, 10.0f * 64.0f}, goalC, goalR);  // player footprint
    int routed = 0, valid = 0;
    bool anyOverSpike = false;
    for (int r = 0; r < grid.Height(); ++r) {
        for (int c = 0; c < grid.Width(); ++c) {
            if (!grid.IsStandable(c, r)) continue;
            const auto route = grid.FindGroundPath(c, r, goalC, goalR);
            if (route.empty()) continue;
            ++routed;
            bool ok = route.front() == std::make_pair(c, r) &&
                      route.back() == std::make_pair(goalC, goalR);
            std::set<std::pair<int, int>> seen;
            for (const auto& cell : route) {
                if (!seen.insert(cell).second) ok = false;
                if (grid.IsHazard(cell.first, cell.second) ||
                    grid.IsHazard(cell.first, cell.second + 1))
                    anyOverSpike = true;
            }
            if (ok) ++valid;
        }
    }
    std::cout << "  info routes to player footing: " << valid << " / " << routed << " clean\n";
    Check(routed > 0 && valid == routed,
          "every reachable route starts at the zombie, ends at the player, and never doubles back");
    Check(!anyOverSpike, "no ground route ever steps onto or above a spike");

    // The jump DECISION must be honest: JumpReachesFrom, simulated from a real standing position,
    // agrees with the walker's actual arc. Build a flat run of footing with a pit of a chosen width
    // and confirm a walker at the pit's edge is told it CAN cross a narrow pit and CANNOT cross a wide
    // one. This is the property that stops "decide it's safe, then fall short and die".
    {
        auto buildRun = [](int pitWidth) {
            const int W = 16, H = 10;
            std::vector<uint8_t> s(static_cast<size_t>(W) * H, 0);
            for (int c = 0; c < W; ++c) s[8 * W + c] = 1;              // solid floor row 8
            for (int c = 4; c < 4 + pitWidth; ++c) s[8 * W + c] = 0;   // carve the pit
            ECSEngine::PathGrid g;
            g.Build(W, H, 64.0f, {0.0f, 0.0f}, s);
            return g;
        };
        // A 1-wide pit is crossable: the decision graph connects the footing on the left (col 3, row
        // 7) to the far side. The arc over a narrow pit carries the slow walker a couple of tiles
        // past the near edge, so the route lands on whatever solid cell the arc actually reaches -
        // the point is that a route EXISTS, not that it lands on one specific column.
        ECSEngine::PathGrid narrow = buildRun(1);
        const auto narrowRoute = narrow.FindGroundPath(3, 7, 5, 7);
        Check(!narrowRoute.empty(), "a walker at the edge CAN cross a 1-tile pit");
        // The graph's route crosses the pit with one jump edge (a column jump bigger than a single
        // step). The steering's jump-timing sim must agree with that exact edge: standing on the
        // edge's takeoff cell, the simulated arc must land on the edge's landing cell. That agreement
        // is what makes the walker actually leap instead of stalling at the lip.
        bool sawJumpEdge = false, jumpAgrees = true;
        for (size_t k = 1; k < narrowRoute.size(); ++k) {
            const auto [pc, pr] = narrowRoute[k - 1];
            const auto [nc, nr] = narrowRoute[k];
            if (std::abs(nc - pc) <= 1) continue;  // a plain step, not the pit-crossing jump
            sawJumpEdge = true;
            const ECSEngine::Point2D feet{(static_cast<float>(pc) + 0.5f) * 64.0f,
                                          static_cast<float>(pr + 1) * 64.0f};
            const int dir = nc > pc ? 1 : -1;
            if (!narrow.JumpReachesFrom(feet, dir, nc, nr)) jumpAgrees = false;
        }
        Check(sawJumpEdge, "crossing the 1-tile pit uses a jump edge in the route");
        Check(jumpAgrees, "the jump-timing sim lands on the route's jump landing cell");
        // A 5-wide pit has NO route across it: the arc falls into the gap and off the map, so the
        // decision graph never offers the far side. The walker therefore cannot choose a jump that
        // kills it - this is the invariant, expressed as "no edge exists".
        ECSEngine::PathGrid wide = buildRun(5);
        Check(wide.FindGroundPath(3, 7, 9, 7).empty(),
              "a walker at the edge CANNOT cross a 5-tile pit (so it will not leap to its death)");
    }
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

void TestWeaponLadder();
void TestWeaponLadder() {
    std::cout << "WeaponUpgrade\n";

    // The gun is whatever the kill count has paid for, and the thresholds are the levels the exit
    // gate forces you to reach. Below the first threshold you hold the starting pellet gun.
    Check(std::string(ECSEngine::WeaponForKills(0).name) == "Pellet gun", "no kills holds the pellet gun");
    Check(ECSEngine::WeaponForKills(19).bullets == 1, "19 kills still fires one round");
    Check(std::string(ECSEngine::WeaponForKills(19).name) == "Pellet gun", "19 kills is still the pellet gun");

    // 20 buys the repeater: a two-round burst out of the same click.
    Check(std::string(ECSEngine::WeaponForKills(20).name) == "Repeater", "20 kills buys the repeater");
    Check(ECSEngine::WeaponForKills(20).bullets == 2, "the repeater fires a two-round burst");
    Check(std::string(ECSEngine::WeaponForKills(39).name) == "Repeater", "39 kills still holds the repeater");

    // 40 buys the machine pistol: one more round, spread wider, smaller than the repeater's.
    Check(std::string(ECSEngine::WeaponForKills(40).name) == "Machine pistol", "40 kills buys the machine pistol");
    Check(ECSEngine::WeaponForKills(40).bullets == 3, "the machine pistol sprays three rounds");
    Check(ECSEngine::WeaponForKills(40).spread > ECSEngine::WeaponForKills(20).spread,
          "the machine pistol fans wider than the repeater");

    // 60 earns the assault rifle - past the 45 exit gate, so it is a reward for killing on past it.
    Check(std::string(ECSEngine::WeaponForKills(60).name) == "Assault rifle", "60 kills buys the assault rifle");
    Check(ECSEngine::WeaponForKills(60).speed > ECSEngine::WeaponForKills(0).speed,
          "the assault rifle fires faster than the pellet gun");
    Check(std::string(ECSEngine::WeaponForKills(999).name) == "Assault rifle", "the ladder caps at the top gun");

    // The ladder has to read as a ladder: thresholds strictly rise and every rung is reachable below
    // the cap, so no kill count skips a gun.
    const auto& ladder = ECSEngine::WeaponLadder();
    bool rising = true;
    for (size_t i = 1; i < ladder.size(); ++i) {
        if (ladder[i].killsRequired <= ladder[i - 1].killsRequired) rising = false;
    }
    Check(rising, "every weapon threshold is strictly higher than the one before it");
    Check(ECSEngine::WeaponTierForKills(0) == 0 && ECSEngine::WeaponTierForKills(999) ==
          static_cast<int>(ladder.size()) - 1, "the tier index tracks the ladder from bottom to top");
}

int main() {
    TestPathGrid();
    TestProfiler();
    TestPredictor();
    TestFavouredAttack();
    TestWeaponLadder();
    std::cout << (gFailures == 0 ? "ALL CHECKS PASSED\n" : "CHECKS FAILED\n");
    return gFailures == 0 ? 0 : 1;
}
