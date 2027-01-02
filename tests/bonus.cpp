#include "OnHitBonus.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
int main() {
    OnHit::Bonus b;
    b.Add(972); b.Add(408);
    CHECK(b.Expected() == 0);            // too little to go on
    // The values of spell 332D99B7 in the log.
    for (float v : {612.f, 612.f, 450.f, 972.f, 873.f, 600.f, 1310.f, 936.f, 900.f, 300.f, 370.f, 413.f}) b.Add(v);
    std::printf("expected bonus from the logged hits: %.0f\n", b.Expected());
    CHECK(b.Expected() >= 400 && b.Expected() <= 700);
    OnHit::Bonus rare; for (int i = 0; i < 20; ++i) rare.Add(i % 3 == 0 ? 500.f : 0.f);
    CHECK(rare.Expected() == 0);
    for (int i = 0; i < 40; ++i) rare.Add(100);
    CHECK(rare.samples.size() == 20 && rare.Expected() == 100);
    std::puts("on-hit bonus tests passed");
}
