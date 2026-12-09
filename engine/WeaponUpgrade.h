#pragma once

#include <array>

namespace ECSEngine {

// The player's gun, bought with kills. Kills are the run's currency: crossing the level only meets
// about sixty zombies, and the exit needs forty-five, so the thresholds below fall where the player
// is actually forced to engage. The gun improves at 20, 40 and 60 kills: forty-five is enough to
// reach the exit and open the boss fight, but pushing on to sixty earns the assault rifle first, so
// the boss is fought with the good gun only by a player who kept killing after the gate opened.
//
// Every tier fires on the same mouse click (InputSystem::HandleClick); a tier only changes how many
// rounds leave the barrel, how fast they fly, and how wide they fan. Bullets are one-hit-kill in this
// engine, so "less damage" is expressed as a wider spread and smaller rounds rather than hit points.
struct WeaponSpec {
    const char* name;
    int killsRequired;  // kills needed to hold this gun
    int bullets;        // rounds fired per click (one volley)
    float speed;        // world units per frame
    float spread;       // total fan width in degrees; 0 fires every round straight ahead
    float bulletSize;   // world size of each round, square
    int damage;         // health a single round takes off the boss
};

// The ladder, cheapest first. A click on the starting pellet gun is one round; the repeater throws a
// two-round burst; the machine pistol sprays three light rounds in a wide fan; the assault rifle is
// the reward for reaching the exit, firing fast, tight and hard. Damage rises with the tier, so the
// gun you earned on the way to the arena is the gun that actually hurts the boss there.
inline const std::array<WeaponSpec, 4>& WeaponLadder() {
    static const std::array<WeaponSpec, 4> ladder{{
        {"Pellet gun", 0, 1, 30.0f, 0.0f, 5.0f, 4},
        {"Repeater", 20, 2, 31.0f, 5.0f, 5.0f, 6},
        {"Machine pistol", 40, 3, 34.0f, 16.0f, 4.0f, 5},
        {"Assault rifle", 60, 2, 42.0f, 2.0f, 6.0f, 12},
    }};
    return ladder;
}

// The best gun the kill count has paid for. Read every fire, so an upgrade takes effect on the very
// next shot without any component to keep in sync.
inline const WeaponSpec& WeaponForKills(int kills) {
    const auto& ladder = WeaponLadder();
    const WeaponSpec* best = &ladder.front();
    for (const WeaponSpec& spec : ladder) {
        if (kills >= spec.killsRequired) best = &spec;
    }
    return *best;
}

// Index of the same gun, for anything that wants to show or compare the tier.
inline int WeaponTierForKills(int kills) {
    const auto& ladder = WeaponLadder();
    int tier = 0;
    for (int i = 0; i < static_cast<int>(ladder.size()); ++i) {
        if (kills >= ladder[i].killsRequired) tier = i;
    }
    return tier;
}

}  // namespace ECSEngine
