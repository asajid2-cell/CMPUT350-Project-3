#pragma once

#include "MathUtil.h"
#include "SpriteManager.h"
#include "Entity.h"

namespace ECSEngine {

// Lives left for the player, and the digit that shows them. The entity carrying this is the lives
// holder: it has no collider, like the score holder, so the collision pass never mistakes it for
// something to hit.
class LivesComponent {
public:
    int lives = 3;
    bool gameOver = false;       // true once the last life has been spent
    SpriteID digitTextureID[10]; // sprite for each digit 0..9
    EntityID digitID = 0;        // the one digit entity that shows lives
};

}  // namespace ECSEngine
