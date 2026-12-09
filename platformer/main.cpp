#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>
#include "DialogueComponent.h"
#include "AISystem.h"
#include "AnimationComponent.h"
#include "AutoplaySystem.h"
#include "CameraSystem.h"
#include "CollisionComponent.h"
#include "CollisionLateSystem.h"
#include "CollisionSystem.h"
#include "ECSEngine.h"
#include "EnemyMovementSystem.h"
#include "EntityManager.h"
#include "EntitySpecs.h"
#include "GravitySystem.h"
#include "HitFlashComponent.h"
#include "HitFlashSystem.h"
#include "InputComponent.h"
#include "InputSystem.h"
#include "LivesComponent.h"
#include "LocationComponent.h"
#include "EndSceneSystem.h"
#include "HudSystem.h"
#include "MenuSceneSystem.h"
#include "ProgressComponent.h"
#include "PathfindingSystem.h"
#include "PauseSystem.h"
#include "NemesisComponent.h"
#include "NemesisSystem.h"
#include "NemesisHudSystem.h"
#include "NemesisArenaSystem.h"
#include "ProfileSystem.h"
#include "PlayerProfile.h"
#include "TextDraw.h"
#include "MathUtil.h"
#include "Matrix.h"
#include "MovementAnimationSystem.h"
#include "MovementSystem.h"
#include "ParticleComponent.h"
#include "ParticleSystem.h"
#include "ScoreComponent.h"
#include "ScoreSystem.h"
#include "SoundNames.h"
#include "SoundSystem.h"
#include "SpawnComponent.h"
#include "SpawnIndicatorSystem.h"
#include "SpawnSystem.h"
#include "SpriteComponent.h"
#include "SpriteManager.h"
#include "SpriteSystem.h"
#include <SFML/Graphics/Color.hpp>
#include <SFML/Graphics/Texture.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

// Where the asset folder lives at run time. An explicit -path wins; otherwise the folder is found
// relative to the executable, because a double-clicked exe starts in its own directory and a bare
// "assets" would then point at nothing.
std::string gResourcePath = "assets";

// Directory the running executable lives in, or an empty path if the platform will not say.
// Windows asks the loader; Linux reads the /proc link to the running image.
static std::filesystem::path ExecutableDir() {
#ifdef _WIN32
    char buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length == 0 || length == MAX_PATH) return {};
    return std::filesystem::path(buffer).parent_path();
#elif defined(__linux__)
    std::error_code ec;
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec) return {};
    return exe.parent_path();
#else
    return {};
#endif
}

// Look for assets next to the exe, then up to three folders above it: a CMake build keeps the exe
// in build/platformer/Debug while the asset copy sits in build/. Falls back to the working
// directory so running from build/ still works.
static std::string ResolveResourcePath() {
    const std::filesystem::path exeDir = ExecutableDir();
    if (!exeDir.empty()) {
        std::filesystem::path candidate = exeDir;
        for (int level = 0; level <= 3; ++level) {
            std::error_code ec;
            const std::filesystem::path assets = candidate / "assets";
            if (std::filesystem::is_directory(assets, ec)) return assets.string();
            candidate /= "..";
        }
    }
    return "assets";
}

// Frames between zombie spawns from one spawner.
static constexpr int kSpawnInterval = 30;

// How close the player must be for a spawner to run. Roughly one screen wide, so a cluster feeds
// the fight you are in and nothing spawns in the parts of the level you have left behind.
static constexpr float kSpawnerRadius = 700.0f;

// Where the player starts. The floor is row 10 of world.map (y = 640) and the player is one tile
// tall, so spawning at y = 576 puts it one tile clear of the ground.


static constexpr float kPlayerStartX = 64.0f * 6.0f;
static constexpr float kPlayerStartY = 64.0f * 7.0f;



// The camera never moves in y. The level is 14 rows of 64-unit tiles (896 tall) and the window is
// 768, so a centre of 512 frames rows 2..13 -- the playable half.
static constexpr float kCameraY = 512.0f;

// Draw layers, low to high. The sprite system uses these for sorting only; scroll speed is the
// per-sprite parallax below. The three sky layers sit behind the world, the world and player share
// the play plane, and the HUD is screen-space so its layer just keeps it on top.
static constexpr int kLayerSkyBack = 0;  // the sky backdrop itself, opaque
static constexpr int kLayerSkyFar = 1;   // distant mesas, slowest moving
static constexpr int kLayerSkyMid = 2;   // the middle distance
static constexpr int kLayerSkyNear = 3;  // the foreground ridge, fastest
static constexpr int kLayerWorld = 4;
static constexpr int kLayerPlayer = 5;
static constexpr int kLayerHud = 6;

// Scroll speed of each background band against the camera, as a fraction of the play plane. The pack
// ships these speeds as the values that read correctly: sky pinned, far barely drifts, middle halfway,
// near moves almost with the world. Three plainly different speeds is what makes the depth read.
static constexpr float kParallaxBack = 0.0f;   // the opaque sky backdrop never moves
static constexpr float kParallaxFar = 0.2f;
static constexpr float kParallaxMid = 0.5f;
static constexpr float kParallaxNear = 0.85f;

// The colour the window is cleared to. The back sky layer is opaque and covers the whole view, so this
// only shows for a frame if that layer is ever missing; it is a dusk blue from the sky art so the
// seam, if one appears, is invisible rather than a band of ochre.
const sf::Color kSkyColour(96, 150, 205);

#define COMPONENTS                                                                             \
    ECSEngine::LocationComponent, ECSEngine::MovementComponent, ECSEngine::CollisionComponent, \
        ECSEngine::SpriteComponent, ECSEngine::SpawnComponent, ECSEngine::CameraComponent,     \
        ECSEngine::CameraFollower, ECSEngine::InputComponent, ECSEngine::GravityComponent,     \
        ECSEngine::CameraShake, ECSEngine::ScoreComponent, ECSEngine::RespawnComponent,        \
        ECSEngine::LivesComponent,                                                              \
        ECSEngine::MovementAnimationComponent, ECSEngine::ClickComponent,                     \
        ECSEngine::TimedInputComponent, ECSEngine::HitFlashComponent,                           \
        ECSEngine::ParticleComponent, ECSEngine::ParticleStylesComponent, ECSEngine::DialogueComponent, \
        ECSEngine::ProgressComponent, ECSEngine::PathFollowerComponent,                        \
        ECSEngine::NemesisComponent
using Engine = ECSEngine::ECSEngine<COMPONENTS>;

// Given an NxM map of tiles. A TileMatrix is an NxM matrix of bits. Where a given matrix entry is 1 if its corresponding tile has a collision component
// And zero otherwise. This matrix is needed by and passed to the AISystem, which uses this matrix to see if a zombie is close to the edge of its platform
 std::unique_ptr<Matrix<bool>> GetTileMatrix(const std::string& path, const std::string& file) {
      std::fstream fs;
    fs.open(std::filesystem::path{path} / std::filesystem::path{file}, std::fstream::in);
    assert(!fs.fail());
    std::string line;

    std::getline(fs, line);
    // Trim a trailing carriage return before reading the dictionary digit. The map files are kept
    // LF in the repo (.gitattributes), but one edited on Windows can pick up CRLF, and the CR makes
    // the digit stop being the last character, so the load below would fail.
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const bool hasBounds = line.back() == '2';
    assert(hasBounds);
    // The assert is the only reader; mark it used so a Release build does not warn about it.
    (void)hasBounds;


    std::getline(fs, line);
    while(line.substr(0,3) != "map") std::getline(fs, line);


    std::array<float, 6> pts = {};
    std::string placeholder;
    std::stringstream l{line};
    size_t i = 0;
    while (l >> placeholder) {
        try {
            pts[i] = std::stof(placeholder);
            ++i;
        } catch (...) {
            // The line is "map origin 0 0 tile 64 64 size 32 12": the words are not numbers, so they
            // throw and are skipped. Only the six numeric fields are kept, in order.
        }
    }

    assert(i == 6);

    auto tileSizeX = static_cast<int>(pts[2]);
    auto tileSizeY = static_cast<int>(pts[3]);

    auto tileCountX = static_cast<int>(pts[4]);
    auto tileCountY = static_cast<int>(pts[5]);

    auto Tiles(std::make_unique<Matrix<bool>>(tileCountY, tileCountX, tileSizeX, tileSizeY, false));

     auto NoCollision = [](const char& symbol) -> bool {
         return symbol == '.' || symbol == 'S'; // Spawners have no collision.
     };
    for (size_t row = 0; row < static_cast<size_t>(pts[5]); ++row) {
        std::getline(fs, line);
        // Same CRLF trim as above: a carriage return would make the row one character too long.
        if (!line.empty() && line.back() == '\r') line.pop_back();
        assert(line.size() == static_cast<size_t>(pts[4]));

        for (size_t col = 0; col < static_cast<size_t>(pts[4]); ++col) {
            const char symbol = line[col];
            // A '.' or an undefined character is not in the dictionary, so nothing is placed there.
             if (!NoCollision(symbol)) (*Tiles)(row,col) = true;






        }
    } return Tiles;

 }

