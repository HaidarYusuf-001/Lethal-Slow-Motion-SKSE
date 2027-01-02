#pragma once

#include <algorithm>
#include <deque>
#include <vector>

// Extra damage that weapons deal on impact through spells (perks, enchantments,
// damage mods). The weapon estimate cannot see it, so it is measured from the
// player's own hits. Kept for the game session.
namespace OnHit
{
    struct Bonus
    {
        static constexpr std::size_t kKept = 20;
        std::deque<float> samples;  // one per hit, 0 when nothing extra came

        void Add(float a_damage)
        {
            samples.push_back(std::max(a_damage, 0.0f));
            if (samples.size() > kKept) {
                samples.pop_front();
            }
        }

        // What can be counted on: the lower quarter of recent hits. Zero unless
        // about three hits in four carry it, so a rare proc never counts.
        float Expected() const
        {
            if (samples.size() < 3) {
                return 0.0f;
            }
            std::vector<float> sorted(samples.begin(), samples.end());
            std::sort(sorted.begin(), sorted.end());
            return sorted[sorted.size() / 4];
        }
    };
}
