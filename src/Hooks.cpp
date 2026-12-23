#include "Hooks.h"

#include <RE/A/ActorCause.h>

#include "Predict.h"
#include "Settings.h"
#include "SlowMo.h"

namespace Hooks
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        std::atomic_bool meleePending{ false };

        constexpr float kDegToRad = 0.01745329252f;
        constexpr float kTwoPi = 6.28318530718f;

        struct ProjectileScanState
        {
            Clock::time_point lastActivity{};
            Clock::time_point lastScan{};
        };

        std::unordered_map<std::uintptr_t, ProjectileScanState> projectileScans;
        Clock::time_point nextProjectileCleanup{};

        float BodyRadius(RE::Actor* a_actor)
        {
            const float width = a_actor->GetBoundMax().x - a_actor->GetBoundMin().x;
            return std::clamp(width * 0.5f * a_actor->GetScale(), 25.0f, 200.0f);
        }

        // ---------------- Melee ----------------

        void CheckMelee(RE::PlayerCharacter* a_player)
        {
            const auto& cfg = Settings::current;
            if (!cfg.enableMelee || !SlowMo::CanStart() || a_player->IsInKillMove()) {
                return;
            }

            auto* process = a_player->GetActorRuntimeData().currentProcess;
            if (!process || !process->high || !process->high->attackData) {
                return;
            }
            const auto attack = process->high->attackData;

            auto* entry = a_player->GetAttackingWeapon();
            auto* object = entry ? entry->GetObject() : nullptr;
            auto* weapon = object ? object->As<RE::TESObjectWEAP>() : nullptr;
            if (weapon && (weapon->IsBow() || weapon->IsCrossbow() || weapon->IsStaff())) {
                return;
            }

            const float reach = 141.0f * (weapon ? weapon->GetReach() : 1.0f) * a_player->GetScale() * cfg.meleeReachMult;
            const float facing = a_player->GetAngleZ() + attack->data.attackAngle * kDegToRad;
            const float cone = (attack->data.strikeAngle > 0.0f ? attack->data.strikeAngle : 35.0f) * kDegToRad;
            const auto origin = a_player->GetPosition();

            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return;
            }

            for (auto& handle : lists->highActorHandles) {
                const auto ptr = handle.get();
                auto* target = ptr.get();
                if (!Predict::IsCandidate(a_player, target) || target->IsBlocking()) {
                    continue;
                }

                const auto delta = target->GetPosition() - origin;
                if (std::abs(delta.z) > 150.0f || std::hypot(delta.x, delta.y) - BodyRadius(target) > reach) {
                    continue;
                }
                if (std::abs(std::remainder(std::atan2(delta.x, delta.y) - facing, kTwoPi)) > cone) {
                    continue;
                }
                bool unused = false;
                if (!a_player->HasLineOfSight(target, unused)) {
                    continue;
                }

                const float damage = Predict::Melee(a_player, target, entry, attack->IsLeftAttack());
                if (Predict::IsLethal(target, damage, cfg.safetyMargin)) {
                    SlowMo::Start(target, damage, Predict::Health(target));
                    return;
                }
            }
        }

        // ---------------- Projectile prediction ----------------

        enum class Kind
        {
            kArrow,
            kMissile,
            kBeam
        };

        struct Contact
        {
            RE::Actor* actor{ nullptr };
            float      time{ 0.0f };
        };

        RE::NiPoint3 Forward(RE::TESObjectREFR* a_ref)
        {
            const float pitch = a_ref->GetAngleX();
            const float yaw = a_ref->GetAngleZ();
            return { std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), -std::sin(pitch) };
        }

        RE::NiPoint3 ActorVelocity(RE::Actor* a_actor)
        {
            auto* controller = a_actor->GetCharController();
            if (!controller) {
                return {};
            }
            RE::hkVector4 velocity;
            controller->GetLinearVelocityImpl(velocity);
            const float scale = RE::bhkWorld::GetWorldScaleInverse();
            return { velocity.quad.m128_f32[0] * scale, velocity.quad.m128_f32[1] * scale, velocity.quad.m128_f32[2] * scale };
        }

        void CleanupProjectileScans(Clock::time_point a_now)
        {
            if (a_now < nextProjectileCleanup) {
                return;
            }
            nextProjectileCleanup = a_now + std::chrono::seconds(4);
            const auto staleAfter = std::chrono::seconds(6);
            for (auto it = projectileScans.begin(); it != projectileScans.end();) {
                if (a_now - it->second.lastActivity > staleAfter) {
                    it = projectileScans.erase(it);
                } else {
                    ++it;
                }
            }
        }

        bool ShouldScanProjectile(RE::Projectile* a_projectile, Clock::time_point a_now)
        {
            const auto& cfg = Settings::current;
            const auto token = reinterpret_cast<std::uintptr_t>(a_projectile);
            auto& scan = projectileScans[token];
            scan.lastActivity = a_now;
            if (scan.lastScan.time_since_epoch().count() != 0 &&
                a_now - scan.lastScan < std::chrono::duration<float>(cfg.projectileScanInterval)) {
                CleanupProjectileScans(a_now);
                return false;
            }
            scan.lastScan = a_now;
            CleanupProjectileScans(a_now);
            return true;
        }

        // Find the first plausible actor intersected by the projectile's current
        // straight-line trajectory. This is a fallback for projectiles without a
        // desiredTarget handle (i.e. no TDM-style target assignment).
        Contact FindContact(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_origin,
            const RE::NiPoint3& a_velocity, float a_horizon, float a_radiusMult, bool a_leadTarget)
        {
            Contact best;
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return best;
            }

            for (auto& handle : lists->highActorHandles) {
                const auto ptr = handle.get();
                auto* actor = ptr.get();
                if (!Predict::IsCandidate(a_player, actor) || actor->IsBlocking()) {
                    continue;
                }

                const float height = actor->GetHeight();
                auto center = actor->GetPosition();
                center.z += height * 0.5f;

                const auto targetVelocity = a_leadTarget ? ActorVelocity(actor) : RE::NiPoint3{};
                const auto relative = center - a_origin;
                const auto relativeVelocity = targetVelocity - a_velocity;
                const float speedSq = relativeVelocity.SqrLength();
                const float t = speedSq > 1.0e-4f ?
                    std::clamp(-relative.Dot(relativeVelocity) / speedSq, 0.0f, a_horizon) : 0.0f;
                const auto miss = relative + relativeVelocity * t;
                const float radius = BodyRadius(actor) * a_radiusMult;

                if (std::hypot(miss.x, miss.y) > radius || std::abs(miss.z) > height * 0.55f + radius * 0.15f) {
                    continue;
                }
                if (!best.actor || t < best.time) {
                    best = { actor, t };
                }
            }
            return best;
        }

        // A few automatic spell systems steer missiles themselves but do not
        // populate Projectile::desiredTarget. For those, estimate the intended
        // target from a conservative forward cone. This is deliberately limited
        // to magic missiles and is a heuristic, not a claim of guaranteed impact.
        Contact FindHomingCandidate(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_origin,
            const RE::NiPoint3& a_velocity, float a_maxETA, float a_maxAngleDegrees)
        {
            Contact best;
            const float speed = a_velocity.Length();
            if (speed < 1.0f) {
                return best;
            }

            const RE::NiPoint3 direction{
                a_velocity.x / speed,
                a_velocity.y / speed,
                a_velocity.z / speed
            };
            const float maxAngle = a_maxAngleDegrees * kDegToRad;
            const float minDot = std::cos(maxAngle);
            float bestScore = std::numeric_limits<float>::max();

            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return best;
            }

            for (auto& handle : lists->highActorHandles) {
                const auto ptr = handle.get();
                auto* actor = ptr.get();
                if (!Predict::IsCandidate(a_player, actor) || actor->IsBlocking()) {
                    continue;
                }

                const float height = actor->GetHeight();
                auto center = actor->GetPosition();
                center.z += height * 0.5f;

                const float distance = (center - a_origin).Length();
                const float eta = distance / speed;
                if (eta <= 0.0f || eta > a_maxETA) {
                    continue;
                }

                // Lead the target by the estimated travel time, then test whether
                // it remains inside the projectile's current steering cone.
                center += ActorVelocity(actor) * eta;
                const auto toTarget = center - a_origin;
                const float futureDistance = toTarget.Length();
                if (futureDistance < 1.0f) {
                    continue;
                }
                const float dot = std::clamp(direction.Dot(toTarget) / futureDistance, -1.0f, 1.0f);
                if (dot < minDot) {
                    continue;
                }

                const float angle = std::acos(dot);
                // Prefer the target most aligned with the launch vector; ETA is a
                // small tie-breaker so a farther target directly ahead can still win.
                const float score = angle + eta * 0.025f;
                if (score < bestScore) {
                    bestScore = score;
                    best = { actor, eta };
                }
            }
            return best;
        }

        bool ClearPath(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_from,
            const RE::NiPoint3& a_to, RE::Actor* a_target)
        {
            auto* tes = RE::TES::GetSingleton();
            if (!tes) {
                return false;
            }
            const float scale = RE::bhkWorld::GetWorldScale();

            RE::bhkPickData pick;
            pick.rayInput.from = RE::hkVector4(a_from * scale);
            pick.rayInput.to = RE::hkVector4(a_to * scale);
            RE::CFilter filter;
            a_player->GetCollisionFilterInfo(filter);
            filter.SetCollisionLayer(RE::COL_LAYER::kLOS);
            pick.rayInput.filterInfo = filter;
            tes->Pick(pick);

            if (!pick.rayOutput.HasHit()) {
                return true;
            }
            if (!pick.rayOutput.rootCollidable) {
                return false;
            }
            return RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable) == a_target;
        }

        bool IsEnabled(Kind a_kind, const Settings::Data& a_cfg)
        {
            switch (a_kind) {
            case Kind::kArrow: return a_cfg.enableRanged;
            case Kind::kMissile: return a_cfg.enableMagic;
            case Kind::kBeam: return a_cfg.enableMagic && a_cfg.enableBeam;
            default: return false;
            }
        }

        bool IsPlayerOwnedProjectile(RE::Projectile* a_projectile, RE::PlayerCharacter* a_player,
            const RE::Projectile::PROJECTILE_RUNTIME_DATA& a_data, const Settings::Data& a_cfg)
        {
            const auto shooter = a_data.shooter.get();
            if (shooter && shooter.get() == a_player) {
                return true;
            }

            // Some automatic/secondary spell systems create a projectile whose
            // immediate shooter is a proxy actor. ActorCause can preserve the
            // original responsible actor, so opt-in ownership stays player-only.
            if (a_cfg.useActorCauseOwnership) {
                if (auto* cause = a_projectile->GetActorCause()) {
                    const auto causeActor = cause->actor.get();
                    if (causeActor && causeActor.get() == a_player) {
                        return true;
                    }
                }
            }
            return false;
        }

        void CheckProjectile(RE::Projectile* a_projectile, Kind a_kind)
        {
            const auto& cfg = Settings::current;
            if (!IsEnabled(a_kind, cfg) || !a_projectile) {
                return;
            }

            auto& data = a_projectile->GetProjectileRuntimeData();
            const auto token = reinterpret_cast<std::uintptr_t>(a_projectile);

            // Only a collision with the target we predicted should finish this
            // projectile's slow-mo. A collision with scenery/another actor may be
            // a ricochet (Ricochet framework), so keep tracking that trajectory.
            if (a_kind != Kind::kBeam && !data.impacts.empty()) {
                bool hitTrackedTarget = false;
                for (auto* impact : data.impacts) {
                    if (!impact) {
                        continue;
                    }
                    const auto collidee = impact->collidee.get();
                    auto* hitActor = collidee ? collidee->As<RE::Actor>() : nullptr;
                    if (hitActor && SlowMo::NotifyProjectileImpact(token, hitActor)) {
                        hitTrackedTarget = true;
                    }
                }
                if (hitTrackedTarget) {
                    projectileScans.erase(token);
                    return;
                }
                // An impact recorded before this projectile triggered means we
                // missed the launch window. Do not start cinematic slow motion
                // after it has already collided; an already-tracked ricochet may
                // continue through the branch above.
                if (!SlowMo::IsTrackingProjectile(token)) {
                    projectileScans.erase(token);
                    return;
                }
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !IsPlayerOwnedProjectile(a_projectile, player, data, cfg) || !SlowMo::CanStart()) {
                return;
            }
            if (a_kind != Kind::kArrow && !data.spell) {
                return;
            }
            if (!ShouldScanProjectile(a_projectile, Clock::now())) {
                return;
            }

            RE::NiPoint3 velocity;
            float projectileSpeed = 0.0f;
            float horizon = cfg.projectileLeadTime;
            if (a_kind == Kind::kBeam) {
                velocity = Forward(a_projectile) * data.range;
                horizon = 1.0f;
            } else {
                a_projectile->GetLinearVelocity(velocity);
                projectileSpeed = velocity.Length();
                if (projectileSpeed < 1.0f) {
                    projectileSpeed = a_projectile->GetSpeed();
                    velocity = Forward(a_projectile) * projectileSpeed;
                }
            }

            RE::Actor* target = nullptr;
            float estimatedETA = 0.0f;
            bool usedDesiredTarget = false;
            bool usedHomingFallback = false;

            // TDM and other projectile aim systems can populate this engine field.
            // For a homing shot this lets us evaluate the locked target immediately,
            // rather than waiting until the projectile is nearly at its collision arc.
            if (cfg.useDesiredTarget && a_kind != Kind::kBeam) {
                const auto desiredHandle = data.desiredTarget.get();
                auto* desiredRef = desiredHandle.get();
                auto* desiredActor = desiredRef ? desiredRef->As<RE::Actor>() : nullptr;
                if (desiredActor && Predict::IsCandidate(player, desiredActor) && !desiredActor->IsBlocking()) {
                    auto destination = desiredActor->GetPosition();
                    destination.z += desiredActor->GetHeight() * 0.5f;
                    const float distance = (destination - a_projectile->GetPosition()).Length();
                    const float speed = std::max(projectileSpeed, 1.0f);
                    const float eta = distance / speed;
                    if (eta <= cfg.homingMaxETA) {
                        target = desiredActor;
                        estimatedETA = eta;
                        usedDesiredTarget = true;
                    }
                }
            }

            if (!target) {
                const auto contact = FindContact(player, a_projectile->GetPosition(), velocity,
                    horizon, cfg.projectileHitRadiusMult, a_kind != Kind::kBeam);
                if (contact.actor && (a_kind == Kind::kBeam || contact.time < horizon)) {
                    target = contact.actor;
                    estimatedETA = contact.time;
                }
            }

            // Fallback for auto-cast / scripted homing magic that has player
            // ownership metadata but no desiredTarget handle. Linear contact
            // remains first choice; the steering cone is used only when that fails.
            if (!target && a_kind == Kind::kMissile && cfg.useHomingFallback) {
                const auto homing = FindHomingCandidate(player, a_projectile->GetPosition(), velocity,
                    cfg.homingMaxETA, cfg.homingFallbackAngleDegrees);
                target = homing.actor;
                estimatedETA = homing.time;
                usedHomingFallback = target != nullptr;
            }
            if (!target) {
                return;
            }

            if (!Predict::IsCandidate(player, target) || target->IsBlocking()) {
                return;
            }

            // A populated desiredTarget is an explicit target assignment. For TDM
            // homing, the path bends toward a moving body node, so a straight ray
            // check would reject valid curved trajectories. Keep LOS on fallback.
            if (cfg.requireProjectileLOS && !usedDesiredTarget && !usedHomingFallback) {
                auto losPoint = target->GetPosition();
                losPoint.z += target->GetHeight() * 0.5f;
                if (!ClearPath(player, a_projectile->GetPosition(), losPoint, target)) {
                    return;
                }
            }

            float damage = 0.0f;
            float margin = 1.0f;
            if (a_kind == Kind::kArrow) {
                damage = Predict::Arrow(player, target, data.weaponDamage) * cfg.rangedDamageMultiplier;
                margin = cfg.rangedSafetyMargin;
            } else {
                damage = Predict::Spell(player, target, data.spell) * cfg.magicDamageMultiplier;
                margin = cfg.magicSafetyMargin;
            }

            if (Predict::IsLethal(target, damage, margin)) {
                // The desiredTarget path can be early, so pass the estimated flight
                // time; SlowMo converts that game-time ETA into a real-time deadline.
                SlowMo::Start(target, damage, Predict::Health(target), token, estimatedETA);
                if (cfg.debugLog) {
                    const char* targetSource = usedDesiredTarget ? "desiredTarget" :
                        (usedHomingFallback ? "homing-cone" : "linear-contact");
                    logger::info("projectile prediction: kind={} source={} target={:08X} ETA={:.3f}s damage={:.1f}",
                        a_kind == Kind::kArrow ? "arrow" : (a_kind == Kind::kMissile ? "magic" : "beam"),
                        targetSource, target->GetFormID(), estimatedETA, damage);
                }
            }
        }

        // ---------------- Hooks ----------------

        struct AnimEventHook
        {
            static RE::BSEventNotifyControl thunk(
                RE::BSTEventSink<RE::BSAnimationGraphEvent>* a_this,
                const RE::BSAnimationGraphEvent* a_event,
                RE::BSTEventSource<RE::BSAnimationGraphEvent>* a_source)
            {
                if (a_event && a_event->holder && a_event->holder->IsPlayerRef()) {
                    static const RE::BSFixedString preHit{ "preHitFrame" };
                    static const RE::BSFixedString swing{ "weaponSwing" };
                    static const RE::BSFixedString leftSwing{ "weaponLeftSwing" };
                    if (a_event->tag == preHit || a_event->tag == swing || a_event->tag == leftSwing) {
                        meleePending = true;
                    }
                }
                return func(a_this, a_event, a_source);
            }

            static inline REL::Relocation<decltype(thunk)> func;
        };

        struct PlayerUpdateHook
        {
            static void thunk(RE::PlayerCharacter* a_this, float a_delta)
            {
                func(a_this, a_delta);
                SlowMo::Update();
                if (meleePending.exchange(false)) {
                    CheckMelee(a_this);
                }
            }

            static inline REL::Relocation<decltype(thunk)> func;
        };

        template <class T, Kind K>
        struct ProjectileHook
        {
            static void thunk(T* a_this, float a_delta)
            {
                func(a_this, a_delta);
                CheckProjectile(a_this, K);
            }

            static inline REL::Relocation<decltype(thunk)> func;

            static void Install(REL::VariantID a_vtable)
            {
                REL::Relocation<std::uintptr_t> vtable{ a_vtable };
                func = vtable.write_vfunc(0xAB, thunk);
            }
        };
    }

    void Install()
    {
        static bool installed = false;
        if (installed) {
            return;
        }
        installed = true;

        REL::Relocation<std::uintptr_t> animSink{ RE::VTABLE_PlayerCharacter[2] };
        AnimEventHook::func = animSink.write_vfunc(0x1, AnimEventHook::thunk);

        REL::Relocation<std::uintptr_t> player{ RE::VTABLE_PlayerCharacter[0] };
        PlayerUpdateHook::func = player.write_vfunc(0xAD, PlayerUpdateHook::thunk);

        ProjectileHook<RE::ArrowProjectile, Kind::kArrow>::Install(RE::VTABLE_ArrowProjectile[0]);
        ProjectileHook<RE::MissileProjectile, Kind::kMissile>::Install(RE::VTABLE_MissileProjectile[0]);
        ProjectileHook<RE::BeamProjectile, Kind::kBeam>::Install(RE::VTABLE_BeamProjectile[0]);

        logger::info("Hooks terpasang (runtime {})", REL::Module::get().version().string());
    }

    void ResetState()
    {
        meleePending = false;
        projectileScans.clear();
    }
}
