#include "Hooks.h"
#include "Atmosphere.h"
#include "OnHitBonus.h"
#include "Cinematic.h"
#include "Focus.h"
#include "FreeflowRules.h"
#include "FreeflowSync.h"

#include <mutex>
#include <unordered_set>
#include <vector>

#include "Predict.h"
#include "Sequence.h"
#include "Settings.h"
#include "SlowMo.h"

namespace Hooks
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        std::atomic_bool meleePending{ false };
        // Time of the last weapon swing animation event (steady clock ticks).
        std::atomic<Clock::rep> lastSwingEvent{ 0 };
        std::atomic<Clock::rep> lastWeaponSwing{ 0 };  // the contact part of a swing
        std::atomic<Clock::rep> lastAttackPress{ 0 };
        // Last frame the player was in the swing attack state.
        std::atomic<Clock::rep> lastSwingState{ 0 };

        constexpr float kDegToRad = 0.01745329252f;
        constexpr float kTwoPi = 6.28318530718f;

        struct ProjectileScanState
        {
            Clock::time_point lastActivity{};
            Clock::time_point lastScan{};
            bool              rejected{ false };  // failed the chance roll
        };

        std::unordered_map<std::uintptr_t, ProjectileScanState> projectileScans;
        Clock::time_point nextProjectileCleanup{};

        std::mutex projectileScanLock;  // guards projectileScans + nextProjectileCleanup

        bool IsPlayerResponsible(RE::Actor* a_actor, RE::PlayerCharacter* a_player, bool a_checkActorCause)
        {
            if (!a_actor || !a_player) {
                return false;
            }
            if (a_actor == a_player) {
                return true;
            }
            if (a_checkActorCause) {
                if (auto* cause = a_actor->GetActorCause()) {
                    const auto responsible = cause->actor.get();
                    if (responsible && responsible.get() == a_player) {
                        return true;
                    }
                }
            }
            return false;
        }

        // ---------------- Magic impact: kill confirmation ----------------
        // Projectile tracking does not see all magic (summoned entities, hazards,
        // auto-cast). ValueModifierEffect::ModifyActorValue is where the engine
        // actually removes HP for a magic effect. There we only RECORD the
        // player's victim; on the next frame, on the main thread, slow motion
        // starts if that victim really died. No damage estimate is involved.

        // Only the blow itself counts. Effects with a duration (poison, burning
        // spells) and the later "taper" ticks of an instant effect (the burn
        // after Firebolt or Fireball) are damage over time.
        constexpr float kContactWindow = 0.15f;

        std::unordered_map<const RE::ActiveEffect*, float> seenEffects;  // effect -> last elapsed; guarded by pendingLock

        std::mutex pendingLock;

        // Damage a spell did on impact, and weapon hits waiting to be matched
        // with it. Guarded by pendingLock.
        struct Burst
        {
            RE::FormID            target;
            float                 damage;
            std::chrono::steady_clock::time_point at;
        };
        struct WeaponHit
        {
            RE::FormID            target;
            bool                  power;
            std::chrono::steady_clock::time_point at;
        };
        std::vector<Burst>     bursts;
        std::vector<WeaponHit> unmatchedHits;
        OnHit::Bonus           lightBonus;  // main thread only
        OnHit::Bonus           powerBonus;

        // true the first time this effect instance damages anything.
        bool FirstBlow(const RE::ActiveEffect* a_effect)
        {
            const std::scoped_lock guard(pendingLock);
            if (seenEffects.size() > 512) {
                seenEffects.clear();
            }
            const auto [it, added] = seenEffects.try_emplace(a_effect, a_effect->elapsedSeconds);
            // A smaller age at the same address is a new effect.
            const bool first = added || a_effect->elapsedSeconds < it->second;
            it->second = a_effect->elapsedSeconds;
            return first;
        }

        std::vector<RE::ActorHandle> pendingKills;

        // Rune (Lobber projectile) and cloak payloads: not "projectile attacks".
        // Filled once before the hooks are installed, read-only afterwards.
        std::unordered_set<const RE::MagicItem*> excludedMagic;

        template <class TSpell>
        void CollectExcludedMagic(RE::TESDataHandler* a_data)
        {
            for (auto* spell : a_data->GetFormArray<TSpell>()) {
                if (!spell) {
                    continue;
                }
                for (auto* effect : spell->effects) {
                    auto* base = effect ? effect->baseEffect : nullptr;
                    if (!base) {
                        continue;
                    }
                    if (base->GetArchetype() == RE::EffectSetting::Archetype::kCloak && base->data.associatedForm) {
                        if (auto* cloakSpell = base->data.associatedForm->template As<RE::SpellItem>()) {
                            excludedMagic.insert(cloakSpell);
                        }
                    }
                    auto* projectile = base->data.projectileBase;
                    if (projectile && projectile->IsGrenade()) {
                        auto* explosion = projectile->data.explosionType;
                        if (explosion && explosion->formEnchanting) {
                            excludedMagic.insert(explosion->formEnchanting);
                        }
                    }
                }
            }
        }

        bool IsKillCandidateHit(RE::ValueModifierEffect* a_effect, RE::Actor* a_target,
            float a_value, RE::ActorValue a_actorValue)
        {
            const auto& cfg = Settings::current;
            // This runs very often: cheapest checks first.
            if (!(cfg.enableMagic || cfg.enableMelee) || a_value >= 0.0f || !a_effect || !a_target) {
                return false;
            }
            const auto actorValue = a_actorValue != RE::ActorValue::kNone ? a_actorValue : a_effect->actorValue;
            if (actorValue != RE::ActorValue::kHealth) {
                return false;
            }

            const auto* spell = a_effect->spell;
            const auto* effect = a_effect->effect;
            if (!spell || !effect || !effect->baseEffect || !effect->baseEffect->IsDetrimental()) {
                return false;
            }
            const auto casting = spell->GetCastingType();
            if (casting == RE::MagicSystem::CastingType::kConcentration ||
                casting == RE::MagicSystem::CastingType::kConstantEffect) {
                return false;
            }
            if (effect->effectItem.duration > 0 || a_effect->elapsedSeconds > kContactWindow) {
                return false;
            }
            if (excludedMagic.contains(spell)) {
                return false;
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto caster = a_effect->GetCasterActor();
            if (!IsPlayerResponsible(caster.get(), player, cfg.useActorCauseOwnership)) {
                return false;
            }
            // HP > 0 before this hit: hits on corpses do not count.
            return Predict::IsCandidate(player, a_target) && Predict::Health(a_target) > 0.0f &&
                FirstBlow(a_effect);
        }

        template <class TEffect>
        struct EffectDamageHook
        {
            static void thunk(RE::ValueModifierEffect* a_this, RE::Actor* a_target,
                float a_value, RE::ActorValue a_actorValue)
            {
                const bool watch = IsKillCandidateHit(a_this, a_target, a_value, a_actorValue);
                const auto handle = watch ? a_target->GetHandle() : RE::ActorHandle{};
                if (watch) {
                    const std::scoped_lock guard(pendingLock);
                    if (bursts.size() > 64) {
                        bursts.erase(bursts.begin());
                    }
                    bursts.push_back({ a_target->GetFormID(), -a_value, std::chrono::steady_clock::now() });
                }
                if (watch && Settings::current.debugLog) {
                    logger::info("[MagicImpact] hit target={:08X} spell={:08X} delta={:.2f} HP={:.2f}",
                        a_target->GetFormID(), a_this->spell->GetFormID(), a_value, Predict::Health(a_target));
                }

                func(a_this, a_target, a_value, a_actorValue);

                if (watch) {
                    const std::scoped_lock guard(pendingLock);
                    pendingKills.push_back(handle);
                }
            }

            static inline REL::Relocation<decltype(thunk)> func;

            static void Install()
            {
                REL::Relocation<std::uintptr_t> vtable{ TEffect::VTABLE[0] };
                func = vtable.write_vfunc(0x20, thunk);
            }
        };

        Settings::Category ConfirmedCategory(RE::Actor* a_victim);
        // false: a damage-over-time death that must not start a slow motion of
        // its own. A melee one with a swing on the way is started here instead.
        bool KilledByTheBlow(RE::Actor* a_victim, Settings::Category a_category);

        // Called from the main thread (PlayerCharacter::Update).
        void ProcessPendingKills()
        {
            std::vector<RE::ActorHandle> batch;
            {
                const std::scoped_lock guard(pendingLock);
                batch.swap(pendingKills);
            }
            for (const auto& handle : batch) {
                if (!SlowMo::CanStart()) {
                    return;
                }
                const auto ptr = handle.get();
                auto* target = ptr.get();
                if (target && (target->IsDead() || Predict::Health(target) <= 0.0f)) {
                    const auto category = ConfirmedCategory(target);
                    if (category == Settings::Category::kMagic && !Settings::current.enableMagic) {
                        continue;
                    }
                    if (!SlowMo::WasRejected(target) && KilledByTheBlow(target, category) &&
                        SlowMo::Start(category, target, 0.0f, Predict::Health(target)) &&
                        Settings::current.debugLog) {
                        logger::info("[MagicImpact] kill confirmed target={:08X}{}", target->GetFormID(),
                            category == Settings::Category::kMagic ? "" : " (on-hit effect of a weapon or arrow)");
                    }
                }
            }
        }

        void InstallMagicImpactHooks()
        {
            if (auto* data = RE::TESDataHandler::GetSingleton()) {
                CollectExcludedMagic<RE::SpellItem>(data);
                CollectExcludedMagic<RE::ScrollItem>(data);
            }

            // Each subclass has its own vtable, so hook them one by one.
            EffectDamageHook<RE::ValueModifierEffect>::Install();
            EffectDamageHook<RE::DualValueModifierEffect>::Install();
            EffectDamageHook<RE::PeakValueModifierEffect>::Install();
            EffectDamageHook<RE::AbsorbEffect>::Install();
            EffectDamageHook<RE::AccumulatingValueModifierEffect>::Install();
            EffectDamageHook<RE::TargetValueModifierEffect>::Install();
            EffectDamageHook<RE::ValueAndConditionsEffect>::Install();

            logger::info("[MagicImpact] hooks installed; {} rune/cloak spells excluded", excludedMagic.size());
        }

        // ---------------- Custom combat mods: confirmed melee kills ----------------
        // Mods such as Freeflow Combat play attack animations themselves, so the
        // swing events used for prediction never fire. For those swings, slow
        // motion starts when the engine reports that the player killed someone.

        std::vector<RE::ActorHandle> pendingMeleeKills;  // guarded by pendingLock

        std::unordered_map<RE::FormID, Clock::time_point> weaponHits;  // victim -> last hit by the player; guarded by pendingLock
        std::unordered_map<RE::FormID, Clock::time_point> arrowHits;   // the same for bows and crossbows

        std::unordered_map<RE::FormID, Clock::time_point> blockedHits;  // guarded by pendingLock

        // A quarter second after each weapon hit: what did spells add to it?
        void LearnBonus()
        {
            using std::chrono::milliseconds;
            std::vector<std::pair<bool, float>> done;
            {
                const std::scoped_lock guard(pendingLock);
                const auto now = Clock::now();
                for (auto it = unmatchedHits.begin(); it != unmatchedHits.end();) {
                    if (now - it->at < milliseconds(300)) {
                        ++it;
                        continue;
                    }
                    float most = 0.0f;
                    for (const auto& burst : bursts) {
                        const auto apart = burst.at > it->at ? burst.at - it->at : it->at - burst.at;
                        if (burst.target == it->target && apart < milliseconds(250)) {
                            most = std::max(most, burst.damage);
                        }
                    }
                    done.emplace_back(it->power, most);
                    it = unmatchedHits.erase(it);
                }
            }
            for (const auto& [power, damage] : done) {
                auto& bonus = power ? powerBonus : lightBonus;
                const float before = bonus.Expected();
                bonus.Add(damage);
                if (Settings::current.debugLog && std::abs(bonus.Expected() - before) > 25.0f) {
                    logger::info("[Bonus] on-hit damage now counted for {} attacks: {:.0f}", power ? "power" : "light",
                        bonus.Expected());
                }
            }
        }

        class HitSink : public RE::BSTEventSink<RE::TESHitEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_event,
                RE::BSTEventSource<RE::TESHitEvent>*) override
            {
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!a_event || !player || a_event->cause.get() != player || !a_event->target) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                // Weapons, shields and fists; not the ticks of spells or poisons.
                const auto* source = a_event->source ? RE::TESForm::LookupByID(a_event->source) : nullptr;
                if (source && !source->Is(RE::FormType::Weapon) && !source->Is(RE::FormType::Armor)) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const bool arrow = a_event->projectile != 0;
                if (arrow && !source) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::scoped_lock guard(pendingLock);
                auto& hits = arrow ? arrowHits : weaponHits;
                if (hits.size() > 256) {
                    hits.clear();
                }
                hits[a_event->target->GetFormID()] = Clock::now();
                if (!arrow && !a_event->flags.any(RE::TESHitEvent::Flag::kHitBlocked)) {
                    if (unmatchedHits.size() > 32) {
                        unmatchedHits.erase(unmatchedHits.begin());
                    }
                    unmatchedHits.push_back({ a_event->target->GetFormID(),
                        a_event->flags.any(RE::TESHitEvent::Flag::kPowerAttack), Clock::now() });
                }
                if (a_event->flags.any(RE::TESHitEvent::Flag::kHitBlocked)) {
                    blockedHits[a_event->target->GetFormID()] = Clock::now();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        bool HitRecently(const std::unordered_map<RE::FormID, Clock::time_point>& a_hits, RE::Actor* a_victim,
            std::chrono::milliseconds a_within = std::chrono::milliseconds(600))
        {
            const std::scoped_lock guard(pendingLock);
            const auto it = a_hits.find(a_victim->GetFormID());
            return it != a_hits.end() && Clock::now() - it->second < a_within;
        }

        bool HitByWeapon(RE::Actor* a_victim) { return HitRecently(weaponHits, a_victim); }

        // A new weapon hit since a_since; health lost to DOT does not count.
        bool HitSince(RE::Actor* a_victim, Clock::time_point a_since)
        {
            const std::scoped_lock guard(pendingLock);
            const auto it = weaponHits.find(a_victim->GetFormID());
            return it != weaponHits.end() && it->second >= a_since;
        }

        class DeathSink : public RE::BSTEventSink<RE::TESDeathEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event,
                RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                const auto& cfg = Settings::current;
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!cfg.enableMelee || !cfg.customCombatSupport || !a_event || !player ||
                    a_event->actorKiller.get() != player) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* victim = a_event->actorDying ? a_event->actorDying->As<RE::Actor>() : nullptr;
                if (!victim || victim == player || victim->IsPlayerTeammate() ||
                    (cfg.onlyHostile && !victim->IsHostileToActor(player))) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                // Melee only, and only when the normal swing detection saw nothing.
                const auto sinceSwing = Clock::now().time_since_epoch() - Clock::duration(lastSwingEvent.load());
                // The death report can arrive just after the swing window closed.
                const auto sinceState = Clock::now().time_since_epoch() - Clock::duration(lastSwingState.load());
                const bool swinging = player->AsActorState()->GetAttackState() == RE::ATTACK_STATE_ENUM::kSwing ||
                    sinceState < std::chrono::milliseconds(500);
                // A swing that raised its event was predicted on; if that said no and
                // the blow killed anyway, this is the late but certain start.
                if (!swinging || (!cfg.slowOnMissedKill && sinceSwing < std::chrono::milliseconds(1500))) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (cfg.skipSequences && (Sequence::Active(player) || Sequence::Active(victim))) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::scoped_lock guard(pendingLock);
                pendingMeleeKills.push_back(victim->GetHandle());
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        float BodyRadius(RE::Actor* a_actor)
        {
            const float width = a_actor->GetBoundMax().x - a_actor->GetBoundMin().x;
            return std::clamp(width * 0.5f * a_actor->GetScale(), 25.0f, 200.0f);
        }

        bool freeflowLoaded{ false };
        bool swingHeavy{ false };  // the last attack press was a heavy one

        // ---------------- Melee: waiting for the blow ----------------

        // The melee prediction being waited on. Main thread only.
        struct Watch
        {
            bool              active{ false };
            RE::ActorHandle   target{};
            float             predicted{ 0.0f };
            float             before{ 0.0f };
            Clock::time_point started{};
            Clock::time_point landed{};  // zero until the player's weapon hits
        };
        Watch watch;

        void ArmWatch(RE::Actor* a_target, float a_predicted)
        {
            watch = { true, a_target->GetHandle(), a_predicted, Predict::Health(a_target), Clock::now(), {} };
        }

        void UpdateWatch(RE::PlayerCharacter* a_player)
        {
            if (!watch.active) {
                return;
            }
            const auto& cfg = Settings::current;
            const auto ptr = watch.target.get();
            auto* target = ptr.get();
            const auto info = SlowMo::Get();
            const bool ours = info.active && info.target == watch.target;
            const auto now = Clock::now();
            const float speed = info.active ? info.speed : 1.0f;
            const auto gameSeconds = [&](Clock::time_point a_from) {
                return std::chrono::duration<float>(now - a_from).count() * speed;
            };
            if (!target) {
                watch.active = false;
                return;
            }
            if (watch.landed == Clock::time_point{}) {
                // A body that damage over time already killed may take no hit:
                // the swing event tells that the blade is there.
                const bool swung = target->IsDead() && Clock::time_point(Clock::duration(lastWeaponSwing.load())) >=
                    watch.started - std::chrono::milliseconds(150);
                // The blade was swung and nothing reached the target: missed or
                // dodged. Another swing event of the same attack restarts the clock.
                const auto blade = Clock::time_point(Clock::duration(lastWeaponSwing.load()));
                if (ours && !HitSince(target, watch.started) && !target->IsDead() && blade >= watch.started - std::chrono::milliseconds(50) &&
                    gameSeconds(blade) > 0.45f) {
                    watch.active = false;
                    SlowMo::EndWithin(0.1f);
                    if (cfg.debugLog) {
                        logger::info("[Outcome] target={:08X} swung and missed", target->GetFormID());
                    }
                    return;
                }
                if (HitSince(target, watch.started) || swung) {
                    watch.landed = now;
                    if (ours) {
                        SlowMo::Contact();
                    }
                } else if (ours && a_player->AsActorState()->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal) {
                    SlowMo::EndWithin(0.2f);  // knocked down: the swing is not coming
                } else if (std::chrono::duration<float>(now - watch.started).count() > 30.0f ||
                    (!ours && std::chrono::duration<float>(now - watch.started).count() > 6.0f)) {
                    watch.active = false;
                }
                return;
            }
            if (gameSeconds(watch.landed) < 0.3f) {
                return;
            }
            watch.active = false;

            const float health = Predict::Health(target);
            const float took = watch.before - health;
            const bool died = target->IsDead() || health <= 0.0f;
            if (cfg.debugLog) {
                logger::info("[Outcome] target={:08X} predicted={:.1f} HP={:.1f}->{:.1f} {}", target->GetFormID(),
                    watch.predicted, watch.before, health, died ? "died" : "survived");
            }
            if (died || !ours) {
                return;
            }
            // Freeflow's own finisher takes almost nothing at contact and kills
            // later in its animation: keep waiting for that death.
            const bool blocked = target->IsBlocking() || HitRecently(blockedHits, target, std::chrono::milliseconds(1500));
            // Its finisher still takes a little (2 %); nothing at all is a dodge.
            if (freeflowLoaded && !blocked && took > 2.0f && took < watch.predicted * 0.1f) {
                SlowMo::HoldFor(1.2f);
                return;
            }
            if (cfg.guaranteeKill && !blocked && !target->IsEssential()) {
                target->KillImpl(a_player, health + 1.0f, true, false);
                return;
            }
            SlowMo::EndWithin(0.2f);  // it landed and did not kill: do not linger
        }

        // ---------------- Melee ----------------

        // A melee trigger waiting for its start delay. Main thread only.
        struct DelayedMelee
        {
            bool              pending{ false };
            RE::ActorHandle   target{};
            float             damage{ 0.0f };
            float             health{ 0.0f };
            Clock::time_point due{};
            Settings::Category category{ Settings::Category::kMeleeThirdPerson };
            float             minWait{ 0.0f };
            Clock::time_point armed{};  // only a hit after this cancels
        };
        DelayedMelee delayedMelee;

        void UpdateDelayedMelee()
        {
            if (!delayedMelee.pending) {
                return;
            }
            const auto ptr = delayedMelee.target.get();
            auto* target = ptr.get();
            const auto now = Clock::now();
            if (!target || now - delayedMelee.due > std::chrono::seconds(1)) {
                delayedMelee.pending = false;
                return;
            }
            const float health = Predict::Health(target);
            const bool dead = target->IsDead() || health <= 0.0f;
            // Already hit but still alive: cancel.
            if (!dead && HitSince(target, delayedMelee.armed)) {
                delayedMelee.pending = false;
                return;
            }
            if (dead || now >= delayedMelee.due) {
                delayedMelee.pending = false;
                if (SlowMo::CanStart()) {
                    if (SlowMo::Start(delayedMelee.category, target, delayedMelee.damage, health, 0, 0.0f,
                            delayedMelee.minWait, true)) {
                        ArmWatch(target, delayedMelee.damage);
                    }
                }
            }
        }

        // First and third person have their own settings (animation lengths differ).
        Settings::Category MeleeCategory()
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            return camera && camera->IsInFirstPerson() ?
                Settings::Category::kMeleeFirstPerson : Settings::Category::kMeleeThirdPerson;
        }

        // A kill by an effect that rode on a blade or an arrow (enchantment, perk,
        // mod effect) is that attack's kill, not a spell's.
        Settings::Category ConfirmedCategory(RE::Actor* a_victim)
        {
            if (Settings::current.enableMelee && HitByWeapon(a_victim)) {
                return MeleeCategory();
            }
            if (Settings::current.enableRanged && HitRecently(arrowHits, a_victim)) {
                return Settings::Category::kRanged;
            }
            return Settings::Category::kMagic;
        }

        Settings::WeaponKind WeaponKindOf(const RE::TESObjectWEAP* a_weapon)
        {
            if (!a_weapon) {
                return Settings::kUnarmed;
            }
            switch (a_weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandDagger: return Settings::kDagger;
            case RE::WEAPON_TYPE::kOneHandSword: return Settings::kSword;
            case RE::WEAPON_TYPE::kOneHandAxe: return Settings::kWarAxe;
            case RE::WEAPON_TYPE::kOneHandMace: return Settings::kMace;
            case RE::WEAPON_TYPE::kTwoHandSword: return Settings::kGreatsword;
            case RE::WEAPON_TYPE::kTwoHandAxe: return Settings::kBattleaxe;
            default: return Settings::kUnarmed;
            }
        }

        std::string EventName(const RE::BGSAttackData& a_attack)
        {
            std::string name = a_attack.event.c_str() ? a_attack.event.c_str() : "";
            std::transform(name.begin(), name.end(), name.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return name;
        }

        Settings::AttackType AttackTypeOf(RE::PlayerCharacter* a_player, const RE::BGSAttackData& a_attack,
            const std::string& a_event)
        {
            using Flag = RE::AttackData::AttackFlag;
            if (a_attack.data.flags.any(Flag::kBashAttack)) {
                return Settings::kBash;
            }
            if (a_player->IsInMidair() || a_event.find("jump") != std::string::npos) {
                return Settings::kJump;
            }
            if (a_player->AsActorState()->IsSprinting() || a_event.find("sprint") != std::string::npos) {
                return Settings::kSprint;
            }
            return a_attack.data.flags.any(Flag::kPowerAttack) ? Settings::kPower : Settings::kLight;
        }

        struct Swing
        {
            float damage{ 0.0f };
            bool  lethal{ false };
            bool  byRules{ false };  // Freeflow's finishing floor
        };
        Swing FreeflowSwing(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_heavy, float a_threshold);
        // Freeflow scales every melee hit of the player, in any view and also
        // swings it does not animate itself.
        Swing Assess(RE::Actor* a_target, float a_damage, bool a_critical, bool a_heavy, bool a_power,
            float a_threshold);
        bool  FreeflowDrives(RE::PlayerCharacter* a_player);

        bool Deadly(RE::Actor* a_target, float a_damage, bool a_critical, float a_threshold)
        {
            // A random critical is never "certain", so it only passes via the HP threshold.
            return (!a_critical && Predict::IsLethal(a_target, a_damage, Settings::current.safetyMargin)) ||
                (a_damage > 0.0f && Predict::BelowThreshold(a_target, a_threshold));
        }

        void CheckMelee(RE::PlayerCharacter* a_player)
        {
            auto& cfg = Settings::current;
            if (!cfg.enableMelee || delayedMelee.pending || !SlowMo::CanStart() || a_player->IsInKillMove()) {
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

            const auto category = MeleeCategory();
            const float threshold = cfg.For(category).healthThreshold;
            const auto event = EventName(*attack);
            const auto type = AttackTypeOf(a_player, *attack, event);
            auto* held = a_player->GetEquippedObject(false);
            const auto kind = WeaponKindOf(weapon ? weapon : (held ? held->As<RE::TESObjectWEAP>() : nullptr));
            const float startDelay = category == Settings::Category::kMeleeFirstPerson ?
                cfg.meleeFirstStartDelay : cfg.ThirdPersonDelay(type, kind, event);

            float reach = 141.0f * (weapon ? weapon->GetReach() : 1.0f) * a_player->GetScale() * cfg.meleeReachMult;
            if (type == Settings::kSprint) {
                reach += 250.0f;  // the run carries the blade to the target
            }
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

                const bool power = type == Settings::kPower;
                Swing swing;
                if (FreeflowDrives(a_player)) {
                    // Freeflow raises these events for its own swings too; its
                    // damage multipliers must count here as on the button press.
                    swing = FreeflowSwing(a_player, target, power || swingHeavy, threshold);
                } else {
                    bool critical = false;
                    const float damage = Predict::Melee(a_player, target, entry, attack->IsLeftAttack(), critical);
                    // Freeflow counts a blow as heavy only for its own swings.
                    const bool heavy = swingHeavy && category != Settings::Category::kMeleeFirstPerson &&
                        Clock::now() - Clock::time_point(Clock::duration(lastAttackPress.load())) < std::chrono::seconds(3);
                    swing = Assess(target, damage, critical, heavy,
                        power || heavy || type == Settings::kSprint || type == Settings::kJump, threshold);
                }
                const float damage = swing.damage;
                if (swing.lethal) {
                    if (SlowMo::WasRejected(target)) {
                        return;
                    }
                    if (cfg.debugLog) {
                        logger::info("swing predicted deadly: damage={:.1f} HP={:.1f} attack={} weapon={} event={} delay={:.2f}s",
                            damage, Predict::Health(target),
                            Settings::kAttackTypeNames[type], Settings::kWeaponKindNames[kind], event, startDelay);
                    }
                    if (startDelay > 0.0f) {
                        delayedMelee = { true, target->GetHandle(), damage, Predict::Health(target),
                            Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                std::chrono::duration<float>(startDelay)), category };
                        delayedMelee.armed = Clock::now();
                    } else if (SlowMo::Start(category, target, damage, Predict::Health(target), 0, 0.0f, 0.0f, true)) {
                        ArmWatch(target, damage);
                    }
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

        void RejectProjectile(std::uintptr_t a_token)
        {
            const std::scoped_lock guard(projectileScanLock);
            projectileScans[a_token].rejected = true;
        }

        void ForgetProjectile(std::uintptr_t a_token)
        {
            const std::scoped_lock guard(projectileScanLock);
            projectileScans.erase(a_token);
        }

        bool ShouldScanProjectile(RE::Projectile* a_projectile, Clock::time_point a_now)
        {
            const auto& cfg = Settings::current;
            const auto token = reinterpret_cast<std::uintptr_t>(a_projectile);
            const std::scoped_lock guard(projectileScanLock);
            auto& scan = projectileScans[token];
            scan.lastActivity = a_now;
            if (scan.rejected) {
                return false;
            }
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
                    ForgetProjectile(token);
                    return;
                }
                // An impact recorded before this projectile triggered means we
                // missed the launch window. Do not start cinematic slow motion
                // after it has already collided; an already-tracked ricochet may
                // continue through the branch above.
                if (!SlowMo::IsTrackingProjectile(token)) {
                    ForgetProjectile(token);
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

            if (!Predict::IsCandidate(player, target) || target->IsBlocking() || SlowMo::WasRejected(target)) {
                return;
            }

            // Too early: scan again later. Beams are instant, so they are never held back.
            const auto& timing = a_kind == Kind::kArrow ? cfg.rangedTiming : cfg.magicTiming;
            auto aimPoint = target->GetPosition();
            aimPoint.z += target->GetHeight() * 0.5f;
            const float remaining = (aimPoint - a_projectile->GetPosition()).Length();
            const float travelled = data.distanceMoved;
            if (a_kind != Kind::kBeam && !timing.Allows(travelled, remaining, estimatedETA)) {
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
            const auto category = a_kind == Kind::kArrow ? Settings::Category::kRanged : Settings::Category::kMagic;
            const float threshold = a_kind == Kind::kArrow ? cfg.ranged.healthThreshold : cfg.magic.healthThreshold;
            if (a_kind == Kind::kArrow) {
                damage = Predict::Arrow(player, target, data.weaponDamage) * cfg.rangedDamageMultiplier;
                margin = cfg.rangedSafetyMargin;
            } else {
                damage = Predict::Spell(player, target, data.spell) * cfg.magicDamageMultiplier;
                margin = cfg.magicSafetyMargin;
            }

            if (Predict::IsLethal(target, damage, margin) ||
                (damage > 0.0f && Predict::BelowThreshold(target, threshold))) {
                // The desiredTarget path can be early, so pass the estimated flight
                // time; SlowMo converts that game-time ETA into a real-time deadline.
                if (!SlowMo::Start(category, target, damage, Predict::Health(target), token, estimatedETA)) {
                    if (SlowMo::WasRejected(target)) {
                        RejectProjectile(token);
                    }
                    return;
                }
                SlowMo::SetProjectile(token, a_projectile->CreateRefHandle());
                Atmosphere::AddFocus(Focus::Of(a_projectile));
                if (cfg.debugLog) {
                    const char* targetSource = usedDesiredTarget ? "desiredTarget" :
                        (usedHomingFallback ? "homing-cone" : "linear-contact");
                    logger::info("projectile prediction: kind={} source={} target={:08X} ETA={:.3f}s damage={:.1f} distance={:.1f}m flown={:.1f}m",
                        a_kind == Kind::kArrow ? "arrow" : (a_kind == Kind::kMissile ? "magic" : "beam"),
                        targetSource, target->GetFormID(), estimatedETA, damage,
                        (travelled + remaining) / Settings::kUnitsPerMeter, travelled / Settings::kUnitsPerMeter);
                }
            }
        }

        // ---------------- Hooks ----------------

        // Called from the main thread (PlayerCharacter::Update).
        bool SwingOnTheWay(RE::PlayerCharacter* a_player)
        {
            const auto now = Clock::now();
            const auto pressed = Clock::time_point(Clock::duration(lastAttackPress.load()));
            const auto swung = Clock::time_point(Clock::duration(lastWeaponSwing.load()));
            return a_player->AsActorState()->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone ||
                (now - pressed < std::chrono::milliseconds(2500) && swung < pressed);
        }

        bool HoldsMagic(RE::PlayerCharacter* a_player)
        {
            for (const bool left : { false, true }) {
                auto* item = a_player->GetEquippedObject(left);
                if (!item) {
                    continue;
                }
                const auto* weapon = item->As<RE::TESObjectWEAP>();
                if (item->Is(RE::FormType::Spell) || (weapon && weapon->IsStaff())) {
                    return true;
                }
            }
            return false;
        }

        bool KilledByTheBlow(RE::Actor* a_victim, Settings::Category a_category)
        {
            using std::chrono::milliseconds;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return false;
            }
            if (a_category == Settings::Category::kRanged) {
                return HitRecently(arrowHits, a_victim, milliseconds(200));
            }
            if (HitRecently(weaponHits, a_victim, milliseconds(200))) {
                return true;  // the blow and the death came together
            }
            // No fresh hit. With a spell in hand this is a spell's own kill;
            // on a victim the player struck lately it is burning or bleeding.
            const bool melee = a_category != Settings::Category::kMagic ||
                (!HoldsMagic(player) && HitRecently(weaponHits, a_victim, milliseconds(15000)));
            if (!melee) {
                return true;
            }
            // It beat the blade: slow down for the swing that is on the way.
            const float apart = player->GetPosition().GetDistance(a_victim->GetPosition()) - BodyRadius(a_victim);
            const auto category = MeleeCategory();
            if (Settings::current.enableMelee && SwingOnTheWay(player) && apart < 250.0f &&
                SlowMo::Start(category, a_victim, 0.0f, Predict::Health(a_victim), 0, 0.0f, 0.0f, true)) {
                ArmWatch(a_victim, 0.0f);
                if (Settings::current.debugLog) {
                    logger::info("[DOT] {:08X} died before the blade: holding until the swing lands", a_victim->GetFormID());
                }
            }
            return false;
        }

        void ProcessMeleeKills()
        {
            std::vector<RE::ActorHandle> batch;
            {
                const std::scoped_lock guard(pendingLock);
                batch.swap(pendingMeleeKills);
            }
            for (const auto& handle : batch) {
                const auto ptr = handle.get();
                auto* target = ptr.get();
                const auto info = SlowMo::Get();
                if (target && watch.active && info.active && info.target == watch.target &&
                    target->GetHandle() != watch.target && HitSince(target, watch.started)) {
                    watch.active = false;
                    SlowMo::Retarget(target);
                    if (Settings::current.debugLog) {
                        logger::info("[CustomCombat] the swing killed {:08X} instead", target->GetFormID());
                    }
                    continue;
                }
                // Burning or poison can kill during a swing; that is not this swing's kill.
                if (!target || !HitByWeapon(target) || !SlowMo::CanStart() || SlowMo::WasRejected(target) ||
                    !KilledByTheBlow(target, MeleeCategory())) {
                    continue;
                }
                if (SlowMo::Start(MeleeCategory(), target, 0.0f, Predict::Health(target)) &&
                    Settings::current.debugLog) {
                    logger::info("[CustomCombat] melee kill confirmed target={:08X}", target->GetFormID());
                }
            }
        }

        // ---------------- Freeflow Combat: predict on the attack button ----------------
        // Its swings raise no event until contact, so the button press is the
        // only early sign of an attack.

        std::atomic_bool attackPressed{ false };
        bool wasSwinging{ false };  // main thread only
        std::atomic_bool attackHeld{ false };
        std::atomic<float> attackHeldFor{ 0.0f };
        std::atomic_bool powerPressed{ false };

        // After a press the prediction is repeated until the swing connects: the
        // button may be held into a heavy, or the press may be queued behind a swing.
        struct PressWindow
        {
            bool              active{ false };
            bool              heavy{ false };
            Clock::time_point start{};
            Clock::time_point next{};
        };
        PressWindow press;

        int KeyCode(const RE::ButtonEvent& a_button)  // SKSE numbering, as in Freeflow's INI
        {
            const auto id = a_button.GetIDCode();
            switch (a_button.GetDevice()) {
            case RE::INPUT_DEVICE::kKeyboard: return id < 256 ? static_cast<int>(id) : -1;
            case RE::INPUT_DEVICE::kMouse: return id < 10 ? static_cast<int>(id) + 256 : -1;
            case RE::INPUT_DEVICE::kGamepad: return static_cast<int>(SKSE::InputMap::GamepadMaskToKeycode(id));
            default: return -1;
            }
        }

        class AttackInputSink : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event,
                RE::BSTEventSource<RE::InputEvent*>*) override
            {
                for (auto* event = a_event ? *a_event : nullptr; event; event = event->next) {
                    const auto* button = event->AsButtonEvent();
                    if (!button) {
                        continue;
                    }
                    if (button->IsDown() && FreeflowRules::values.powerKey > 0 &&
                        KeyCode(*button) == FreeflowRules::values.powerKey) {
                        powerPressed = true;
                        continue;
                    }
                    std::string_view control{ button->QUserEvent().c_str() };
                    if (control.empty()) {
                        if (const auto* map = RE::ControlMap::GetSingleton()) {
                            control = map->GetUserEventName(button->GetIDCode(), button->GetDevice());
                        }
                    }
                    if (control == "Right Attack/Block") {
                        attackHeld = button->IsPressed();
                        attackHeldFor = button->HeldDuration();
                        if (button->IsDown()) {
                            attackPressed = true;
                        }
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // True when the player is in the state where Freeflow Combat drives melee.
        bool CanSwingFreely(RE::PlayerCharacter* a_player)
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui || ui->GameIsPaused() || ui->IsApplicationMenuOpen()) {
                return false;
            }
            const auto* camera = RE::PlayerCamera::GetSingleton();
            if (!camera || camera->IsInFirstPerson() || a_player->IsSneaking() || a_player->IsOnMount() ||
                a_player->IsInKillMove() || !a_player->AsActorState()->IsWeaponDrawn()) {
                return false;
            }
            auto* right = a_player->GetEquippedObject(false);
            if (right) {
                const auto* weapon = right->As<RE::TESObjectWEAP>();
                if (!weapon || weapon->IsBow() || weapon->IsCrossbow() || weapon->IsStaff()) {
                    return false;
                }
            }
            return a_player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kStamina) > 0.0f;
        }

        // The enemy the swing is most likely aimed at: near the camera heading, then close.
        RE::Actor* PressTarget(RE::PlayerCharacter* a_player, float a_range)
        {
            float heading = a_player->GetAngleZ();
            if (const auto* camera = RE::PlayerCamera::GetSingleton();
                camera && camera->currentState && camera->currentState->id == RE::CameraState::kThirdPerson) {
                heading += static_cast<const RE::ThirdPersonState*>(camera->currentState.get())->freeRotation.x;
            }
            // Freeflow attacks where the movement input points, if there is any.
            if (const auto* controls = RE::PlayerControls::GetSingleton()) {
                const auto& move = controls->data.moveInputVec;
                if (std::hypot(move.x, move.y) > 0.15f) {
                    heading += std::atan2(move.x, move.y);
                }
            }

            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return nullptr;
            }
            const auto origin = a_player->GetPosition();
            RE::Actor* best = nullptr;
            float bestScore = std::numeric_limits<float>::max();
            for (auto& handle : lists->highActorHandles) {
                const auto ptr = handle.get();
                auto* target = ptr.get();
                if (!Predict::IsCandidate(a_player, target) || target->IsBlocking()) {
                    continue;
                }
                const auto delta = target->GetPosition() - origin;
                const float distance = std::hypot(delta.x, delta.y) - BodyRadius(target);
                const float angle = std::abs(std::remainder(std::atan2(delta.x, delta.y) - heading, kTwoPi));
                if (std::abs(delta.z) > 150.0f || distance > a_range || angle > 70.0f * kDegToRad) {
                    continue;
                }
                const float score = angle + std::max(distance, 0.0f) / a_range;
                bool unused = false;
                if (score < bestScore && a_player->HasLineOfSight(target, unused)) {
                    best = target;
                    bestScore = score;
                }
            }
            return best;
        }

        // Vanilla damage for a light or a heavy, with the attack data Freeflow will use at contact.
        float SwingDamage(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_heavy, bool& a_critical)
        {
            auto* process = a_player->GetActorRuntimeData().currentProcess;
            auto* race = a_player->GetRace();
            auto* map = race ? race->attackDataMap.get() : nullptr;
            RE::NiPointer<RE::BGSAttackData> previous;
            bool swapped = false;
            if (process && process->high && map) {
                const auto it = map->attackDataMap.find(RE::BSFixedString(a_heavy ? "attackPowerStartInPlace" : "attackStart"));
                if (it != map->attackDataMap.end() && it->second) {
                    previous = process->high->attackData;
                    process->high->attackData = it->second;
                    swapped = true;
                }
            }
            const float damage = Predict::Melee(a_player, a_target, a_player->GetEquippedEntryData(false), false, a_critical);
            if (swapped) {
                process->high->attackData = previous;
            }
            return damage;
        }

        FreeflowRules::Target DescribeTarget(RE::Actor* a_target)
        {
            static auto* npcKeyword = RE::TESForm::LookupByID<RE::BGSKeyword>(0x00013794);  // ActorTypeNPC
            FreeflowRules::Target info;
            info.health = Predict::Health(a_target);
            info.maxHealth = std::max(1.0f, a_target->AsActorValueOwner()->GetPermanentActorValue(RE::ActorValue::kHealth));
            const auto* race = a_target->GetRace();
            info.person = race && npcKeyword && race->HasKeyword(npcKeyword);
            const auto* base = a_target->GetActorBase();
            info.unique = base && base->IsUnique();
            info.essential = a_target->IsEssential();
            // Approximation of Freeflow's boss test: the dungeon "Boss" location tag.
            if (const auto* tag = a_target->extraList.GetByType<RE::ExtraLocationRefType>(); tag && tag->locRefType) {
                const char* id = tag->locRefType->GetFormEditorID();
                info.boss = id && std::string_view(id).find("Boss") != std::string_view::npos;
            }
            return info;
        }

        Swing Assess(RE::Actor* a_target, float a_damage, bool a_critical, bool a_heavy, bool a_power,
            float a_threshold)
        {
            const auto& cfg = Settings::current;
            Swing swing;
            swing.damage = a_damage;
            const bool rules = freeflowLoaded && cfg.freeflowDamageRules && FreeflowRules::values.lethality;
            if (rules) {
                swing.damage = FreeflowRules::Scale(swing.damage, a_heavy);
                const auto info = DescribeTarget(a_target);
                const float share = FreeflowRules::KillShare(info, a_heavy);
                swing.byRules = share > 0.0f && info.health <= share * info.maxHealth;
            }
            // Extra on-hit damage, measured as it landed (already scaled).
            if (cfg.learnOnHitDamage) {
                swing.damage += (a_power ? powerBonus : lightBonus).Expected();
            }
            // With damage scaled down, "below X % health" says nothing about a kill.
            const bool scaledDown = rules && FreeflowRules::values.all < 1.0f;
            swing.lethal = swing.byRules || Deadly(a_target, swing.damage, a_critical, scaledDown ? 0.0f : a_threshold);
            return swing;
        }

        Swing FreeflowSwing(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_heavy, float a_threshold)
        {
            bool critical = false;
            const float damage = SwingDamage(a_player, a_target, a_heavy, critical);
            return Assess(a_target, damage, critical, a_heavy, a_heavy, a_threshold);
        }

        bool FreeflowDrives(RE::PlayerCharacter* a_player)
        {
            return freeflowLoaded && Settings::current.customCombatSupport && CanSwingFreely(a_player);
        }

        // true = slow motion started for this press.
        bool TryPress(RE::PlayerCharacter* a_player, bool a_heavy)
        {
            auto& cfg = Settings::current;
            if (delayedMelee.pending || !SlowMo::CanStart() || !CanSwingFreely(a_player)) {
                return false;
            }
            auto* target = PressTarget(a_player, cfg.pressTargetRange * Settings::kUnitsPerMeter);
            if (!target || SlowMo::WasRejected(target)) {
                return false;
            }

            const auto category = Settings::Category::kMeleeThirdPerson;
            const auto swing = FreeflowSwing(a_player, target, a_heavy, cfg.For(category).healthThreshold);
            if (!swing.lethal) {
                return false;
            }
            if (!SlowMo::Start(category, target, swing.damage, Predict::Health(target), 0, 0.0f, 0.0f, true)) {
                return false;
            }
            ArmWatch(target, swing.damage);
            if (cfg.debugLog) {
                logger::info("[CustomCombat] attack press predicts a kill, target={:08X} heavy={} freeflowRule={}",
                    target->GetFormID(), a_heavy, swing.byRules);
            }
            return true;
        }

        // Runs every frame, before TrackSwingState updates wasSwinging.
        void UpdatePress(RE::PlayerCharacter* a_player)
        {
            const bool power = powerPressed.exchange(false);
            const bool light = attackPressed.exchange(false);
            if (power || light) {
                lastAttackPress = Clock::now().time_since_epoch().count();
            }
            const auto& cfg = Settings::current;
            static Clock::time_point reread{};
            if (freeflowLoaded && Clock::now() >= reread) {  // its menu can change the multipliers at any time
                reread = Clock::now() + std::chrono::seconds(3);
                FreeflowRules::Load();
                static float shown[3]{};
                const auto& v = FreeflowRules::values;
                if (cfg.debugLog && (shown[0] != v.all || shown[1] != v.light || shown[2] != v.heavy)) {
                    shown[0] = v.all, shown[1] = v.light, shown[2] = v.heavy;
                    logger::info("[Freeflow] damage rules={} all={:.2f} light={:.2f} heavy={:.2f}", v.lethality, v.all, v.light, v.heavy);
                }
            }
            if (!freeflowLoaded || !cfg.enableMelee || !cfg.customCombatSupport || !cfg.startOnAttackPress) {
                press.active = false;
                return;
            }
            const auto now = Clock::now();
            if (power || light) {
                press = { true, power, now, now };
                swingHeavy = power;
            }
            if (!press.active) {
                return;
            }
            if (attackHeld && attackHeldFor >= FreeflowRules::values.heavyHoldSec && !press.heavy) {
                press.heavy = true;
                swingHeavy = true;
                press.next = now;
            }
            // The next swing window opening is the one this press asked for.
            const bool contact = !(power || light) && !wasSwinging &&
                a_player->AsActorState()->GetAttackState() == RE::ATTACK_STATE_ENUM::kSwing;
            if (contact || now - press.start > std::chrono::milliseconds(1200)) {
                press.active = false;
            }
            if (contact || (press.active && now >= press.next)) {
                press.next = now + std::chrono::milliseconds(50);
                if (TryPress(a_player, press.heavy)) {
                    press.active = false;
                }
            }
        }

        void TrackSwingState(RE::PlayerCharacter* a_player)
        {
            wasSwinging = a_player->AsActorState()->GetAttackState() == RE::ATTACK_STATE_ENUM::kSwing;
        }

        // Optional: slow motion for the player's own killmoves.
        void UpdateKillmove(RE::PlayerCharacter* a_player)
        {
            static bool running = false;
            const bool killing = Settings::current.slowOnKillmove && a_player->IsInKillMove();
            if (!killing) {
                if (running) {
                    running = false;
                    SlowMo::EndKillmove();
                }
                return;
            }
            if (running) {
                return;
            }
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return;
            }
            RE::Actor* victim = nullptr;
            float nearest = 600.0f;
            for (auto& handle : lists->highActorHandles) {
                const auto ptr = handle.get();
                auto* actor = ptr.get();
                if (!actor || actor == a_player || !actor->IsInKillMove()) {
                    continue;
                }
                const float distance = a_player->GetPosition().GetDistance(actor->GetPosition());
                if (distance < nearest) {
                    nearest = distance;
                    victim = actor;
                }
            }
            // Retried each frame until the victim is flagged and the speed is free.
            if (victim && SlowMo::StartKillmove(MeleeCategory(), victim)) {
                running = true;
                watch.active = false;
                delayedMelee = {};
            }
        }

        void UpdateAtmosphere()
        {
            static Clock::time_point last{};
            const auto now = Clock::now();
            const float delta = std::clamp(std::chrono::duration<float>(now - last).count(), 0.0f, 0.05f);
            last = now;
            const auto info = SlowMo::Get();
            // Freeflow quiets the world itself during its parry/dodge slow motion.
            Atmosphere::Tick(info.active, info.category, delta, !FreeflowSync::OwnSlowMoRunning());
        }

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
                        lastSwingEvent = Clock::now().time_since_epoch().count();
                        if (a_event->tag != preHit) {
                            lastWeaponSwing = lastSwingEvent.load();
                        }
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
                if (a_this->AsActorState()->GetAttackState() == RE::ATTACK_STATE_ENUM::kSwing) {
                    lastSwingState = Clock::now().time_since_epoch().count();
                }
                ProcessPendingKills();
                ProcessMeleeKills();
                UpdateDelayedMelee();
                LearnBonus();
                UpdateWatch(a_this);
                UpdateKillmove(a_this);  // before Update, which would stop for one
                SlowMo::Update();
                FreeflowSync::Update(std::abs(RE::BSTimer::QGlobalTimeMultiplier() - 1.0f) < 0.01f, a_delta);
                UpdateAtmosphere();
                UpdatePress(a_this);
                TrackSwingState(a_this);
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
        InstallMagicImpactHooks();
        Atmosphere::Install();
        Cinematic::Install();
        FreeflowSync::Init(REX::W32::GetModuleHandleW(L"FreeflowCombat"));
        freeflowLoaded = FreeflowSync::Loaded();
        if (freeflowLoaded) {
            if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
                static AttackInputSink inputSink;
                input->AddEventSink(&inputSink);
            }
            FreeflowRules::Load();
            logger::info("Freeflow Combat found: predicting its attacks from the attack button");
        }
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            static DeathSink deathSink;
            events->AddEventSink<RE::TESDeathEvent>(&deathSink);
            static HitSink hitSink;
            events->AddEventSink<RE::TESHitEvent>(&hitSink);
        }

        logger::info("Hooks installed (runtime {})", REL::Module::get().version().string());
    }

    void ResetState()
    {
        press = {};
        Atmosphere::Release();
        Cinematic::Release();
        if (freeflowLoaded) {
            FreeflowRules::Load();  // pick up changes made in Freeflow's menu
        }
        meleePending = false;
        attackPressed = false;
        swingHeavy = false;
        delayedMelee = {};
        watch = {};
        {
            const std::scoped_lock guard(projectileScanLock);
            projectileScans.clear();
        }
        {
            const std::scoped_lock guard(pendingLock);
            pendingKills.clear();
            seenEffects.clear();
            weaponHits.clear();
            arrowHits.clear();
            pendingMeleeKills.clear();
        }
    }
}
