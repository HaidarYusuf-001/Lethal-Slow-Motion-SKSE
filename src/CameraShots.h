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

    // First projectile shot: ride behind and beside it.
    inline Shot Follow(Vec a_projectile, Vec a_direction, int a_try)
    {
        const Vec direction = Unit(a_direction);
        const Vec right = Unit(Cross(direction, { 0, 0, 1 }), { 1, 0, 0 });
        const float side = a_try == 0 ? 55.0f : -55.0f;
        return { a_projectile - direction * 130.0f + right * side + Vec{ 0, 0, 28.0f }, a_projectile + direction * 140.0f, 68.0f };
    }

    // When to leave the follow shot: close enough that the hit is still to come.
    inline float CutDistance(float a_speed, float a_timeScale)
    {
        return std::clamp(a_speed * a_timeScale * 0.45f, 260.0f, 700.0f);
    }
}
