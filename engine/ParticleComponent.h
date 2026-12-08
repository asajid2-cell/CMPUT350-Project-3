#pragma once

#include <vector>

#include "SpriteManager.h"

namespace ECSEngine {

// One short-lived decoration: a chip of debris, a spark, a puff of dust.
//
// Nothing about how it moves lives here. A particle carries the ordinary Location, Movement and
// Gravity components, so MovementSystem and GravitySystem already drive it -- this only records how
// long it has left and how big it started, so the particle system can shrink it as it ages.
struct ParticleComponent {
    int framesLeft = 0;   // the entity is removed when this reaches zero
    int totalFrames = 1;  // life at birth, so the current shrink is a fraction of it
    float baseWidth = 0;  // sprite size at birth, in world units
    float baseHeight = 0;
};

// The sprite ids every effect at this point is built from. They are solid-colour blocks generated
// into the atlas at start-up (SpriteManager::RegisterBlock), so a splatter needs no art file: a
// particle is one of these blocks picking a random colour from its list.
//
// Held on a single entity in the scene rather than as a global, so the collision system finds it the
// same way it finds the score and lives holders.
struct ParticleStylesComponent {
    std::vector<SpriteID> blood;  // a zombie dying, the player taking a hit
    std::vector<SpriteID> spark;  // a bullet striking a wall
    std::vector<SpriteID> dust;   // the player landing
    int layer = 4;                // draw layer; set by the game to its actor layer
};

}  // namespace ECSEngine
