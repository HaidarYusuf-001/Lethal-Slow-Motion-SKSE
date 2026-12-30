#include "Cinematic.h"

#include "CameraShots.h"
#include "Sequence.h"
#include "Settings.h"
#include "SlowMo.h"

#include <cstring>
#include <random>

namespace Cinematic
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        using Shots::Vec;

        enum class Stage { kOff, kRefused, kMelee, kFollow, kImpact };

        struct State
        {
            Stage             stage{ Stage::kOff };
            std::uint32_t     serial{ 0 };  // which slow motion this belongs to
            std::uint32_t     reported{ 0 };
            int               angle{ 0 };
            Shots::Shot       shot{};
            Vec               direction{ 0, 1, 0 };  // last flight direction of the projectile
            float             normalFov{ 0.0f };     // 0 = not overridden
            Clock::time_point started{};
            Clock::time_point last{};
        } state;

        std::mt19937 rng{ std::random_device{}() };

        Vec From(const RE::NiPoint3& a) { return { a.x, a.y, a.z }; }
        RE::NiPoint3 To(Vec a) { return { a.x, a.y, a.z }; }

        // Chest of an actor; follows the body when it is thrown or falls.
        Vec Chest(RE::Actor* a_actor)
        {
            static const RE::BSFixedString spine("NPC Spine2 [Spn2]");
            if (auto* root = a_actor->Get3D()) {
                if (auto* node = root->GetObjectByName(spine)) {
                    return From(node->world.translate);
                }
            }
            return From(a_actor->GetPosition()) + Vec{ 0, 0, a_actor->GetHeight() * 0.65f };
        }

        // How much of the line from the subject to the camera is free, 0..1.
        float Free(Vec a_from, Vec a_to, RE::Actor* a_target)
        {
            auto* tes = RE::TES::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!tes || !player) {
                return 0.0f;
            }
            const float scale = RE::bhkWorld::GetWorldScale();
            RE::bhkPickData pick;
            pick.rayInput.from = RE::hkVector4(To(a_from) * scale);
            pick.rayInput.to = RE::hkVector4(To(a_to) * scale);
            RE::CFilter filter;
            player->GetCollisionFilterInfo(filter);
            filter.SetCollisionLayer(RE::COL_LAYER::kLOS);
            pick.rayInput.filterInfo = filter;
            tes->Pick(pick);
            if (!pick.rayOutput.HasHit()) {
                return 1.0f;
            }
            if (pick.rayOutput.rootCollidable) {
                auto* ref = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable);
                if (ref && (ref == player || ref == a_target)) {
                    return 1.0f;
                }
            }
            return pick.rayOutput.hitFraction;
        }

        // Pulls a camera toward its subject until nothing is in between.
        bool Fit(Shots::Shot& a_shot, RE::Actor* a_target, float a_minimum)
        {
            const float free = Free(a_shot.focus, a_shot.position, a_target);
            if (free >= 1.0f) {
                return true;
            }
            const float length = Shots::Length(a_shot.position - a_shot.focus);
            const float allowed = length * free - 16.0f;
            if (allowed < a_minimum) {
                return false;
            }
            a_shot.position = Shots::Lerp(a_shot.focus, a_shot.position, allowed / length);
            return true;
        }

        template <class TMake>
        bool Choose(TMake a_make, RE::Actor* a_target)
        {
            // Prefer a fully clear angle, then accept a closer one.
            for (int attempt = 0; attempt < Shots::kMeleeTries; ++attempt) {
                const auto shot = a_make(attempt);
                if (Free(shot.focus, shot.position, a_target) >= 1.0f) {
                    state.shot = shot;
                    state.angle = attempt;
                    return true;
                }
            }
            for (int attempt = 0; attempt < Shots::kMeleeTries; ++attempt) {
                auto shot = a_make(attempt);
                if (Fit(shot, a_target, 120.0f)) {
                    state.shot = shot;
                    state.angle = attempt;
                    return true;
                }
            }
            return false;
        }

        bool Allowed(RE::PlayerCamera* a_camera, RE::PlayerCharacter* a_player)
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && !ui->GameIsPaused() && a_camera->currentState &&
                a_camera->currentState->id == RE::CameraStates::kThirdPerson && !a_player->IsDead() &&
                !Sequence::Active(a_player);
        }

        bool Wanted(Settings::Category a_category)
        {
            const auto& cfg = Settings::current;
            switch (a_category) {
            case Settings::Category::kMeleeThirdPerson: return cfg.cameraMelee;
            case Settings::Category::kRanged: return cfg.cameraRanged;
            case Settings::Category::kMagic: return cfg.cameraMagic;
            default: return false;  // never in first person melee
            }
        }

        bool StartImpact(RE::Actor* a_target)
        {
            const Vec chest = Chest(a_target);
            const Vec direction = state.direction;
            if (!Choose([&](int a_try) { return Shots::Impact(chest, direction, a_try); }, a_target)) {
                return false;
            }
            state.stage = Stage::kImpact;
            state.started = Clock::now();
            return true;
        }

        // One line per slow motion in the debug log: what the camera did, or why not.
        void Report(std::uint32_t a_serial, std::string_view a_what)
        {
            if (state.reported != a_serial && Settings::current.debugLog && Settings::current.cinematicCamera) {
                logger::info("[Cinematic] {}", a_what);
            }
            state.reported = a_serial;
        }

        // Decides what to show this frame. false = leave the camera alone.
        bool Direct(RE::PlayerCamera* a_camera)
        {
            const auto info = SlowMo::Get();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!info.active || !Settings::current.cinematicCamera || !player || !Wanted(info.category) ||
                !Allowed(a_camera, player)) {
                if (info.active && player && state.stage == Stage::kOff) {
                    Report(info.serial, !Wanted(info.category) ? "no shot: off for this kind of attack (first person melee never has one)" :
                        !Allowed(a_camera, player) ? "no shot: not in third person, game paused, or a killmove is playing" :
                        "no shot: off");
                }
                state.stage = info.active ? Stage::kRefused : Stage::kOff;
                state.serial = info.serial;
                return false;
            }
            const auto targetPtr = info.target.get();
            auto* target = targetPtr.get();
            if (!target || !target->Is3DLoaded()) {
                return false;
            }
            const auto projectilePtr = info.projectile.get();
            auto* projectile = static_cast<RE::Projectile*>(projectilePtr.get());  // only ever set from a Projectile
            const auto now = Clock::now();
            const Vec chest = Chest(target);

            if (state.serial != info.serial || state.stage == Stage::kOff) {
                state.serial = info.serial;
                state.started = state.last = now;
                state.stage = Stage::kRefused;
                std::uniform_real_distribution<float> roll(0.0f, 1.0f);
                if (roll(rng) >= Settings::current.cameraChance) {
                    Report(info.serial, "no shot: camera chance");
                    return false;
                }
                const Vec self = Chest(player);
                state.direction = Shots::Flat(chest - self);
                if (info.category == Settings::Category::kMeleeThirdPerson) {
                    if (Choose([&](int a_try) { return Shots::Melee(self, chest, a_try); }, target)) {
                        state.stage = Stage::kMelee;
                    }
                } else if (projectile && !info.impact && Shots::Length(chest - From(projectile->GetPosition())) > 450.0f) {
                    state.stage = Stage::kFollow;
                    state.angle = 0;
                } else {
                    StartImpact(target);
                }
                Report(info.serial, state.stage == Stage::kMelee ? "melee shot" :
                    state.stage == Stage::kFollow ? "follow shot" :
                    state.stage == Stage::kImpact ? "impact shot" : "no shot: every angle is blocked");
            }
            if (state.stage == Stage::kRefused) {
                return false;
            }

            const float delta = std::min(std::chrono::duration<float>(now - state.last).count(), 0.05f);
            state.last = now;

            if (state.stage == Stage::kFollow) {
                bool cut = !projectile || info.impact || info.killSeen || target->IsDead();
                if (!cut) {
                    const Vec at = From(projectile->GetPosition());
                    RE::NiPoint3 velocity;
                    projectile->GetLinearVelocity(velocity);
                    if (velocity.Length() > 1.0f) {
                        state.direction = Shots::Unit(From(velocity));
                    }
                    cut = Shots::Length(chest - at) < Shots::CutDistance(velocity.Length(), info.speed);
                    if (!cut) {
                        auto shot = Shots::Follow(at, state.direction, state.angle);
                        if (Free(at, shot.position, target) < 1.0f) {
                            state.angle ^= 1;
                            shot = Shots::Follow(at, state.direction, state.angle);
                            const float free = Free(at, shot.position, target);
                            shot.position = Shots::Lerp(at, shot.position, std::max(free - 0.1f, 0.25f));
                        }
                        state.shot = shot;
                        return true;
                    }
                }
                if (!StartImpact(target)) {
                    state.stage = Stage::kRefused;
                    return false;
                }
            }

            // Static camera: it stays put and only turns, gently, to keep the victim framed.
            const Vec subject = state.stage == Stage::kMelee ? Shots::Lerp(Chest(player), chest, 0.6f) : chest;
            state.shot.focus = Shots::Lerp(state.shot.focus, subject, std::min(delta * 5.0f, 1.0f));
            return true;
        }

        void Restore(RE::PlayerCamera* a_camera)
        {
            if (state.normalFov > 0.0f) {
                a_camera->GetRuntimeData2().worldFOV = state.normalFov;
                state.normalFov = 0.0f;
            }
        }

        void Apply(RE::PlayerCamera* a_camera)
        {
            auto* root = a_camera->cameraRoot.get();
            if (!root) {
                return;
            }
            const auto basis = Shots::LookAt(state.shot.position, state.shot.focus);
            RE::NiMatrix3 rotation;
            const Vec columns[3]{ basis.right, basis.forward, basis.up };
            for (int c = 0; c < 3; ++c) {
                rotation.entry[0][c] = columns[c].x;
                rotation.entry[1][c] = columns[c].y;
                rotation.entry[2][c] = columns[c].z;
            }
            root->local.translate = root->world.translate = To(state.shot.position);
            root->local.rotate = root->world.rotate = rotation;
            RE::NiUpdateData data;
            root->Update(data);
        }

        struct CameraHook
        {
            static void thunk(RE::TESCamera* a_this)
            {
                auto* camera = RE::PlayerCamera::GetSingleton();
                const bool ours = camera && static_cast<RE::TESCamera*>(camera) == a_this;
                // The field of view is read during the original update.
                if (ours && state.normalFov > 0.0f) {
                    camera->GetRuntimeData2().worldFOV = state.shot.fov;
                }
                func(a_this);
                if (!ours) {
                    return;
                }
                if (Direct(camera)) {
                    if (state.normalFov <= 0.0f) {
                        state.normalFov = camera->GetRuntimeData2().worldFOV;
                    }
                    camera->GetRuntimeData2().worldFOV = state.shot.fov;
                    Apply(camera);
                } else {
                    Restore(camera);
                }
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };
    }

    // The game calls the camera update directly, not through the vtable, so the
    // call itself is redirected (the same place True Directional Movement uses).
    void Install()
    {
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE_PlayerCamera[0] };
        const auto update = reinterpret_cast<const std::uintptr_t*>(table.address())[2];
        const auto base = REL::Module::get().base();
        const auto word = [](std::uintptr_t a) { return *reinterpret_cast<const std::uint32_t*>(a); };
        const auto size = word(base + word(base + 0x3C) + 0x50);  // SizeOfImage
        const auto target = [](std::uintptr_t a_call) {
            std::int32_t offset{};
            std::memcpy(&offset, reinterpret_cast<const void*>(a_call + 1), sizeof(offset));
            return a_call + 5 + offset;
        };
        const auto isCall = [](std::uintptr_t a) { return *reinterpret_cast<const std::uint8_t*>(a) == 0xE8; };

        REL::Relocation<std::uintptr_t> caller{ REL::RelocationID(49852, 50784) };
        std::uintptr_t site = caller.address() + 0x1A6;
        // Another mod may have redirected it already; its code is outside the game.
        const auto elsewhere = [&](std::uintptr_t a) { return a < base || a >= base + size; };
        if (!isCall(site) || (target(site) != update && !elsewhere(target(site)))) {
            site = 0;
            for (std::uintptr_t a = caller.address(); a < caller.address() + 0x400; ++a) {
                if (isCall(a) && target(a) == update) {
                    site = a;
                    break;
                }
            }
        }
        if (!site) {
            logger::warn("[Cinematic] camera update not found on this game version; the cinematic camera is unavailable");
            return;
        }
        CameraHook::func = SKSE::GetTrampoline().write_call<5>(site, CameraHook::thunk);
        logger::info("[Cinematic] camera hook installed");
    }

    void Release()
    {
        if (auto* camera = RE::PlayerCamera::GetSingleton()) {
            Restore(camera);
        }
        state = {};
    }
}
