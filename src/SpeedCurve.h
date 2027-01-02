#pragma once

#include <algorithm>
#include <cmath>

// The optional changing game speed: eases in from normal speed, gets slower as
// the blow or projectile approaches, and eases back out. Plain maths.
namespace SpeedCurve
{
    inline float Smooth(float a_t)
    {
        const float t = std::clamp(a_t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    struct Shape
    {
        float slow{ 0.25f };    // speed at the hit (the profile's speed)
        float start{ 0.60f };   // speed right after easing in
        float rampIn{ 0.15f };  // real seconds
        float approach{ 0.8f };  // least real seconds from the start speed to the slowest
        float power{ 1.5f };    // above 1: stays faster longer, drops near the hit
    };

    // a_real: real seconds since the start. a_progress: 0..1 toward the expected
    // hit, 1 once it happened.
    inline float Target(const Shape& a_shape, float a_real, float a_progress)
    {
        const float start = std::max(a_shape.start, a_shape.slow);
        const float along = Smooth(std::pow(std::clamp(a_progress, 0.0f, 1.0f), a_shape.power));
        const float speed = start + (a_shape.slow - start) * along;
        const float in = a_shape.rampIn > 0.0f ? Smooth(a_real / a_shape.rampIn) : 1.0f;
        return 1.0f + (speed - 1.0f) * in;
    }

    // How far along the curve. It runs in real time, so it can be seen even when
    // the slow motion begins at the moment of the hit. a_estimate: real seconds
    // until the hit is expected; a_hitAt: when it did happen, below 0 if not yet.
    inline float Progress(const Shape& a_shape, float a_real, float a_estimate, float a_hitAt)
    {
        float span = a_estimate;
        if (a_hitAt >= 0.0f) {
            span = std::min(span, a_hitAt + 0.25f);  // an early hit hurries it
        }
        return std::clamp(a_real / std::max({ span, a_shape.approach, 0.05f }), 0.0f, 1.0f);
    }

    // No jumps: an early hit slows down over a few frames.
    inline float Approach(float a_from, float a_to, float a_delta)
    {
        const float most = 6.0f * a_delta;
        return a_from + std::clamp(a_to - a_from, -most, most);
    }

    // Back to normal speed; a_t = 0..1 of the way out.
    inline float Release(float a_from, float a_t) { return a_from + (1.0f - a_from) * Smooth(a_t); }
}
