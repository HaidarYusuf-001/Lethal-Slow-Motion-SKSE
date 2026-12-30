#include "Cinematic.h"

#include "CameraShots.h"
#include "ShotPicker.h"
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
            int               angle{ 0 };  // side of the follow shot
            int               bad{ 0 };    // failed re-checks in a row
            bool              repicked{ false };
            Clock::time_point checked{};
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

        // Share of the line that is free of the world. Actors are skipped here;
        // ShotPicker tests them as bodies.
        float Cast(Vec a_from, Vec a_to, RE::COL_LAYER a_layer)
        {
            auto* tes = RE::TES::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const float length = Shots::Length(a_to - a_from);
            if (!tes || !player) {
                return 0.0f;
            }
            if (length < 1.0f) {
                return 1.0f;
            }
            const float scale = RE::bhkWorld::GetWorldScale();
            RE::CFilter filter;
            player->GetCollisionFilterInfo(filter);
            filter.SetCollisionLayer(a_layer);

            Vec start = a_from;
            for (int skipped = 0; skipped < 4; ++skipped) {
                RE::bhkPickData pick;
                pick.rayInput.from = RE::hkVector4(To(start) * scale);
                pick.rayInput.to = RE::hkVector4(To(a_to) * scale);
                pick.rayInput.filterInfo = filter;
                tes->Pick(pick);
                if (!pick.rayOutput.HasHit()) {
                    return 1.0f;
                }
                const Vec hit = Shots::Lerp(start, a_to, pick.rayOutput.hitFraction);
                auto* ref = pick.rayOutput.rootCollidable ?
                    RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable) : nullptr;
                if (!ref || !ref->As<RE::Actor>()) {
                    return Shots::Length(hit - a_from) / length;
                }
                // An actor: go on from just past it.
                start = hit + Shots::Unit(a_to - start) * 20.0f;
                if (Shots::Length(start - a_from) >= length) {
                    return 1.0f;
                }
            }
            return 1.0f;
        }

        // What blocks the game's own camera, and what blocks sight.
        float World(Vec a_from, Vec a_to)
        {
            const float camera = Cast(a_from, a_to, RE::COL_LAYER::kCameraPick);
            return camera < 1.0f ? camera : Cast(a_from, a_to, RE::COL_LAYER::kLOS);
        }

        Shots::Body BodyOf(RE::Actor* a_actor)
        {
            const float width = a_actor->GetBoundMax().x - a_actor->GetBoundMin().x;
            return { From(a_actor->GetPosition()), std::max(a_actor->GetHeight(), 60.0f),
                std::clamp(width * 0.4f * a_actor->GetScale(), 20.0f, 120.0f) };
        }

        Shots::Scene SceneOf(RE::Actor* a_target, bool a_needPlayer)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            Shots::Scene scene;
            scene.player = BodyOf(player);
            scene.target = BodyOf(a_target);
            scene.needPlayer = a_needPlayer;
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                for (auto& handle : lists->highActorHandles) {
                    const auto ptr = handle.get();
                    auto* actor = ptr.get();
                    if (!actor || actor == player || actor == a_target || !actor->Is3DLoaded() || actor->IsDead()) {
                        continue;
                    }
                    const auto body = BodyOf(actor);
                    if (Shots::Length(body.feet - scene.target.feet) < 600.0f) {
                        scene.others.push_back(body);
                    }
                }
            }
            return scene;
        }

        bool Accept(const Shots::Choice& a_choice)
        {
            if (!a_choice.found) {
                if (Settings::current.debugLog) {
                    std::string why;
                    for (std::size_t i = 1; i < a_choice.faults.size(); ++i) {
                        if (a_choice.faults[i] > 0) {
                            why += std::string(" ") + Shots::kFaultNames[i] + "=" + std::to_string(a_choice.faults[i]);
                        }
                    }
                    logger::info("[Cinematic] no usable angle here:{}", why);
                }
                return false;
            }
            state.shot = a_choice.shot;
            state.bad = 0;
            state.checked = Clock::now();
            return true;
        }

        bool ChooseMelee(RE::Actor* a_target)
        {
            const Vec self = Chest(RE::PlayerCharacter::GetSingleton());
            const Vec chest = Chest(a_target);
            return Accept(Shots::Pick(Shots::kMeleeAngles,
                [&](float a_angle) { return Shots::Melee(self, chest, a_angle); }, SceneOf(a_target, true), World));
        }

        // The follow camera only needs room around itself and a line to the projectile.
        bool FollowFits(Vec a_projectile, Vec a_camera)
        {
            if (World(a_projectile, a_camera) < 1.0f || World(a_camera, a_projectile) < 1.0f ||
                World(a_camera, a_camera - Vec{ 0, 0, 1500.0f }) >= 1.0f) {
                return false;
            }
            for (const Vec side : { Vec{ 24, 0, 0 }, Vec{ -24, 0, 0 }, Vec{ 0, 24, 0 }, Vec{ 0, -24, 0 }, Vec{ 0, 0, 24 } }) {
                if (World(a_camera, a_camera + side) < 1.0f) {
                    return false;
                }
            }
            return true;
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
            if (!Accept(Shots::Pick(Shots::kImpactAngles,
                    [&](float a_angle) { return Shots::Impact(chest, direction, a_angle); },
                    SceneOf(a_target, false), World))) {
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
                state.repicked = false;
                state.angle = 0;
                std::uniform_real_distribution<float> roll(0.0f, 1.0f);
                if (roll(rng) >= Settings::current.cameraChance) {
                    Report(info.serial, "no shot: camera chance");
                    return false;
                }
                const Vec self = Chest(player);
                state.direction = Shots::Flat(chest - self);
                if (info.category == Settings::Category::kMeleeThirdPerson) {
                    if (ChooseMelee(target)) {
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
                    state.stage == Stage::kImpact ? "impact shot" : "no shot: keeping your own camera");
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
                        if (!FollowFits(at, shot.position)) {
                            state.angle ^= 1;
                            shot = Shots::Follow(at, state.direction, state.angle);
                        }
                        if (FollowFits(at, shot.position)) {
                            state.shot = shot;
                            return true;
                        }
                        // Too tight to follow: go to the victim now.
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

            // Fighters move and things fall in the way: check the shot as it runs.
            // Not once the victim is dead; a falling body must not cause a cut.
            if (!info.killSeen && !target->IsDead() && now - state.checked > std::chrono::milliseconds(120)) {
                state.checked = now;
                const bool melee = state.stage == Stage::kMelee;
                const auto rating = Shots::Rate(state.shot, SceneOf(target, melee), World, 0.35f, 0.45f);
                state.bad = rating.Ok() ? 0 : state.bad + 1;
                if (state.bad >= 2) {
                    // One new angle at most; otherwise give the camera back.
                    const bool again = !state.repicked && (melee ? ChooseMelee(target) : StartImpact(target));
                    state.repicked = true;
                    if (!again) {
                        state.stage = Stage::kRefused;
                        return false;
                    }
                }
            }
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
