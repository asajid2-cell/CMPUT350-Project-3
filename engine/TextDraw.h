#pragma once

#include <string>

#include "WindowManager.h"
#include <SFML/Graphics/Color.hpp>
#include <SFML/Graphics/Font.hpp>
#include <SFML/Graphics/Text.hpp>

namespace ECSEngine {

// Screen-space text, drawn straight to the window.
//
// Why not entities: the sprite system batches quads from the atlas, and a glyph atlas with per-size
// kerning is a lot of machinery for the handful of strings a menu needs. Text is drawn immediately,
// after the top scene's systems have run, so it sits on top of whatever the scene drew. That keeps
// it out of the ECS entirely, which is the right trade for four menu lines.
//
// The font is loaded once by the game from assets and handed in each frame; a null font draws
// nothing, so a scene stays usable while the font is missing.
struct TextDraw {
    std::string text;
    float x = 0.0f;
    float y = 0.0f;
    unsigned int size = 32;
    sf::Color colour = sf::Color::White;
    bool centred = false;  // x is the horizontal centre rather than the left edge
};

// Draw one string. `centred` centres on the window width, which is what a title or a prompt wants;
// left-aligned text uses x as the left edge.
inline void DrawText(WindowManager& window, const sf::Font& font, const TextDraw& draw) {
    sf::Text text(font, draw.text, draw.size);
    text.setFillColor(draw.colour);
    if (draw.centred) {
        const sf::FloatRect bounds = text.getLocalBounds();
        text.setPosition({(window.GetWindowBounds().width - bounds.size.x) * 0.5f - bounds.position.x,
                          draw.y});
    } else {
        text.setPosition({draw.x, draw.y});
    }
    window.GetWindow()->draw(text);
}

// A screen-space panel behind menu text, so white type reads against the sky. Cheap and consistent:
// a translucent dark card with a thin border.
inline void DrawPanel(WindowManager& window, const sf::FloatRect& rect, sf::Color fill) {
    sf::RectangleShape panel({rect.size.x, rect.size.y});
    panel.setPosition(rect.position);
    panel.setFillColor(fill);
    panel.setOutlineColor(sf::Color(255, 255, 255, 90));
    panel.setOutlineThickness(2.0f);
    window.GetWindow()->draw(panel);
}

}  // namespace ECSEngine
