#pragma once

// Experimental: a camera that frames the lethal blow while slow motion runs.
// It only overrides the final camera transform and field of view, after the
// game and camera mods have done their work, and changes no camera state; when
// it stops, the player's own camera is simply visible again.
namespace Cinematic
{
    void Install();  // once, at kDataLoaded
    void Release();  // loading
}
