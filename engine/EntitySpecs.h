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

    [[maybe_unused]] static constexpr float kZombiePixelSizeX = 349.0f;
    [[maybe_unused]] static constexpr float kZombiePixelSizeY = 736.0f;

    [[maybe_unused]] static constexpr float kPlayerSizeX = kPlayerPixelSizeX * kPlayerSizeMultiplier;
    [[maybe_unused]] static constexpr float kPlayerSizeY = kPlayerPixelSizeY * kPlayerSizeMultiplier;

    [[maybe_unused]] const std::string gResourcePath = "assets";
    [[maybe_unused]] const std::string playerPath = gResourcePath + "/player";
    [[maybe_unused]] const std::string zombiePath = gResourcePath + "/zombie";

    [[maybe_unused]] const std::string stationaryPath = playerPath + "/stationary.png";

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

    [[maybe_unused]] static MovementAnimationComponent GetMovementAnimation(const std::string& playerPath ,SpriteManager& spriteManager, float pixelSizeX, float pixelSizeY){
        Animation left = GetAnimations("/Left", playerPath, spriteManager, pixelSizeX,  pixelSizeY);
        Animation right = GetAnimations("/Right", playerPath, spriteManager, pixelSizeX,  pixelSizeY);
        SpriteID stationary = spriteManager.RegisterTexture(playerPath + "/stationary.png", {{0.0f,0.0f}, pixelSizeX, pixelSizeY});
        return MovementAnimationComponent(left,right,stationary);
    }   


}