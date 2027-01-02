#include "SlowMo.h"

#include "FreeflowSync.h"
#include "Sequence.h"
#include "Settings.h"
#include "SpeedCurve.h"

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
            float             slow{ 1.0f };        // the profile's speed: the slowest point
            bool              dynamic{ false };
            float             gameElapsed{ 0.0f };
            float             hitAt{ -1.0f };      // real seconds from start to the hit
            float             reached{ 1.0f };     // slowest speed the curve got to
            bool              taken{ false };      // another plugin changed the speed
            bool              killmove{ false };   // runs as long as the killmove does
            float             expected{ 0.0f };    // game seconds until the blow or impact
            bool              releasing{ false };  // easing back to normal speed
            float             releaseFrom{ 1.0f };
            const char*       reason{ "" };
            Clock::time_point releaseAt{};
            Clock::time_point stepped{};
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

        // No other enemy is still fighting the player nearby.
        bool LastEnemy(RE::Actor* a_victim)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!player || !lists) {
                return true;
            }
            for (auto& handle : lists->highActorHandles) {
                const auto ptr = handle.get();
                auto* actor = ptr.get();
                if (!actor || actor == player || actor == a_victim || actor->IsDead() || !actor->Is3DLoaded() ||
                    actor->IsPlayerTeammate() || !actor->IsHostileToActor(player) || !actor->IsInCombat()) {
                    continue;
                }
                // An essential enemy on its knees is not in the fight.
                if (actor->IsEssential() && actor->AsActorState()->IsBleedingOut()) {
                    continue;
                }
                if (player->GetPosition().GetDistance(actor->GetPosition()) < 5000.0f) {
                    return false;
                }
            }
            return true;
        }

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

        // Changes the running speed, unless another plugin has taken it over.
        void Drive(float a_speed)
        {
            if (std::abs(a_speed - state.applied) < 0.001f) {
                return;
            }
            if (!Near(RE::BSTimer::QGlobalTimeMultiplier(), state.applied)) {
                if (!state.taken && Settings::current.debugLog) {
                    logger::info("[Speed] game speed is {:.2f}, expected {:.2f}: something else controls it, curve stopped",
                        RE::BSTimer::QGlobalTimeMultiplier(), state.applied);
                }
                state.taken = true;
                return;
            }
            state.reached = std::min(state.reached, a_speed);
            state.applied = a_speed;
            FreeflowSync::Apply(a_speed);
            SetTime(a_speed);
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
            if (state.dynamic && Settings::current.debugLog) {
                logger::info("[Speed] slowest reached {:.2f}", state.reached);
            }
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
            state.projectileImpactSeen, state.killSeen, state.killmove };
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
        if (cfg.onlyLastEnemy && !LastEnemy(a_target)) {
            return false;
        }
        state.killmove = false;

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
        state.slow = profile.timeMultiplier;
        state.dynamic = cfg.dynamicSpeed;
        // With the curve the game still runs at 1.0 here; Update eases it in.
        state.applied = state.dynamic ? 1.0f : state.slow;
        state.gameElapsed = 0.0f;
        state.hitAt = -1.0f;
        state.reached = 1.0f;
        state.taken = false;
        state.releasing = false;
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
        if (state.dynamic && cfg.debugLog) {
            const float start = a_category == Settings::Category::kRanged || a_category == Settings::Category::kMagic ?
                cfg.dynamicStartSpeedRanged : cfg.dynamicStartSpeed;
            logger::info("[Speed] curve from {:.2f} to {:.2f} over at least {:.2f}s{}", std::max(start, state.slow), state.slow,
                cfg.dynamicApproach,
                start <= state.slow ? " (flat: the start speed is not above this attack type's speed)" : "");
        }
        state.stepped = state.startedAt;
        // A kill that already happened has nothing to approach.
        state.expected = a_awaitBlow ? blowTime : a_projectileToken != 0 ? a_estimatedImpactGameSeconds : 0.0f;
        if (!state.dynamic) {
            FreeflowSync::Apply(state.applied);
            SetTime(state.applied);
        }

        if (cfg.debugLog) {
            logger::info("slow-mo: kind={} target={:08X} predicted={:.1f} HP={:.1f} ETA(game)={:.2f}s wait(real)={:.2f}s",
                CategoryName(a_category), a_target->GetFormID(), a_predicted, a_health, a_estimatedImpactGameSeconds, wait);
        }
        return true;
    }

    bool StartKillmove(Settings::Category a_category, RE::Actor* a_victim)
    {
        const std::scoped_lock guard(lock);
        auto& cfg = Settings::current;
        if (!a_victim) {
            return false;
        }
        const auto now = Clock::now();
        if (!state.active) {
            // The game's kill camera may run its own speed; leave that alone.
            if (!Near(RE::BSTimer::QGlobalTimeMultiplier(), 1.0f) || (cfg.onlyLastEnemy && !LastEnemy(a_victim))) {
                return false;
            }
            state.active = true;
            ++state.serial;
            state.applied = 1.0f;
            state.startedAt = state.stepped = now;
            state.gameElapsed = 0.0f;
            state.reached = 1.0f;
            state.taken = false;
        }
        state.category = a_category;
        state.target = a_victim->GetHandle();
        state.killmove = true;
        state.releasing = false;
        state.awaitBlow = false;
        state.killSeen = false;
        state.contact = false;
        state.deadSeen = false;
        state.projectile = {};
        state.projectileToken = 0;
        state.projectileImpactSeen = false;
        state.slow = cfg.killmoveSpeed;
        state.dynamic = cfg.dynamicSpeed;
        state.hitAt = -1.0f;
        state.expected = 0.0f;
        state.tail = cfg.For(a_category).tail;
        state.endAt = now + Seconds(15.0f);  // a safety limit only
        if (!state.dynamic) {
            Drive(state.slow);
        }
        if (cfg.debugLog) {
            logger::info("[Killmove] slow motion {:.2f} target={:08X}", state.slow, a_victim->GetFormID());
        }
        return true;
    }

    void EndKillmove()
    {
        const std::scoped_lock guard(lock);
        if (state.active && state.killmove) {
            state.endAt = Clock::now() + Seconds(state.tail);
        }
    }

    void Contact()
    {
        const std::scoped_lock guard(lock);
        if (!state.active || state.contact || state.releasing) {
            return;
        }
        state.contact = true;
        const float took = state.gameElapsed;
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

    void Retarget(RE::Actor* a_victim)
    {
        const std::scoped_lock guard(lock);
        if (!state.active || !a_victim || state.killSeen || state.releasing) {
            return;
        }
        state.target = a_victim->GetHandle();
        state.contact = true;
        state.killSeen = true;
        state.endAt = Clock::now() + Seconds(state.tail);
    }

    void EndWithin(float a_gameSeconds)
    {
        const std::scoped_lock guard(lock);
        if (state.active && !state.killSeen && !state.killmove) {
            state.endAt = std::min(state.endAt, Clock::now() + Seconds(a_gameSeconds / std::max(state.slow, 0.05f)));
        }
    }

    void HoldFor(float a_gameSeconds)
    {
        const std::scoped_lock guard(lock);
        if (state.active) {
            state.endAt = std::max(state.endAt, Clock::now() + Seconds(a_gameSeconds / std::max(state.slow, 0.05f)));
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
        if (!state.killmove && InSequence(state.target.get().get())) {
            StopLocked("killmove/execution started");
            return;
        }
        const float delta = std::clamp(std::chrono::duration<float>(now - state.stepped).count(), 0.0f, 0.1f);
        state.stepped = now;
        state.gameElapsed += delta * state.applied;

        if (state.releasing) {
            const float t = std::chrono::duration<float>(now - state.releaseAt).count() /
                std::max(Settings::current.dynamicRampOut, 0.01f);
            Drive(SpeedCurve::Release(state.releaseFrom, t));
            if (t >= 1.0f) {
                StopLocked(state.reason);
            }
            return;
        }
        if (state.dynamic) {
            const auto& cfg = Settings::current;
            const bool hit = state.contact || state.projectileImpactSeen || state.killSeen;
            const float real = std::chrono::duration<float>(now - state.startedAt).count();
            if (hit && state.hitAt < 0.0f) {
                state.hitAt = real;
            }
            const float start = state.category == Settings::Category::kRanged ||
                    state.category == Settings::Category::kMagic ?
                cfg.dynamicStartSpeedRanged : cfg.dynamicStartSpeed;
            const SpeedCurve::Shape shape{ state.slow, start, cfg.dynamicRampIn, cfg.dynamicApproach, cfg.dynamicCurve };
            const float estimate = state.expected / std::max((std::max(start, state.slow) + state.slow) * 0.5f, 0.05f);
            const float target = SpeedCurve::Target(shape, real,
                SpeedCurve::Progress(shape, real, estimate, state.hitAt));
            // The ease-in is followed exactly; after it, changes are rate limited.
            Drive(real < cfg.dynamicRampIn ? target : SpeedCurve::Approach(state.applied, target, delta));
        }
        // Every frame, in case Freeflow read the speed before it had changed.
        if (Near(RE::BSTimer::QGlobalTimeMultiplier(), state.applied)) {
            FreeflowSync::Apply(state.applied);
        }
        if (!state.killSeen && !state.killmove) {
            const auto target = state.target.get();
            if (!target || target->IsDead()) {
                if (state.awaitBlow && !state.contact) {
                    // Burning, bleeding or poison beat the blade to it: stay
                    // slow until the swing would have landed.
                    if (!state.deadSeen) {
                        state.deadSeen = true;
                        const auto due = now + Seconds(std::max(blowTime * 1.5f - state.gameElapsed, 1.0f) / std::max(state.slow, 0.05f));
                        state.endAt = std::max(due, now) + Seconds(state.tail);
                    }
                } else if (state.projectileToken != 0 && !state.projectileImpactSeen) {
                    // The same while the arrow or spell is still flying.
                    if (!state.deadSeen) {
                        state.deadSeen = true;
                        state.endAt = std::min(state.endAt, now + Seconds(1.5f / std::max(state.slow, 0.05f)));
                    }
                } else {
                    state.killSeen = true;
                    state.endAt = now + Seconds(state.tail);
                }
            }
        }

        // Never stuck: a swing's slow motion has a hard limit in real time.
        if (state.awaitBlow) {
            state.endAt = std::min(state.endAt, state.startedAt + Seconds(Settings::current.longestMelee));
        }
        // Never a flash: whatever ends it, it lasts long enough to be seen.
        constexpr float kShortest = 1.2f;  // real seconds
        if (now >= state.endAt && now - state.startedAt >= Seconds(kShortest)) {
            const char* reason = state.killmove ? "killmove over" :
                state.deadSeen && !state.killSeen ? "target died, no blow seen" :
                state.killSeen             ? "HIT, target died" :
                state.projectileImpactSeen ? "PROJECTILE IMPACT, target still alive" :
                                             "MISS/TIMEOUT, target still alive";
            if (state.dynamic && Settings::current.dynamicRampOut > 0.0f) {
                state.releasing = true;
                state.releaseFrom = state.applied;
                state.releaseAt = now;
                state.reason = reason;
            } else {
                StopLocked(reason);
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
