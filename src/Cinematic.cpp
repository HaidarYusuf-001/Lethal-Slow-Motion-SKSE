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
            bool              still{ false };  // tight room: the camera does not move at all
            bool              both{ true };    // the shot frames the player as well
            bool              forced{ false }; // we left first person for this shot
            const char*       name{ "" };
            bool              charge{ false };  // filming a run-in: the camera pushes in
            Shots::Framing    framing{ Shots::Framing::kFull };
            const char*       last{ "" };      // style of the previous shot
            std::uint32_t     lost{ 0 };     // slow motion whose camera loss was logged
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
                        // Enemies in the thick of it are part of the picture.
                        const bool close = Shots::Length(body.feet - scene.target.feet) < 230.0f ||
                            Shots::Length(body.feet - scene.player.feet) < 230.0f;
                        if (a_needPlayer && close && scene.group.size() < 4 && actor->IsHostileToActor(player)) {
                            scene.group.push_back(body);
                        } else {
                            scene.others.push_back(body);
                        }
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
        void Take(const Shots::Choice& a_choice, Shots::Framing a_framing, bool a_still, bool a_both)
        {
            state.shot = a_choice.shot;
            state.name = a_choice.name;
            state.framing = a_framing;
            state.charge = false;
            state.still = a_still;
            state.both = a_both;
            if (Settings::current.debugLog) {
                logger::info("[Cinematic] shot: {}{}", a_choice.name, a_still ? " (static)" : "");
            }
        }

        // The fighters are within weapon reach of each other.
        constexpr float kWithinReach = 110.0f;

        bool Indoors()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            return cell && cell->IsInteriorCell();
        }

        bool Cramped(RE::Actor* a_target)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player->GetParentCell();
            return cell && cell->IsInteriorCell() &&
                Shots::Cramped(Shots::Lerp(Chest(player), Chest(a_target), 0.5f), World);
        }

        // Close on the weapon and the hit, composed for where the blow will
        // land: the attacker may still be stepping in. false = not here (too far
        // to guess, a crowd that wants a wide shot, or no angle).
        bool ChooseClose(RE::Actor* a_target)
        {
            auto scene = SceneOf(a_target, true);
            const float gap = Shots::Gap(scene);
            // Indoors a close-up hides the movement; leave the room to see it.
            if (Indoors() || !scene.group.empty() || gap > 150.0f) {
                return false;
            }
            if (gap > 40.0f) {
                const Vec way = Shots::Flat(scene.target.feet - scene.player.feet);
                scene.player.feet = scene.player.feet + way * (gap - 40.0f);
                scene.player.yaw = std::atan2(way.x, way.y);
            }
            const auto choice = Shots::Pick(Shots::kCloseStyles, scene, World, Shots::Framing::kClose, Bars(),
                static_cast<std::uint32_t>(rng()), state.last);
            if (!choice.found) {
                return false;
            }
            Take(choice, Shots::Framing::kClose, Cramped(a_target), true);
            return true;
        }

        bool Choose(RE::Actor* a_target, bool a_both)
        {
            auto scene = SceneOf(a_target, a_both);
            const bool cramped = Cramped(a_target);
            const auto seed = static_cast<std::uint32_t>(rng());

            // Melee keeps both fighters in full. The hit of an arrow or spell is
            // free: the victim alone, whole or closer.
            auto framing = Shots::Framing::kFull;
            Shots::Choice choice;
            bool charge = false;
            if (a_both) {
                if (Shots::Gap(scene) > 170.0f) {
                    choice = Shots::Pick(Shots::kChargeStyles, scene, World, framing, Bars(), seed, state.last);
                    charge = choice.found;
                }
                if (!choice.found) {
                    choice = Shots::Pick(Shots::kStyles, scene, World, framing, Bars(), seed, state.last);
                }
            } else {
                framing = !Indoors() && (seed >> 3) % 2 ? Shots::Framing::kUpper : Shots::Framing::kFull;
                choice = Shots::Pick(Shots::kImpactStyles, scene, World, framing, Bars(), seed, state.last);
                if (!choice.found) {
                    framing = Shots::Framing::kUpper;
                    choice = Shots::Pick(Shots::kImpactStyles, scene, World, framing, Bars(), seed, state.last);
                }
            }
            bool still = cramped;
            // A crowd that does not fit: frame the two that matter.
            if (!choice.found && !scene.group.empty()) {
                scene.others.insert(scene.others.end(), scene.group.begin(), scene.group.end());
                scene.group.clear();
                choice = Shots::Pick(Shots::kStyles, scene, World, framing, Bars(), seed, state.last);
            }
            if (!choice.found) {
                scene.others.insert(scene.others.end(), scene.group.begin(), scene.group.end());
                scene.group.clear();
                auto tight = Shots::Pick(Shots::kTightStyles, scene, World, framing, Bars(), seed);
                if (!tight.found) {
                    framing = Shots::Framing::kUpper;
                    tight = Shots::Pick(Shots::kTightStyles, scene, World, framing, Bars(), seed);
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
            Take(choice, framing, still, a_both);
            state.charge = charge;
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

        bool StartImpact(RE::Actor* a_target)
        {
            if (!Choose(a_target, false)) {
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
            const bool wanted = info.active && Settings::current.cinematicCamera && player && Wanted(info.category);
            if (!wanted || !Allowed(a_camera, player)) {
                if (info.active && player && state.serial == info.serial && state.stage != Stage::kOff &&
                    state.stage != Stage::kRefused) {
                    // A passing obstacle: the same shot comes back afterwards.
                    if (state.lost != info.serial && Settings::current.debugLog) {
                        state.lost = info.serial;
                        logger::info("[Cinematic] shot paused: camera state {}, killmove or menu",
                            a_camera->currentState ? static_cast<int>(a_camera->currentState->id) : -1);
                    }
                    return false;
                }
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
                state.angle = 0;
                std::uniform_real_distribution<float> roll(0.0f, 1.0f);
                if (roll(rng) >= Settings::current.cameraChance) {
                    Report(info.serial, "no shot: camera chance");
                    return false;
                }
                state.direction = Shots::Flat(chest - Chest(player));
                if (info.category == Settings::Category::kMeleeThirdPerson) {
                    std::uniform_real_distribution<float> roll(0.0f, 1.0f);
                    const bool wantClose = roll(rng) < Settings::current.cameraCloseUps;
                    if ((wantClose && ChooseClose(target)) || Choose(target, true)) {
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
            // One shot per slow motion: nothing is chosen again from here on.
            // In a tight room it does not move at all; in the open it turns
            // gently with the fight and steps back if the fighters move apart.
            if (state.still || info.killSeen || target->IsDead()) {
                return true;
            }
            const auto scene = SceneOf(target, state.both);
            const bool closeUp = state.framing == Shots::Framing::kClose;
            if (closeUp && Shots::Gap(scene) > kWithinReach) {
                return true;  // still stepping in: the shot waits at the place of the hit
            }
            std::vector<Vec> points;
            if (closeUp) {
                Shots::Corners(scene.player, 0.55f, 1.02f, points);
                points.push_back(Shots::ContactPoint(scene));
            } else {
                Shots::Corners(scene.target, 0.0f, 1.0f, points);
                if (state.both) {
                    Shots::Corners(scene.player, 0.0f, 1.0f, points);
                }
            }
            Vec sum{};
            bool out = false;
            for (const Vec p : points) {
                sum = sum + p;
                out = out || !Shots::Inside(state.shot, p, Bars());
            }
            state.shot.focus = Shots::Lerp(state.shot.focus, sum * (1.0f / points.size()), std::min(delta * 3.0f, 1.0f));
            // A run-in ends with the fighters together: push in with them.
            if (state.charge && !out) {
                const Vec from = Shots::Unit(state.shot.position - state.shot.focus);
                const float now_far = Shots::Length(state.shot.position - state.shot.focus);
                const auto frame = Shots::FrameOf(state.shot.fov, Bars());
                const auto view = Shots::LookAt(state.shot.position, state.shot.focus);
                float need = 240.0f;
                for (const Vec p : points) {
                    const Vec d = p - state.shot.focus;
                    const float depth = Shots::Dot(d, view.forward);
                    need = std::max({ need, std::abs(Shots::Dot(d, view.right)) / frame.h - depth,
                        std::abs(Shots::Dot(d, view.up)) / frame.v - depth });
                }
                if (need * 1.1f < now_far) {
                    const float next = now_far + (need * 1.1f - now_far) * std::min(delta * 2.5f, 1.0f);
                    const Vec closer = state.shot.focus + from * next;
                    if (World(state.shot.focus, closer) >= 1.0f && World(closer, closer - Vec{ 0, 0, 24.0f }) >= 1.0f) {
                        state.shot.position = closer;
                    }
                }
            }
            // A close-up stays close: it follows but never backs away.
            if (out && !closeUp) {
                const Vec back = state.shot.position + Shots::Unit(state.shot.position - state.shot.focus) * (delta * 260.0f);
                const Vec beyond = back + Shots::Unit(back - state.shot.position) * 30.0f;
                if (World(state.shot.position, beyond) >= 1.0f) {
                    state.shot.position = back;
                }
            }
            return true;
        }

        void Restore(RE::PlayerCamera* a_camera)
        {
            if (state.forced && (!SlowMo::IsActive() || state.stage == Stage::kRefused)) {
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
