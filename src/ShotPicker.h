#pragma once

#include "CameraShots.h"

#include <array>
#include <cstdint>
#include <vector>

// Composes camera shots around the fighters whatever their size, and checks
// that each one works where the fight happens. Plain geometry; the caller
// supplies the ray test:
//   float ray(Vec from, Vec to)  -> share of the line that is free of the world
//                                   (1 = nothing in the way). Actors are ignored
//                                   by the ray; they are tested here as bodies.
namespace Shots
{
    inline constexpr float kRad = 0.01745329252f;

    struct Body
    {
        Vec   feet;
        float height{ 128.0f };
        float halfWidth{ 26.0f };
        float halfLength{ 22.0f };
        float yaw{ 0.0f };  // game heading: 0 faces +y, clockwise seen from above
        float Radius() const { return std::min(halfWidth, halfLength); }
    };

    struct Scene
    {
        Body              player;
        Body              target;
        std::vector<Body> others;              // bystanders that can get in the way
        std::vector<Body> group;               // more enemies to keep in a full shot
        bool              needPlayer{ true };  // false: only the victim is framed
    };

    // Direction from the fight to the camera: azimuth degrees from "behind the
    // player" (positive to the right), elevation degrees above level.
    struct Style
    {
        const char* name;
        float       azimuth, elevation, fov, room;  // room: extra distance, 1 = tight
        float       taste;                          // how much it is preferred
    };
    inline constexpr std::array<Style, 9> kStyles{ {
        { "profile", 90, 4, 50, 1.05f, 0.9f },
        { "three-quarter back", 40, 8, 55, 1.05f, 0.8f },
        { "three-quarter front", 132, 5, 55, 1.05f, 0.9f },
        { "low hero", 62, -10, 65, 1.0f, 1.0f },
        { "low front", 118, -8, 65, 1.0f, 0.9f },
        { "high angle", 75, 30, 55, 1.1f, 0.6f },
        { "wide", 105, 12, 50, 1.45f, 0.5f },
        { "over shoulder", 18, 14, 60, 1.05f, 0.7f },
        { "behind the victim", 160, 16, 55, 1.1f, 0.5f },
    } };
    // The hit of an arrow or spell: any angle on the victim, the shooter need
    // not be in it. Azimuth 0 looks from the shooter's side, 180 back at him.
    inline constexpr std::array<Style, 8> kImpactStyles{ {
        { "impact side", 90, 2, 48, 1.05f, 0.9f },
        { "impact face", 165, 4, 55, 1.05f, 0.9f },
        { "impact three-quarter", 135, 8, 55, 1.05f, 0.9f },
        { "impact low", 115, -16, 68, 1.0f, 1.0f },
        { "impact low side", 70, -12, 65, 1.0f, 0.8f },
        { "impact high", 55, 34, 55, 1.1f, 0.7f },
        { "impact over shooter", 15, 8, 40, 1.05f, 0.7f },
        { "impact wide", 105, 14, 50, 1.6f, 0.4f },
    } };
    // A sprint or a long lunge: seen from the side, so the run-in can be read.
    inline constexpr std::array<Style, 4> kChargeStyles{ {
        { "charge side", 90, 3, 52, 1.08f, 1.0f },
        { "charge low", 78, -10, 64, 1.05f, 1.0f },
        { "charge front quarter", 122, -3, 55, 1.08f, 0.9f },
        { "charge high", 95, 20, 52, 1.12f, 0.6f },
    } };
    // Near the line of the fight: the free direction in a tunnel or corridor.
    inline constexpr std::array<Style, 6> kTightStyles{ {
        { "corridor back", 14, 10, 68, 1.0f, 0.9f },
        { "corridor overhead", 22, 36, 70, 1.15f, 0.8f },
        { "corridor front", 166, 10, 68, 1.0f, 0.7f },
        { "close three-quarter", 35, 6, 70, 1.0f, 0.8f },
        { "close high", 30, 26, 70, 1.0f, 0.6f },
        { "close side", 80, 8, 72, 1.0f, 0.5f },
    } };

    // What a shot must show: whole bodies, knees up, or the attacker's upper
    // body and the spot the weapon hits.
    enum class Framing { kFull, kUpper, kClose };

    inline constexpr std::array<Style, 5> kCloseStyles{ {
        { "close-up side", 82, 4, 48, 1.08f, 0.9f },
        { "close-up over attacker", 30, 14, 55, 1.08f, 0.8f },
        { "close-up on the face", 128, 2, 50, 1.08f, 0.9f },
        { "close-up low impact", 62, -14, 62, 1.05f, 1.0f },
        { "close-up from above", 55, 30, 52, 1.1f, 0.6f },
    } };

