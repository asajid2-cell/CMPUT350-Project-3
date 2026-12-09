#pragma once

#include <string>

#include "MovementPredictor.h"
#include "PlayerProfile.h"

namespace ECSEngine {

// The attack the boss favours, chosen from how the player played the level:
//   0 = ground slam (punishes a player who spends time in the air or jumps a lot)
//   1 = lunge      (punishes a camper, or a player who barely moves)
//   2 = volley     (punishes a player who runs in straight lines, uses the prediction)
// A free function, not a member, so the rule is unit-testable without a window. The brain calls it on
// the fight's first frame and the HUD reads the result.
inline int ChooseFavouredAttack(const PlayerProfile::Tendencies& t) {
    if (t.airTime > 0.4f || t.jumpiness > 0.5f) return 0;
    if (t.standoff > 0.6f || t.mobility < 0.25f) return 1;
    return 2;
}

// The nemesis: one named boss that reads how you played the level and fights in a style built around
// it. This component is the boss's memory and its state machine, kept as plain data so the brain
// system can drive it and the HUD can read it.
struct NemesisComponent {
    // Where the fight is. Windup telegraphs, Fire commits, Recover is the punish window the player
    // gets for reading the telegraph. The player breaking their habits forces re-planning, which is
    // what makes the fight feel like it is reacting.
    enum class Phase { Stalk, Windup, Fire, Recover };
    Phase phase = Phase::Stalk;
    int phaseTimer = 0;  // frames left in the current phase
    int nextAttack = 0;  // attack chosen for the next windup

    // The boss's own health and how many times it has landed a hit on the player. Each landed hit
    // makes it bolder (enrage), which is the in-fight escalation: it beats you, it gets stronger.
    // Sized for the gun ladder: the pellet gun (4 a round) takes a long, tense fight, while the
    // assault rifle (12 a round, fired twice per click) cuts it down fast - an earned shortcut, not
    // a one-shot. At a hundred the rifle killed in under a second, which is why this is eight times
    // bigger.
    int health = 800;
    int maxHealth = 800;
    int hitsLanded = 0;
    bool enraged = false;

    // The profile read at the start of the arena - "how you fight" - and the live predictor used to
    // lead its aim. Storing the numbers here is the memory: the fight is shaped by the level you
    // just played.
    PlayerProfile::Tendencies tendencies{0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    MovementPredictor predictor;

    // Repetition counter for the mid-fight adaptation: it learns which way you keep dodging and
    // starts leading there. Resets when you change it up, so breaking the pattern works.
    int sameDodgeStreak = 0;
    float lastDodgeDir = 0.0f;   // -1 left, +1 right, 0 none
    float lastPlayerX = 0.0f;    // previous frame's player x, to derive the dodge direction

    // The boss's display name, set once. Kept here so the HUD and any taunts can use it.
    std::string name = "the Rival";

    // The sprite its shots are drawn with. The arena sets it once at build time; a shot with no
    // sprite would still collide and still hurt, but would be invisible, which makes the fight
    // unreadable.
    std::size_t shotSprite = 0;

    // The attack the boss currently favours, chosen from the profile. -1 = none yet.
    //   0 = ground slam (punishes air)
    //   1 = lunge      (punishes standing still / camping)
    //   2 = volley     (punishes running straight, uses prediction)
    int favouredAttack = -1;

    // Frames left before the phase machine will pick another attack; keeps it from spamming.
    int attackCooldown = 0;

    // Set by the arena's rules once the fight is decided, so the end card can show the outcome. The
    // arena pops itself and pushes the card a moment later.
    bool fightOver = false;
    bool won = false;
};

}  // namespace ECSEngine
