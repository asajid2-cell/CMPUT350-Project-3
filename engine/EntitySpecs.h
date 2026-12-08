#pragma once
#include <string>
#include <string_view>
#include "SpriteComponent.h"

#include "AnimationComponent.h"
#include "SpriteManager.h"

namespace SpriteUtilities {

    using namespace ECSEngine;

    [[maybe_unused]] static constexpr float kPlayerSizeMultiplier = 2.0f;

    [[maybe_unused]] static constexpr float kPlayerPixelSizeX = 32.0f ;
    [[maybe_unused]] static constexpr float kPlayerPixelSizeY = 58.0f ;

    [[maybe_unused]] static constexpr float kZombiePixelSizeX = 343.0f;
    [[maybe_unused]] static constexpr float kZombiePixelSizeY = 736.0f;

    [[maybe_unused]] static constexpr float kPlayerSizeX = kPlayerPixelSizeX * kPlayerSizeMultiplier;
    [[maybe_unused]] static constexpr float kPlayerSizeY = kPlayerPixelSizeY * kPlayerSizeMultiplier;

    // The zombies share the player's on-screen scale; only the source-pixel size differs.
    [[maybe_unused]] static constexpr float kZombieSizeX = kPlayerSizeX;
    [[maybe_unused]] static constexpr float kZombieSizeY = kPlayerSizeY;

    // The resource folder the game is running against. main sets it from -path; everything that
    // builds an asset path asks for it here instead of hardcoding "assets".
    inline std::string& ResourceRoot() {
        static std::string root = "assets";
        return root;
    }

    // Paths relative to the resource folder, so they still work when -path points the game at a
    // copy of assets somewhere else.
    [[maybe_unused]] inline const std::string playerPath = "/player";
    [[maybe_unused]] inline const std::string zombiePath = "/zombie";

    [[maybe_unused]] inline const std::string stationaryPath = playerPath + "/stationary.png";

    [[maybe_unused]] static auto GetAnimations = [](const std::string& direction, const std::string& playerPath ,SpriteManager& spriteManager, float pixelSizeX, float pixelSizeY) -> Animation {
            auto first = spriteManager.RegisterTexture(playerPath + direction + "/1.png", {{0.0f,0.0f}, pixelSizeX, pixelSizeY});
            auto second = spriteManager.RegisterTexture(playerPath + direction + "/2.png", {{0.0f,0.0f}, pixelSizeX, pixelSizeY});            
            return {first,second};
        };

    [[maybe_unused]] static auto GetPlayerAnimations = [](const std::string& direction, const std::string& playerPath ,SpriteManager& spriteManager) -> Animation {
            auto first = spriteManager.RegisterTexture(playerPath + direction + "/1.png", {{0.0f,0.0f}, 41.0f, 58.0f});
            auto second = spriteManager.RegisterTexture(playerPath + direction + "/2.png", {{0.0f,0.0f}, 53.0f, 58.0f});            
            return {first,second};
        };

    [[maybe_unused]] static auto GetStationaryPlayer = [](SpriteManager& spriteManager) -> SpriteID {
        auto stationarySprite = spriteManager.RegisterTexture(
            stationaryPath,
            Rect{Point2D{0.0f, 0.0f}, kPlayerSizeX, kPlayerSizeY});
            return stationarySprite;
    };

    [[maybe_unused]] static MovementAnimationComponent GetMovementAnimation(const std::string& playerPath ,SpriteManager& spriteManager, float pixelSizeX, float pixelSizeY, const int& time_step = 1){
        // WARNING: Assumes that the sprite sizes for both left,right, and stationary are all the same.
        Animation left = GetAnimations("/Left", playerPath, spriteManager, pixelSizeX,  pixelSizeY);
        Animation right = GetAnimations("/Right", playerPath, spriteManager, pixelSizeX,  pixelSizeY);
        SpriteID stationary = spriteManager.RegisterTexture(playerPath + "/stationary.png", {{0.0f,0.0f}, pixelSizeX, pixelSizeY});
        return MovementAnimationComponent(left,right,stationary,time_step);
    }


    [[maybe_unused]] static MovementAnimationComponent GetPlayerMovementAnimation(const std::string& playerPath ,SpriteManager& spriteManager){
        // WARNING: Assumes that the sprite sizes for both left,right, and stationary are all the same.
        Animation left = GetPlayerAnimations("/Left", playerPath, spriteManager);
        Animation right = GetPlayerAnimations("/Right", playerPath, spriteManager);
        SpriteID stationary = spriteManager.RegisterTexture(playerPath + "/stationary.png", {{0.0f,0.0f}, kPlayerPixelSizeX, kPlayerPixelSizeY});
        return MovementAnimationComponent(left,right,stationary);
    }


}