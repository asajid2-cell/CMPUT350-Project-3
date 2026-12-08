#pragma once

#include <memory>
#include <string>

#include "MathUtil.h"
#include <SFML/Graphics.hpp>
#include <SFML/Graphics/RenderWindow.hpp>
#include <SFML/System/Vector2.hpp>
#include <SFML/Window.hpp>

namespace ECSEngine {
    using Vector2D = Point2D;

// Owns the render window and the world/screen mapping.
//
// The view is a world-space centre plus a scale in world units per pixel. Every world point maps to
// the window through that pair, which is how the camera works: moving the centre scrolls the world,
// changing the scale zooms it. Screen-space drawing (the HUD) skips the conversion.
class WindowManager {
public:
    WindowManager(unsigned int width, unsigned int height, const std::string& title);

    // Copies another manager: same window, same starting camera. A new scene is built from the
    // engine's manager, so every scene draws into the one window but keeps its own view centre and
    // scale from that point on.
    WindowManager(const WindowManager& other);

    ~WindowManager() = default;

    // The window this manager owns. The shared_ptr may be copied but the manager keeps ownership.
    std::shared_ptr<sf::RenderWindow> GetWindow() const;

    // The window's size in pixels, with its top-left at (0, 0).
    Rect GetWindowBounds() const;

    // Switch between a floating window and borderless fullscreen on the current desktop mode. The
    // windowed size is remembered, so toggling back returns to the size the window had when it went
    // fullscreen rather than to a default. Recreating the window also resets its frame cap, so this
    // puts back whatever SetFramerateLimit was last given.
    void ToggleFullscreen();
    bool IsFullscreen() const { return mFullscreen; }

    // Records the cap on the shared window as well as applying it: ToggleFullscreen recreates the
    // window, which drops the cap to uncapped, so it has to be re-applied afterwards.
    void SetFramerateLimit(unsigned int limit);

    // Reset the render view to match the window's current pixel size, so world coordinates map 1:1
    // after the window is resized or recreated (fullscreen toggle, maximize button). Without this the
    // stale view stretches the scene across the new framebuffer.
    void SyncViewToWindow();

    // Puts worldPt at screenPt by moving the view centre.
    void SetCamera(const Point2D& worldPt, const Point2D& screenPt);

    // Sets the world point that is drawn at the centre of the window.
    void SetWorldCenter(const Point2D& worldCenter);

    // Fits worldCameraRect to the window: its centre becomes the view centre and its width sets the
    // scale. Height follows the window's aspect ratio.
    void SetWorldRect(const Rect& worldCameraRect);

    // Sets how many world units one pixel covers (1 = no zoom).
    void SetWorldScale(float worldUnitsPerPixel);

    Point2D GetWorldCenter() const;
    float GetWorldScale() const;

    // Conversions between world and window coordinates. The scalar forms scale a length; the point
    // and rect forms also apply the camera centre.
    float WindowToWorld(float x) const;
    float WorldToWindow(float x) const;
    Rect WindowToWorld(const Rect& rect) const;
    Rect WorldToWindow(const Rect& rect) const;
    Point2D WorldToWindow(const Point2D& pt) const;
    Point2D WindowToWorld(const Point2D& pt) const;

    // Debug helpers. Both take a world-space rect and draw it immediately, so call them after the
    // sprite pass or the sprites will be drawn over them.
    void DebugDrawRect(const Rect& r, int red, int green, int blue, int alpha = 255);
    void DebugFrameRect(const Rect& r, int red, int green, int blue, int alpha = 255);

private:
    std::shared_ptr<sf::RenderWindow> mWindow;
    Vector2D windowSize() const;  // size of the window in screen pixels (window coordinates)
    Vector2D mViewCenterWorld;    // world point drawn at the centre of the window
    float mWorldUnitsPerPixel = 1.0f;  // 1:1 until the game sets a zoom

    // What ToggleFullscreen needs to put the window back where it started. The title is a create()
    // argument, so it has to be kept; the windowed size is captured when we go fullscreen, not at
    // construction, so a resized window returns to the size it was when the player toggled.
    std::string mTitle;
    sf::Vector2u mWindowedSize;
    bool mFullscreen = false;
    // The cap lives behind a shared_ptr because every scene holds a COPY of this manager but they all
    // drive one window. A plain member meant the gameplay scene's SetFramerateLimit(30) was invisible
    // to the engine's own copy, so a fullscreen toggle re-applied 0 and the per-frame game raced
    // uncapped. Shared, every copy sees the same cap. 0 = uncapped.
    std::shared_ptr<unsigned int> mFramerateLimit = std::make_shared<unsigned int>(0);
};

}  // namespace ECSEngine
