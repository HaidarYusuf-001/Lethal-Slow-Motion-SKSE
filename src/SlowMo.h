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
        bool                killmove{ false };
    };
    Info Get();
    void SetProjectile(std::uintptr_t a_projectileToken, RE::ObjectRefHandle a_projectile);
    // false = not started (already active, or the chance roll failed).
    bool Start(Settings::Category a_category, RE::Actor* a_target, float a_predicted, float a_health,
        std::uintptr_t a_projectileToken = 0, float a_estimatedImpactGameSeconds = 0.0f,
        float a_minWaitSeconds = 0.0f, bool a_awaitBlow = false);
    // The optional slow motion of a killmove; takes over one already running.
    // It lasts until EndKillmove.
    bool StartKillmove(Settings::Category a_category, RE::Actor* a_victim);
    void EndKillmove();
    // The player's blow (or weapon hit) reached the running target.
    void Contact();
    // The swing killed someone else than the one it was aimed at.
    void Retarget(RE::Actor* a_victim);
    // End after this many game seconds (only shortens) / no sooner than this.
    void EndWithin(float a_gameSeconds);
    void HoldFor(float a_gameSeconds);
    // true if this target recently failed the chance roll.
    bool WasRejected(RE::Actor* a_target);
    bool IsTrackingProjectile(std::uintptr_t a_projectileToken);
    bool NotifyProjectileImpact(std::uintptr_t a_projectileToken, RE::Actor* a_hitActor);
    void Update();
    void Reset();
}
