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
    // than the player. Parallax scroll speed is derived from the layer in the sprite system.
    int layer = 0;

    // Shader registered with ShaderManager, or empty for none. A name that was never registered
    // draws unshaded rather than failing, so art can be added before its shader exists.
    std::string shaderName;
};

}  // namespace ECSEngine