    // Where the weapon meets the victim: its near side, at the attacker's chest
    // height, or as close to it as the victim reaches (dog, giant, dragon).
    inline Vec ContactPoint(const Scene& a_scene)
    {
        const Body& t = a_scene.target;
        const Vec gap = a_scene.player.feet - t.feet;
        const Vec toward = Flat({ gap.x, gap.y, 0 });
        // Never farther from the attacker than a weapon reaches, however wide
        // the victim's bounds are (a dragon's wings).
        const float apart = Length({ gap.x, gap.y, 0 });
        const float reach = std::max(std::min(t.Radius() * 0.8f, apart * 0.5f), apart - 110.0f);
        const float z = std::clamp(a_scene.player.feet.z + a_scene.player.height * 0.68f, t.feet.z + 10.0f,
            t.feet.z + std::max(t.height - 5.0f, 11.0f));
        return { t.feet.x + toward.x * reach, t.feet.y + toward.y * reach, z };
    }

    // Free space between the two bodies, on the ground.
    inline float Gap(const Scene& a_scene)
    {
        const Vec d = a_scene.target.feet - a_scene.player.feet;
        return Length({ d.x, d.y, 0 }) - a_scene.player.Radius() - a_scene.target.Radius();
    }

    enum class Fault { kNone, kNoRoom, kAgainstWall, kOutside, kHidden, kCovered, kFrame, kCount };
    inline constexpr const char* kFaultNames[]{ "ok", "wall in between", "against a wall", "outside the room",
        "fighters hidden", "screen covered", "does not fit the frame" };

    struct Rating
    {
        Fault fault{ Fault::kNone };
        float covered{ 0.0f };
        float seen{ 1.0f };
        bool  Ok() const { return fault == Fault::kNone; }
    };

    inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    // Tangents of the half angles that may be used. Deliberately the narrower
    // reading of the game's field of view, so a body is never cut off.
    // a_bars: share of the screen height taken by letterbox bars (both).
    struct Frame
    {
        float h, v;
    };
    inline Frame FrameOf(float a_fov, float a_bars)
    {
        const float t = std::tan(a_fov * 0.5f * kRad);
        return { t * 0.90f, t * (9.0f / 16.0f) * std::max(1.0f - a_bars - 0.08f, 0.5f) };
    }

    // The corners of a body between two shares of its height.
    inline void Corners(const Body& a_body, float a_from, float a_to, std::vector<Vec>& a_out)
    {
        const float s = std::sin(a_body.yaw), c = std::cos(a_body.yaw);
        const Vec ahead{ s, c, 0 }, side{ c, -s, 0 };
        for (const float z : { a_from, a_to }) {
            for (const float x : { -1.0f, 1.0f }) {
                for (const float y : { -1.0f, 1.0f }) {
                    a_out.push_back(a_body.feet + side * (x * a_body.halfWidth) + ahead * (y * a_body.halfLength) +
                        Vec{ 0, 0, a_body.height * z });
                }
            }
        }
    }

    inline bool Inside(const Shot& a_shot, Vec a_point, float a_bars)
    {
        const Basis view = LookAt(a_shot.position, a_shot.focus);
        const Frame frame = FrameOf(a_shot.fov, a_bars);
        const Vec to = a_point - a_shot.position;
        const float ahead = Dot(to, view.forward);
        return ahead > 20.0f && std::abs(Dot(to, view.right)) <= ahead * frame.h * 1.02f &&
            std::abs(Dot(to, view.up)) <= ahead * frame.v * 1.02f;
    }

    inline constexpr float kFarthest = 4500.0f;