// Loads one .map file into the engine. A dictionary of 1 is sprites only (the sky layer); 2 adds a
// collision box per sprite (the world). Every grid cell becomes an entity at its world position,
// and the spawner symbol S gets a SpawnComponent instead of a collider.
void LoadMap(ECSEngine::SpriteManager& spriteManager, ECSEngine::EntityManager<COMPONENTS>& entityManager,
             const std::string& path, const std::string& file, int layer, float parallax = 1.0f,
             char onlySymbol = '\0', float parallaxY = 1.0f, float gridScale = 0.0f) {
    std::fstream fs;
    fs.open(std::filesystem::path{path} / std::filesystem::path{file}, std::fstream::in);
    assert(!fs.fail());
    std::string line;

    std::getline(fs, line);
    // Trim a trailing carriage return before reading the dictionary digit. The map files are kept
    // LF in the repo (.gitattributes), but one edited on Windows can pick up CRLF, and the CR makes
    // the digit stop being the last character, so the load below would fail.
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const bool hasBounds = line.back() == '2';
    assert(line.back() == '2' || line.back() == '1');

    struct SpriteData{
        ECSEngine::SpriteID id;
        struct BoundsInfo {
            ECSEngine::Point2D offset;
            float width;
            float height;
        };

        std::optional<BoundsInfo> bounds{};
    };


    std::unordered_map<char, SpriteData> c;
    std::getline(fs, line);
    while(line.substr(0,3) != "map") {
        std::string current_parse;
        std::stringstream line_stream{line};

        std::getline(line_stream, current_parse, ' ');

        const char sym = current_parse[0];

        std::getline(line_stream, current_parse, ' ');
        std::string file_path = (std::filesystem::path{path} / std::filesystem::path{current_parse}).string();


        // Read the numeric fields outside the assert. An assert is compiled out in a Release build
        // (NDEBUG), and a read done inside it would vanish with it, leaving every rect 0x0 -- the
        // whole map then registers zero-size sprites and nothing draws. Keep the parse unconditional.
        std::vector<float> pts(hasBounds ? 8 : 4,0.0f);
        for (auto& f : pts) {
            const bool read = static_cast<bool>(line_stream >> f);
            assert(read);
            (void)read;
        }

        ECSEngine::Rect textRect{{pts[0],pts[1]},pts[2],pts[3]};

        SpriteData data{
            spriteManager.RegisterTexture(file_path, textRect),
            hasBounds ? SpriteData::BoundsInfo{ECSEngine::Point2D{pts[4], pts[5]}, pts[6] ,pts[7]} : std::optional<SpriteData::BoundsInfo>{} };


        c[sym] = std::move(data);


        std::getline(fs, line);      
    }

    std::array<float, 6> pts = {};
    std::string placeholder;
    std::stringstream l{line};
    size_t i = 0;
    while (l >> placeholder) {
        try {
            pts[i] = std::stof(placeholder);
            ++i;
        } catch (...) {
            // The line is "map origin 0 0 tile 64 64 size 32 12": the words are not numbers, so they
            // throw and are skipped. Only the six numeric fields are kept, in order.
        }
    }

    assert(i == 6);



    ECSEngine::Point2D origin{pts[0], pts[1]};
    float scale = pts[2]; // WARNING: assuming that given tile <width> <height>, <width> = <height>. Because our scaling doest change between x adn y
    // The background bands ship as 384x216 pixel art meant to be scaled up. The map loader uses one
    // number for both the cell spacing and the sprite's draw size, so for the background it is set to
    // the final on-screen size (native 384 x 4 = 1536) rather than the file's 384 grid. The world grid
    // keeps its own 64-pixel tiles.
    if (gridScale > 0.0f) scale = gridScale;
    ECSEngine::Point2D worldTileSize{pts[4], pts[5]};
    ECSEngine::Point2D tileSize{pts[2], pts[3]};

    
    for (size_t row = 0; row < static_cast<size_t>(pts[5]); ++row) {
        std::getline(fs, line);
        // Same CRLF trim as above: a carriage return would make the row one character too long.
        if (!line.empty() && line.back() == '\r') line.pop_back();
        assert(line.size() == static_cast<size_t>(pts[4]));

        for (size_t col = 0; col < static_cast<size_t>(pts[4]); ++col) {
            const char symbol = line[col];
            // A '.' or an undefined character is not in the dictionary, so nothing is placed there.
            if (c.find(symbol) == c.end()) continue;
            // The sky map is loaded once per depth band; each pass places only its own band's
            // symbols, so a band's cells land on that band's layer and no others.
            if (onlySymbol != '\0' && symbol != onlySymbol) continue;

            // The grid cell's world position. Every entity gets its own location, which is what
            // the sprite and collision systems treat as the entity's origin.
            const ECSEngine::Point2D cellLoc{origin.x + static_cast<float>(col) * scale,
                                             origin.y + static_cast<float>(row) * scale};

            // The sprite's draw box is relative to the entity location, so it starts at the cell's
            // top-left and is one tile wide and tall. Parallax is per-sprite: the caller passes the
            // band's speed, and the world/player default to the play plane so the floor stays under
            // the feet that the physics has resting on it.
            // The three sky bands run through the vignette shader, which darkens the screen edges so
            // the play area reads as lit from the middle. The world and player stay unshaded: a
            // vignette over the tiles would dim the ground under the player's feet.
            const bool isSky = layer == kLayerSkyBack || layer == kLayerSkyFar ||
                               layer == kLayerSkyMid || layer == kLayerSkyNear;
            ECSEngine::SpriteComponent sprite{c[symbol].id, {ECSEngine::Point2D{0.0f, 0.0f}, scale, scale},
                                              true, layer, isSky ? "vignette" : "", parallax, parallaxY};
            ECSEngine::LocationComponent loc{cellLoc};

            const ECSEngine::EntityID id = entityManager.CreateEntity("tile");

            entityManager.template AddComponent<ECSEngine::LocationComponent>(id, loc);


            // The spawner tile is a marker: no sprite of its own, just a SpawnComponent that the
            // spawn system counts down to make zombies. The world map draws it as a zombie frame.
            if (symbol == 'S') {
                ECSEngine::SpawnComponent spawner{};
                spawner.entityID = id;
                spawner.spawnTextureID = c['S'].id;
                spawner.spawnType = "zombie";
                spawner.timeToNextSpawn = 0;  // first zombie after a full interval, not immediately
                spawner.timeBetweenSpawns = kSpawnInterval;
                // A lifetime handful per spot, and only while the player is close. Standing in one
                // place spends its few spawns and then has nothing more to give, so the quota can
                // only be filled by moving forward through the level.
                spawner.totalSpawns = 6;
                spawner.activeRadius = kSpawnerRadius;

                entityManager.template AddComponent<ECSEngine::SpawnComponent>(id, spawner);
                continue;
            
            // C is the symbol for a check point tile.
            } else if (symbol == 'C') {
                ECSEngine::RespawnComponent respawn{.loc = cellLoc};
                ECSEngine::CollisionComponent collision;
                const auto& info = c[symbol].bounds;
                collision.collisionBox = {info->offset, info->width, info->height};
                collision.staticEntity = true;
                collision.mTag = ECSEngine::CollisionComponent::CHECKPOINT;
                entityManager.template AddComponent<ECSEngine::RespawnComponent>(id,respawn);
                entityManager.template AddComponent<ECSEngine::CollisionComponent>(id,collision);
                entityManager.template AddComponent<ECSEngine::SpriteComponent>(id, sprite);
                continue;
                
            }

            if (hasBounds) {
                const auto& info = c[symbol].bounds;
                ECSEngine::CollisionComponent collision{};
                // Flags and the exit are triggers, not walls: they never block movement, they only
                // need a box the collision pass can overlap against. Everything else is solid.
                collision.staticEntity = (symbol != 'F' && symbol != 'E');
                collision.hazard = (symbol == 'x');
                if (symbol == 'F') collision.mTag = ECSEngine::CollisionComponent::FLAG;
                if (symbol == 'E') collision.mTag = ECSEngine::CollisionComponent::EXIT;
                collision.collisionBox = {info->offset, info->width, info->height};
                entityManager.template AddComponent<ECSEngine::CollisionComponent>(id, collision);
            }

            entityManager.template AddComponent<ECSEngine::SpriteComponent>(id, sprite);


        }
    } 








}

