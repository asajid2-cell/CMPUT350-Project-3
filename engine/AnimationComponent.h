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

    MovementAnimationComponent(const Animation& LeftAnimation, const Animation& RightAnimation, const SpriteID& StationarySprite, const int& step = 1)
    : mLeftAnimation{LeftAnimation}, mRightAnimation{RightAnimation}, mStationary{StationarySprite}, currentAnimationStep{0}, mStep(step) {}

    MovementAnimationComponent() = default;

    void IncrementAnimation(SpriteID& sprite) {
        if (currentStep == 0) {
        if (mState == CurrentState::LEFT) IncrementLeftAnimation(sprite);
        else if (mState == CurrentState::RIGHT) IncrementRightAnimation(sprite);
        }

        currentStep = (currentStep - 1) % mStep;
    }

    void ResetState(SpriteID& sprite, const CurrentState& state) {
        mState = state;
        currentAnimationStep = 0;
        currentStep = 0;
        switch (mState) {
            case CurrentState::STATIONARY: sprite = mStationary; break;
            case CurrentState::LEFT: sprite = mLeftAnimation[currentAnimationStep]; break;
            case CurrentState::RIGHT: sprite = mRightAnimation[currentAnimationStep]; break;
        } return;
    }

    const CurrentState& GetCurrentState() const {
        return mState;
    }

    // The frame drawn when the entity is standing still. The sprite component is built from this
    // before the entity is added, so the animation has to hand it out.
    SpriteID GetStationarySprite() const {
        return mStationary;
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
    int mStep;
    int currentStep;


    



};

}  // namespace ECSEngine
