#pragma once

namespace SlowMo
{
    bool CanStart();
    void Start(RE::Actor* a_target, float a_predicted, float a_health,
        std::uintptr_t a_projectileToken = 0, float a_estimatedImpactGameSeconds = 0.0f);
    bool IsTrackingProjectile(std::uintptr_t a_projectileToken);
    bool NotifyProjectileImpact(std::uintptr_t a_projectileToken, RE::Actor* a_hitActor);
    void Update();
    void Reset();
}
