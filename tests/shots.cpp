#include "ShotPicker.h"
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace Shots;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
struct Box { Vec lo, hi; };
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
static const Box kFloor{{-8000,-8000,-100},{8000,8000,0}};
static Body Human(float y) { return {{0,y,0},128,26,22,0}; }
static bool AllInFrame(const Choice& c, const Scene& s, float bars) {
    std::vector<Vec> p; Corners(s.target, 0, 1, p); if (s.needPlayer) Corners(s.player, 0, 1, p);
    for (auto v : p) if (!Inside(c.shot, v, bars)) return false;
    return true;
}
int main() {
    World open{{kFloor}};
    // Every size of enemy, every distance, with and without letterbox: whole bodies in frame.
    const Body enemies[]{ Human(0), {{0,0,0},60,30,50,0}, {{0,0,0},330,75,60,0}, {{0,0,0},420,450,500,0.6f} };
    const char* names[]{ "human", "dog", "giant", "dragon" };
    for (int e = 0; e < 4; ++e) for (float gap : {100.f, 350.f, 900.f, 1800.f}) for (float bars : {0.f, 0.25f}) {
        Scene s; s.player = Human(0); s.target = enemies[e]; s.target.feet = {0, gap + enemies[e].halfLength, 0};
        for (std::uint32_t seed : {1u, 77u, 12345u}) {
            auto c = Pick(kStyles, s, open, Framing::kFull, bars, seed);
            if (!c.found) { std::printf("no shot: %s gap %.0f\n", names[e], gap); std::exit(1); }
            CHECK(AllInFrame(c, s, bars));
            CHECK(c.shot.position.z >= 21.0f);
        }
    }
    // The same shot is not repeated back to back, and there is variety.
    Scene s; s.player = Human(0); s.target = Human(120);
    std::string last, seen; int different = 0;
    for (std::uint32_t i = 1; i <= 40; ++i) {
        auto c = Pick(kStyles, s, open, Framing::kFull, 0, i * 2654435761u, last.c_str());
        CHECK(c.found);
        if (seen.find(std::string("|") + c.name + "|") == std::string::npos) { seen += std::string("|") + c.name + "|"; ++different; }
        last = c.name;
    }
    std::printf("%d different styles in 40 slow motions\n", different);
    CHECK(different >= 3);
    // Corridor 2.6 m wide, low ceiling: cramped, and only near-axis shots can work.
    for (float half : {140.f, 90.f}) {
        World t{{kFloor, {{half,-3000,0},{half+40,3000,400}}, {{-half-40,-3000,0},{-half,3000,400}}, {{-half,-3000,230},{half,3000,260}}}};
        CHECK(Cramped(Vec{0,60,90}, t));
        auto c = Pick(kStyles, s, t, Framing::kFull, 0, 5);
        if (!c.found) c = Pick(kTightStyles, s, t, Framing::kFull, 0, 5);
        if (!c.found) c = Pick(kTightStyles, s, t, Framing::kUpper, 0, 5);
        std::printf("corridor %.0f: found=%d %s x=%.0f y=%.0f z=%.0f\n", half, c.found, c.name, c.shot.position.x, c.shot.position.y, c.shot.position.z);
        if (c.found) CHECK(std::abs(c.shot.position.x) < half - 27 && c.shot.position.z < 203);
        if (half > 100) CHECK(c.found);
    }
    CHECK(!Cramped(Vec{0,60,90}, open));
    // Walled in on all sides: no camera at all.
    World shut{{kFloor, {{40,-500,0},{80,600,400}}, {{-80,-500,0},{-40,600,400}}, {{-40,-90,0},{40,-50,400}}, {{-40,170,0},{40,210,400}}, {{-40,-50,140},{40,170,200}}}};
    CHECK(!Pick(kStyles, s, shut, Framing::kFull, 0, 3).found);
    CHECK(!Pick(kTightStyles, s, shut, Framing::kUpper, 0, 3).found);
    // Close-ups: near the camera, attacker's upper body and the hit in frame,
    // against any size of victim.
    for (int e = 0; e < 4; ++e) {
        Scene c; c.player = Human(0); c.target = enemies[e];
        c.target.feet = {0, 40 + c.target.Radius() + c.player.Radius(), 0};
        CHECK(Gap(c) < 110);
        auto pick = Pick(kCloseStyles, c, open, Framing::kClose, 0.22f, 9);
        std::printf("close-up %-6s found=%d %s distance=%.0f\n", names[e], pick.found, pick.name,
            Length(pick.shot.position - pick.shot.focus));
        CHECK(pick.found);
        CHECK(Length(pick.shot.position - pick.shot.focus) < 340);
        Shot full; CHECK(Compose(kStyles[0], 1, c, Framing::kFull, 0.22f, full));
        CHECK(Length(pick.shot.position - pick.shot.focus) < Length(full.position - full.focus));  // really closer
        CHECK(Inside(pick.shot, ContactPoint(c), 0.22f));
        CHECK(Inside(pick.shot, c.player.feet + Vec{0, 0, c.player.height * 0.93f}, 0.22f));
    }
    // A crowd in the open: every enemy of the group is in the picture.
    Scene g; g.player = Human(0); g.target = Human(100);
    g.group = { {{-150,120,0},128,26,22,0}, {{160,60,0},128,26,22,0}, {{40,220,0},128,26,22,0} };
    auto wide = Pick(kStyles, g, open, Framing::kFull, 0.22f, 4);
    CHECK(wide.found);
    for (const auto& e : g.group) { std::vector<Vec> p; Corners(e, 0, 1, p); for (auto v : p) CHECK(Inside(wide.shot, v, 0.22f)); }
    // Arrow or spell hit: victim alone from any angle, however far the shooter.
    Scene far; far.player = Human(0); far.target = Human(2000); far.needPlayer = false;
    std::string names_seen; int kinds = 0;
    for (std::uint32_t i = 1; i <= 40; ++i) {
        auto c = Pick(kImpactStyles, far, open, i % 2 ? Framing::kFull : Framing::kUpper, 0.22f, i * 2654435761u);
        CHECK(c.found);
        CHECK(Length(c.shot.position - far.target.feet) < 800);  // on the victim, not out to the shooter
        if (names_seen.find(std::string("|") + c.name + "|") == std::string::npos) { names_seen += std::string("|") + c.name + "|"; ++kinds; }
    }
    std::printf("%d impact styles in 40 hits\n", kinds);
    CHECK(kinds >= 4);
    std::puts("all shot tests passed");
}
