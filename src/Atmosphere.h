#pragma once

#include "Settings.h"

#include <cstdint>
#include <vector>

// Optional feel for slow motion, modelled on Freeflow Combat's (GPL-3.0):
// the world goes quiet, the edges of the picture go dark, and weapon sounds
// stay as they are. Does not need Freeflow Combat.
namespace Atmosphere
{
    void Install();                        // once, at kDataLoaded
    // main thread; a_delta in real seconds. a_sounds = false leaves all sounds
    // alone (Freeflow is running its own slow motion).
    void Tick(bool a_slow, Settings::Category a_category, float a_delta, bool a_sounds = true);
    void AddFocus(const std::vector<std::uint64_t>& a_files);  // sounds of the tracked projectile
    void Release();                        // at once: pausing menu, loading
    float Volume();                        // current multiplier for quieted sounds
    float Darkness();                      // current darkness of the corners, 0..1
    float FocusVolume();                   // multiplier for the sounds in focus
    float Bars();                          // letterbox bar height, share of the screen
}
