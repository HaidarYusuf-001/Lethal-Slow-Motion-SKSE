#pragma once

// Optional feel for slow motion, modelled on Freeflow Combat's (GPL-3.0):
// the world goes quiet, the edges of the picture go dark, and weapon sounds
// stay as they are. Does not need Freeflow Combat.
namespace Atmosphere
{
    void Install();                        // once, at kDataLoaded
    void Tick(bool a_slow, float a_delta);  // main thread; a_delta in real seconds
    void Release();                        // at once: pausing menu, loading
    float Volume();                        // current multiplier for quieted sounds
    float Darkness();                      // current darkness of the corners, 0..1
}
