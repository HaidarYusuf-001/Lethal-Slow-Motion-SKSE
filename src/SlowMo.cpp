#include "SlowMo.h"

#include "FreeflowSync.h"
#include "Sequence.h"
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
            bool              awaitBlow{ false };  // a swing is on its way
            bool              contact{ false };
            bool              deadSeen{ false };   // died before the blow or projectile arrived
            Clock::time_point startedAt{};
            float             tail{ 0.8f };
            std::uintptr_t    projectileToken{ 0 };
            RE::ActorHandle   target{};
            RE::ObjectRefHandle projectile{};
            Settings::Category category{};
            std::uint32_t     serial{ 0 };
            Clock::time_point endAt{};
            Clock::time_point readyAt{};
        };

        State        state;
        // Another mod may remember our slow speed and restore it after we ended.
        float             echoValue{ 1.0f };
        Clock::time_point echoUntil{};
        RE::ActorHandle   rejectedTarget{};
        Clock::time_point rejectedUntil{};
        std::mutex   lock;
        float        blowTime{ 1.0f };  // game seconds from start to contact, learned
        std::mt19937 rng{ std::random_device{}() };

        Clock::duration Seconds(float a_seconds)
        {
            return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(a_seconds));
        }

        const char* CategoryName(Settings::Category a_category)
        {
            switch (a_category) {
            case Settings::Category::kMeleeFirstPerson: return "melee-1st-person";
            case Settings::Category::kMeleeThirdPerson: return "melee-3rd-person";
            case Settings::Category::kRanged: return "ranged";
            default: return "magic";
            }
        }

        bool Near(float a, float b) { return std::abs(a - b) < 0.01f; }

        bool InSequence(RE::Actor* a_target)
        {
            return Settings::current.skipSequences &&
                (Sequence::Active(RE::PlayerCharacter::GetSingleton()) || Sequence::Active(a_target));
        }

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
            } else if (!Near(RE::BSTimer::QGlobalTimeMultiplier(), 1.0f)) {
                echoValue = state.applied;
                echoUntil = Clock::now() + Seconds(5.0f);
            }
            FreeflowSync::Release();
            state.active = false;
            state.projectileToken = 0;
            state.target = {};
            state.readyAt = Clock::now() + Seconds(Settings::current.cooldown);
            if (Settings::current.debugLog) {
                logger::info("slow-mo ended: {}", a_reason);
            }
        }
    }

    bool IsActive()
    {
        const std::scoped_lock guard(lock);
        return state.active;
    }

    Info Get()
    {
        const std::scoped_lock guard(lock);
        return { state.active, state.category, state.target, state.projectile, state.serial, state.applied,
            state.projectileImpactSeen, state.killSeen };
    }

    void SetProjectile(std::uintptr_t a_projectileToken, RE::ObjectRefHandle a_projectile)
    {
        const std::scoped_lock guard(lock);
        if (state.active && state.projectileToken == a_projectileToken) {
            state.projectile = a_projectile;
        }
    }

    bool CanStart()
    {
        const std::scoped_lock guard(lock);
        return !state.active && Clock::now() >= state.readyAt &&
            Near(RE::BSTimer::QGlobalTimeMultiplier(), 1.0f);
    }

    bool WasRejected(RE::Actor* a_target)
    {
        const std::scoped_lock guard(lock);
        if (!a_target || Clock::now() >= rejectedUntil) {
            return false;
        }
        const auto rejected = rejectedTarget.get();
        return rejected && rejected.get() == a_target;
    }

    bool Start(Settings::Category a_category, RE::Actor* a_target, float a_predicted, float a_health,
        std::uintptr_t a_projectileToken, float a_estimatedImpactGameSeconds,
        float a_minWaitSeconds, bool a_awaitBlow)
    {
        const std::scoped_lock guard(lock);
        auto& cfg = Settings::current;
        const auto& profile = cfg.For(a_category);
        if (state.active || !a_target || InSequence(a_target)) {
            return false;
        }

        std::uniform_real_distribution<float> roll(0.0f, 1.0f);
        if (profile.chance < 1.0f && roll(rng) >= profile.chance) {
            // Don't let another detection path re-roll for the same target.
            rejectedTarget = a_target->GetHandle();
            rejectedUntil = Clock::now() + Seconds(3.0f);
            return false;
        }

        state.active = true;
        state.category = a_category;
        ++state.serial;
        state.projectile = {};
        state.killSeen = false;
        state.projectileImpactSeen = false;
        state.applied = profile.timeMultiplier;
        state.tail = profile.tail;
        state.projectileToken = a_projectileToken;
        state.target = a_target->GetHandle();

        // A projectile ETA is game-time seconds. Once global time is slowed,
        // its real-time flight time grows by roughly 1 / timeMultiplier. Add a
        // configurable buffer for homing curvature and moving targets.
        const float paddedGameETA = a_estimatedImpactGameSeconds * cfg.projectileETAPadding + 0.15f;
        const float estimatedRealFlight = a_projectileToken != 0 ?
            paddedGameETA / std::max(profile.timeMultiplier, 0.05f) + cfg.projectileImpactGrace : 0.0f;
        const float estimatedWait = a_projectileToken != 0 ? estimatedRealFlight + 0.10f : profile.maxWait;
        // Do not allow long-range homing shots to hold global slow motion indefinitely.
        // maxWait remains the minimum, while maxProjectileSlowMo is the projectile cap.
        const float projectileCap = std::max(profile.maxWait, cfg.maxProjectileSlowMo);
        const float waitSeconds = a_projectileToken != 0 ?
            std::clamp(estimatedWait, profile.maxWait, projectileCap) : profile.maxWait;
        state.awaitBlow = a_awaitBlow;
        state.contact = false;
        state.deadSeen = false;
        state.startedAt = Clock::now();
        // A swing is waited for in game time, so any slow motion speed works:
        // Max wait in real seconds cut slow swings off before they landed.
        const float wait = a_awaitBlow ?
            std::min(cfg.meleeContactWait / std::max(profile.timeMultiplier, 0.05f), 25.0f) :
            std::max(waitSeconds, a_minWaitSeconds);
        state.endAt = state.startedAt + Seconds(wait);
        FreeflowSync::Apply(state.applied);
        SetTime(state.applied);

        if (cfg.debugLog) {
            logger::info("slow-mo: kind={} target={:08X} predicted={:.1f} HP={:.1f} ETA(game)={:.2f}s wait(real)={:.2f}s",
                CategoryName(a_category), a_target->GetFormID(), a_predicted, a_health, a_estimatedImpactGameSeconds, wait);
        }
        return true;
    }

    void Contact()
    {
        const std::scoped_lock guard(lock);
        if (!state.active || state.contact) {
            return;
        }
        state.contact = true;
        const float took = std::chrono::duration<float>(Clock::now() - state.startedAt).count() * state.applied;
        if (state.awaitBlow) {
            blowTime = std::clamp(blowTime * 0.7f + took * 0.3f, 0.2f, 2.5f);
        }
        // The death came first (burning, or the report of the hit came late):
        // the tail starts now that the blade has arrived.
        if (state.killSeen || state.deadSeen) {
            state.killSeen = true;
            state.endAt = Clock::now() + Seconds(state.tail);
        }
    }

    void EndWithin(float a_gameSeconds)
    {
        const std::scoped_lock guard(lock);
        if (state.active && !state.killSeen) {
            state.endAt = std::min(state.endAt, Clock::now() + Seconds(a_gameSeconds / std::max(state.applied, 0.05f)));
        }
    }

    void HoldFor(float a_gameSeconds)
    {
        const std::scoped_lock guard(lock);
        if (state.active) {
            state.endAt = std::max(state.endAt, Clock::now() + Seconds(a_gameSeconds / std::max(state.applied, 0.05f)));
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
        const auto now = Clock::now();
        if (!state.active) {
            if (now < echoUntil && Near(RE::BSTimer::QGlobalTimeMultiplier(), echoValue)) {
                SetTime(1.0f);
                echoUntil = {};
            }
            return;
        }

        // A killmove or execution started: give the time back to it.
        if (InSequence(state.target.get().get())) {
            StopLocked("killmove/execution started");
            return;
        }
        // Every frame, in case Freeflow read the speed before it had changed.
        if (Near(RE::BSTimer::QGlobalTimeMultiplier(), state.applied)) {
            FreeflowSync::Apply(state.applied);
        }
        if (!state.killSeen) {
            const auto target = state.target.get();
            if (!target || target->IsDead()) {
                if (state.awaitBlow && !state.contact) {
                    // Burning, bleeding or poison beat the blade to it: stay
                    // slow until the swing would have landed.
                    if (!state.deadSeen) {
                        state.deadSeen = true;
                        const auto due = state.startedAt + Seconds(blowTime * 1.25f / std::max(state.applied, 0.05f));
                        state.endAt = std::max(due, now) + Seconds(state.tail);
                    }
                } else if (state.projectileToken != 0 && !state.projectileImpactSeen) {
                    // The same while the arrow or spell is still flying.
                    if (!state.deadSeen) {
                        state.deadSeen = true;
                        state.endAt = std::min(state.endAt, now + Seconds(1.5f / std::max(state.applied, 0.05f)));
                    }
                } else {
                    state.killSeen = true;
                    state.endAt = now + Seconds(state.tail);
                }
            }
        }

        if (now >= state.endAt) {
            if (state.deadSeen && !state.killSeen) {
                StopLocked("target died, no blow seen");
            } else if (state.killSeen) {
                StopLocked("HIT, target died");
            } else if (state.projectileImpactSeen) {
                StopLocked("PROJECTILE IMPACT, target still alive");
            } else {
                StopLocked("MISS/TIMEOUT, target still alive");
            }
        }
    }

    void Reset()
    {
        const std::scoped_lock guard(lock);
        StopLocked("load/new game");
        state.readyAt = {};
        rejectedTarget = {};
        rejectedUntil = {};
        echoUntil = {};
    }
}
