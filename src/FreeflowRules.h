#pragma once

// Freeflow Combat kills some enemies that Skyrim's own damage estimate would
// leave alive (light/heavy multipliers, "most light hits" floor, sliver finish).
// This repeats those rules (Freeflow 1.0.0, GPL-3.0, Damage.h) using the
// values in its INI, so kills can be predicted when the button is pressed.
namespace FreeflowRules
{
    struct Values
    {
        bool  lethality{ true };
        float light{ 0.80f };
        float heavy{ 1.00f };
        float all{ 1.00f };
        bool  floor{ true };
        int   lightHits{ 7 };
        float bossMult{ 4.00f };
        float heavyHoldSec{ 0.20f };
        int   powerKey{ 0 };  // SKSE key code; 0 = none
    };

    inline Values values;

    void Load(const char* a_path = "Data/SKSE/Plugins/FreeflowCombat.ini");

    struct Target
    {
        float health{ 0.0f };
        float maxHealth{ 1.0f };
        bool  person{ false };
        bool  unique{ false };
        bool  boss{ false };
        bool  essential{ false };
    };

    // Damage after Freeflow's multiplier.
    float Scale(float a_damage, bool a_heavy);
    // Share of maximum health at or below which the next blow kills; 0 = none.
    float KillShare(const Target& a_target, bool a_heavy);
}
