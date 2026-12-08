#pragma once

#include <bitset>
#include <limits>
#include <unordered_map>

#include "MathUtil.h"
#include "SpriteManager.h"
#include "WindowManager.h"
#include "SpriteComponent.h"
#include <SFML/Graphics/Sprite.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <SFML/Window/Keyboard.hpp>
#include "Keyboard.h"

namespace ECSEngine {


// The player's input state. The two bitsets are written by the engine's event pump and read by
// InputSystem; the other fields are memory the input system needs from one frame to the next (dash
// cooldown, last wall jumped, dash burst).



struct InputComponent {
    // Defaulted so the sparse set can clear a removed slot with InputComponent{}.
    InputComponent(EntityID whichEntity = std::numeric_limits<EntityID>::max())
        : entity(whichEntity), lastDash(0), lastWallSide(0), dashTimer(0), dashDir(1.0f), dashDirY(0.0f) {}
    EntityID entity;
    int lastDash;  // frames since the last dash, counted up to kDashInterval
    // Which wall the last wall jump came off: -1 left, +1 right, 0 none. A new wall jump has to use a
    // different wall (or come after touching the ground), so one wall cannot be climbed by mashing.
    int lastWallSide;
    // Frames left in the current dash, and the direction it is holding (unit vector). While this is
    // running the velocity is held at the dash speed along (dashDir, dashDirY) and gravity is
    // switched off, so the dash is a straight lunge in any of the eight directions the player picks.
    int dashTimer;
    float dashDir;    // x component, -1..1
    float dashDirY;   // y component, -1..1 (0 = the old purely horizontal dash)
    std::bitset<sf::Keyboard::ScancodeCount> keydown;
    std::bitset<sf::Keyboard::ScancodeCount> lastKeydown;
    bool BoundToKeyBoard{true};
};

struct TimedInputComponent{
    std::bitset<sf::Keyboard::ScancodeCount> keydown;
    int timer;
};

struct ClickComponent{
    Vector2D mPosition; // screenspace.
    bool isClicked;
    bool wasClicked;
    SpriteID bulletID;
};

}  // namespace ECSEngine
