#pragma once

namespace ECSEngine {

// A timed visual flash driven through the hit_flash shader. The sprite system reads it, sets the
// shader's uniforms for that batch, and counts the timer down. The collision system starts it when
// the player takes a hit.
//
// It is separate from SpriteComponent because the state is per-frame and decays: the sprite only
// says which shader to use, and this says what to feed it right now.
struct HitFlashComponent {
    int framesLeft = 0;      // frames the flash has left; 0 means off
    int totalFrames = 1;     // frames the flash started with, so strength can decay from 1 to 0
    float flashStrength = 0.0f;
};

}  // namespace ECSEngine
