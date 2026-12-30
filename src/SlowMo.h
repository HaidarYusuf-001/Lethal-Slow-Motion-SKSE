#pragma once

#include "Settings.h"

namespace SlowMo
{
    bool CanStart();
    bool IsActive();

    // What the running slow motion is showing (camera and sound focus).
    struct Info
    {
        bool                active{ false };
        Settings::Category  category{};
        RE::ActorHandle     target{};
        RE::ObjectRefHandle projectile{};  // empty for melee and confirmed kills
        std::uint32_t       serial{ 0 };   // changes with every slow motion
        float               speed{ 1.0f };
        bool                impact{ false };    // the projectile reached the target
        bool                killSeen{ false };
    };
    Info Get();
    void SetProjectile(std::uintptr_t a_projectileToken, RE::ObjectRefHandle a_projectile);
    // false = not started (already active, or the chance roll failed).
    bool Start(Settings::Category a_category, RE::Actor* a_target, float a_predicted, float a_health,
        std::uintptr_t a_projectileToken = 0, float a_estimatedImpactGameSeconds = 0.0f,
        float a_minWaitSeconds = 0.0f);
    // The swing this slow motion waits for is over: stop soon unless the target dies.
    void EndSwing();
    // true if this target recently failed the chance roll.
    bool WasRejected(RE::Actor* a_target);
    bool IsTrackingProjectile(std::uintptr_t a_projectileToken);
    bool NotifyProjectileImpact(std::uintptr_t a_projectileToken, RE::Actor* a_hitActor);
    void Update();
    void Reset();
}
