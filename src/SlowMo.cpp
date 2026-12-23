#include "SlowMo.h"

#include "Settings.h"

namespace SlowMo
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        struct State
        {
            bool              active{ false };
            bool              killSeen{ false };
            bool              projectileImpactSeen{ false };
            float             applied{ 1.0f };
            std::uintptr_t    projectileToken{ 0 };
            RE::ActorHandle   target{};
            Clock::time_point endAt{};
            Clock::time_point readyAt{};
        };

        State        state;
        std::mutex   lock;
        std::mt19937 rng{ std::random_device{}() };

        Clock::duration Seconds(float a_seconds)
        {
            return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(a_seconds));
        }

        bool Near(float a, float b) { return std::abs(a - b) < 0.01f; }

        void SetTime(float a_multiplier)
        {
            if (auto* timer = RE::BSTimer::GetSingleton()) {
                timer->SetGlobalTimeMultiplier(a_multiplier, true);
            }
        }

        void StopLocked(const char* a_reason)
        {
            if (!state.active) {
                return;
            }
            // Do not overwrite a time multiplier another plugin changed after us.
            if (Near(RE::BSTimer::QGlobalTimeMultiplier(), state.applied)) {
                SetTime(1.0f);
            }
            state.active = false;
            state.projectileToken = 0;
            state.target = {};
            state.readyAt = Clock::now() + Seconds(Settings::current.cooldown);
            if (Settings::current.debugLog) {
                logger::info("slow-mo selesai: {}", a_reason);
            }
        }
    }

    bool CanStart()
    {
        const std::scoped_lock guard(lock);
        return !state.active && Clock::now() >= state.readyAt &&
            Near(RE::BSTimer::QGlobalTimeMultiplier(), 1.0f);
    }

    void Start(RE::Actor* a_target, float a_predicted, float a_health,
        std::uintptr_t a_projectileToken, float a_estimatedImpactGameSeconds)
    {
        const std::scoped_lock guard(lock);
        const auto& cfg = Settings::current;
        if (state.active || !a_target) {
            return;
        }

        std::uniform_real_distribution<float> roll(0.0f, 1.0f);
        if (roll(rng) > cfg.chance) {
            state.readyAt = Clock::now() + Seconds(1.0f);  // Avoid rolling every projectile frame.
            return;
        }

        state.active = true;
        state.killSeen = false;
        state.projectileImpactSeen = false;
        state.applied = cfg.timeMultiplier;
        state.projectileToken = a_projectileToken;
        state.target = a_target->GetHandle();

        // A projectile ETA is game-time seconds. Once global time is slowed,
        // its real-time flight time grows by roughly 1 / timeMultiplier. Add a
        // configurable buffer for homing curvature and moving targets.
        const float paddedGameETA = a_estimatedImpactGameSeconds * cfg.projectileETAPadding + 0.15f;
        const float estimatedRealFlight = a_projectileToken != 0 ?
            paddedGameETA / std::max(cfg.timeMultiplier, 0.05f) + cfg.projectileImpactGrace : 0.0f;
        const float estimatedWait = a_projectileToken != 0 ? estimatedRealFlight + 0.10f : cfg.maxWait;
        // Do not allow long-range homing shots to hold global slow motion indefinitely.
        // maxWait remains the minimum, while maxProjectileSlowMo is the projectile cap.
        const float projectileCap = std::max(cfg.maxWait, cfg.maxProjectileSlowMo);
        const float waitSeconds = a_projectileToken != 0 ?
            std::clamp(estimatedWait, cfg.maxWait, projectileCap) : cfg.maxWait;
        state.endAt = Clock::now() + Seconds(waitSeconds);
        SetTime(state.applied);

        if (cfg.debugLog) {
            logger::info("slow-mo: target={:08X} prediksi={:.1f} HP={:.1f} ETA(game)={:.2f}s wait(real)={:.2f}s",
                a_target->GetFormID(), a_predicted, a_health, a_estimatedImpactGameSeconds, waitSeconds);
        }
    }

    bool IsTrackingProjectile(std::uintptr_t a_projectileToken)
    {
        if (a_projectileToken == 0) {
            return false;
        }
        const std::scoped_lock guard(lock);
        return state.active && state.projectileToken == a_projectileToken;
    }

    bool NotifyProjectileImpact(std::uintptr_t a_projectileToken, RE::Actor* a_hitActor)
    {
        if (a_projectileToken == 0 || !a_hitActor) {
            return false;
        }
        const std::scoped_lock guard(lock);
        if (!state.active || state.projectileToken != a_projectileToken || state.killSeen) {
            return false;
        }

        const auto trackedTarget = state.target.get();
        if (!trackedTarget || trackedTarget.get() != a_hitActor) {
            return false;
        }

        // ImpactData remains in the projectile's list across subsequent update
        // frames. Only start the grace timer once; otherwise every frame would
        // extend the timer forever.
        if (!state.projectileImpactSeen) {
            state.projectileImpactSeen = true;
            state.endAt = Clock::now() + Seconds(Settings::current.projectileImpactGrace);
        }
        return true;
    }

    void Update()
    {
        const std::scoped_lock guard(lock);
        if (!state.active) {
            return;
        }

        const auto now = Clock::now();
        if (!state.killSeen) {
            const auto target = state.target.get();
            if (!target || target->IsDead()) {
                state.killSeen = true;
                state.endAt = now + Seconds(Settings::current.tail);
            }
        }

        if (now >= state.endAt) {
            if (state.killSeen) {
                StopLocked("HIT, target mati");
            } else if (state.projectileImpactSeen) {
                StopLocked("PROJECTILE IMPACT, target masih hidup");
            } else {
                StopLocked("MISS/TIMEOUT, target masih hidup");
            }
        }
    }

    void Reset()
    {
        const std::scoped_lock guard(lock);
        StopLocked("load/new game");
        state.readyAt = {};
    }
}
