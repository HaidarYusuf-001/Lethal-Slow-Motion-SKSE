#pragma once

namespace Settings
{
    enum class Category
    {
        kMeleeFirstPerson,
        kMeleeThirdPerson,
        kRanged,
        kMagic
    };

    // Slow motion settings, separate for each kind of attack.
    struct Profile
    {
        float timeMultiplier{ 0.50f };
        float maxWait{ 0.80f };
        float tail{ 0.80f };
        float chance{ 1.00f };
        float healthThreshold{ 0.0f };  // percent of maximum HP; 0 = off
    };

    // Skyrim game units per meter (approximate).
    inline constexpr float kUnitsPerMeter = 70.0f;

    // Decides when slow motion may start for an arrow or magic missile.
    struct FlightTiming
    {
        bool  adaptive{ true };       // decide by distance to the target
        float nearDistance{ 10.0f };  // meters: this close = start at launch
        float farStart{ 50.0f };      // percent of the way for farther targets
        float startETA{ 12.0f };      // non-adaptive: seconds before impact; 12 = at once

        // a_travelled and a_remaining are in game units, a_eta in game seconds.
        bool Allows(float a_travelled, float a_remaining, float a_eta) const
        {
            if (!adaptive) {
                return startETA >= 12.0f || a_eta <= startETA;
            }
            const float total = a_travelled + a_remaining;
            if (total <= nearDistance * kUnitsPerMeter) {
                return true;
            }
            return a_travelled >= total * farStart / 100.0f;
        }
    };

    struct Data
    {
        // Attack categories
        bool  enableMelee{ true };
        bool  enableRanged{ true };
        bool  enableMagic{ true };
        bool  enableBeam{ false };
        bool  onlyHostile{ true };
        bool  debugLog{ true };
        bool  difficultyOnMelee{ false };

        // Compatibility
        bool  skipSequences{ true };        // no slow motion during killmoves / executions
        bool  customCombatSupport{ true };  // confirm melee kills when there is no swing event
        bool  startOnAttackPress{ true };   // Freeflow Combat: predict when the attack button is pressed
        float pressTargetRange{ 5.5f };     // meters
        bool  syncFreeflow{ true };         // Freeflow animations follow slow motion at once

        // Projectile prediction
        bool  useDesiredTarget{ true };
        bool  useActorCauseOwnership{ true };
        bool  useHomingFallback{ true };
        bool  requireProjectileLOS{ true };

        // Slow motion
        // { time multiplier, max wait, tail, chance, HP threshold % }
        Profile meleeFirst{ 0.50f, 0.80f, 0.80f, 1.00f, 30.0f };
        Profile meleeThird{ 0.25f, 0.80f, 0.80f, 1.00f, 30.0f };
        Profile ranged{ 0.50f, 0.80f, 0.80f, 1.00f, 15.0f };
        Profile magic{ 0.50f, 0.80f, 0.80f, 1.00f, 20.0f };
        float maxProjectileSlowMo{ 12.00f };
        float cooldown{ 0.00f };

        // When slow motion starts
        float meleeFirstStartDelay{ 0.0f };  // seconds after the swing animation event
        float meleeThirdStartDelay{ 0.40f };
        FlightTiming rangedTiming{};
        FlightTiming magicTiming{ true, 10.0f, 30.0f, 12.0f };

        Profile& For(Category a_category)
        {
            switch (a_category) {
            case Category::kMeleeFirstPerson: return meleeFirst;
            case Category::kMeleeThirdPerson: return meleeThird;
            case Category::kRanged: return ranged;
            default: return magic;
            }
        }

        float MeleeStartDelay(Category a_category) const
        {
            return a_category == Category::kMeleeFirstPerson ? meleeFirstStartDelay : meleeThirdStartDelay;
        }

        // Lethality thresholds: melee keeps the original setting.
        float safetyMargin{ 0.85f };
        float rangedSafetyMargin{ 0.95f };
        float magicSafetyMargin{ 0.80f };

        // Prediction tuning
        float projectileLeadTime{ 2.50f };
        float homingMaxETA{ 6.00f };
        float homingFallbackAngleDegrees{ 55.0f };
        float projectileETAPadding{ 1.25f };
        float projectileScanInterval{ 0.035f };
        float projectileImpactGrace{ 0.30f };
        float projectileHitRadiusMult{ 1.25f };
        float rangedDamageMultiplier{ 1.00f };
        float magicDamageMultiplier{ 1.00f };
        float meleeReachMult{ 1.50f };
    };

    inline Data current;

    void Load();
    bool Save();
}
