#pragma once

#include "Settings.h"

#include <cstdint>
#include <vector>

// Which sound files belong to the attack being shown (arrow, wind, spell).
namespace Focus
{
    inline std::uint64_t Key(const RE::BSResource::ID& a_id)
    {
        return (static_cast<std::uint64_t>(a_id.dir) << 32) | static_cast<std::uint64_t>(a_id.file);
    }

    // The player's equipped bow and ammo, or spells; plus weather wind for arrows.
    std::vector<std::uint64_t> Equipped(Settings::Category a_category);
    // The sounds of one projectile in flight, added when it starts slow motion.
    std::vector<std::uint64_t> Wind();  // the current weather's wind sounds
    std::vector<std::uint64_t> Of(RE::Projectile* a_projectile);
}
