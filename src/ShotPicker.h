#pragma once

#include "CameraShots.h"

#include <array>
#include <vector>

// Decides whether a camera shot actually works where the fight happens: inside
// the room, not against a wall, nothing big in front of the lens, and the
// fighters really visible. Plain geometry; the caller supplies the ray test:
//   float ray(Vec from, Vec to)  -> share of the line that is free of the world
//                                   (1 = nothing in the way). Actors are ignored
//                                   by the ray; they are tested here as bodies.
namespace Shots
{
    struct Body
    {
        Vec   feet;
        float height{ 128.0f };
        float radius{ 30.0f };
    };

    struct Scene
    {
        Body              player;
        Body              target;
        std::vector<Body> others;                // bystanders that can get in the way
        bool              needPlayer{ true };    // false: only the victim must be seen
    };

    enum class Fault { kNone, kNoRoom, kAgainstWall, kOutside, kHidden, kCovered, kCount };
    inline constexpr const char* kFaultNames[]{ "ok", "wall in between", "against a wall", "outside the room",
        "fighters hidden", "screen covered" };

    struct Rating
    {
        Fault fault{ Fault::kNone };
        float covered{ 0.0f };  // share of the picture taken by something close to the lens
        float seen{ 1.0f };     // share of the body points that are visible
        bool  Ok() const { return fault == Fault::kNone; }
    };

    inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    // Does the line a-b pass through the upright body? Its ends do not count.
    inline bool Crosses(Vec a, Vec b, const Body& a_body)
    {
        constexpr int kSteps = 24;
        for (int i = 1; i < kSteps - 1; ++i) {
            const Vec p = Lerp(a, b, static_cast<float>(i) / kSteps);
            if (p.z < a_body.feet.z || p.z > a_body.feet.z + a_body.height) {
                continue;
            }
            const float dx = p.x - a_body.feet.x, dy = p.y - a_body.feet.y;
            if (dx * dx + dy * dy < a_body.radius * a_body.radius) {
                return true;
            }
        }
        return false;
    }

