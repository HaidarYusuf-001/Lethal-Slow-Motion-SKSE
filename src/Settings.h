#pragma once

#include <array>
#include <map>
#include <string>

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

    // Third person melee: the delay depends on the attack and the weapon.
    enum AttackType { kLight, kPower, kSprint, kJump, kBash, kAttackTypes };
    enum WeaponKind { kUnarmed, kDagger, kSword, kWarAxe, kMace, kGreatsword, kBattleaxe, kWeaponKinds };
    inline constexpr const char* kAttackTypeNames[kAttackTypes]{ "Light", "Power", "Sprint", "Jump", "Bash" };
    inline constexpr const char* kWeaponKindNames[kWeaponKinds]{ "Unarmed", "Dagger", "Sword", "WarAxe", "Mace", "Greatsword", "Battleaxe" };

    using SwingDelays = std::array<float, kAttackTypes>;  // seconds

    struct WeaponDelays
    {
        bool        own{ false };  // false: use the delays for all weapons
        SwingDelays delay{ 0.0f, 0.40f, 0.20f, 0.0f, 0.0f };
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
        float pressTargetRange{ 6.5f };     // meters
        bool  freeflowDamageRules{ true };  // count Freeflow's damage rules when predicting
        bool  syncFreeflow{ true };         // Freeflow animations follow slow motion at once

        // Melee accuracy
        float meleeContactWait{ 2.5f };  // longest wait for the blade, in game seconds
        bool  slowOnMissedKill{ true };  // start at the kill if the swing was not predicted
        bool  guaranteeKill{ false };    // finish a survivor of a predicted blow, like a killmove

        // Changing game speed (optional). A profile's speed is the slowest point.
        bool  dynamicSpeed{ false };
        float dynamicStartSpeed{ 0.60f };        // melee
        float dynamicStartSpeedRanged{ 0.25f };  // arrows and magic
        float dynamicRampIn{ 0.15f };   // real seconds from normal speed
        float dynamicRampOut{ 0.35f };  // real seconds back to normal speed
        float dynamicCurve{ 1.5f };     // above 1: stays faster longer
        float dynamicApproach{ 0.8f };  // least real seconds to get to the slowest speed

        float longestMelee{ 6.0f };        // real seconds; a melee slow motion never lasts longer
        bool  learnOnHitDamage{ true };    // count extra damage that spells add on impact

        // Optional
        bool  slowOnKillmove{ false };  // slow motion while your killmove plays
        float killmoveSpeed{ 0.4f };
        bool  onlyLastEnemy{ false };   // only the kill that ends the fight

        // Close-ups and first person melee
        float cameraCloseUps{ 0.5f };          // share of melee shots that end close on the blow
        bool  letterboxFirstPerson{ true };    // letterbox also in first person melee
        bool  hideHudFirstPerson{ true };

        // Camera and sound extras
        bool  cameraFollow{ false };       // ride behind arrows and spells (cannot show full bodies)
        float magicOthersQuiet{ 0.92f };   // magic: how much everything but the spell is turned down, 0 = off

        // Atmosphere during slow motion (edges off unless chosen)
        bool  worldQuiet{ true };
        float quietStrength{ 0.70f };
        bool  darkEdges{ false };
        float edgeStrength{ 0.55f };
        float focusBoost{ 2.0f };     // extra volume of the sounds in focus, 0..2

        // Experimental
        bool  cinematicCamera{ false };
        bool  cameraMelee{ true };    // third person melee
        bool  cameraRanged{ true };
        bool  cameraMagic{ true };
        float cameraChance{ 1.0f };
        bool  letterbox{ false };
        float letterboxSize{ 0.11f }; // each bar, share of screen height
        float letterboxBottom{ 0.0f }; // added to the bottom bar, if it looks thinner
        bool  hideHud{ false };

        // Projectile prediction
        bool  useDesiredTarget{ true };
        bool  useActorCauseOwnership{ true };
        bool  useHomingFallback{ false };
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
        SwingDelays meleeThirdDelay{ 0.0f, 0.40f, 0.20f, 0.0f, 0.0f };
        std::array<WeaponDelays, kWeaponKinds> weaponDelays{};
        std::map<std::string, float> eventDelays{};  // attack event name (lower case) -> seconds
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

        // a_event is the attack's animation event name in lower case.
        float ThirdPersonDelay(AttackType a_type, WeaponKind a_weapon, const std::string& a_event) const
        {
            if (const auto it = eventDelays.find(a_event); it != eventDelays.end()) {
                return it->second;
            }
            const auto& weapon = weaponDelays[a_weapon];
            return weapon.own ? weapon.delay[a_type] : meleeThirdDelay[a_type];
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
