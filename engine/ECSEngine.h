#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "CameraComponent.h"
#include "CollisionComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "Scene.h"
#include "ScoreComponent.h"
#include "ShaderManager.h"
#include "SoundManager.h"
#include "SpawnComponent.h"
#include "SpriteComponent.h"
#include "SpriteManager.h"
#include "SystemManager.h"
#include "WindowManager.h"
#include <SFML/Graphics.hpp>
#include <SFML/Window.hpp>
#include <SFML/Window/Event.hpp>
#include <SFML/Window/Mouse.hpp>

namespace ECSEngine {

// What a system is allowed to touch. Engine-owned resources (window, sounds, sprites) come from
// here; the entities a system works on come from the scene it runs in. The scene calls let a
// system stack a new scene on top (a pause screen) or end the current one.
template <typename... Components>
class EngineView {
public:
    virtual SoundManager& GetSoundManager() = 0;
    virtual SpriteManager& GetSpriteManager() = 0;
    virtual ShaderManager& GetShaderManager() = 0;
    virtual WindowManager& GetWindowManager() = 0;

    // The scene currently being run (the top of the stack).
    virtual std::shared_ptr<SceneView<Components...>> GetScene() = 0;

    // Creates an empty scene that shares this engine's window. Add it with AddScene.
    virtual std::shared_ptr<SceneView<Components...>> MakeScene() = 0;

    // Adds a scene on top of the stack. It starts running (and drawing) on the next frame.
    virtual void AddScene(std::shared_ptr<SceneView<Components...>> scene) = 0;

    // Removes the scene on top of the stack. Takes effect at the end of the frame, so a system can
    // call it and still finish the frame safely.
    virtual void PopScene() = 0;

    // Scenes below the top one may still draw. A pause screen sets this on itself so the game it
    // covers keeps showing through; a menu does not, so the game underneath is hidden. Read by the
    // engine once per frame.
    virtual void SetTransparentDraw(bool transparent) = 0;
    virtual bool GetTransparentDraw() const = 0;

    // True while the scene this system belongs to is not the top of the stack. Input systems check
    // it so a covered scene (the game under a pause screen) does not keep acting on held keys.
    virtual bool IsSceneActive() const = 0;

    // The last mouse position the engine saw, in screen pixels. A menu reads it for hover; the
    // click flag itself still flows through ClickComponent.
    virtual Point2D GetMousePosition() const = 0;
};

// The engine owns the window and the shared resource managers, and runs the scene stack. Each frame
// it drains events, clears the window, runs the top scene, and displays. Only the top scene runs;
// the scenes underneath are paused, waiting for it to pop.
template <typename... Components>
class ECSEngine : public EngineView<Components...> {
public:
    ECSEngine(unsigned int width, unsigned int height, const std::string& name);
    ~ECSEngine();

    // Runs until the window closes or the last scene pops itself.
    void Run();

    // The colour the window is cleared to each frame. The game sets this to its sky colour so a
    // background band that scrolls out of view leaves sky behind it, not black. Defaults to black,
    // which is the same as before this existed.
    void SetClearColour(const sf::Color& colour) { mClearColour = colour; }

    SoundManager& GetSoundManager() override { return mSoundManager; }

    SpriteManager& GetSpriteManager() override { return mSpriteManager; }

    ShaderManager& GetShaderManager() override { return mShaderManager; }

    WindowManager& GetWindowManager() override { return mWindowManager; }

    std::shared_ptr<SceneView<Components...>> GetScene() override { return mScenes.back(); }

    void SetTransparentDraw(bool transparent) override {
        if (!mScenes.empty()) mScenes.back()->SetTransparentDraw(transparent);
    }
    bool GetTransparentDraw() const override {
        return !mScenes.empty() && mScenes.back()->WantsTransparentDraw();
    }
    bool IsSceneActive() const override {
        return !mScenes.empty() && !mScenes.back()->IsCovered();
    }
    Point2D GetMousePosition() const override { return mMousePosition; }

    std::shared_ptr<SceneView<Components...>> MakeScene() override {
        return std::shared_ptr<SceneView<Components...>>(new ECSScene<Components...>(mWindowManager));
    }

    void AddScene(std::shared_ptr<SceneView<Components...>> scene) override {
        mNewScenes.push_back(std::move(scene));
    }

