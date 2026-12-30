#include "ShotPicker.h"
#include <cassert>
#include <cstdio>
#include <algorithm>
using namespace Shots;
struct Box { Vec lo, hi; };
// Solid boxes: fraction of the segment before the first one it enters.
struct World {
    std::vector<Box> boxes;
    float operator()(Vec a, Vec b) const {
        float best = 1.0f;
        for (auto& bx : boxes) {
            float t0 = 0, t1 = 1;
            float o[3]{a.x,a.y,a.z}, d[3]{b.x-a.x,b.y-a.y,b.z-a.z}, lo[3]{bx.lo.x,bx.lo.y,bx.lo.z}, hi[3]{bx.hi.x,bx.hi.y,bx.hi.z};
            bool hit = true;
            for (int i = 0; i < 3; ++i) {
                if (std::abs(d[i]) < 1e-6f) { if (o[i] < lo[i] || o[i] > hi[i]) hit = false; continue; }
                float u = (lo[i]-o[i])/d[i], v = (hi[i]-o[i])/d[i];
                if (u > v) std::swap(u, v);
                t0 = std::max(t0, u); t1 = std::min(t1, v);
            }
            if (hit && t0 <= t1) best = std::min(best, t0);
        }
        return best;
    }
};
static const Box kFloor{{-5000,-5000,-100},{5000,5000,0}};
static Scene Fight() { Scene s; s.player = {{0,0,0},128,28}; s.target = {{0,110,0},128,28}; return s; }
static Choice Run(const World& w, const Scene& s) {
    const Vec a{0,0,83}, b{0,110,83};
    return Pick(kMeleeAngles, [&](float g){ return Shots::Melee(a, b, g); }, s, w);
}
static void Show(const char* n, const Choice& c) {
    std::printf("%-22s found=%d pos=(%.0f, %.0f, %.0f) fov=%.0f faults:", n, c.found, c.shot.position.x, c.shot.position.y, c.shot.position.z, c.shot.fov);
    for (std::size_t i = 1; i < c.faults.size(); ++i) if (c.faults[i]) std::printf(" %s=%d", kFaultNames[i], c.faults[i]);
    std::printf("\n");
}
int main() {
    World open{{kFloor}};
    auto c = Run(open, Fight()); Show("open field", c);
    assert(c.found && std::abs(c.shot.position.x) > 150);

    for (float half : {140.f, 90.f, 70.f}) {  // tunnel along y
        World t{{kFloor, {{half,-2000,0},{half+40,2000,400}}, {{-half-40,-2000,0},{-half,2000,400}}, {{-half,-2000,230},{half,2000,260}}}};
        c = Run(t, Fight()); Show(half > 100 ? "tunnel 4 m" : half > 80 ? "tunnel 2.6 m" : "tunnel 2 m", c);
        if (c.found) assert(std::abs(c.shot.position.x) < half - 27 && c.shot.position.z < 230 - 27);
        if (half > 100) assert(c.found);
    }
    // Pillar close to the preferred lens, beside its centre line.
    auto s = Fight();
    const Shot first = Shots::Melee({0,0,83}, {0,110,83}, 68);
    const Vec mid = Lerp(first.position, first.focus, 0.3f);
    World p{{kFloor, {{mid.x-22, mid.y-22, 0},{mid.x+22, mid.y+22, 300}}}};
    assert(!Rate(first, s, p).Ok());
    c = Run(p, s); Show("pillar", c);
    assert(c.found && Rate(c.shot, s, p).covered <= 0.22f);

    // Outside the floor: nothing below the camera.
    World ledge{{{{-60,-500,-100},{60,600,0}}}};
    c = Run(ledge, Fight()); Show("narrow bridge", c);
    if (c.found) assert(std::abs(c.shot.position.x) <= 60);

    World shut{{kFloor, {{20,-500,0},{60,600,400}}, {{-60,-500,0},{-20,600,400}}, {{-20,-80,0},{20,-40,400}}, {{-20,150,0},{20,190,400}}, {{-20,-40,140},{20,150,200}}}};
    c = Run(shut, Fight()); Show("boxed in", c);
    assert(!c.found);

    auto crowd = Fight(); crowd.others.push_back({{ first.position.x*0.6f, first.position.y*0.6f+20, 0 },140,45});
    c = Run(open, crowd); Show("bystander", c);
    assert(c.found && Rate(c.shot, crowd, open).Ok());
    std::puts("all shot tests passed");
}
