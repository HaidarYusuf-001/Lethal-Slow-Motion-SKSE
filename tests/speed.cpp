#include "SpeedCurve.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
using namespace SpeedCurve;
int main() {
    Shape s;
    CHECK(std::abs(Target(s, 0, 0) - 1.0f) < 1e-5f);            // starts at normal speed
    CHECK(std::abs(Target(s, 0.15f, 0) - 0.60f) < 1e-5f);       // eased in
    CHECK(std::abs(Target(s, 1.0f, 1) - 0.25f) < 1e-5f);        // slowest at the hit
    float last = 1.0f;
    for (int i = 0; i <= 100; ++i) { float v = Target(s, 1.0f, i / 100.0f); CHECK(v <= last + 1e-6f); last = v; }
    s.start = 0.1f; CHECK(std::abs(Target(s, 1.0f, 0) - 0.25f) < 1e-5f);  // never below the profile speed
    CHECK(std::abs(Approach(0.6f, 0.25f, 0.016f) - (0.6f - 0.096f)) < 1e-5f);
    CHECK(std::abs(Release(0.25f, 0) - 0.25f) < 1e-5f && std::abs(Release(0.25f, 1) - 1.0f) < 1e-5f);
    std::puts("speed curve tests passed");
}
