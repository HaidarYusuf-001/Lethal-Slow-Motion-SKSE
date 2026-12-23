#pragma once

namespace Settings
{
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
        float timeMultiplier{ 0.30f };
        float maxWait{ 1.50f };
        float maxProjectileSlowMo{ 8.00f };
        float tail{ 0.80f };
        float cooldown{ 4.00f };
        float chance{ 1.00f };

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
