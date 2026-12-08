#pragma once

#include <cmath>

namespace ECSEngine {

// A plain tally of how the player has been playing. It holds no game types and no OpenGL, so the
// nemesis brain can read it and the numbers can be unit-tested by feeding it samples directly.
//
// The counts are intent, not raw physics: the caller tells the profiler "the player jumped this
// frame", "the player dashed", "the player is this far from the enemy", and the profiler folds them
// into rates and a few derived tendencies. Everything here is a running average, so it reflects the
// whole run rather than the last second.
struct PlayerProfile {
    // Totals, so a rate can be read at any point in the run.
    float seconds = 0.0f;      // time observed, in seconds
    int jumps = 0;             // jump presses
    int dashes = 0;            // dash presses
    int updrafts = 0;          // frames spent rising - a proxy for time spent airborne
    float distanceSum = 0.0f;  // summed separation from the enemy, for an average
    int distanceSamples = 0;

    // The size of the region the player actually moves in. A tight spread means a camper; a wide one
    // means a mover. Both are world units.
    float minX = 1e30f, maxX = -1e30f;

    // --- the inputs the profiler accepts, called once per frame by the game ---
    void ObserveFrame(float dt, bool jumpedThisFrame, bool dashedThisFrame, bool rising,
                      float distanceToEnemy, float playerX) {
        seconds += dt;
        if (jumpedThisFrame) ++jumps;
        if (dashedThisFrame) ++dashes;
        if (rising) ++updrafts;
        if (distanceToEnemy >= 0.0f) {
            distanceSum += distanceToEnemy;
            ++distanceSamples;
        }
        if (playerX < minX) minX = playerX;
        if (playerX > maxX) maxX = playerX;
    }

    // --- derived tendencies, each in 0..1, that the nemesis reads to shape its fight ---

    // Jumps per second, scaled so ~2/s reads as 1.0 (a very jumpy player).
    float Jumpiness() const { return Clamp01(Rate(jumps, 2.0f)); }

    // Dashes per second, scaled so ~1/s reads as 1.0.
    float Dashiness() const { return Clamp01(Rate(dashes, 1.0f)); }

    // How much of the time the player is airborne, 0..1.
    float AirTime() const {
        if (seconds <= 0.0f) return 0.0f;
        return Clamp01(static_cast<float>(updrafts) / (seconds * 30.0f));
    }

    // Average separation from the enemy, normalised so ~600 units reads as 1.0. High = a player who
    // keeps their distance (a camper/kiter); low = a brawler who gets in close.
    float Standoff() const {
        if (distanceSamples == 0) return 0.5f;
        return Clamp01((distanceSum / static_cast<float>(distanceSamples)) / 600.0f);
    }

    // How wide a strip the player roams, normalised so ~1200 units reads as 1.0. High = mover,
    // low = camper.
    float Mobility() const {
        if (maxX < minX) return 0.0f;
        return Clamp01((maxX - minX) / 1200.0f);
    }

    // This is the number the nemesis leads with: one blended read of "how does this player fight".
    // It is deliberately a small, legible set rather than a black box, so it can be explained and
    // tuned.
    struct Tendencies {
        float jumpiness;
        float dashiness;
        float airTime;
        float standoff;
        float mobility;
    };
    Tendencies Read() const {
        return {Jumpiness(), Dashiness(), AirTime(), Standoff(), Mobility()};
    }

private:
    static float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    float Rate(int count, float perSecondForFull) const {
        if (seconds <= 0.0f) return 0.0f;
        return (static_cast<float>(count) / seconds) / perSecondForFull;
    }
};

}  // namespace ECSEngine