    // Queues the top scene for removal. The pop happens between frames, never inside one: a system
    // that calls this is still running inside that scene's own DoOneFrame, so popping immediately
    // would destroy the scene and its system list under the caller.
    void PopScene() override { ++mPopRequests; }

private:
    bool ProcessEvents();

    // Drains every key bit in a scene's input components, as if the keys had been released. Called
    // when the window loses focus: the OS sends no KeyReleased for a key that was held at that
    // moment, so without this the last held direction keeps being acted on forever -- the looped
    // input the game showed when the mouse left the window while moving.
    void ReleaseAllKeys();

    // Drops every entity's click flag, for a mouse button whose release will never arrive (pointer
    // left the window, or the window lost focus while it was down).
    void ClearClicks();

    SpriteManager mSpriteManager;
    SoundManager mSoundManager;
    ShaderManager mShaderManager;
    WindowManager mWindowManager;

    std::vector<std::shared_ptr<SceneView<Components...>>> mScenes;     // stack; back() runs
    std::vector<std::shared_ptr<SceneView<Components...>>> mNewScenes;  // added during a frame
    size_t mPopRequests = 0;  // PopScene calls waiting for the end of the current frame

    sf::Color mClearColour = sf::Color::Black;  // what the window is cleared to each frame

    Point2D mMousePosition{0.0f, 0.0f};  // last mouse position seen by ProcessEvents

    bool mExit = false;  // set when the window closes; ProcessEvents reports it to Run
};

template <typename... Components>
ECSEngine<Components...>::ECSEngine(unsigned int width, unsigned int height,
                                    const std::string& name)
    : mWindowManager(width, height, name) {}

template <typename... Components>
ECSEngine<Components...>::~ECSEngine() {}

template <typename... Components>
void ECSEngine<Components...>::Run() {
    while (!mExit) {
        ProcessEvents();

        // Scenes added during the last frame join the stack now, so the run below always has one.
        for (auto& scene : mNewScenes) mScenes.push_back(std::move(scene));
        mNewScenes.clear();

        // Nothing left to run: the game is over.
        if (mScenes.empty()) break;

        mWindowManager.GetWindow()->clear(mClearColour);

        // Mark everything below the top as covered, so a paused game stops acting on held keys. The
        // top scene is the only one that is not covered.
        for (size_t i = 0; i + 1 < mScenes.size(); ++i) mScenes[i]->SetCovered(true);
        mScenes.back()->SetCovered(false);

        // Only the top scene runs. It comes off after the frame, whether it finished or a system
        // asked for it to be popped, and whatever is underneath resumes.
        const bool done = mScenes.back()->DoOneFrame(this) == kSceneDone;
        size_t pops = mPopRequests;
        mPopRequests = 0;
        // kSceneDone and a PopScene in the same frame are the same request, so they count once.
        if (done && pops == 0) pops = 1;
        while (pops > 0 && !mScenes.empty()) {
            mScenes.pop_back();
            --pops;
        }

        mWindowManager.GetWindow()->display();
    }
}

template <typename... Components>
void ECSEngine<Components...>::ReleaseAllKeys() {
    // Every scene, not just the top one: the game under a pause screen was holding keys when the
    // window lost focus too, and it must not resume with them still pressed.
    for (auto& scene : mScenes) {
        auto& entities = scene->GetEntityManager();
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<InputComponent>(id)) continue;
            auto& input = entities.template GetComponent<InputComponent>(id);
            // lastKeydown goes with it, so the stale bits cannot read as a fresh press or a release
            // edge (a jump-cut, a dash) on the first frame back.
            input.keydown.reset();
            input.lastKeydown.reset();
        }
    }
    // A button held at the moment of focus loss never gets its release either.
    ClearClicks();
}

template <typename... Components>
void ECSEngine<Components...>::ClearClicks() {
    // Every scene, for the same reason ReleaseAllKeys walks them all: the game under a pause screen
    // was mid-click when the pointer left, and must not resume still holding it.
    for (auto& scene : mScenes) {
        auto& entities = scene->GetEntityManager();
        for (const Entity& e : entities) {
            const EntityID id = e.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<ClickComponent>(id)) continue;
            auto& click = entities.template GetComponent<ClickComponent>(id);
            click.isClicked = false;
            // wasClicked goes too: leaving it set would pair with the next real press to look like
            // "already handled", and that press would be swallowed.
            click.wasClicked = false;
        }
    }
}

