#pragma once

#include <unordered_map>

#include "Entity.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "SpriteComponent.h"
#include "SpriteManager.h"
#include <SFML/Graphics/Sprite.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <array>
namespace ECSEngine {
constexpr size_t AnimationSize{2}; // # of sprites for each Animation
using Animation = std::array<SpriteID, AnimationSize>; 

class MovementAnimationComponent{
    public:


    enum class CurrentState{ // is the entity stationary, moving left or right?
        STATIONARY,
        LEFT,
        RIGHT,
    };

    MovementAnimationComponent(const Animation& LeftAnimation, const Animation& RightAnimation, const SpriteID& StationarySprite)
    : mLeftAnimation{LeftAnimation}, mRightAnimation{RightAnimation}, mStationary{StationarySprite}, currentAnimationStep{0} {}

    MovementAnimationComponent() = default;

    void IncrementAnimation(SpriteID& sprite) {
        if (mState == CurrentState::LEFT) IncrementLeftAnimation(sprite);
        else if (mState == CurrentState::RIGHT) IncrementRightAnimation(sprite);
    }

    void ResetState(SpriteID& sprite, const CurrentState& state) {
        mState = state;
        currentAnimationStep = 0;
        switch (mState) {
            case CurrentState::STATIONARY: sprite = mStationary; break;
            case CurrentState::LEFT: sprite = mLeftAnimation[currentAnimationStep]; break;
            case CurrentState::RIGHT: sprite = mRightAnimation[currentAnimationStep]; break;
        } return;
    }

    const CurrentState& GetCurrentState() const {
        return mState;
    }

    private:
    
    inline void IncrementLeftAnimation(SpriteID& sprite) {
        sprite = mLeftAnimation[IncrementStep()];
    }


    inline void IncrementRightAnimation(SpriteID& sprite) {
        sprite = mRightAnimation[IncrementStep()];
    }

    inline size_t& IncrementStep() {
        return currentAnimationStep = (currentAnimationStep + 1) % AnimationSize;
    }

    Animation mLeftAnimation;
    Animation mRightAnimation;
    SpriteID mStationary; // SpriteID for stationary sprite
    size_t currentAnimationStep;
    CurrentState mState;


    



};

}  // namespace ECSEngine
