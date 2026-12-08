#include <cassert>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "../cmake-build-debug/_deps/harfbuzz-src/src/hb-cplusplus.hh"
#include "AnimationComponent.h"
#include "AISystem.h"
#include "CameraSystem.h"
#include "CollisionComponent.h"
#include "CollisionLateSystem.h"
#include "CollisionSystem.h"
#include "ECSEngine.h"
#include "EnemyMovementSystem.h"
#include "EntityManager.h"
#include "EntitySpecs.h"
#include "GravitySystem.h"
#include "InputComponent.h"
#include "InputSystem.h"
#include "LivesComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "Matrix.h"
#include "MovementAnimationSystem.h"
#include "MovementSystem.h"
#include "ScoreComponent.h"
#include "ScoreSystem.h"
#include "SoundNames.h"
#include "SpawnComponent.h"
#include "SpawnSystem.h"
#include "SpriteComponent.h"
#include "SpriteManager.h"
#include "SpriteSystem.h"
#include <memory>
#include <SFML/Graphics/Texture.hpp>

// Where the asset folder lives at run time. Overridable with -path so the exe can be pointed at a
// copy of assets from anywhere; the default matches the copy CMake makes next to the build.
std::string gResourcePath = "assets";

// Frames between star spawns, and how many stars stay alive at once.
static constexpr int kSpawnInterval = 30;

// Where the player starts. The floor is row 10 of world.map (y = 640) and the player is one tile
// tall, so spawning at y = 576 puts it one tile clear of the ground.


static constexpr float kPlayerStartX = 64.0f * 6.0f;
static constexpr float kPlayerStartY = 64.0f * 7.0f;



// The camera never moves in y. The level is 14 rows of 64-unit tiles (896 tall) and the window is
// 768, so a centre of 512 frames rows 2..13 -- the playable half.
static constexpr float kCameraY = 512.0f;

// Draw layers, low to high. The sprite system uses these for both sorting and parallax, so the sky
// is the slowest-moving layer and the HUD sits on top.
static constexpr int kLayerSky = 0;
static constexpr int kLayerWorld = 2;
static constexpr int kLayerPlayer = 3;
static constexpr int kLayerHud = 4;

// How fast the sky scrolls against the camera, as a fraction of the play plane. Below 1.0 so the
// background drifts behind the level instead of moving with it.
static constexpr float kSkyParallax = 0.25f;

#define COMPONENTS                                                                             \
    ECSEngine::LocationComponent, ECSEngine::MovementComponent, ECSEngine::CollisionComponent, \
        ECSEngine::SpriteComponent, ECSEngine::SpawnComponent, ECSEngine::CameraComponent,     \
        ECSEngine::CameraFollower, ECSEngine::InputComponent, ECSEngine::GravityComponent,     \
        ECSEngine::CameraShake, ECSEngine::ScoreComponent, ECSEngine::RespawnComponent,        \
        ECSEngine::LivesComponent,                                                              \
        ECSEngine::MovementAnimationComponent, ECSEngine::ClickComponent, ECSEngine::FromSpawnComponent, \
        ECSEngine::TimedInputComponent
using Engine = ECSEngine::ECSEngine<COMPONENTS>;

// Loads one .map file into the engine. A dictionary of 1 is sprites only (the sky layer); 2 adds a
// collision box per sprite (the world). Every grid cell becomes an entity at its world position,
// and the spawner symbol S gets a SpawnComponent instead of a collider.
std::unique_ptr<Matrix<bool>> LoadMap(ECSEngine::SpriteManager& spriteManager, ECSEngine::EntityManager<COMPONENTS>& entityManager,
             const std::string& path, const std::string& file, int layer) {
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


        std::vector<float> pts(hasBounds ? 8 : 4,0.0f);
        for (auto& f : pts) assert(line_stream >> f);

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
    auto originX = static_cast<int>(pts[0]);
    auto originY = static_cast<int>(pts[1]);

    auto tileSizeX = static_cast<int>(pts[2]);
    auto tileSizeY = static_cast<int>(pts[3]);

    auto tileCountX = static_cast<int>(pts[4]);
    auto tileCountY = static_cast<int>(pts[5]);


    ECSEngine::Point2D origin{pts[0], pts[1]};
    float scale = pts[2]; // WARNING: assuming that given tile <width> <height>, <width> = <height>. Because our scaling doest change between x adn y
    ECSEngine::Point2D worldTileSize{pts[4], pts[5]};
    ECSEngine::Point2D tileSize{pts[2], pts[3]};
    std::unique_ptr<Matrix<bool>> Tiles(std::make_unique<Matrix<bool>>(tileCountY, tileCountX, tileSizeX, tileSizeY, false));

    
    for (size_t row = 0; row < static_cast<size_t>(pts[5]); ++row) {
        std::getline(fs, line);
        // Same CRLF trim as above: a carriage return would make the row one character too long.
        if (!line.empty() && line.back() == '\r') line.pop_back();
        assert(line.size() == static_cast<size_t>(pts[4]));

        for (size_t col = 0; col < static_cast<size_t>(pts[4]); ++col) {
            const char symbol = line[col];
            // A '.' or an undefined character is not in the dictionary, so nothing is placed there.
            if (c.find(symbol) == c.end()) continue;

            // The grid cell's world position. Every entity gets its own location, which is what
            // the sprite and collision systems treat as the entity's origin.
            const ECSEngine::Point2D cellLoc{origin.x + static_cast<float>(col) * scale,
                                             origin.y + static_cast<float>(row) * scale};

            // The sprite's draw box is relative to the entity location, so it starts at the cell's
            // top-left and is one tile wide and tall. The sky layer is the only one that scrolls
            // slower than the play plane; the world has to move exactly with the player, or the
            // floor slides out from under the feet that the physics has resting on it.
            const float parallax = layer == kLayerSky ? kSkyParallax : 1.0f;
            ECSEngine::SpriteComponent sprite{c[symbol].id, {ECSEngine::Point2D{0.0f, 0.0f}, scale, scale},
                                              true, layer, {}, parallax};
            ECSEngine::LocationComponent loc{cellLoc};

            const ECSEngine::EntityID id = entityManager.CreateEntity("tile");

            // The spawner tile is a marker: no sprite of its own, just a SpawnComponent that the
            // spawn system counts down to make zombies. The world map draws it as a zombie frame.
            if (symbol == 'S') {
                ECSEngine::SpawnComponent spawner{};
                spawner.entityID = id;
                spawner.spawnTextureID = c['S'].id;
                spawner.spawnType = "zombie";
                spawner.timeToNextSpawn = 0;  // first zombie after a full interval, not immediately
                spawner.timeBetweenSpawns = kSpawnInterval;
                spawner.totalSpawns = 5;  // keep spawning for the whole session

                entityManager.template AddComponent<ECSEngine::SpawnComponent>(id, spawner);
                entityManager.template AddComponent<ECSEngine::LocationComponent>(id, loc);
                continue;
            }

            entityManager.template AddComponent<ECSEngine::SpriteComponent>(id, sprite);
            entityManager.template AddComponent<ECSEngine::LocationComponent>(id, loc);

            if (hasBounds) {
                const auto& info = c[symbol].bounds;
                ECSEngine::CollisionComponent collision{};
                collision.staticEntity = true;
                // The x sheet is the spike bed. It is still solid (the movement code resolves against
                // it), but anything that touches it dies instead of resting on it.
                collision.hazard = (symbol == 'x');
                collision.collisionBox = {info->offset, info->width, info->height};
                entityManager.template AddComponent<ECSEngine::CollisionComponent>(id, collision);
                (*Tiles)(row,col) = true;
            }


        }
    } return Tiles;








}

