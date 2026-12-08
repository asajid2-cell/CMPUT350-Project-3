# CMPUT 350 - Project 3

A small level-based platformer on a component-based ECS engine. The engine is a scene stack: each
scene owns its entities, its systems and its own view of the shared window, and the engine runs the
top scene each frame. The player runs, jumps, wall jumps, dashes and shoots through a level, then
fights a nemesis boss in a style built from how they played.

## Build and run

From the repository root:

    cmake -S . -B build
    cmake --build build --config Debug

On Windows the executable is `build/platformer/Debug/platformer.exe`; on Linux it is
`build/platformer`. Run it from the repository root (or pass `-path <assets dir>`) so the assets
folder is found.

On an offline Linux box (no network for FetchContent), configure with
`-DPLATFORMER_USE_BUNDLED_SFML=ON` to build against the bundled SFML under `extern/`. The Ubuntu
20.04 lab image with GCC 9.4 selects it automatically.

## Controls

    WASD / arrows   move
    SPACE or Z      jump (hold for a higher jump, tap for a hop)
    SHIFT or C      dash (eight-directional, once a second)
    S / Down        fast fall
    mouse click     fire
    ESC             pause
    ENTER / click   start, and replay from the end card

## What it does

- A menu, the gameplay level, a pause overlay, a boss arena and an end card, all as scenes on one
  engine.
- Five-minute clock, a 45-kill quota and five flags; reach the exit with the quota met to open the
  boss arena.
- A weapon ladder driven by kills: pellet gun, repeater, machine pistol, assault rifle.
- Zombies that path over the level with A*, jump gaps and chase the player.
- Four-band parallax sky, a camera that keeps the ground in view, and a boss that reads the run.

## Current state

- `engine/Scene.h` - `SceneView` / `ECSScene`, and the engine's `MakeScene`, `AddScene` and
  `PopScene` on `EngineView`.
- `engine/ECSEngine.h` - the run loop drains events, clears, runs the top scene and displays.
- `engine/SpriteManager.*` - every sprite is packed into one atlas so the sprite system can
  batch them.
- `engine/SpriteSystem.h` - draws every sprite as one vertex array per (layer, shader) run, with
  per-sprite parallax.
- `engine/ShaderManager.*` - registers a fragment shader by name; sprites opt in with
  `SpriteComponent::shaderName`.

See `ABOUT.TXT` for the project map: the engine and scene API, the managers, every component and
system, collision and respawn, pathfinding, weapons and HUD, parallax, the boss, the resource-lifetime
rules, the map format, and the team split.