// Builds the world.map into the walkable tile grid the zombie brains path over. Only the world map
// has collisions, so only its blocking tiles become walls; flags, the exit and the spawner are left
// open, the same way they are non-solid in the level. Handed to PathfindingSystem once per scene.
static ECSEngine::PathGrid BuildWorldGrid(const std::string& path) {
    ECSEngine::PathGrid grid;
    std::fstream fs;
    fs.open(std::filesystem::path{path} / std::filesystem::path{"world.map"}, std::fstream::in);
    assert(!fs.fail());
    std::string line;

    // Version line, then a dictionary of "symbol file x y w h offsetX offsetY boxW boxH" rows up to
    // the "map ..." line. A symbol blocks the path unless it is a flag, the exit or the spawner.
    // The spike bed ('x') is tracked separately as a hazard: it blocks the path like a wall, but it
    // must also never be a FOOTING - the empty cells directly above it would otherwise read as
    // standable floor and the pathfinder would walk zombies onto the spikes to their death.
    std::getline(fs, line);
    std::unordered_map<char, bool> solidSymbol;
    std::unordered_map<char, bool> hazardSymbol;
    std::getline(fs, line);
    while (line.substr(0, 3) != "map") {
        std::stringstream row{line};
        std::string sym;
        std::getline(row, sym, ' ');
        if (!sym.empty()) {
            const char s = sym[0];
            solidSymbol[s] = (s != 'F' && s != 'E' && s != 'S');
            hazardSymbol[s] = (s == 'x');
        }
        std::getline(fs, line);
    }

    // "map origin ox oy tile size ... size cols rows": collect the six numbers in order.
    std::array<float, 6> pts = {};
    std::stringstream header{line};
    std::string word;
    size_t i = 0;
    while (header >> word) {
        try {
            pts[i++] = std::stof(word);
        } catch (...) {
        }
    }
    const ECSEngine::Point2D origin{pts[0], pts[1]};
    const float tile = pts[2];
    const int cols = static_cast<int>(pts[4]);
    const int rows = static_cast<int>(pts[5]);

    std::vector<uint8_t> solid(static_cast<size_t>(cols) * static_cast<size_t>(rows), 0);
    std::vector<uint8_t> hazard(static_cast<size_t>(cols) * static_cast<size_t>(rows), 0);
    for (int r = 0; r < rows; ++r) {
        std::getline(fs, line);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        for (int c = 0; c < cols && c < static_cast<int>(line.size()); ++c) {
            const char sym = line[static_cast<size_t>(c)];
            const size_t at = static_cast<size_t>(r) * static_cast<size_t>(cols) +
                              static_cast<size_t>(c);
            const auto found = solidSymbol.find(sym);
            // '.' and unknown symbols are empty; a known solid symbol marks the cell.
            if (found != solidSymbol.end() && found->second) solid[at] = 1;
            const auto haz = hazardSymbol.find(sym);
            if (haz != hazardSymbol.end() && haz->second) hazard[at] = 1;
        }
    }

    grid.Build(cols, rows, tile, origin, solid);
    grid.SetHazards(hazard);
    return grid;
}

// Stand-in for the nemesis body until we pick a dedicated sprite together. It is the large orange
// horned creature from the enemies sheet, drawn at 2.5x a tile so it reads as an imposing boss.
static constexpr float kBossSize = 160.0f;  // 2.5 tiles at 64 units each
static ECSEngine::SpriteID BossSprite(ECSEngine::SpriteManager& sm) {
    return sm.RegisterTexture(gResourcePath + "/spritesheet-enemies-default.png",
                              ECSEngine::Rect{ECSEngine::Point2D{448.0f, 0.0f}, 64.0f, 64.0f});
}

// A flat arena as a tiny map: a stone floor with walls on both ends and two pillars to break up the
// space. Built from the same tile sheet the level uses, so the art matches. Returns the solid grid
// for the boss's pathing, in the same form BuildWorldGrid produces.
static ECSEngine::PathGrid BuildArena(ECSEngine::SpriteManager& sm,
                                      ECSEngine::EntityManager<COMPONENTS>& em) {
    // The room is exactly the window: 16 x 12 tiles at 64 units is 1024 x 768, so the camera sits
    // still and shows the whole arena at once. '#' wall, 'P' pillar, '.' open.
    constexpr int cols = 16;
    constexpr int rows = 12;
    constexpr float tile = 64.0f;
    const char* layout[rows] = {
        "#..............#",
        "#..............#",
        "#....PP........#",
        "#..............#",
        "#..............#",
        "#........PP....#",
        "#..............#",
        "#..............#",
        "#..............#",
        "#..............#",
        "#..............#",
        "################",
    };
    // Two floor tiles from the tiles sheet: a wave (the level's ground) and a brick, so the arena
    // reads as a different room.
    const ECSEngine::SpriteID floor = sm.RegisterTexture(
        gResourcePath + "/spritesheet-tiles-default.png",
        ECSEngine::Rect{ECSEngine::Point2D{128.0f, 64.0f}, 64.0f, 64.0f});
    const ECSEngine::SpriteID brick = sm.RegisterTexture(
        gResourcePath + "/spritesheet-tiles-default.png",
        ECSEngine::Rect{ECSEngine::Point2D{1024.0f, 960.0f}, 64.0f, 64.0f});

    std::vector<uint8_t> solid(static_cast<size_t>(cols) * rows, 0);
    for (int r = 0; r < rows; ++r) {
        const std::string line(layout[r]);
        for (int c = 0; c < cols; ++c) {
            const char chr = line.at(static_cast<size_t>(c));
            if (chr == '.') continue;
            const bool isPillar = chr == 'P';
            if (isPillar || chr == '#')
                solid[static_cast<size_t>(r) * cols + static_cast<size_t>(c)] = 1;

            const ECSEngine::EntityID id = em.CreateEntity("arena-tile");
            ECSEngine::SpriteComponent sprite{isPillar ? brick : floor,
                                              {ECSEngine::Point2D{0.0f, 0.0f}, tile, tile}, true,
                                              kLayerWorld, "", 1.0f};
            ECSEngine::LocationComponent loc{
                ECSEngine::Point2D{static_cast<float>(c) * tile, static_cast<float>(r) * tile}};
            ECSEngine::CollisionComponent col{};
            col.staticEntity = true;
            col.collisionBox = {{0.0f, 0.0f}, tile, tile};
            em.AddComponent<ECSEngine::SpriteComponent>(id, sprite);
            em.AddComponent<ECSEngine::LocationComponent>(id, loc);
            em.AddComponent<ECSEngine::CollisionComponent>(id, col);
        }
    }
    ECSEngine::PathGrid grid;
    grid.Build(cols, rows, tile, {0.0f, 0.0f}, solid);
    return grid;
}