int main(int argc, char* argv[]) {
    if (argc >= 3 && argv[1] == std::string("-path")) {
        gResourcePath = argv[2];
    }
    // The engine-side spawn code builds its own asset paths; point it at the same folder.
    SpriteUtilities::ResourceRoot() = gResourcePath;
    std::cout << "Usage: " << argv[0] << " [-path resource_path]\n";
    std::cout << "Using resource path: " << gResourcePath << "\n";

    // Engine test code
    Engine engine(1024, 768, "Test Engine");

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
    }

    // Shaders. Nothing uses one yet -- the sprite system still draws sprite by sprite -- so this only
    // proves the manager loads a file and hands it back.
    engine.GetShaderManager().RegisterShader(gResourcePath + "/tint.frag", "tint");
    assert(engine.GetShaderManager().GetShader("tint") != nullptr);

    // Create the gameplay scene. Everything the game draws and updates lives in this scene's own
    // entity manager; the engine only owns the window and the shared resources.
    std::shared_ptr<ECSEngine::SceneView<COMPONENTS>> gameplay = engine.MakeScene();
    ECSEngine::EntityManager<COMPONENTS>& entityManager = gameplay->GetEntityManager();
    ECSEngine::SpriteManager& spriteManager = engine.GetSpriteManager();

    // Load maps
    // Layer order: sky behind the world, gameplay sprites in front of both. The parallax factor in
    // SpriteSystem is derived from the layer, so the sky drifts slower than the level.
    LoadMap(spriteManager, entityManager, gResourcePath, "sky.map", kLayerSky);
    auto mapInfo = LoadMap(spriteManager, entityManager, gResourcePath, "world.map", kLayerWorld);

    // The scene has its own WindowManager (sharing the engine's window). The camera belongs to the
    // scene now, so the view centre and scale are set there, not on the engine.
    engine.GetWindowManager().GetWindow()->setFramerateLimit(30);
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
        ECSEngine::SpriteComponent playerSpriteComp{
            stationarySprite, {ECSEngine::Point2D{0.0f, 0.0f}, kMultipliedPlayerSizex, kMultipliedPlayerSizey}, true,
            kLayerPlayer, {}};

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

    // Setup Camera. One camera entity, pinned to the player, with a fixed y from the map.
    {
        const ECSEngine::EntityID camera = entityManager.CreateEntity("camera");

        ECSEngine::CameraComponent cameraComponent{};
        cameraComponent.position = {kPlayerStartX, kCameraY};
        cameraComponent.worldUnitsPerPixel = 1.0f;
        cameraComponent.speed = 1.0f;

        ECSEngine::CameraFollower follower{};
        follower.entityID = player;

        entityManager.AddComponent<ECSEngine::CameraComponent>(camera, cameraComponent);
        entityManager.AddComponent<ECSEngine::CameraFollower>(camera, follower);
    }

    // Add all systems to the scene, in the order they run.
    auto& sm = gameplay->GetSystemManager();
    sm.AddSystem(std::make_unique<ECSEngine::CollisionLateSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::InputSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::GravitySystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::MovementSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::MovementAnimationSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::CollisionSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::ScoreSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::CameraSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::SpriteSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::SpawnSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::EnemyMovementSystem<COMPONENTS>>());
    sm.AddSystem(std::make_unique<ECSEngine::AISystem<COMPONENTS>>(mapInfo, player));

    engine.AddScene(gameplay);
    engine.Run();
    return 0;
}
