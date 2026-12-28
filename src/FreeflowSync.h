#pragma once

// Freeflow Combat plays its attacks on its own clock, which follows another
// mod's game speed only after about 0.6 s. This tells that clock about our slow
// motion at once, in memory. No Freeflow file is changed.
namespace FreeflowSync
{
    // a_module: base address of the loaded FreeflowCombat.dll, or null.
    void Init(void* a_module);
    bool Loaded();
    // Call once per frame; a_normalSpeed = the game currently runs at 1.0x.
    void Update(bool a_normalSpeed, float a_delta);
    void Apply(float a_speed);  // slow motion is running at a_speed
    void Release();             // slow motion ended
    bool OwnSlowMoRunning();    // Freeflow's parry/dodge slow motion
}