// Registers three voice-line files from one folder and returns their paths, which the player's
// DialogueComponent picks from. RegisterSound is idempotent, so building a second gameplay scene does
// not reload them. The filenames are the ones the royalty-free pack shipped with, not "1/2/3", so the
// caller passes them explicitly.
static std::array<std::string, 3> LoadVoiceLines(const std::string& folder,
                                                const std::array<std::string, 3>& names,
                                                ECSEngine::SoundManager& sounds) {
    std::array<std::string, 3> lines;
    for (size_t i = 0; i < lines.size(); ++i) {
        lines[i] = folder + "/" + names[i];
        sounds.RegisterSound(lines[i], lines[i]);
    }
    return lines;
}

// The three kill voice lines, the three death lines and the three spawn lines, by their real filenames.
static const std::array<std::string, 3> kKillLineFiles{"1.mp3", "2.mp3", "3.mp3"};
static const std::array<std::string, 3> kDeathLineFiles{
    "Damn__that_was_annoying.mp3", "This_really_pisses_me_off(1).mp3", "yeah-this-sucks.mp3"};
static const std::array<std::string, 3> kSpawnLineFiles{
    "good-back-to-work-you-slacker.mp3", "i-m-going-in.mp3",
    "looks-like-it-s-time-for-me-to-go-postal.mp3"};

// Builds a fresh gameplay scene: maps, player, HUD, camera, systems. Called by the menu when the
// player starts. Each call makes a new scene with its own entities, so replaying after a menu start
// begins from a clean level.
static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildGameplay(Engine& engine,
                                                                      const sf::Font& font,
                                                                      const sf::Font& bigFont);

// Builds the pause scene: one full-screen prompt system. Pushed by PauseTriggerSystem over the game.
static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildPause(Engine& engine,
                                                                   const sf::Font& font,
                                                                   const sf::Font& bigFont);

// Builds the menu scene: title, prompt, and a start that pushes a new gameplay scene.
static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildMenu(Engine& engine,
                                                                  const sf::Font& font,
                                                                  const sf::Font& bigFont);

// Builds the win/lose card from a finished run's snapshot. Its "play again" builds a fresh gameplay
// scene, so it needs BuildGameplay -- the two are mutually recursive.
static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildEnd(
    Engine& engine, const ECSEngine::EndSceneSystem<COMPONENTS>::Result& result,
    const sf::Font& font, const sf::Font& bigFont);

// Builds the nemesis arena scene: the boss fight reached after the level, fed the profile recorded
// during it. Its end card reuses BuildEnd, so it is mutually recursive with BuildGameplay too.
static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildBossArena(
    Engine& engine, const ECSEngine::PlayerProfile& profile, int kills, const sf::Font& font,
    const sf::Font& bigFont);

int main(int argc, char* argv[]) {
    gResourcePath = ResolveResourcePath();
    if (argc >= 3 && argv[1] == std::string("-path")) {
        gResourcePath = argv[2];
    }
    // The engine-side spawn code builds its own asset paths; point it at the same folder.
    SpriteUtilities::ResourceRoot() = gResourcePath;
    std::cout << "Usage: " << argv[0] << " [-path resource_path]\n";
    std::cout << "Using resource path: " << gResourcePath << "\n";

    // Engine test code
    Engine engine(1024, 768, "Night of the Horde");
    engine.SetClearColour(kSkyColour);

    // Load sounds. From the editor's own sfx set: a jump for leaving the ground, a footstep for
    // landing, the gem chime for a collected star, the error blip for a wall slide, and a higher
    // jump for the dash.
    {
        auto& sounds = engine.GetSoundManager();
        sounds.RegisterSound(gResourcePath + "/sfx_jump.ogg", ECSEngine::SoundName::kJump);
        sounds.RegisterSound(gResourcePath + "/footstep_grass_003.ogg", ECSEngine::SoundName::kLand);
        sounds.RegisterSound(gResourcePath + "/sfx_gem.ogg", ECSEngine::SoundName::kStar);
        sounds.RegisterSound(gResourcePath + "/error_008.ogg", ECSEngine::SoundName::kWallSlide);
        sounds.RegisterSound(gResourcePath + "/sfx_jump-high.ogg", ECSEngine::SoundName::kDash);
        sounds.RegisterSound(gResourcePath + "/playerSounds/gun.mp3", ECSEngine::SoundName::kGunShot);
        sounds.RegisterSound(gResourcePath + "/playerSounds/bullet_impact.mp3", ECSEngine::SoundName::kImpact);
        sounds.RegisterSound(gResourcePath + "/bullet_hit_body.mp3", ECSEngine::SoundName::kBodyHit);

    }

    // Shaders. tint.frag is the manager's smoke test (a plain multiply) and is not applied to
    // anything; the two the game actually uses are the player's hit flash and the sky's vignette.
    engine.GetShaderManager().RegisterShader(gResourcePath + "/tint.frag", "tint");
    engine.GetShaderManager().RegisterShader(gResourcePath + "/hit_flash.frag", "hit_flash");
    engine.GetShaderManager().RegisterShader(gResourcePath + "/vignette.frag", "vignette");
    assert(engine.GetShaderManager().GetShader("tint") != nullptr);

    // Menu and pause text. DejaVu Sans is bundled with the game and freely redistributable, so the
    // lab machines have it too. Loaded once here and handed to the scenes by reference; both fonts
    // outlive every scene because they are stack locals of main and the engine runs inside main.
    sf::Font uiFont;
    sf::Font titleFont;
    const bool fontOk = uiFont.openFromFile(gResourcePath + "/DejaVuSans-Bold.ttf");
    const bool titleFontOk = titleFont.openFromFile(gResourcePath + "/DejaVuSans-Bold.ttf");
    assert(fontOk && "could not load the UI font");
    assert(titleFontOk && "could not load the title font");
    // Both asserts compile out in a Release build; mark the flags used so it does not warn.
    (void)fontOk;
    (void)titleFontOk;

    // The engine reopens both fonts if the window is recreated (F11), because a font's glyph pages
    // are textures in the OpenGL context that a new window replaces.
    engine.RegisterFont(uiFont, gResourcePath + "/DejaVuSans-Bold.ttf");
    engine.RegisterFont(titleFont, gResourcePath + "/DejaVuSans-Bold.ttf");

    // Start at the menu. The menu's start pushes a fresh gameplay scene; the gameplay scene pushes
    // the pause scene on Escape. Three scenes, each built on demand.
    engine.AddScene(BuildMenu(engine, uiFont, titleFont));
    engine.Run();
    return 0;
}

