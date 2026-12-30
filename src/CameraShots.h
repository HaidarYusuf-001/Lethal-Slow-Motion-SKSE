#pragma once

#include <algorithm>
#include <cmath>

// Camera direction for the cinematic camera: plain geometry, no game types.
// Units are game units (about 70 per meter), z is up.
namespace Shots
{
    struct Vec
    {
        float x{}, y{}, z{};
    };
    inline Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline Vec operator*(Vec a, float s) { return { a.x * s, a.y * s, a.z * s }; }
    inline float Length(Vec a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    inline Vec Unit(Vec a, Vec a_fallback = { 0, 1, 0 })
    {
        const float length = Length(a);
        return length > 0.001f ? a * (1.0f / length) : a_fallback;
    }
    inline Vec Flat(Vec a) { return Unit({ a.x, a.y, 0.0f }); }
    inline Vec Cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline Vec Lerp(Vec a, Vec b, float t) { return a + (b - a) * t; }

    // Columns of a camera rotation: right, forward, up.
    struct Basis
    {
        Vec right, forward, up;
    };
    inline Basis LookAt(Vec a_from, Vec a_to)
    {
        const Vec forward = Unit(a_to - a_from);
        const Vec right = Unit(Cross(forward, { 0, 0, 1 }), { 1, 0, 0 });
        return { right, forward, Cross(right, forward) };
    }

    struct Shot
    {
        Vec   position;
        Vec   focus;
        float fov{ 60.0f };  // horizontal, degrees
    };

    // Direction from the subject to the camera: a_side degrees away from
    // "straight back along a_axis", positive to the right of a_axis.
    inline Vec Around(Vec a_axis, float a_side)
    {
        const Vec forward = Flat(a_axis);
        const Vec right = Cross(forward, { 0, 0, 1 });
        const float r = a_side * 0.01745329252f;
        return forward * -std::cos(r) + right * std::sin(r);
    }

    // Melee: a profile of the blow, a little behind the attacker, framed on the
    // space between the weapon and the point it will hit. a_try picks another
    // angle when a wall is in the way; 0 is the preferred one (weapon side).
    inline constexpr int kMeleeTries = 6;
    inline Shot Melee(Vec a_player, Vec a_target, int a_try)
    {
        static constexpr float angles[kMeleeTries]{ 68.0f, -68.0f, 40.0f, -40.0f, 108.0f, -108.0f };
        const Vec axis = a_target - a_player;
        const float apart = Length({ axis.x, axis.y, 0.0f });
        const Vec focus = Lerp(a_player, a_target, 0.6f);
        // Stand far enough back that both fighters stay well inside the frame:
        // each sits `across` beside and `along` toward the camera from the focus.
        const float r = angles[a_try] * 0.01745329252f;
        const float side = std::abs(std::sin(r)) / 0.445f;  // 0.445 = tan(24 degrees)
        const float depth = std::cos(r);
        const float distance = std::max({ std::clamp(apart * 0.9f + 150.0f, 200.0f, 340.0f),
            apart * 0.6f * (side + depth), apart * 0.4f * (side - depth) });
        return { focus + Around(axis, angles[a_try]) * distance + Vec{ 0, 0, 8.0f }, focus, 58.0f };
    }

    // First projectile shot: ride behind and beside it.
    inline Shot Follow(Vec a_projectile, Vec a_direction, int a_try)
    {
        const Vec direction = Unit(a_direction);
        const Vec right = Unit(Cross(direction, { 0, 0, 1 }), { 1, 0, 0 });
        const float side = a_try == 0 ? 55.0f : -55.0f;
        return { a_projectile - direction * 130.0f + right * side + Vec{ 0, 0, 28.0f }, a_projectile + direction * 140.0f, 68.0f };
    }

    // Second shot: waiting at the victim, three quarters from the front.
    inline Shot Impact(Vec a_target, Vec a_direction, int a_try)
    {
        static constexpr float angles[kMeleeTries]{ 55.0f, -55.0f, 85.0f, -85.0f, 28.0f, -28.0f };
        return { a_target + Around(a_direction, angles[a_try]) * 230.0f + Vec{ 0, 0, 30.0f }, a_target, 55.0f };
    }

    // When to leave the follow shot: close enough that the hit is still to come.
    inline float CutDistance(float a_speed, float a_timeScale)
    {
        return std::clamp(a_speed * a_timeScale * 0.45f, 260.0f, 700.0f);
    }
}
