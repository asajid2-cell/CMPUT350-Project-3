#include "WindowManager.h"

#include <cstdint>

#include <SFML/Window/VideoMode.hpp>

#include "SfHelper.h"

namespace ECSEngine {

WindowManager::WindowManager(unsigned int width, unsigned int height, const std::string& title)
    : mWindow(std::make_shared<sf::RenderWindow>(sf::VideoMode({width, height}), title)),
      mTitle(title),
      mWindowedSize(width, height) {}

// Copy: shares the window, and starts with the same camera. The scale is copied too -- a scene built
// from the engine must not begin with an unset (zero) scale, which would divide by zero in the
// world/window conversions.
WindowManager::WindowManager(const WindowManager& other)
    : mWindow(other.mWindow),
      mViewCenterWorld(other.mViewCenterWorld),
      mWorldUnitsPerPixel(other.mWorldUnitsPerPixel),
      mTitle(other.mTitle),
      mWindowedSize(other.mWindowedSize),
      mFullscreen(other.mFullscreen),
      mFramerateLimit(other.mFramerateLimit) {}

std::shared_ptr<sf::RenderWindow> WindowManager::GetWindow() const { return mWindow; }

void WindowManager::ToggleFullscreen() {
    // Remember the size the window has right now, so leaving fullscreen returns to it. A window
    // the player resized since launch is the size they want back, not the constructor's.
    if (!mFullscreen) mWindowedSize = mWindow->getSize();

    const sf::Vector2u target = mFullscreen ? mWindowedSize : sf::VideoMode::getDesktopMode().size;
    const sf::State state = mFullscreen ? sf::State::Windowed : sf::State::Fullscreen;

    // RenderWindow::create closes the old window first, and closing it destroys its OpenGL context:
    // that is why the engine re-uploads the atlas, recompiles the shaders and reopens the fonts
    // afterwards, since every GPU handle they held was named by the dead context. create() also
    // runs initialize(), which resets the frame cap to uncapped, so the cap goes back on here too.
    //
    // The desktop's own bit depth, so a toggle does not quietly change it. State::Fullscreen already
    // makes the window borderless, so the style is the same in both directions.
    const sf::VideoMode mode(target, sf::VideoMode::getDesktopMode().bitsPerPixel);
    mWindow->create(mode, mTitle, sf::Style::Default, state);
    if (*mFramerateLimit > 0) mWindow->setFramerateLimit(*mFramerateLimit);
    // Recreating the window leaves a default view sized to the new window, but pin it explicitly so
    // the world is drawn 1:1 into the new back buffer at the toggled size rather than through a stale
    // view - the "fullscreen looks stretched / half the screen is missing" bug.
    SyncViewToWindow();

    mFullscreen = !mFullscreen;
}

void WindowManager::SetFramerateLimit(unsigned int limit) {
    *mFramerateLimit = limit;
    mWindow->setFramerateLimit(limit);
}

void WindowManager::SyncViewToWindow() {
    // A view equal to the window's pixel size draws world coordinates 1:1 into the window, which is
    // exactly what the world-to-window math here assumes (world units per pixel, origin top-left).
    // SFML does not resize the view for us when the window changes size, so we do it whenever the
    // window is resized or recreated; otherwise the scene is stretched and offset across the framebuffer.
    const sf::Vector2u size = mWindow->getSize();
    mWindow->setView(sf::View(sf::FloatRect({0.0f, 0.0f},
                                            {static_cast<float>(size.x), static_cast<float>(size.y)})));
}

Rect WindowManager::GetWindowBounds() const {
    auto windowSize = SfHelper::PntSf(mWindow->getSize()); 
    return {{0.0f,0.0f}, windowSize.x, windowSize.y}; 
}

// Both of these take a rect in WORLD coordinates -- the point of a debug draw is to show where the
// engine thinks something is, and colliders live in world space. The rect is converted to window
// space and drawn immediately, so call them from a system after the sprite pass or they will be
// covered by whatever draws next.
void WindowManager::DebugDrawRect(const Rect& r, int red, int green, int blue, int alpha) {
    const Rect onScreen = WorldToWindow(r);

    sf::RectangleShape shape({onScreen.width, onScreen.height});
    shape.setPosition({onScreen.topLeft.x, onScreen.topLeft.y});
    shape.setFillColor(sf::Color(static_cast<uint8_t>(red), static_cast<uint8_t>(green),
                                 static_cast<uint8_t>(blue), static_cast<uint8_t>(alpha)));
    mWindow->draw(shape);
}

void WindowManager::DebugFrameRect(const Rect& r, int red, int green, int blue, int alpha) {
    const Rect onScreen = WorldToWindow(r);

    sf::RectangleShape shape({onScreen.width, onScreen.height});
    shape.setPosition({onScreen.topLeft.x, onScreen.topLeft.y});
    shape.setFillColor(sf::Color::Transparent);
    shape.setOutlineColor(sf::Color(static_cast<uint8_t>(red), static_cast<uint8_t>(green),
                                    static_cast<uint8_t>(blue), static_cast<uint8_t>(alpha)));
    shape.setOutlineThickness(1.0f);
    mWindow->draw(shape);
}

Rect WindowManager::WindowToWorld(const Rect& rect) const { 
    return {WindowToWorld(rect.topLeft), WindowToWorld(rect.width), WindowToWorld(rect.height)}; }

Point2D WindowManager::WindowToWorld(const Point2D& pt) const { 
    return mViewCenterWorld - ((windowSize() * 0.5f) * mWorldUnitsPerPixel) +
               (pt * mWorldUnitsPerPixel); }

Rect WindowManager::WorldToWindow(const Rect& rect) const { 
    return {WorldToWindow(rect.topLeft), WorldToWindow(rect.width), WorldToWindow(rect.height)}; }

Point2D WindowManager::WorldToWindow(const Point2D& pt) const { return (pt - (mViewCenterWorld - ((windowSize() * 0.5f) * mWorldUnitsPerPixel))) /
               mWorldUnitsPerPixel; }

void WindowManager::SetCamera(const Point2D& pWorld, const Point2D& pWindow) {
    mViewCenterWorld =
            pWorld - pWindow * mWorldUnitsPerPixel + windowSize() * 0.5f * mWorldUnitsPerPixel;
}

Point2D WindowManager::GetWorldCenter() const { return mViewCenterWorld; }

float WindowManager::GetWorldScale() const { return mWorldUnitsPerPixel; }

void WindowManager::SetWorldCenter(const Point2D& worldCenter) { mViewCenterWorld = worldCenter;}

void WindowManager::SetWorldScale(float worldUnitsPerPixel) {
    mWorldUnitsPerPixel = worldUnitsPerPixel;
}

void WindowManager::SetWorldRect(const Rect& worldCameraRect) {
    // Map the rect's width onto the window's width, then put its centre at the window centre.
    const Vector2D size = windowSize();
    if (size.x > 0.0f) mWorldUnitsPerPixel = worldCameraRect.width / size.x;
    mViewCenterWorld = worldCameraRect.center();
}

float WindowManager::WindowToWorld(float x) const { return x * mWorldUnitsPerPixel; }

float WindowManager::WorldToWindow(float x) const { return x / mWorldUnitsPerPixel; }

Vector2D WindowManager::windowSize() const {
    return {GetWindowBounds().width, GetWindowBounds().height};
}

}  // namespace ECSEngine
