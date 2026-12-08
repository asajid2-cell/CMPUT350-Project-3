#pragma once

#include <string>
#include <unordered_map>

#include "Entity.h"
#include "MathUtil.h"
#include "SpriteManager.h"

namespace ECSEngine {

// A spawner. SpawnSystem counts it down and, when it fires, creates an entity at this entity's
// location with the given texture. The platformer's S tile is the only spawner and it spawns zombies.
class SpawnComponent {
public:
    EntityID entityID;       // the entity this spawner is attached to
    std::string spawnType;   // what to create; "zombie" in this game
    SpriteID spawnTextureID; // texture the spawned entity is drawn with

    int timeToNextSpawn;     // frames until the next spawn
    int timeBetweenSpawns;   // frames between spawns
    int totalSpawns;         // lifetime spawns left; -1 means forever

    // Proximity gate. A spawner only runs while the player is within activeRadius of it (0 = always
    // on). Since each spawner also has a lifetime spawn budget, a spot offers only a few zombies and
    // then is spent for good -- a kill does not hand it another. So standing in one place cannot feed
    // the kill quota; filling it means walking to the next cluster. This is what makes the quota
    // require a full traverse.
    float activeRadius = 0.0f;

    // Telegraph state, read by SpawnIndicatorSystem to light up the spot the player is about to be
    // attacked from, so a spawn is never a total surprise.
    //   active      - the spawner was in range and counting this frame (so its light can blink)
    //   glowFrames  - frames left of the solid "just spawned" glow after it fired
    bool active = false;
    int glowFrames = 0;
};


}  // namespace ECSEngine
