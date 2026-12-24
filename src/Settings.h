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
        float timeMultiplier{ 0.30f };
        float maxWait{ 1.50f };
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
        bool  difficultyOnMelee{ true };

        // Projectile prediction
        bool  useDesiredTarget{ true };
        bool  useActorCauseOwnership{ true };
        bool  useHomingFallback{ true };
        bool  requireProjectileLOS{ true };

        // Slow motion
        Profile meleeFirst{};
        Profile meleeThird{};
        Profile ranged{};
        Profile magic{};
        float maxProjectileSlowMo{ 8.00f };
        float cooldown{ 4.00f };

        // When slow motion starts
        float meleeFirstStartDelay{ 0.0f };  // seconds after the swing animation event
        float meleeThirdStartDelay{ 0.0f };
        FlightTiming rangedTiming{};
        FlightTiming magicTiming{};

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
        float safetyMargin{ 1.00f };
        float rangedSafetyMargin{ 0.95f };
        float magicSafetyMargin{ 0.90f };

        // Prediction tuning
        float projectileLeadTime{ 2.50f };
        float homingMaxETA{ 6.00f };
        float homingFallbackAngleDegrees{ 55.0f };
        float projectileETAPadding{ 1.25f };
        float projectileScanInterval{ 0.035f };
        float projectileImpactGrace{ 0.30f };
        float projectileHitRadiusMult{ 1.15f };
        float rangedDamageMultiplier{ 1.00f };
        float magicDamageMultiplier{ 1.00f };
        float meleeReachMult{ 1.10f };
    };

    inline Data current;

    void Load();
    bool Save();
}
