#include "Calibration.h"
#include <cassert>
#include <cstdio>
int main() {
    Calibration::Ratio r;
    assert(!r.Vetoes(316, 281));          // nothing learned yet: never vetoes
    r.Exact(316, 76); r.Exact(209.8f, 70);  // the two survivals in the log
    std::printf("ratio after the log's hits: %.2f\n", r.value);
    assert(r.Vetoes(316, 281) && !r.Vetoes(314, 75));
    const float low = r.value; r.AtLeast(164, 160); assert(r.value > low);
    for (int i = 0; i < 20; ++i) { r.Exact(100, 1); }
    assert(r.value >= 0.2f);
    for (int i = 0; i < 20; ++i) { r.AtLeast(100, 500); }
    assert(r.value <= 1.0f);
    std::puts("calibration tests passed");
}
