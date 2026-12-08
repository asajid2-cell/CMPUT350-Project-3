#pragma once

#include <algorithm>
#include <cmath>
#include <deque>

#include "MathUtil.h"

namespace ECSEngine {

// A soft guess at where the player is about to be, built from their recent movement. The nemesis
// aims at a blend of the player's real position and this guess, so it often leads the player - but
// the guess is only ever a nudge, so a player who changes direction breaks it and slips through.
//
// The whole thing is pure math over a short rolling window of samples: no game state, no randomness
// the caller cannot see. That is what makes it unit-testable - push a straight run and the guess
// points straight; push a reversal and the guess is wrong on purpose.
//
// The design rule from the brief: it is NOT a future-sight cheat. It extrapolates the trend it has
// seen, weighted by how consistent that trend is. A player moving steadily is predicted well; a
// player juking is predicted poorly, which is the counterplay.
class MovementPredictor {
public:
    // How many frames of history to keep. At the fixed 30 fps this is about two-thirds of a second -
    // long enough to see a trend, short enough to react to a change.
    static constexpr int kWindow = 20;

    // Feed the player's current position each frame. The predictor keeps its own short history.
    void Observe(const Point2D& position) {
        if (!mHistory.empty()) {
            // Per-frame velocity, so the trend is independent of how far apart samples land in time.
            const Point2D prev = mHistory.back();
            mVelSum += position - prev;
        }
        mHistory.push_back(position);
        if (static_cast<int>(mHistory.size()) > kWindow) {
            const Point2D dropped = mHistory.front();
            const Point2D after = mHistory[1];
            mVelSum -= (after - dropped);
            mHistory.pop_front();
        }
        mLast = position;
    }

    // The soft guess: the last position nudged forward along the average recent velocity, scaled by
    // how consistent that velocity has been. A consistent run gets a full lead; a jittery one gets
    // almost none.
    Point2D Predict(float leadFrames) const {
        if (mHistory.size() < 2) return mLast;
        const float n = static_cast<float>(mHistory.size() - 1);
        const Point2D avgVel = mVelSum / n;

        // Consistency 0..1: how straight the recent path is. Straight-line motion has |avg| close to
        // the mean step length; a juke has a small average despite large steps.
        float stepSum = 0.0f;
        for (size_t i = 1; i < mHistory.size(); ++i)
            stepSum += static_cast<float>(mHistory[i].Distance(mHistory[i - 1]));
        const float stepMean = stepSum / n;
        const float straightness = stepMean > 0.0001f
                                       ? std::min(1.0f, static_cast<float>(avgVel.Distance({0, 0})) / stepMean)
                                       : 0.0f;

        // A consistency curve that punishes a juking player hard: straight motion trusts the trend,
        // a change of mind drops the lead to near zero.
        const float trust = straightness * straightness;
        return mLast + avgVel * (leadFrames * trust);
    }

    // The consistency read alone, 0..1, in case the boss wants "am I reading this player well".
    float Confidence() const {
        if (mHistory.size() < 2) return 0.0f;
        const float n = static_cast<float>(mHistory.size() - 1);
        float stepSum = 0.0f;
        for (size_t i = 1; i < mHistory.size(); ++i)
            stepSum += static_cast<float>(mHistory[i].Distance(mHistory[i - 1]));
        const float stepMean = stepSum / n;
        if (stepMean <= 0.0001f) return 0.0f;
        const Point2D avgVel = mVelSum / n;
        return std::min(1.0f, static_cast<float>(avgVel.Distance({0, 0})) / stepMean);
    }

private:
    std::deque<Point2D> mHistory;
    Point2D mVelSum{0.0f, 0.0f};
    Point2D mLast{0.0f, 0.0f};
};

}  // namespace ECSEngine
