#pragma once

#include <string>

#include "MathUtil.h"
#include "SpriteManager.h"

namespace ECSEngine {

// How an entity is drawn. The draw rect is relative to the entity's LocationComponent, which the
// sprite system adds in before drawing. The entity needs a LocationComponent as well; the sprite
// system asserts that.
class SpriteComponent {
public:
    SpriteID textureID;  // sprite registered with SpriteManager
    Rect bounds;         // draw rect relative to the entity location
    bool worldSpace;     // true = moved by the camera; false = drawn in screen space

    // Draw order and effect. Sprites are batched by (layer, shader), so everything that shares both
    // is drawn together in one call. Lower layers draw first, so a background gets a lower layer
    // than the player.
    int layer = 0;

    // Shader registered with ShaderManager, or empty for none. A name that was never registered
    // draws unshaded rather than failing, so art can be added before its shader exists.
    std::string shaderName;

    // How fast this sprite scrolls against the camera, as a fraction of the play plane. 1.0 is the
    // play plane: the sprite moves exactly with the world, so a floor and the player standing on it
    // keep the same relative position. Below 1.0 is a background that lags behind (parallax); above
    // 1.0 is a foreground that outruns the world. Only read for worldSpace sprites.
    //
    // This is per-sprite rather than derived from the layer because one level mixes both: the ground
    // and the player share a scroll speed but not a draw order.
    float parallax = 1.0f;

    // The vertical scroll speed, kept separate because the camera follows the player's jumps as well
    // as their run. A background that scrolled vertically at the same rate as the world would bob up
    // and down on every jump and the sky would slide out of frame. At 0 the sprite is pinned to a
    // fixed horizon in world space and only the camera's x moves it; that is what a real parallax sky
    // does. Defaults to 1.0 so every existing sprite keeps moving with the world in y.
    float parallaxY = 1.0f;
};

}  // namespace ECSEngine