static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildGameplay(Engine& engine,
                                                                      const sf::Font& font,
                                                                      const sf::Font& bigFont) {
    // Everything the game draws and updates lives in this scene's own entity manager; the engine
    // only owns the window and the shared resources.
    std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> gameplay = engine.MakeScene();
    ECSEngine::EntityManager<COMPONENTS>& entityManager = gameplay->GetEntityManager();
    ECSEngine::SpriteManager& spriteManager = engine.GetSpriteManager();

    // The run's play-style profile. ProfileSystem folds every frame into this; when the player wins
    // and the arena opens, the same object is handed to the nemesis so it fights in a style built
    // from how this run was played.
    auto profile = std::make_shared<ECSEngine::PlayerProfile>();

    // Load maps. The sky is a full-coverage base of far hills, then two bands laid over it: each
    // pass places only its own symbol on its own layer at its own scroll speed. Three distinct
    // speeds are what make the background read as depth; the base is what stops a gap opening
    // between bands when one scrolls faster and leaves the square behind. The world is one pass at
    // the play plane (parallax 1.0), so it moves exactly with the player.
    // Four stacked background layers from the SpritePilot desert pack (CC0). Each is one row of a
    // 12-cell-wide map, so the strip is 12 x 384 x 4 = 18,432 world units across, far wider than the
    // level; the art repeats sideways without a seam. They are drawn biggest-to-smallest and each
    // scrolls at its own speed so they slide against one another. Vertically they are pinned
    // (parallaxY 0): the camera follows the player's jumps, and a band that moved with it would bob
    // and slide the sky out of frame. The horizon stays put. The grid scale is 4 so the 384-pixel art
    // fills the screen at four times its native size.
    LoadMap(spriteManager, entityManager, gResourcePath, "bg-sky.map",  kLayerSkyBack, kParallaxBack, '\0', 0.0f, 1536.0f);
    LoadMap(spriteManager, entityManager, gResourcePath, "bg-far.map",  kLayerSkyFar,  kParallaxFar,  '\0', 0.0f, 1536.0f);
    LoadMap(spriteManager, entityManager, gResourcePath, "bg-mid.map",  kLayerSkyMid,  kParallaxMid,  '\0', 0.0f, 1536.0f);
    LoadMap(spriteManager, entityManager, gResourcePath, "bg-near.map", kLayerSkyNear, kParallaxNear, '\0', 0.0f, 1536.0f);
    LoadMap(spriteManager, entityManager, gResourcePath, "world.map", kLayerWorld);
    // Load maps
    // Layer order: sky behind the world, gameplay sprites in front of both. The parallax factor in
    // SpriteSystem is derived from the layer, so the sky drifts slower than the level.

    // The scene has its own WindowManager (sharing the engine's window). The camera belongs to the
    // scene now, so the view centre and scale are set there, not on the engine.
    engine.GetWindowManager().SetFramerateLimit(30);
    gameplay->GetWindowManager().SetWorldScale(1);
    gameplay->GetWindowManager().SetWorldCenter({kPlayerStartX, kCameraY});

    // Place player. The player is one entity carrying Location, Movement, Sprite, Collision,
    // Gravity, Input, CameraShake, Respawn, Click and its walk animation. There is no Player class
    // -- the systems find it by asking which entities have the components they need.
    ECSEngine::EntityID player = 0;
    {
        // The player has a two-frame walk cycle for each direction plus a single standing frame. The
        // animation component swaps the sprite's id between these; the sprite's box stays put.
        player = entityManager.CreateEntity("player");

        ECSEngine::MovementAnimationComponent playerAnimations = SpriteUtilities::GetPlayerMovementAnimation(gResourcePath + SpriteUtilities::playerPath, engine.GetSpriteManager());
        // The reason we have a specialized function for getting the MovementAnimation component of the PLAYER
        // Is that I made a mistake in that the player's sprites for looking left/right arent the same size as its stationary sprite
        // So this function incorporates the hardcoded pixel sizes of the left/right sprites.
        // Reaaally bad practice but it works for now and it won't affect anything else.
        const ECSEngine::SpriteID stationarySprite = playerAnimations.GetStationarySprite();

        ECSEngine::LocationComponent playerLoc{{kPlayerStartX, kPlayerStartY}};
        ECSEngine::MovementComponent playerMove{{0.0f, 0.0f}};
        constexpr float kMultipliedPlayerSizex = SpriteUtilities::kPlayerSizeX;
        constexpr float kMultipliedPlayerSizey = SpriteUtilities::kPlayerSizeY;
        // The player is the one sprite that runs through the hit-flash shader: a flash of white
        // when a zombie or a spike takes a life. The shader draws the sprite normally while the
        // HitFlashComponent's strength is 0, so the cost is one extra draw path, not a visible
        // change in the common case.
        ECSEngine::SpriteComponent playerSpriteComp{
            stationarySprite, {ECSEngine::Point2D{0.0f, 0.0f}, kMultipliedPlayerSizex, kMultipliedPlayerSizey}, true,
            kLayerPlayer, "hit_flash"};

        ECSEngine::CollisionComponent playerCollision{};
        playerCollision.collisionBox = {{0.0f, 0.0f}, kMultipliedPlayerSizex, kMultipliedPlayerSizey};
        playerCollision.doesDamage = false;
        playerCollision.mTag = ECSEngine::CollisionComponent::PLAYER;
        ECSEngine::GravityComponent playerGravity{{0.0f, 1.0f}};
        ECSEngine::InputComponent playerInput{player};
        ECSEngine::CameraShake playerShake{};
        ECSEngine::RespawnComponent playerSpawn{{kPlayerStartX, kPlayerStartY}};
        ECSEngine::ClickComponent playerClick;
        playerClick.isClicked = false;
        playerClick.wasClicked = false;
        playerClick.bulletID = engine.GetSpriteManager().RegisterTexture(gResourcePath + "/bullet.png", {{0.0f,0.0f}, 5.0f,5.0f});

        const std::string playerSoundsPath = gResourcePath + "/playerSounds";
        const auto killLines =
            LoadVoiceLines(playerSoundsPath + "/Kill", kKillLineFiles, engine.GetSoundManager());
        const auto deathLines =
            LoadVoiceLines(playerSoundsPath + "/Killed", kDeathLineFiles, engine.GetSoundManager());
        const auto spawnLines =
            LoadVoiceLines(playerSoundsPath + "/Spawned In", kSpawnLineFiles, engine.GetSoundManager());
        ECSEngine::DialogueComponent playerDialogue(deathLines, spawnLines, killLines);

        entityManager.AddComponent<ECSEngine::MovementAnimationComponent>(player, playerAnimations);
        entityManager.AddComponent<ECSEngine::LocationComponent>(player, playerLoc);
        entityManager.AddComponent<ECSEngine::MovementComponent>(player, playerMove);
        entityManager.AddComponent<ECSEngine::SpriteComponent>(player, playerSpriteComp);
        entityManager.AddComponent<ECSEngine::CollisionComponent>(player, playerCollision);
        entityManager.AddComponent<ECSEngine::GravityComponent>(player, playerGravity);
        entityManager.AddComponent<ECSEngine::InputComponent>(player, playerInput);
        entityManager.AddComponent<ECSEngine::CameraShake>(player, playerShake);
        entityManager.AddComponent<ECSEngine::RespawnComponent>(player, playerSpawn);
        entityManager.AddComponent<ECSEngine::ClickComponent>(player, playerClick);
        entityManager.AddComponent<ECSEngine::DialogueComponent>(player, playerDialogue);

        // Off by default; the collision system starts it when a hit takes a life.
        ECSEngine::HitFlashComponent playerFlash{};
        entityManager.AddComponent<ECSEngine::HitFlashComponent>(player, playerFlash);
    }

    // Setup score component. The HUD digit sprites come from the tiles sheet, which is where the
    // number glyphs live.
    {
        ECSEngine::ScoreComponent scoreComponent{};
        scoreComponent.score = 0;
        for (int d = 0; d < 10; ++d) {
            // The numerals are one column of the tiles sheet, counting down 9..0 from the top.
            const float cellY = 256.0f + static_cast<float>(9 - d) * 64.0f;
            scoreComponent.digitTextureID[d] = spriteManager.RegisterTexture(
                gResourcePath + "/spritesheet-tiles-default.png",
                ECSEngine::Rect{ECSEngine::Point2D{832.0f, cellY}, 64.0f, 64.0f});
        }

        const ECSEngine::EntityID hud = entityManager.CreateEntity("hud");
        ECSEngine::LocationComponent hudLoc{{8.0f, 8.0f}};
        entityManager.AddComponent<ECSEngine::LocationComponent>(hud, hudLoc);

        // Three digit entities, written by ScoreSystem. They live in screen space, so the camera
        // transform never touches them.
        for (int slot = 0; slot < 3; ++slot) {
            const ECSEngine::EntityID digit = entityManager.CreateEntity("hud-digit");
            ECSEngine::SpriteComponent digitSprite{
                scoreComponent.digitTextureID[0],
                {{hudLoc.loc.x + static_cast<float>(slot) * 30.0f, hudLoc.loc.y}, 32.0f, 32.0f},
                false, kLayerHud, {}};
            ECSEngine::LocationComponent digitLoc{{0.0f, 0.0f}};
            entityManager.AddComponent<ECSEngine::SpriteComponent>(digit, digitSprite);
            entityManager.AddComponent<ECSEngine::LocationComponent>(digit, digitLoc);
            scoreComponent.digitID[slot] = digit;
        }

        entityManager.AddComponent<ECSEngine::ScoreComponent>(hud, scoreComponent);
    }

    // Setup the lives holder. It reuses the score digits' sprites and sits on the right, one digit
    // showing the lives left; the collision system writes the number.
    {
        ECSEngine::LivesComponent livesComponent{};
        livesComponent.lives = 3;
        for (int d = 0; d < 10; ++d) {
            const float cellY = 256.0f + static_cast<float>(9 - d) * 64.0f;
            livesComponent.digitTextureID[d] = spriteManager.RegisterTexture(
                gResourcePath + "/spritesheet-tiles-default.png",
                ECSEngine::Rect{ECSEngine::Point2D{832.0f, cellY}, 64.0f, 64.0f});
        }

        // Screen space, top right, clear of the score on the left.
        const ECSEngine::Point2D livesAt{static_cast<float>(1024) - 48.0f, 8.0f};
        const ECSEngine::EntityID livesDigit = entityManager.CreateEntity("hud-lives");
        ECSEngine::SpriteComponent livesSprite{livesComponent.digitTextureID[3],
                                               {{livesAt.x, livesAt.y}, 32.0f, 32.0f}, false, kLayerHud, {}};
        ECSEngine::LocationComponent livesLoc{{0.0f, 0.0f}};
        entityManager.AddComponent<ECSEngine::SpriteComponent>(livesDigit, livesSprite);
        entityManager.AddComponent<ECSEngine::LocationComponent>(livesDigit, livesLoc);
        livesComponent.digitID = livesDigit;

        const ECSEngine::EntityID livesHolder = entityManager.CreateEntity("lives");
        entityManager.AddComponent<ECSEngine::LivesComponent>(livesHolder, livesComponent);
    }

    // Run rules: the kill quota, the clock, and the exit. The flag total and the exit's world x are
    // read off what the map actually placed, so tuning the map tuning the run.
    {
        ECSEngine::ProgressComponent progress{};
        int flags = 0;
        for (const ECSEngine::Entity& e : entityManager) {
            const ECSEngine::EntityID id = e.GetID();
            if (!entityManager.IsValid(id)) continue;
            if (!entityManager.HasComponent<ECSEngine::CollisionComponent>(id)) continue;
            const auto& col = entityManager.GetComponent<ECSEngine::CollisionComponent>(id);
            if (col.mTag == ECSEngine::CollisionComponent::FLAG) ++flags;
            // The exit marker's world x is the finish line: the run wins when the player reaches it
            // with the quota full. Reading it off the map means moving the E tile moves the goal.
            if (col.mTag == ECSEngine::CollisionComponent::EXIT &&
                entityManager.HasComponent<ECSEngine::LocationComponent>(id))
                progress.exitX = entityManager.GetComponent<ECSEngine::LocationComponent>(id).loc.x;
        }
        progress.flagsTotal = flags;

        const ECSEngine::EntityID progressHolder = entityManager.CreateEntity("progress");
        entityManager.AddComponent<ECSEngine::ProgressComponent>(progressHolder, progress);
    }

    // Setup the effect palettes. These are the only "art" the particles need: a handful of solid
    // colour blocks generated into the atlas, and a splatter picks from them at random. Blood is a
    // dark red ramp, sparks a hot orange, dust a cold grey.
    {
        ECSEngine::ParticleStylesComponent styles{};
        styles.layer = kLayerPlayer;  // in front of the level, behind the HUD
        styles.blood = ECSEngine::Particles::MakeBlockPalette(
            spriteManager, 5, {{150, 20, 20}, {180, 30, 30}, {110, 12, 18}, {200, 60, 50}});
        styles.spark = ECSEngine::Particles::MakeBlockPalette(
            spriteManager, 3, {{255, 220, 120}, {255, 180, 60}, {255, 245, 200}});
        styles.dust = ECSEngine::Particles::MakeBlockPalette(
            spriteManager, 4, {{150, 140, 120}, {120, 110, 95}, {175, 165, 145}});

        const ECSEngine::EntityID stylesHolder = entityManager.CreateEntity("particle-styles");
        entityManager.AddComponent<ECSEngine::ParticleStylesComponent>(stylesHolder, styles);
    }

    // Setup Camera. One camera entity, pinned to the player, with a fixed y from the map.
    {
        const ECSEngine::EntityID camera = entityManager.CreateEntity("camera");

        ECSEngine::CameraComponent cameraComponent{};
        cameraComponent.position = {kPlayerStartX, kCameraY};
        cameraComponent.worldUnitsPerPixel = 1.0f;
        cameraComponent.speed = 1.0f;
        // Look a little below the player so the ground beneath them -- and the platform they are
        // jumping toward -- stays on screen. Clamped to the level's vertical span so the view never
        // leaves the map: top edge is world y 0 (row 0 of the map), bottom is the spike floor, and the
        // window is 768 tall, so the centre may range from 384 (top of the map) to 896-384 = 512.
        cameraComponent.lookDownBias = 90.0f;
        cameraComponent.minCenterY = 384.0f;
        cameraComponent.maxCenterY = 512.0f;

        ECSEngine::CameraFollower follower{};
        follower.entityID = player;

        entityManager.AddComponent<ECSEngine::CameraComponent>(camera, cameraComponent);
        entityManager.AddComponent<ECSEngine::CameraFollower>(camera, follower);
    }

    // Add all systems to the scene, in the order they run.
    auto& sm = gameplay->GetSystemManager();
    sm.AddSystem(std::make_unique<ECSEngine::CollisionLateSystem<COMPONENTS>>());
    // In-app test pilot (only active with the AUTOPLAY env var). It writes the player's own input bits
    // before the InputSystem reads them, so a test drives the real player code without sending any
    // synthetic input to the operating system.
    sm.AddSystem(std::make_unique<ECSEngine::AutoplaySystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::InputSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::GravitySystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::MovementSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::MovementAnimationSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::CollisionSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::ScoreSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::CameraSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::HitFlashSystem<COMPONENTS>>());
    // Folds this frame into the run's play-style profile. Observe-only: it changes nothing.
    sm.AddSystem(std::make_unique<ECSEngine::ProfileSystem<COMPONENTS>>(profile));
    // Ages the particles CollisionSystem spawned this frame, and shrinks them, before they draw.
    sm.AddSystem(std::make_unique<ECSEngine::ParticleSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::SpriteSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::SpawnSystem<COMPONENTS>>());
    // Draws the spawn telegraph lights after the spawn system updates their state, and after the
    // sprite pass so the glow sits on top of the world.
    sm.AddSystem(std::make_unique<ECSEngine::SpawnIndicatorSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::EnemyMovementSystem<COMPONENTS>>());
    // Ali's enemy AI: zombies walk toward the player and stop at ledge edges, using the tile matrix
    // to know where the floor is. Added before the HUD so it only steers, never draws.
    sm.AddSystem(std::make_unique<ECSEngine::AISystem<COMPONENTS>>(GetTileMatrix(gResourcePath, "world.map"), player));
    // A* walker brain, added AFTER the AI so it can take over the key bits when it has a real route.
    // It presses left/right and jump; the InputSystem next frame turns those into real, gravity-driven
    // movement - so a chasing zombie jumps and falls like the player, never floats. It only writes
    // keys, never velocity.
    auto pathSystem = std::make_unique<ECSEngine::PathfindingSystem<COMPONENTS>>();
    pathSystem->SetGrid(BuildWorldGrid(gResourcePath));
    pathSystem->SetBodySize(SpriteUtilities::kZombieSizeX, SpriteUtilities::kZombieSizeY);
    pathSystem->SetPlayerHeight(SpriteUtilities::kPlayerSizeY);
    sm.AddSystem(std::move(pathSystem));
    // Draws the quota bar, timer and flag count over the scene.
    sm.AddSystem(std::make_unique<ECSEngine::HudSystem<COMPONENTS>>(font));
    // Decides win/lose and, on an end, pushes the end card with a snapshot of the run.
    sm.AddSystem(std::make_unique<ECSEngine::GameRulesSystem<COMPONENTS>>(
        [&font, &bigFont, profile](ECSEngine::EngineView<COMPONENTS>* view,
                                   const ECSEngine::ProgressComponent& progress) {
            // The run's kill count, read once. It picks the gun the arena carries in, and it is also
            // what a loss card shows, so both branches below want it.
            const int kills = [&] {
                auto& em = view->GetScene()->GetEntityManager();
                for (const auto& e : em)
                    if (em.IsValid(e.GetID()) && em.template HasComponent<ECSEngine::ScoreComponent>(e.GetID()))
                        return em.template GetComponent<ECSEngine::ScoreComponent>(e.GetID()).score;
                return 0;
            }();
            // A win does not end the game: it opens the nemesis arena, fed the profile of this run
            // and its kills so the earned gun comes along. A loss shows the normal card. This is the
            // hook the bonus hangs on - reach the exit and the boss you have been building a fight
            // against is waiting.
            if (progress.won) {
                view->AddScene(
                    BuildBossArena(*static_cast<Engine*>(view), *profile, kills, font, bigFont));
                view->PopScene();
                return;
            }
            ECSEngine::EndSceneSystem<COMPONENTS>::Result result;
            result.won = false;
            result.kills = kills;
            result.quota = progress.killQuota;
            result.flags = progress.flagsCollected;
            result.flagsTotal = progress.flagsTotal;
            result.secondsUsed = progress.secondsTotal - progress.secondsLeft;
            view->AddScene(BuildEnd(*static_cast<Engine*>(view), result, font, bigFont));
            view->PopScene();
        }));
    // Watches Escape and pushes the pause scene over this one. Added last so the frame that paused
    // still finished resolving the game before the pause screen goes up. The builder captures the
    // fonts by reference; they outlive every scene.
    sm.AddSystem(std::make_unique<ECSEngine::PauseTriggerSystem<COMPONENTS>>(
        [&font, &bigFont](ECSEngine::EngineView<COMPONENTS>* view)
            -> std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> {
            return BuildPause(static_cast<Engine&>(*view), font, bigFont);
        }));
    // Ali's sound system: plays the queued one-shot sound effects for this frame.
    sm.AddSystem(std::make_unique<ECSEngine::SoundSystem<COMPONENTS>>());

    return gameplay;
}

