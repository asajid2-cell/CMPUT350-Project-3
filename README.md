# CMPUT 350 - Project 3

A small platformer on a component-based ECS engine. The engine is now a scene stack: each scene
owns its entities, its systems and its own view of the shared window, and the engine runs the top
scene each frame.

## Build and run

From the repository root:

    cmake -S . -B build
    cmake --build build --config Debug

On Windows the executable is `build/platformer/Debug/platformer.exe`; on Linux it is
`build/platformer`. Run it from the repository root (or pass `-path <assets dir>`) so the
assets folder is found.

## Controls

    Left / Right    move
    Z               jump (hold for a higher jump, tap for a hop)
    C               dash (once a second)
    Down            fast fall

The player starts on the left side of the level. Collect the stars for points; the first spike
corridor is climbed by jumping between its walls, the wide one needs the dash.

## Current state

- `engine/Scene.h` - `SceneView` / `ECSScene`, and the engine's `MakeScene`, `AddScene` and
  `PopScene` on `EngineView`.
- `engine/ECSEngine.h` - the run loop drains events, clears, runs the top scene and displays.
- `engine/SpriteManager.*` - every sprite is packed into one atlas so the sprite system can
  batch them.
- `engine/SpriteSystem.h` - draws every sprite as one vertex array per (layer, shader) run,
  with parallax derived from the layer.
- `engine/ShaderManager.*` - registers a fragment shader by name; sprites opt in with
  `SpriteComponent::shaderName`.

Animation, the menu and pause scenes, particles and the full gameplay run are the remaining
Project 3 work.

See `ABOUT.TXT` for the implementation notes, the resource-lifetime rules and the team split.