// Drain everything the OS queued since last frame. Key events are written straight into the
// InputComponent bitsets of the scene that is running, so the systems only ever look at the bitset
// and never at SFML.
template <typename... Components>
bool ECSEngine<Components...>::ProcessEvents() {
    auto window = mWindowManager.GetWindow();

    auto IsBoundToKeyboard = [](const Entity& e, EntityManager<Components...>& manager) -> bool {
        return manager.template GetComponent<InputComponent>(e.GetID()).BoundToKeyBoard;
    };

    while (const std::optional event = window->pollEvent()) {
        if (event->is<sf::Event::Closed>()) {
            mExit = true;
        } else if (event->is<sf::Event::FocusLost>()) {
            // The OS stops sending key events the moment focus leaves, so a direction or jump held
            // at that instant never gets its KeyReleased. Drop everything here or the game keeps
            // running on the last held keys while the player is away -- the looped input.
            ReleaseAllKeys();
        } else if (event->is<sf::Event::MouseLeft>()) {
            // The mouse leaving the window sends no MouseButtonReleased for a button held as it
            // leaves, so the click flag would stay latched and the player would keep firing on the
            // last aim. Keys keep flowing while focus remains, so only clicks are cleared here.
            ClearClicks();
        } else if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
            // With no scene on the stack there is nothing to hold input yet.
            if (mScenes.empty()) continue;
            auto& entities = mScenes.back()->GetEntityManager();
            const size_t scan = static_cast<size_t>(key->scancode);
            for (const Entity& e : entities) {
                // .template is required here: EntityManager<Components...> is a dependent type, so
                // the compiler cannot know HasComponent names a template until it is instantiated.
                // MSVC lets this slide, GCC does not.
                // Only an input component bound to the keyboard hears a physical key; a menu screen
                // can leave its input unbound so the gameplay scene does not react underneath it.
                if (entities.template HasComponent<InputComponent>(e.GetID()) &&
                    IsBoundToKeyboard(e, entities))
                    entities.template GetComponent<InputComponent>(e.GetID()).keydown.set(scan);
            }
        } else if (const auto* released = event->getIf<sf::Event::KeyReleased>()) {
            if (mScenes.empty()) continue;
            auto& entities = mScenes.back()->GetEntityManager();
            const size_t scan = static_cast<size_t>(released->scancode);
            for (const Entity& e : entities) {
                if (entities.template HasComponent<InputComponent>(e.GetID()) &&
                    IsBoundToKeyboard(e, entities))
                    entities.template GetComponent<InputComponent>(e.GetID()).keydown.reset(scan);
            }
        } else if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
            mMousePosition = {static_cast<float>(mousePressed->position.x),
                              static_cast<float>(mousePressed->position.y)};
            if (mousePressed->button == sf::Mouse::Button::Left) {
                if (mScenes.empty()) continue;
                auto& entities = mScenes.back()->GetEntityManager();
                for (const Entity& e : entities) {
                    if (entities.template HasComponent<ClickComponent>(e.GetID())) {
                        ClickComponent& click = entities.template GetComponent<ClickComponent>(e.GetID());
                        click.isClicked = true;
                        click.mPosition = {static_cast<float>(mousePressed->position.x),
                                           static_cast<float>(mousePressed->position.y)};
                    }
                }
            }
        } else if (const auto* mouseMoved = event->getIf<sf::Event::MouseMoved>()) {
            mMousePosition = {static_cast<float>(mouseMoved->position.x),
                              static_cast<float>(mouseMoved->position.y)};
        } else if (const auto* mouseReleased = event->getIf<sf::Event::MouseButtonReleased>()) {
            mMousePosition = {static_cast<float>(mouseReleased->position.x),
                              static_cast<float>(mouseReleased->position.y)};
            if (mouseReleased->button == sf::Mouse::Button::Left) {
                if (mScenes.empty()) continue;
                auto& entities = mScenes.back()->GetEntityManager();
                for (const Entity& e : entities) {
                    if (entities.template HasComponent<ClickComponent>(e.GetID())) {
                        entities.template GetComponent<ClickComponent>(e.GetID()).isClicked = false;
                    }
                }
            }
        }
    }

    return !mExit;
}

}  // namespace ECSEngine