static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildPause(Engine& engine,
                                                                   const sf::Font& font,
                                                                   const sf::Font& bigFont) {
    std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> pause = engine.MakeScene();
    auto& pm = pause->GetSystemManager();
    pm.AddSystem(std::make_unique<ECSEngine::PauseSceneSystem<COMPONENTS>>(font, bigFont));

    // The engine delivers a click by writing it into a ClickComponent, so a scene that wants to
    // react to clicks needs an entity carrying one. The pause screen has no player, so this is a
    // bare catcher at the origin.
    const ECSEngine::EntityID catcher = pause->GetEntityManager().CreateEntity("pause-click");
    ECSEngine::ClickComponent pauseClick{};
    pauseClick.isClicked = false;
    pauseClick.wasClicked = false;
    pause->GetEntityManager().AddComponent<ECSEngine::ClickComponent>(catcher, pauseClick);

    return pause;
}

static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildEnd(
    Engine& engine, const ECSEngine::EndSceneSystem<COMPONENTS>::Result& result,
    const sf::Font& font, const sf::Font& bigFont) {
    std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> end = engine.MakeScene();
    end->GetSystemManager().AddSystem(std::make_unique<ECSEngine::EndSceneSystem<COMPONENTS>>(
        result, font, bigFont,
        [&font, &bigFont](ECSEngine::EngineView<COMPONENTS>* view)
            -> std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> {
            return BuildGameplay(static_cast<Engine&>(*view), font, bigFont);
        }));

    // The end card restarts on a click, which only fires if some entity carries a ClickComponent for
    // the engine to write the click into. Without this the "click to play again" prompt is a lie - the
    // same catcher the menu and pause scenes need.
    const ECSEngine::EntityID catcher = end->GetEntityManager().CreateEntity("end-click");
    ECSEngine::ClickComponent endClick{};
    endClick.isClicked = false;
    endClick.wasClicked = false;
    end->GetEntityManager().AddComponent<ECSEngine::ClickComponent>(catcher, endClick);

    return end;
}

