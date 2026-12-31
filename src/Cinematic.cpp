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
            bool              still{ false };  // tight room: the camera does not move at all
            bool              both{ true };    // the shot frames the player as well
            bool              forced{ false }; // we left first person for this shot
            const char*       name{ "" };
            const char*       last{ "" };      // style of the previous shot
            bool              repicked{ false };
            Clock::time_point checked{};
            Shots::Shot       shot{};
            Vec               direction{ 0, 1, 0 };  // last flight direction of the projectile
            float             normalFov{ 0.0f };     // 0 = not overridden
            Clock::time_point started{};
            Clock::time_point frame{};
        } state;

        std::mt19937 rng{ std::random_device{}() };

        Vec From(const RE::NiPoint3& a) { return { a.x, a.y, a.z }; }
        RE::NiPoint3 To(Vec a) { return { a.x, a.y, a.z }; }

        // Chest of an actor; follows the body when it is thrown or falls. The
        // player is taken from his position: in first person the other skeleton
        // is not kept up to date.
        Vec Chest(RE::Actor* a_actor)
        {
            static const RE::BSFixedString spine("NPC Spine2 [Spn2]");
            if (auto* root = a_actor->IsPlayerRef() ? nullptr : a_actor->Get3D()) {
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

        // The space the actor fills, from the bounds of its base form: people,
        // giants and dragons alike.
        Shots::Body BodyOf(RE::Actor* a_actor)
        {
            const float scale = a_actor->GetScale();
            const auto lo = a_actor->GetBoundMin();
            const auto hi = a_actor->GetBoundMax();
            Shots::Body body;
            body.feet = From(a_actor->GetPosition());
            body.height = std::max({ a_actor->GetHeight(), (hi.z - lo.z) * scale, 60.0f });
            body.halfWidth = std::clamp((hi.x - lo.x) * 0.5f * scale, 24.0f, 600.0f);
            body.halfLength = std::clamp((hi.y - lo.y) * 0.5f * scale, 22.0f, 600.0f);
            body.yaw = a_actor->GetAngleZ();
            return body;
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

        float Bars()
        {
            const auto& cfg = Settings::current;
            return cfg.letterbox ? cfg.letterboxSize * 2.0f + cfg.letterboxBottom : 0.0f;
        }

        // Full bodies first; a tight room gets a shot that never moves, framed
        // from the knees up if need be. Nothing works: keep the own camera.
        bool Choose(RE::Actor* a_target, bool a_both)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto scene = SceneOf(a_target, a_both);
            const auto* cell = player->GetParentCell();
            const Vec middle = Shots::Lerp(Chest(player), Chest(a_target), 0.5f);
            const bool cramped = cell && cell->IsInteriorCell() && Shots::Cramped(middle, World);
            const auto seed = static_cast<std::uint32_t>(rng());

            auto choice = Shots::Pick(Shots::kStyles, scene, World, true, Bars(), seed, state.last);
            bool still = cramped;
            if (!choice.found) {
                auto tight = Shots::Pick(Shots::kTightStyles, scene, World, true, Bars(), seed);
                if (!tight.found) {
                    tight = Shots::Pick(Shots::kTightStyles, scene, World, false, Bars(), seed);
                }
                for (std::size_t i = 0; i < tight.faults.size(); ++i) {
                    tight.faults[i] += choice.faults[i];
                }
                choice = tight;
                still = true;
            }
            if (!choice.found) {
                if (Settings::current.debugLog) {
                    std::string why;
                    for (std::size_t i = 1; i < choice.faults.size(); ++i) {
                        if (choice.faults[i] > 0) {
                            why += std::string(" ") + Shots::kFaultNames[i] + "=" + std::to_string(choice.faults[i]);
                        }
                    }
                    logger::info("[Cinematic] no usable angle here:{}", why);
                }
                return false;
            }
            state.shot = choice.shot;
            state.name = choice.name;
            state.still = still;
            state.both = a_both;
            state.bad = 0;
            state.checked = Clock::now();
            if (Settings::current.debugLog) {
                logger::info("[Cinematic] shot: {}{}", choice.name, still ? " (static)" : "");
            }
            return true;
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
            if (!ui || ui->GameIsPaused() || !a_camera->currentState || a_player->IsDead() || Sequence::Active(a_player)) {
                return false;
            }
            const auto id = a_camera->currentState->id;
            // Arrows and spells from first person too: we step out for the shot.
            const auto category = SlowMo::Get().category;
            const bool shooting = category == Settings::Category::kRanged || category == Settings::Category::kMagic;
            return id == RE::CameraStates::kThirdPerson || (shooting && id == RE::CameraStates::kFirstPerson);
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

        // Both fighters if the frame can hold them, else the victim alone.
        bool StartImpact(RE::Actor* a_target)
        {
            if (!Choose(a_target, true) && !Choose(a_target, false)) {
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
                state.started = state.frame = now;
                state.stage = Stage::kRefused;
                state.repicked = false;
                state.angle = 0;
                std::uniform_real_distribution<float> roll(0.0f, 1.0f);
                if (roll(rng) >= Settings::current.cameraChance) {
                    Report(info.serial, "no shot: camera chance");
                    return false;
                }
                state.direction = Shots::Flat(chest - Chest(player));
                if (info.category == Settings::Category::kMeleeThirdPerson) {
                    if (Choose(target, true)) {
                        state.stage = Stage::kMelee;
                    }
                } else if (Settings::current.cameraFollow && projectile && !info.impact &&
                    Shots::Length(chest - From(projectile->GetPosition())) > 450.0f) {
                    state.stage = Stage::kFollow;
                } else {
                    StartImpact(target);
                }
                if (state.stage != Stage::kRefused && a_camera->IsInFirstPerson()) {
                    a_camera->ForceThirdPerson();
                    state.forced = true;
                }
                Report(info.serial, state.stage == Stage::kMelee ? "melee shot" :
                    state.stage == Stage::kFollow ? "follow shot" :
                    state.stage == Stage::kImpact ? "impact shot" : "no shot: keeping your own camera");
            }
            if (state.stage == Stage::kRefused) {
                return false;
            }

            const float delta = std::min(std::chrono::duration<float>(now - state.frame).count(), 0.05f);
            state.frame = now;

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

            state.last = state.name;
            // A tight room: nothing about the camera changes.
            if (state.still) {
                if (!info.killSeen && !target->IsDead() && now - state.checked > std::chrono::milliseconds(250)) {
                    state.checked = now;
                    const auto rating = Shots::Rate(state.shot, SceneOf(target, state.both), World, false, Bars(), true);
                    state.bad = rating.Ok() ? 0 : state.bad + 1;
                    if (state.bad >= 3) {
                        state.stage = Stage::kRefused;  // no new angle: just hand the camera back
                        return false;
                    }
                }
                return true;
            }
            // Otherwise it turns gently with the fight and steps back if the
            // fighters move apart.
            if (!info.killSeen && !target->IsDead()) {
                const auto scene = SceneOf(target, state.both);
                std::vector<Vec> points;
                Shots::Corners(scene.target, 0.0f, 1.0f, points);
                if (state.both) {
                    Shots::Corners(scene.player, 0.0f, 1.0f, points);
                }
                Vec sum{};
                bool out = false;
                for (const Vec p : points) {
                    sum = sum + p;
                    out = out || !Shots::Inside(state.shot, p, Bars());
                }
                state.shot.focus = Shots::Lerp(state.shot.focus, sum * (1.0f / points.size()), std::min(delta * 3.0f, 1.0f));
                if (out) {
                    const Vec back = state.shot.position + Shots::Unit(state.shot.position - state.shot.focus) * (delta * 260.0f);
                    const Vec beyond = back + Shots::Unit(back - state.shot.position) * 30.0f;
                    if (World(state.shot.position, beyond) >= 1.0f) {
                        state.shot.position = back;
                    }
                }
                // Fighters move and things fall in the way: check the shot as it runs.
                if (now - state.checked > std::chrono::milliseconds(150)) {
                    state.checked = now;
                    const auto rating = Shots::Rate(state.shot, scene, World, true, Bars(), true);
                    state.bad = rating.Ok() ? 0 : state.bad + 1;
                    if (state.bad >= 3) {
                        // One new angle at most; otherwise give the camera back.
                        const bool again = !state.repicked && Choose(target, state.both);
                        state.repicked = true;
                        if (!again) {
                            state.stage = Stage::kRefused;
                            return false;
                        }
                    }
                }
            }
            return true;
        }

        void Restore(RE::PlayerCamera* a_camera)
        {
            if (state.forced) {
                state.forced = false;
                if (a_camera->currentState && a_camera->currentState->id == RE::CameraStates::kThirdPerson) {
                    a_camera->ForceFirstPerson();
                }
            }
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