    // Places the camera for a style: the closest distance at which every body is
    // completely in frame (a_full), or from the knees up (tight rooms).
    inline bool Compose(const Style& a_style, float a_mirror, const Scene& a_scene, Framing a_framing, float a_bars,
        Shot& a_shot)
    {
        std::vector<Vec> points;
        const float low = a_framing == Framing::kFull ? 0.0f : 0.3f;
        if (a_framing == Framing::kClose) {
            Corners(a_scene.player, 0.55f, 1.02f, points);
            const Vec hit = ContactPoint(a_scene);
            for (const float side : { -26.0f, 26.0f }) {
                points.push_back(hit + Vec{ side, 0, 0 });
                points.push_back(hit + Vec{ 0, side, 0 });
                points.push_back(hit + Vec{ 0, 0, side });
            }
        } else {
            Corners(a_scene.target, low, 1.0f, points);
            for (const Body& enemy : a_scene.group) {
                Corners(enemy, low, 1.0f, points);
            }
            if (a_scene.needPlayer) {
                Corners(a_scene.player, low, 1.0f, points);
            }
        }
        Vec lo = points.front(), hi = points.front();
        for (const Vec p : points) {
            lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) };
            hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) };
        }
        const Vec   focus = Lerp(lo, hi, 0.5f);
        const float floor = std::min(a_scene.target.feet.z, a_scene.needPlayer ? a_scene.player.feet.z : a_scene.target.feet.z);
        const Vec   axis = a_scene.target.feet - a_scene.player.feet;  // also when only the victim is framed
        const Vec   flat = Around(Length({ axis.x, axis.y, 0 }) > 1.0f ? axis : Vec{ 0, 1, 0 }, a_style.azimuth * a_mirror);
        const Frame frame = FrameOf(a_style.fov, a_bars);

        float elevation = a_style.elevation * kRad;
        float distance = 0.0f;
        Vec   toCamera;
        for (int pass = 0; pass < 3; ++pass) {
            toCamera = flat * std::cos(elevation) + Vec{ 0, 0, std::sin(elevation) };
            const Basis view = LookAt(focus + toCamera * 100.0f, focus);
            distance = a_framing == Framing::kFull ? 230.0f : a_framing == Framing::kUpper ? 210.0f : 95.0f;
            for (const Vec p : points) {
                const Vec   d = p - focus;
                const float depth = Dot(d, view.forward);
                distance = std::max({ distance, std::abs(Dot(d, view.right)) / frame.h - depth,
                    std::abs(Dot(d, view.up)) / frame.v - depth });
            }
            distance *= a_style.room;
            // A low angle must not put the camera into the ground.
            const float lowest = std::asin(std::clamp((floor + 22.0f - focus.z) / distance, -0.9f, 0.9f));
            if (elevation >= lowest) {
                break;
            }
            elevation = lowest;
        }
        a_shot = { focus + toCamera * distance, focus, a_style.fov };
        return distance <= kFarthest;
    }

    // Does the line a-b pass through the upright body? Its ends do not count.
    inline bool Crosses(Vec a, Vec b, const Body& a_body)
    {
        constexpr int kSteps = 32;
        const float   radius = a_body.Radius();
        for (int i = 1; i < kSteps - 1; ++i) {
            const Vec p = Lerp(a, b, static_cast<float>(i) / kSteps);
            if (p.z < a_body.feet.z || p.z > a_body.feet.z + a_body.height) {
                continue;
            }
            const float dx = p.x - a_body.feet.x, dy = p.y - a_body.feet.y;
            if (dx * dx + dy * dy < radius * radius) {
                return true;
            }
        }
        return false;
    }

    // a_full: whole bodies must be in frame and visible. a_lenient: keeping a
    // running shot, so only real obstructions count.
    template <class Ray>
    Rating Rate(const Shot& a_shot, const Scene& a_scene, Ray&& a_ray, Framing a_framing, float a_bars = 0.0f,
        bool a_lenient = false)
    {
        const Vec  eye = a_shot.position;
        const auto fail = [](Fault f) { return Rating{ f, 1.0f, 0.0f }; };

        // Both directions: many dungeon walls only collide from their front face.
        if (a_ray(a_shot.focus, eye) < 1.0f || a_ray(eye, a_shot.focus) < 1.0f) {
            return fail(Fault::kNoRoom);
        }
        if (a_ray(eye, eye - Vec{ 0, 0, 4000.0f }) >= 1.0f) {
            return fail(Fault::kOutside);  // nothing below: beyond the walls
        }
        constexpr float kClear = 28.0f;
        static constexpr float sides[6][3]{ { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        for (const auto& s : sides) {
            const Vec out = eye + Vec{ s[0], s[1], s[2] } * (s[2] < 0 ? 18.0f : kClear);
            if (a_ray(eye, out) < 1.0f || a_ray(out, eye) < 1.0f) {
                return fail(Fault::kAgainstWall);
            }
        }

        int  total = 0, visible = 0;
        bool framed = true;
        const auto look = [&](const Body& a_body, const Body* a_otherFighter) {
            const float full[]{ 0.08f, 0.3f, 0.55f, 0.75f, 0.93f }, upper[]{ 0.55f, 0.75f, 0.93f };
            const bool whole = a_framing == Framing::kFull;
            const float* shares = whole ? full : upper;
            const int count = whole ? 5 : 3;
            int here = 0;
            for (int i = 0; i < count; ++i) {
                const Vec point = a_body.feet + Vec{ 0, 0, a_body.height * shares[i] };
                ++total;
                if (!Inside(a_shot, point, a_bars)) {
                    framed = false;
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
            return here >= (a_lenient ? count / 2 : count - 1);
        };
        const bool close = a_framing == Framing::kClose;
        const Vec hit = close ? ContactPoint(a_scene) : Vec{};
        bool victim = true;
        if (close) {
            // The spot of the hit must be in the picture and not behind anyone.
            // Looking at it through the victim or the attacker does not count.
            ++total;
            framed = Inside(a_shot, hit, a_bars);
            victim = framed && a_ray(hit, eye) >= 1.0f && a_ray(eye, hit) >= 1.0f && !Crosses(eye, hit, a_scene.player);
            for (const auto& other : a_scene.others) {
                victim = victim && !Crosses(eye, hit, other);
            }
            visible += victim;
        } else {
            victim = look(a_scene.target, a_scene.needPlayer ? &a_scene.player : nullptr);
        }
        // From behind the victim's side of a close-up the victim may hide the attacker.
        const bool self = !a_scene.needPlayer || look(a_scene.player, &a_scene.target);
        const float seen = total ? static_cast<float>(visible) / total : 0.0f;
        if (!framed && !a_lenient) {
            return { Fault::kFrame, 1.0f, seen };
        }
        if (!victim || !self) {
            return { Fault::kHidden, 1.0f, seen };
        }

        // Is something big between the lens and the action? Rays through the
        // picture, stopping short of the nearer fighter; the middle counts double.
        const Basis view = LookAt(eye, a_shot.focus);
        const Frame frame = FrameOf(a_shot.fov, a_bars);
        float nearest = Length(a_shot.focus - eye);
        if (close) {
            nearest = std::min(nearest, Dot(hit - eye, view.forward));
        }
        for (const Body* body : { close ? nullptr : &a_scene.target, a_scene.needPlayer ? &a_scene.player : nullptr }) {
            if (body) {
                nearest = std::min(nearest, Dot(body->feet - eye, view.forward) - body->Radius());
            }
        }
        const float depth = std::max(nearest * 0.85f, 40.0f);
        float covered = 0.0f, weight = 0.0f;
        for (const float v : { -0.6f, 0.0f, 0.7f }) {
            for (const float h : { -0.85f, -0.42f, 0.0f, 0.42f, 0.85f }) {
                const Vec direction = Unit(view.forward + view.right * (h * frame.h) + view.up * (v * frame.v));
                const Vec end = eye + direction * depth;
                const float w = std::abs(h) <= 0.42f ? 2.0f : 1.0f;
                bool blocked = a_ray(eye, end) < 1.0f;
                for (const auto& other : a_scene.others) {
                    blocked = blocked || Crosses(eye, end, other);
                }
                covered += blocked ? w : 0.0f;
                weight += w;
            }
        }
        covered /= weight;
        return { covered > (a_lenient ? 0.38f : 0.2f) ? Fault::kCovered : Fault::kNone, covered, seen };
    }

    struct Choice
    {
        bool        found{ false };
        Shot        shot{};
        const char* name{ "" };
        float       score{ 0.0f };
        std::array<int, static_cast<int>(Fault::kCount)> faults{};  // why angles were dropped
    };

    // The best working shot of a set of styles. a_seed varies the pick between
    // slow motions; a_last (the previous style) is avoided.
    template <class Styles, class Ray>
    Choice Pick(const Styles& a_styles, const Scene& a_scene, Ray&& a_ray, Framing a_framing, float a_bars,
        std::uint32_t a_seed, const char* a_last = "")
    {
        Choice best;
        std::uint32_t noise = a_seed | 1u;
        for (const Style& style : a_styles) {
            for (const float mirror : { 1.0f, -1.0f }) {
                noise ^= noise << 13, noise ^= noise >> 17, noise ^= noise << 5;
                Shot shot;
                if (!Compose(style, mirror, a_scene, a_framing, a_bars, shot)) {
                    ++best.faults[static_cast<int>(Fault::kFrame)];
                    continue;
                }
                const Rating rating = Rate(shot, a_scene, a_ray, a_framing, a_bars);
                if (!rating.Ok()) {
                    ++best.faults[static_cast<int>(rating.fault)];
                    continue;
                }
                const float score = rating.seen * 2.0f - rating.covered * 3.0f + style.taste +
                    static_cast<float>(noise % 1000) * 0.0012f - (style.name == a_last ? 0.6f : 0.0f);
                if (!best.found || score > best.score) {
                    best.found = true;
                    best.shot = shot;
                    best.name = style.name;
                    best.score = score;
                }
            }
        }
        return best;
    }

    // A tunnel, a low ceiling or a small room around the fight.
    template <class Ray>
    bool Cramped(Vec a_centre, Ray&& a_ray)
    {
        if (a_ray(a_centre, a_centre + Vec{ 0, 0, 220.0f }) < 1.0f) {
            return true;
        }
        int open = 0;
        for (int i = 0; i < 8; ++i) {
            const float r = i * 45.0f * kRad;
            open += a_ray(a_centre, a_centre + Vec{ std::sin(r), std::cos(r), 0 } * 380.0f) >= 1.0f;
        }
        return open < 5;
    }
}
