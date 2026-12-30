#pragma once

#include <algorithm>

// How much of the estimated damage really lands, learned from the player's own
// hits (difficulty, damage mods and armour can all make the estimate too high).
// It only ever lowers an estimate, and only kept for this game session.
namespace Calibration
{
    struct Ratio
    {
        float value{ 1.0f };
        int   samples{ 0 };

        void Move(float a_to)
        {
            value = std::clamp(value + (std::clamp(a_to, 0.2f, 1.0f) - value) * 0.5f, 0.2f, 1.0f);
            ++samples;
        }
        // The victim survived: the damage is known.
        void Exact(float a_predicted, float a_actual)
        {
            if (a_predicted > 0.0f && a_actual > 0.0f) {
                Move(a_actual / a_predicted);
            }
        }
        // The blow killed: the damage is at least the health that was left.
        void AtLeast(float a_predicted, float a_health)
        {
            if (a_predicted > 0.0f && a_health / a_predicted > value) {
                Move(a_health / a_predicted);
            }
        }
        float Apply(float a_predicted) const { return a_predicted * value; }
        // Clear evidence that the estimate runs high, and by that evidence no kill.
        bool Vetoes(float a_predicted, float a_health) const { return value < 0.95f && Apply(a_predicted) < a_health; }
    };
}