    // a_maxCovered / a_minSeen: looser values are used to keep a running shot.
    template <class Ray>
    Rating Rate(const Shot& a_shot, const Scene& a_scene, Ray&& a_ray,
        float a_maxCovered = 0.22f, float a_minSeen = 0.6f)
    {
        const Vec eye = a_shot.position;
        const auto fail = [](Fault f) { return Rating{ f, 1.0f, 0.0f }; };

        // Both directions: many dungeon walls only collide from their front face.
        if (a_ray(a_shot.focus, eye) < 1.0f || a_ray(eye, a_shot.focus) < 1.0f) {
            return fail(Fault::kNoRoom);
        }
        // There must be something to stand on somewhere below; outside a cave
        // or a dungeon there is only the void.
        if (a_ray(eye, eye - Vec{ 0, 0, 1500.0f }) >= 1.0f) {
            return fail(Fault::kOutside);
        }
        constexpr float kClear = 28.0f;
        static constexpr float sides[6][3]{ { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        for (const auto& s : sides) {
            const Vec out = eye + Vec{ s[0], s[1], s[2] } * kClear;
            if (a_ray(eye, out) < 1.0f || a_ray(out, eye) < 1.0f) {
                return fail(Fault::kAgainstWall);
            }
        }

        const Basis view = LookAt(eye, a_shot.focus);
        const float tanH = std::tan(a_shot.fov * 0.5f * 0.01745329252f);
        const float tanV = tanH * 9.0f / 16.0f;

        // Are the fighters visible and inside the picture?
        int total = 0, visible = 0;
        const auto look = [&](const Body& a_body, const Body* a_otherFighter) {
            int here = 0;
            for (const float share : { 0.88f, 0.65f, 0.40f }) {
                const Vec point = a_body.feet + Vec{ 0, 0, a_body.height * share };
                const Vec to = point - eye;
                const float ahead = Dot(to, view.forward);
                ++total;
                if (ahead < 60.0f || std::abs(Dot(to, view.right)) > ahead * tanH * 0.95f ||
                    std::abs(Dot(to, view.up)) > ahead * tanV * 1.05f) {
                    continue;
                }
                if (a_ray(point, eye) < 1.0f || a_ray(eye, point) < 1.0f) {
                    continue;
                }
                bool behind = a_otherFighter && Crosses(eye, point, *a_otherFighter);
                for (const auto& other : a_scene.others) {
                    behind = behind || Crosses(eye, point, other);
                }
                if (!behind) {
                    ++here;
                    ++visible;
                }
            }
            return here >= 2;
        };
        const bool victim = look(a_scene.target, a_scene.needPlayer ? &a_scene.player : nullptr);
        const bool self = !a_scene.needPlayer || look(a_scene.player, &a_scene.target);
        const float seen = total ? static_cast<float>(visible) / total : 0.0f;
        if (!victim || !self || seen < a_minSeen) {
            return { Fault::kHidden, 1.0f, seen };
        }

        // How much of the picture is taken by something between lens and action?
        // A grid of rays through the frame; the middle counts double.
        const float depth = Length(a_shot.focus - eye) * 0.72f;
        float covered = 0.0f, weight = 0.0f;
        for (const float v : { -0.55f, 0.0f, 0.55f }) {
            for (const float h : { -0.8f, -0.4f, 0.0f, 0.4f, 0.8f }) {
                const Vec direction = Unit(view.forward + view.right * (h * tanH) + view.up * (v * tanV));
                const Vec end = eye + direction * depth;
                const float w = std::abs(h) <= 0.4f ? 2.0f : 1.0f;
                bool blocked = a_ray(eye, end) < 1.0f;
                for (const auto& other : a_scene.others) {
                    blocked = blocked || Crosses(eye, end, other);
                }
                covered += blocked ? w : 0.0f;
                weight += w;
            }
        }
        covered /= weight;
        return { covered > a_maxCovered ? Fault::kCovered : Fault::kNone, covered, seen };
    }

    struct Choice
    {
        bool  found{ false };
        Shot  shot{};
        float score{ 0.0f };
        std::array<int, static_cast<int>(Fault::kCount)> faults{};  // why angles were dropped
    };

    // Melee angles, best first: profiles, then three quarters, then tight ones
    // near the line of the fight (the only free direction in a narrow tunnel).
    inline constexpr std::array<float, 12> kMeleeAngles{ 68, -68, 40, -40, 108, -108, 22, -22, 145, -145, 12, -12 };
    inline constexpr std::array<float, 10> kImpactAngles{ 55, -55, 85, -85, 28, -28, 10, -10, 130, -130 };

    // a_preferred: camera position for an angle at full distance and normal height.
    template <class Angles, class Make, class Ray>
    Choice Pick(const Angles& a_angles, Make&& a_make, const Scene& a_scene, Ray&& a_ray)
    {
        Choice best;
        int rank = 0;
        for (const float scale : { 1.0f, 0.72f, 0.50f }) {
            for (const float lift : { 0.0f, 48.0f, -28.0f }) {
                for (const float angle : a_angles) {
                    Shot shot = a_make(angle);
                    shot.position = Lerp(shot.focus, shot.position, scale);
                    shot.position.z += lift;
                    // A closer camera needs a wider lens to hold the same fight.
                    shot.fov = std::min(shot.fov + (1.0f - scale) * 30.0f, 75.0f);
                    const Rating rating = Rate(shot, a_scene, a_ray);
                    ++rank;
                    if (!rating.Ok()) {
                        ++best.faults[static_cast<int>(rating.fault)];
                        continue;
                    }
                    const float score = rating.seen * 2.0f - rating.covered * 3.0f - rank * 0.006f;
                    if (!best.found || score > best.score) {
                        best.found = true;
                        best.shot = shot;
                        best.score = score;
                    }
                    // Everything visible and nothing in the way: no need to search on.
                    if (rating.seen >= 0.99f && rating.covered <= 0.001f) {
                        return best;
                    }
                }
            }
        }
        return best;
    }
}
