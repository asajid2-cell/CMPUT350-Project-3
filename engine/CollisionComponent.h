#pragma once

#include <bitset>
#include <cstdint>
#include <unordered_map>

#include "MathUtil.h"
#include <SFML/Graphics/Sprite.hpp>
#include <SFML/Graphics/Texture.hpp>

namespace ECSEngine {

// A collider and the contacts it had last frame.
//
// The box is stored relative to the entity's LocationComponent, so the world box is the box plus
// the location. The four side flags are written by CollisionSystem during a resolve and read by the
// systems that run earlier in the next frame (input, gravity), which is why they describe the
// previous frame rather than the current one.
struct CollisionComponent {
    // Zero-initialised by default: the flags are bitfields with no implicit initialiser, so a plain
    // `CollisionComponent c;` would leave staticEntity (and every contact flag) indeterminate. That
    // is how a spawned bullet could read as a static tile and be skipped by the dynamic passes.
    uint8_t staticEntity : 1 = 0;  // 1 = never moves; other colliders are resolved against it
    uint8_t doesDamage : 1 = 0;    // 1 = a projectile that means harm (the nemesis's shots)
    uint8_t hostile : 1 = 0;       // 1 = a BULLET that damages the player (not the player's own)
    uint8_t hazard : 1 = 0;        // 1 = anything that touches it dies (spikes)
    uint8_t onGround : 1 = 0;      // touched a top face last frame
    uint8_t onCeiling : 1 = 0;     // touched a bottom face last frame
    uint8_t onLeftWall : 1 = 0;    // touched a wall on the left last frame
    uint8_t onRightWall : 1 = 0;   // touched a wall on the right last frame
    Rect collisionBox;         // local box, relative to the entity location
    Rect previousCollisionBox; // world box recorded at the start of the frame
    int damage = 0;            // for a BULLET: health it takes off the boss, set from the gun's tier

    enum CollisionTag { // including a collisionTag because we have different rules of collision resolution between these tags
        PLAYER,
        ZOMBIE,
        BULLET,
        FLAG,       // an optional pickup; touching it collects it
        EXIT,       // the level's goal marker; the run rules read its position
        CHECKPOINT,  // a respawn point; touching it moves the player's respawn there
        BOSS,       // the nemesis: takes bullet damage and hits the player, but is not culled
        UNSPECIFIED,
    };

    CollisionTag mTag{CollisionTag::UNSPECIFIED};
};

struct Bullet {};

}  // namespace ECSEngine