// Builds the nemesis arena: a flat room, the player with two lives, and the boss. Everything the
// fight needs is here, using the systems the level already proved: movement, collision, particles,
// the sprite batcher. The boss's brain and the fight HUD are the only new systems.
static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildBossArena(
    Engine& engine, const ECSEngine::PlayerProfile& profile, int kills, const sf::Font& font,
    const sf::Font& bigFont) {
    std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> arena = engine.MakeScene();
    ECSEngine::EntityManager<COMPONENTS>& em = arena->GetEntityManager();
    ECSEngine::SpriteManager& sm = engine.GetSpriteManager();

    ECSEngine::PathGrid grid = BuildArena(sm, em);

    // Camera: fixed on the arena centre; the room is exactly the window so the view does not scroll.
    arena->GetWindowManager().SetWorldScale(1);
    arena->GetWindowManager().SetWorldCenter({512.0f, 384.0f});

    // --- player, placed on the left of the floor ---
    {
        const ECSEngine::EntityID id = em.CreateEntity("arena-player");
        ECSEngine::MovementAnimationComponent anim =
            SpriteUtilities::GetPlayerMovementAnimation(gResourcePath + SpriteUtilities::playerPath,
                                                        sm);
        ECSEngine::SpriteComponent sprite{
            anim.GetStationarySprite(),
            {ECSEngine::Point2D{0.0f, 0.0f}, SpriteUtilities::kPlayerSizeX,
             SpriteUtilities::kPlayerSizeY},
            true, kLayerPlayer, "hit_flash"};
        ECSEngine::CollisionComponent col{};
        col.mTag = ECSEngine::CollisionComponent::PLAYER;
        col.collisionBox = {{0.0f, 0.0f}, SpriteUtilities::kPlayerSizeX,
                            SpriteUtilities::kPlayerSizeY};
        ECSEngine::ClickComponent click;
        click.isClicked = click.wasClicked = false;
        click.bulletID = sm.RegisterTexture(gResourcePath + "/bullet.png",
                                            {{0.0f, 0.0f}, 5.0f, 5.0f});
        // Standing on the arena floor: the floor row starts at y = 11 * 64, so the player's feet sit
        // there and its top is one player-height above.
        const ECSEngine::Point2D spawn{200.0f, 704.0f - SpriteUtilities::kPlayerSizeY};
        ECSEngine::LocationComponent loc{spawn};
        ECSEngine::MovementComponent move{{0.0f, 0.0f}};
        ECSEngine::GravityComponent gravity{{0.0f, 1.0f}};
        ECSEngine::InputComponent input{id};
        ECSEngine::CameraShake shake{};
        ECSEngine::HitFlashComponent flash{};
        // A death in the arena puts the player back here, like it does in the level.
        ECSEngine::RespawnComponent spawnPoint{spawn};
        // The collision system plays a voice line on death and on a flag grab; give the arena player
        // the same dialogue component the level player has so those calls are valid here too.
        const std::string playerSoundsPath = gResourcePath + "/playerSounds";
        ECSEngine::DialogueComponent dialogue(
            LoadVoiceLines(playerSoundsPath + "/Killed", kDeathLineFiles, engine.GetSoundManager()),
            LoadVoiceLines(playerSoundsPath + "/Spawned In", kSpawnLineFiles, engine.GetSoundManager()),
            LoadVoiceLines(playerSoundsPath + "/Kill", kKillLineFiles, engine.GetSoundManager()));
        em.AddComponent<ECSEngine::MovementAnimationComponent>(id, anim);
        em.AddComponent<ECSEngine::LocationComponent>(id, loc);
        em.AddComponent<ECSEngine::MovementComponent>(id, move);
        em.AddComponent<ECSEngine::SpriteComponent>(id, sprite);
        em.AddComponent<ECSEngine::CollisionComponent>(id, col);
        em.AddComponent<ECSEngine::GravityComponent>(id, gravity);
        em.AddComponent<ECSEngine::InputComponent>(id, input);
        // Carry the run's kill count into the arena. InputSystem::HandleClick reads the first
        // ScoreComponent it finds to pick the gun, so stamping the count here means the fight is
        // fought with the weapon the player actually earned on the way to the exit.
        ECSEngine::ScoreComponent scoreComponent{};
        scoreComponent.score = kills;
        em.AddComponent<ECSEngine::ScoreComponent>(id, scoreComponent);
        em.AddComponent<ECSEngine::CameraShake>(id, shake);
        em.AddComponent<ECSEngine::ClickComponent>(id, click);
        em.AddComponent<ECSEngine::HitFlashComponent>(id, flash);
        em.AddComponent<ECSEngine::RespawnComponent>(id, spawnPoint);
        em.AddComponent<ECSEngine::DialogueComponent>(id, dialogue);
    }

    // --- boss, on the right, with the profile the run produced folded into it ---
    {
        const ECSEngine::EntityID id = em.CreateEntity("nemesis");
        ECSEngine::SpriteComponent sprite{BossSprite(sm),
                                          {ECSEngine::Point2D{0.0f, 0.0f}, kBossSize, kBossSize}, true,
                                          kLayerPlayer, ""};
        ECSEngine::CollisionComponent col{};
        col.mTag = ECSEngine::CollisionComponent::BOSS;
        col.collisionBox = {{20.0f, 30.0f}, kBossSize - 40.0f, kBossSize - 30.0f};
        ECSEngine::NemesisComponent nem;
        nem.tendencies = profile.Read();
        // A hot red orb for its shots, generated into the atlas so no extra art file is needed.
        nem.shotSprite = sm.RegisterBlock(10, 10, sf::Color(255, 110, 60));
        // Hovering on the right of the room, a little above the floor.
        ECSEngine::LocationComponent loc{{760.0f, 470.0f}};
        ECSEngine::MovementComponent move{{0.0f, 0.0f}};
        em.AddComponent<ECSEngine::SpriteComponent>(id, sprite);
        em.AddComponent<ECSEngine::LocationComponent>(id, loc);
        em.AddComponent<ECSEngine::MovementComponent>(id, move);
        em.AddComponent<ECSEngine::CollisionComponent>(id, col);
        em.AddComponent<ECSEngine::NemesisComponent>(id, nem);
    }

    // --- effect palettes, so boss hits, the player's deaths and the projectiles all splatter ---
    {
        ECSEngine::ParticleStylesComponent styles{};
        styles.layer = kLayerPlayer;
        styles.blood = ECSEngine::Particles::MakeBlockPalette(
            sm, 5, {{150, 20, 20}, {180, 30, 30}, {110, 12, 18}, {200, 60, 50}});
        styles.spark = ECSEngine::Particles::MakeBlockPalette(
            sm, 3, {{255, 220, 120}, {255, 180, 60}, {255, 245, 200}});
        styles.dust = ECSEngine::Particles::MakeBlockPalette(
            sm, 4, {{150, 140, 120}, {120, 110, 95}, {175, 165, 145}});
        const ECSEngine::EntityID stylesHolder = em.CreateEntity("arena-particle-styles");
        em.AddComponent<ECSEngine::ParticleStylesComponent>(stylesHolder, styles);
    }

    // --- lives: three, shown as a plain HUD number by the nemesis HUD ---
    {
        ECSEngine::LivesComponent lives{};
        lives.lives = 3;
        // LoseLife writes the lives digit into whatever entity digitID names when a life is lost.
        // There is no digit sprite in the arena (the HUD draws the number), so point it at an empty
        // entity rather than leaving it at 0 - entity 0 is a floor tile, and LoseLife would swap that
        // tile's texture for a digit on the first death.
        lives.digitID = em.CreateEntity("arena-lives-blank");
        const ECSEngine::EntityID id = em.CreateEntity("arena-lives");
        em.AddComponent<ECSEngine::LivesComponent>(id, lives);
    }

    auto& sys = arena->GetSystemManager();
    sys.AddSystem(std::make_unique<ECSEngine::CollisionLateSystem<COMPONENTS>>());
    // Inert unless AUTOPLAY is set; when it is, the pilot fights the boss like a human would. It
    // writes the player's key bits and click, so it must run before InputSystem reads them.
    sys.AddSystem(std::make_unique<ECSEngine::AutoplaySystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::InputSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::NemesisSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::GravitySystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::MovementSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::MovementAnimationSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::CollisionSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::CameraSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::HitFlashSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::ParticleSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::SpriteSystem<COMPONENTS>>());
    sys.AddSystem(std::make_unique<ECSEngine::NemesisHudSystem<COMPONENTS>>(font, bigFont));
    // Decides the fight's end and shows the card. The card's "play again" restarts the level.
    sys.AddSystem(std::make_unique<ECSEngine::NemesisArenaSystem<COMPONENTS>>(
        [&font, &bigFont](ECSEngine::EngineView<COMPONENTS>* view, bool won, int hits) {
            ECSEngine::EndSceneSystem<COMPONENTS>::Result result;
            result.nemesis = true;
            result.won = won;
            result.nemesisHits = hits;
            view->AddScene(BuildEnd(*static_cast<Engine*>(view), result, font, bigFont));
            view->PopScene();
        }));
    // ESC pause works in the arena too, like in the level.
    sys.AddSystem(std::make_unique<ECSEngine::PauseTriggerSystem<COMPONENTS>>(
        [&font, &bigFont](ECSEngine::EngineView<COMPONENTS>* view)
            -> std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> {
            return BuildPause(static_cast<Engine&>(*view), font, bigFont);
        }));

    (void)grid;  // reserved: the boss could path the pillars with this later
    return arena;
}

static std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> BuildMenu(Engine& engine,
                                                                  const sf::Font& font,
                                                                  const sf::Font& bigFont) {
    std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> menu = engine.MakeScene();
    auto& mm = menu->GetSystemManager();
    // The menu builds a fresh gameplay scene on start. Capture the fonts by reference; they outlive
    // every scene (they are locals of main), so the callbacks stay valid.
    mm.AddSystem(std::make_unique<ECSEngine::MenuSceneSystem<COMPONENTS>>(
        font, bigFont,
        [&font, &bigFont](ECSEngine::EngineView<COMPONENTS>* view)
            -> std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> {
            return BuildGameplay(static_cast<Engine&>(*view), font, bigFont);
        }));

    // Same click catcher the pause screen needs: "click to begin" only works if some entity in this
    // scene carries a ClickComponent for the engine to write the click into.
    const ECSEngine::EntityID catcher = menu->GetEntityManager().CreateEntity("menu-click");
    ECSEngine::ClickComponent menuClick{};
    menuClick.isClicked = false;
    menuClick.wasClicked = false;
    menu->GetEntityManager().AddComponent<ECSEngine::ClickComponent>(catcher, menuClick);

    return menu;
}
