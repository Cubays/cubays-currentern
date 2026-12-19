// Offline selftest of currentern_logic (no Cubase, no host). Build and run:
//   cmake --build mods/build --target currentern-selftest && mods/build/currentern/currentern-selftest.exe
#include "currentern_logic.h"
#include "cubase/touchpoints_json.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace currentern;

int g_failed = 0;
int g_passed = 0;

void check(bool cond, const char* expr, int line)
{
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

// A lane of n steps, 0x50 bytes each.
struct Lane {
    std::vector<uint8_t> b;
    explicit Lane(int32_t n) : b(static_cast<size_t>(n) * kStepSize, 0)
    {
        for (int32_t i = 0; i < n; ++i) setTie(i, 1, 0);
    }
    int32_t n() const { return static_cast<int32_t>(b.size() / kStepSize); }
    uint8_t* st(int32_t i) { return b.data() + static_cast<size_t>(i) * kStepSize; }
    const uint8_t* st(int32_t i) const { return b.data() + static_cast<size_t>(i) * kStepSize; }
    void setTie(int32_t i, int32_t len, int32_t idx)
    {
        std::memcpy(st(i) + 0x38, &len, 4);
        std::memcpy(st(i) + 0x3C, &idx, 4);
    }
    void setActive(int32_t i, bool on) { st(i)[0] = on ? 1 : 0; }
    int32_t len(int32_t i) const { int32_t v; std::memcpy(&v, st(i) + 0x38, 4); return v; }
    int32_t idx(int32_t i) const { int32_t v; std::memcpy(&v, st(i) + 0x3C, 4); return v; }
    bool active(int32_t i) const { return st(i)[0] != 0; }
    void tie(int32_t head, int32_t length)
    {
        const int32_t nn = n();
        for (int32_t k = 0; k < length; ++k) setTie((head + k) % nn, length, k);
        setActive(head, true);
    }
};

NativeShrinkSim simOf(const Lane& l)
{
    NativeShrinkSim s;
    s.L.resize(static_cast<size_t>(l.n()));
    for (int32_t i = 0; i < l.n(); ++i) s.L[static_cast<size_t>(i)] = SimStep{ l.st(i)[0], l.len(i), l.idx(i) };
    return s;
}

// 480 PPQ: resolution 0 = 1/16 (120 PPQ), 1 = 1/8 (240), 6 = a triplet resolution (80), 0x12 = Fit
double fakeResToPPQ(int32_t res)
{
    switch (res) {
        case 0: return 120.0;
        case 1: return 240.0;
        case 6: return 80.0;
        case 0x12: return 120.0;
        default: return 0.0;
    }
}

uint32_t g_rng = 12345u;
uint32_t rnd() { g_rng = g_rng * 1664525u + 1013904223u; return g_rng >> 8; }

void testLimits()
{
    CHECK(clampMaxSteps(0) == 128);
    CHECK(clampMaxSteps(127) == 128);
    CHECK(clampMaxSteps(128) == 128);
    CHECK(clampMaxSteps(2048) == 2048);
    CHECK(clampMaxSteps(16384) == 16384);
    CHECK(clampMaxSteps(99999) == 16384);
    CHECK(!stepCountInHardRange(0));
    CHECK(stepCountInHardRange(1));
    CHECK(stepCountInHardRange(16384));
    CHECK(!stepCountInHardRange(16385));
    CHECK(effectiveStepLimit(16, 2048) == 2048);
    CHECK(effectiveStepLimit(4096, 2048) == 4096);   // a pattern above the cap keeps its own length editable
    CHECK(effectiveStepLimit(20000, 2048) == 16384);
    CHECK(stepCountAllowed(2048, 16, 2048));
    CHECK(!stepCountAllowed(2049, 16, 2048));
    CHECK(!stepCountAllowed(0, 16, 2048));
    CHECK(stepCountAllowed(4096, 4096, 128));         // lowering the cap never blocks what is already there
    CHECK(!stepCountAllowed(4097, 4096, 128));
}

void testSwingLcm()
{
    CHECK(safeLcm(4, 6, 100) == 12);
    CHECK(safeLcm(7, 13, 50) == 51);                  // 91 > limit: limit + 1
    CHECK(safeLcm(0, 6, 100) == 101);
    CHECK(safeLcm(-3, 6, 100) == 101);
    CHECK(safeLcm(1, 1, 100) == 1);
    CHECK(swingKeepsPhase(16, 0, false));
    CHECK(!swingKeepsPhase(15, 0, false));
    CHECK(swingKeepsPhase(12, 6, false));             // triplet resolution: multiple of 3
    CHECK(!swingKeepsPhase(8, 6, false));
    CHECK(swingKeepsPhase(8, 0x12, true));            // Fit lanes always use the period 2
    CHECK(!swingKeepsPhase(9, 6, true));
    CHECK(nearlyEqual(120.0, 120.0 + 1e-9));
    CHECK(!nearlyEqual(120.0, 121.0));
}

void testNativeShrinkSim()
{
    Lane plain(16);
    for (int32_t i = 0; i < 16; i += 4) plain.setActive(i, true);
    NativeShrinkSim s = simOf(plain);
    CHECK(s.shrinkStaysInside(8));
    CHECK(!s.oob);
    CHECK(s.L.size() == 8);

    // a complete tie across the loop end shrinks without leaving the lane
    Lane wrap(16);
    wrap.tie(14, 4);                                  // steps 14, 15, 0, 1
    s = simOf(wrap);
    CHECK(s.shrinkStaysInside(8));

    // m outside (0, n): nothing to do
    s = simOf(plain);
    CHECK(s.shrinkStaysInside(16));
    CHECK(s.shrinkStaysInside(0));

    // a tie over a whole 200-step lane from step 20, written the way the native writer does (lengths clamp at 127, the index is
    // min(k, 127)): shortening the lane to 20 steps makes the repair compute step indexes outside the lane
    Lane big(200);
    for (int32_t k = 0; k < 200; ++k) big.setTie((20 + k) % 200, 127, std::min(k, 127));
    s = simOf(big);
    CHECK(!s.shrinkStaysInside(20));
    CHECK(s.oob);
}

void testRepairLaneTies()
{
    // complete ties of up to 127 steps and untied steps are never touched
    Lane l(32);
    l.tie(2, 5);
    l.tie(30, 6);                                     // wraps
    Lane before = l;
    CHECK(repairLaneTies(l.b.data(), 32, 1.0, 0) == 0);
    CHECK(l.b == before.b);
    CHECK(repairLaneTies(l.b.data(), 32, 1.0, 16) == 0 || l.b != before.b); // may touch an incomplete tie only

    // impossible data becomes plain: an index of 127 or more, a negative length, a tie longer than its lane
    Lane bad(16);
    bad.setActive(3, true);
    bad.setTie(3, 1, 130);                            // an index of 127 or more on an untied step
    bad.setActive(11, true);
    bad.setTie(11, 127, 127);                         // saturated continuation
    bad.setTie(5, -2, 1);
    bad.setTie(7, 40, 3);                             // longer than the lane
    bad.setActive(9, true);
    bad.setTie(9, 1, 1);                              // untied but with an index: kept (stock Half Resolution leaves such steps)
    int32_t changed = repairLaneTies(bad.b.data(), 16, 1.0, 0);
    CHECK(changed == 4);
    CHECK(bad.len(3) == 1 && bad.idx(3) == 0);
    CHECK(bad.active(3));                             // a plain step that sounds stays active
    CHECK(bad.len(11) == 1 && bad.idx(11) == 0);
    CHECK(!bad.active(11));                           // a continuation step is cleared
    CHECK(bad.len(5) == 1 && bad.idx(5) == 0);
    CHECK(bad.len(7) == 1 && bad.idx(7) == 0);
    CHECK(!bad.active(7));                            // a continuation step is cleared
    CHECK(bad.len(9) == 1 && bad.idx(9) == 1);

    // a continuation step made plain gets the default value the native repair writes
    Lane cont(16);
    cont.setActive(4, true);
    cont.setTie(4, 200, 150);
    repairLaneTies(cont.b.data(), 16, 100.0, 0);
    double v = 0.0, half = 0.0;
    std::memcpy(&v, cont.st(4) + 0x08, 8);
    std::memcpy(&half, cont.st(4) + 0x10, 8);
    CHECK(v == 100.0 && half == 0.5);
    CHECK(!cont.active(4));
}

// the guard's own invariant: after it, the native shrink the simulation follows stays inside the lane
void testGuardKeepsShrinkInside()
{
    int32_t unsafeBefore = 0, checked = 0;
    for (int round = 0; round < 3000; ++round) {
        const int32_t n = 4 + static_cast<int32_t>(rnd() % 60);
        Lane l(n);
        const int32_t heads = static_cast<int32_t>(rnd() % 5);
        for (int32_t h = 0; h < heads; ++h) l.tie(static_cast<int32_t>(rnd() % n), 2 + static_cast<int32_t>(rnd() % 6));
        const int32_t junk = static_cast<int32_t>(rnd() % 4);
        for (int32_t j = 0; j < junk; ++j) {
            const int32_t s = static_cast<int32_t>(rnd() % n);
            const int32_t len = static_cast<int32_t>(rnd() % 9) - 1;
            const int32_t idx = static_cast<int32_t>(rnd() % 9) - 1;
            l.setTie(s, len, idx);
            l.setActive(s, (rnd() & 1) != 0);
        }
        const int32_t m = 1 + static_cast<int32_t>(rnd() % (n - 1));
        NativeShrinkSim raw = simOf(l);
        if (!raw.shrinkStaysInside(m)) ++unsafeBefore;
        repairLaneTies(l.b.data(), n, 1.0, m);
        NativeShrinkSim fixed = simOf(l);
        ++checked;
        if (!fixed.shrinkStaysInside(m)) {
            CHECK(false && "guard left an unsafe shrink");
            break;
        }
    }
    CHECK(checked == 3000);
    CHECK(unsafeBefore > 0);                          // the random lanes do contain cases the guard has to fix
}

void testEndCrossingTies()
{
    // lane of 16, tie head 6 length 4 (steps 6..9), cut to 8: the tie ends at the cut (steps 6, 7)
    Lane l(16);
    l.tie(6, 4);
    CHECK(endCrossingTies(l.b.data(), 16, 1.0, 8) == 1);
    CHECK(l.len(6) == 2 && l.idx(6) == 0);
    CHECK(l.len(7) == 2 && l.idx(7) == 1);
    CHECK(l.active(6));

    // a tie that shrinks to one step becomes a plain note
    Lane one(16);
    one.tie(7, 3);
    CHECK(endCrossingTies(one.b.data(), 16, 1.0, 8) == 1);
    CHECK(one.len(7) == 1 && one.idx(7) == 0);
    CHECK(one.active(7));

    // a sounding step in the way ends the tie in front of it
    Lane obs(16);
    obs.tie(4, 6);                                    // 4..9
    obs.setActive(6, true);                           // a note at 6 inside the run
    obs.setTie(6, 1, 0);
    CHECK(endCrossingTies(obs.b.data(), 16, 1.0, 8) == 1);
    CHECK(obs.len(4) == 2 && obs.idx(4) == 0 && obs.len(5) == 2 && obs.idx(5) == 1);

    // a tie inside the new length, and degenerate arguments, change nothing
    Lane inside(16);
    inside.tie(2, 3);
    Lane keep = inside;
    CHECK(endCrossingTies(inside.b.data(), 16, 1.0, 8) == 0);
    CHECK(inside.b == keep.b);
    CHECK(endCrossingTies(inside.b.data(), 16, 1.0, 16) == 0);
    CHECK(endCrossingTies(inside.b.data(), 16, 1.0, 0) == 0);
    CHECK(endCrossingTies(nullptr, 16, 1.0, 8) == 0);

    // a head whose tail is missing (stock Half Resolution leaves such heads) also ends at the cut
    Lane headOnly(16);
    headOnly.setActive(6, true);
    headOnly.setTie(6, 4, 0);
    CHECK(endCrossingTies(headOnly.b.data(), 16, 1.0, 8) == 1);
    CHECK(headOnly.len(6) == 2 && headOnly.len(7) == 2);
}

void testClearTieOrphans()
{
    // nothing to clear on a plain lane
    Lane plain(16);
    std::vector<uint8_t> clr(16, 0);
    CHECK(clearTieOrphans(plain.b.data(), 16, 1.0, 8, clr.data()));
    for (uint8_t c : clr) CHECK(c == 0);

    // an orphan continuation step at the start of the lane (its head is gone) is cleared when the cut would silence a note
    Lane o(16);
    o.setActive(1, true);                             // a note the native repair would silence
    o.setTie(0, 3, 2);                                // orphan: claims steps -2..0 of a 3-step tie
    std::vector<uint8_t> clr2(16, 0);
    bool ok = clearTieOrphans(o.b.data(), 16, 1.0, 8, clr2.data());
    CHECK(ok);
    // whatever it cleared, it only cleared silent continuation steps
    for (int32_t i = 0; i < 16; ++i) {
        if (clr2[static_cast<size_t>(i)]) CHECK(o.len(i) >= 2 && o.idx(i) != 0 && !o.active(i));
    }

    // degenerate arguments
    CHECK(clearTieOrphans(nullptr, 16, 1.0, 8, clr2.data()));
    CHECK(clearTieOrphans(plain.b.data(), 16, 1.0, 16, clr2.data()));
}

void testPrepareLaneCut()
{
    Lane l(16);
    l.tie(6, 4);
    LaneCutPrep p = prepareLaneCut(l.b.data(), 16, 8, 1.0, false, false);
    CHECK(p.tiesEnded == 1 && p.orphansCleared == 0 && !p.fragmentLeft);
    CHECK(l.len(6) == 2);

    Lane w(16);
    w.tie(6, 4);
    Lane keep = w;
    p = prepareLaneCut(w.b.data(), 16, 8, 1.0, true, false);   // wrapCutTies on: left to the native repair
    CHECK(p.tiesEnded == 0);
    CHECK(w.b == keep.b);
}

void testSanitizeAndFill()
{
    // exact multiple: untouched
    Lane l(4);
    l.tie(2, 4);                                      // wraps round the old end: steps 2, 3, 0, 1
    l.b.resize(static_cast<size_t>(12) * kStepSize, 0);
    for (int32_t i = 4; i < 12; ++i) {
        const int32_t one = 1, zero = 0;
        std::memcpy(l.st(i) + 0x38, &one, 4);
        std::memcpy(l.st(i) + 0x3C, &zero, 4);
    }
    fillGrownStepLane(l.b.data(), 4, 12, 0);
    CHECK(l.len(8) == l.len(0) && l.idx(8) == l.idx(0));
    CHECK(l.len(11) == l.len(3) && l.idx(11) == l.idx(3));

    // not an exact multiple: the orphaned wrap-around tail at step 0 is cleared and the tie cut at the new end is shortened
    Lane g(4);
    g.tie(2, 4);                                      // 2, 3, 0, 1: step 0 holds (4, 2)
    g.b.resize(static_cast<size_t>(6) * kStepSize, 0);
    for (int32_t i = 4; i < 6; ++i) g.setTie(i, 1, 0);
    fillGrownStepLane(g.b.data(), 4, 6, 0);
    CHECK(g.len(0) == 1 && g.idx(0) == 0);           // the old wrap tail at the start is plain now
    CHECK(!g.active(0));

    // sanitize is a no-op for degenerate arguments
    sanitizeSeamTies(nullptr, 4, 8);
    sanitizeSeamTies(g.b.data(), 4, 4);
    sanitizeSeamTies(g.b.data(), 0, 4);

    // alternating direction mirrors odd copies and their tie index
    Lane a(4);
    a.setActive(0, true);
    a.setActive(1, true);
    a.setTie(1, 3, 0);                                // 1, 2, 3
    a.setTie(2, 3, 1);
    a.setTie(3, 3, 2);
    a.b.resize(static_cast<size_t>(8) * kStepSize, 0);
    fillGrownStepLane(a.b.data(), 4, 8, 2);
    CHECK(a.active(4) == a.active(3));                // step 4 = source 3 (mirrored)
    CHECK(a.idx(4) == (a.len(4) - 1) - a.idx(3));
    CHECK(a.len(4) == a.len(3));

    // entry lanes (0x10 bytes): plain cyclic copy, mirrored on odd copies when alternating
    uint8_t e[8 * 0x10] = {};
    for (int i = 0; i < 4; ++i) e[i * 0x10] = static_cast<uint8_t>(i + 1);
    fillGrownEntryLane(e, 4, 8, 0);
    CHECK(e[4 * 0x10] == 1 && e[7 * 0x10] == 4);
    uint8_t m[8 * 0x10] = {};
    for (int i = 0; i < 4; ++i) m[i * 0x10] = static_cast<uint8_t>(i + 1);
    fillGrownEntryLane(m, 4, 8, 2);
    CHECK(m[4 * 0x10] == 4 && m[7 * 0x10] == 1);
}

PatternShape simplePattern(int32_t steps, int32_t laneCount, std::vector<Lane>& lanes)
{
    PatternShape s;
    s.steps = steps;
    s.res = 0;
    lanes.assign(static_cast<size_t>(laneCount), Lane(steps));
    for (auto& l : lanes) {
        LaneShape ls;
        ls.steps = l.b.data();
        ls.curL = steps;
        ls.res = 0;
        ls.dir = 0;
        s.lanes.push_back(ls);
    }
    return s;
}

void testPlanGrowAndCut()
{
    std::vector<Lane> lanes;
    PatternShape p = simplePattern(16, 3, lanes);

    // 1.25 bars (2400 PPQ at 120 PPQ per step): 16 -> 20, every lane follows
    PatternPlan g = planPattern(p, 0, 2400.0, 2048, fakeResToPPQ);
    CHECK(g.result == PlanResult::Built && g.kind == PlanKind::Grow);
    CHECK(g.info.oldSteps == 16 && g.info.newSteps == 20 && !g.info.truncated);
    CHECK(g.info.stepDur == 120.0 && g.info.changeFrom == 20 * 120.0);
    CHECK(g.laneTarget.size() == 3 && g.laneTarget[0] == 20 && g.laneTarget[2] == 20);
    CHECK(g.warnings.empty());
    CHECK(planChangesSound(g.result, g.info));         // 20 is not a multiple of 16

    // 2 bars: 32 steps, a whole number of the old length: nothing sounds different for the others
    g = planPattern(p, 0, 3840.0, 2048, fakeResToPPQ);
    CHECK(g.result == PlanResult::Built && g.info.newSteps == 32);
    CHECK(!planChangesSound(g.result, g.info));

    // half a bar: 16 -> 8, a cut
    PatternPlan c = planPattern(p, 0, 960.0, 2048, fakeResToPPQ);
    CHECK(c.result == PlanResult::Built && c.kind == PlanKind::Cut && c.info.truncated);
    CHECK(c.info.oldSteps == 16 && c.info.newSteps == 8 && c.info.changeFrom == 960.0);
    CHECK(c.laneTarget.size() == 3 && c.laneTarget[0] == 8);
    CHECK(planChangesSound(c.result, c.info));

    // the same length: no change; no steps: skipped; hard cap
    CHECK(planPattern(p, 0, 1920.0, 2048, fakeResToPPQ).result == PlanResult::NoChange);
    PatternShape empty;
    CHECK(planPattern(empty, 0, 1920.0, 2048, fakeResToPPQ).result == PlanResult::Skipped);
    CHECK(planPattern(p, 0, 1e9, 2048, fakeResToPPQ).result == PlanResult::Built);
    PatternPlan huge = planPattern(p, 0, 1e9, 2048, fakeResToPPQ);
    CHECK(huge.info.newSteps <= 2048);

    // already at the cap: skipped with a warning
    PatternPlan atCap = planPattern(p, 7, 3840.0, 16, fakeResToPPQ);
    CHECK(atCap.result == PlanResult::Skipped && atCap.warnings.size() == 1);
    CHECK(atCap.warnings[0] == "follows-event skipped pattern 7: already at maxPatternSteps=16");

    // the cap clamps the growth (multiples of the lane unit only)
    PatternPlan clamped = planPattern(p, 0, 3840.0, 24, fakeResToPPQ);
    CHECK(clamped.result == PlanResult::Built && clamped.info.newSteps <= 24);

    // a lane with another resolution keeps its own loop
    std::vector<Lane> l2;
    PatternShape poly = simplePattern(16, 2, l2);
    poly.lanes[1].res = 1;                            // 1/8 resolution, 16 steps: its own loop
    PatternPlan pg = planPattern(poly, 0, 2400.0, 2048, fakeResToPPQ);
    CHECK(pg.result == PlanResult::Built && pg.laneTarget[0] == 20 && pg.laneTarget[1] == 0);

    // backward direction: grow to a multiple of the old length only
    std::vector<Lane> l3;
    PatternShape back = simplePattern(16, 1, l3);
    back.lanes[0].dir = 1;
    PatternPlan bg = planPattern(back, 0, 2400.0, 2048, fakeResToPPQ);
    CHECK(bg.result == PlanResult::Built && bg.info.newSteps == 32 && bg.laneTarget[0] == 32);

    // swing on a lane whose length does not keep the phase: the lane keeps its own length (and warns)
    std::vector<Lane> l4;
    PatternShape sw = simplePattern(15, 1, l4);
    sw.lanes[0].swing = 0.3;
    PatternPlan sg = planPattern(sw, 2, 2400.0, 2048, fakeResToPPQ);
    CHECK(sg.result == PlanResult::Built && sg.laneTarget[0] == 0 && sg.warnings.size() == 1);

    // a swung Fit lane blocks the whole growth
    std::vector<Lane> l5;
    PatternShape fit = simplePattern(15, 1, l5);
    fit.lanes[0].res = 0x12;
    fit.lanes[0].swing = 0.3;
    PatternPlan fg = planPattern(fit, 3, 2400.0, 2048, fakeResToPPQ);
    CHECK(fg.result == PlanResult::Skipped && fg.warnings.size() == 1);

    // global lanes follow the pattern; pattern swing that does not keep its phase skips the growth
    std::vector<Lane> l6;
    PatternShape gl = simplePattern(16, 1, l6);
    gl.autoLen = { 16, 16 };
    gl.autoBound = { 0, -1 };
    gl.ccLen = { 16, 8 };
    PatternPlan gp = planPattern(gl, 0, 2400.0, 2048, fakeResToPPQ);
    CHECK(gp.result == PlanResult::Built);
    CHECK(gp.autoTarget.size() == 2 && gp.autoTarget[0] == 20 && gp.autoTarget[1] == 20);
    CHECK(gp.ccTarget.size() == 2 && gp.ccTarget[0] == 20 && gp.ccTarget[1] == 0);   // the 8-step CC lane has its own loop
    std::vector<Lane> l7;
    PatternShape gs = simplePattern(15, 1, l7);
    gs.swing = 0.2;
    gs.autoLen = { 15 };
    gs.autoBound = { -1 };
    CHECK(planPattern(gs, 0, 2400.0, 2048, fakeResToPPQ).result == PlanResult::Skipped);

    // cut: global lanes shrink with the pattern, bound ones with their lane
    PatternShape cp = gl;
    cp.lanes[0].steps = l6[0].b.data();
    PatternPlan cg = planPattern(cp, 0, 960.0, 2048, fakeResToPPQ);
    CHECK(cg.result == PlanResult::Built && cg.kind == PlanKind::Cut);
    CHECK(cg.autoTarget[0] == 8 && cg.autoTarget[1] == 8);
    CHECK(cg.ccTarget[0] == 8 && cg.ccTarget[1] == 0);                              // 8 is not above 8

    // a Fit lane that cannot be cut exactly skips the whole cut
    std::vector<Lane> l8;
    PatternShape fc = simplePattern(16, 2, l8);
    fc.lanes[1].res = 0x12;
    fc.lanes[1].curL = 15;
    PatternPlan fcp = planPattern(fc, 4, 960.0, 2048, fakeResToPPQ);                // 15 * 8 / 16 is not whole
    CHECK(fcp.result == PlanResult::Skipped && fcp.warnings.size() == 1);

    // a tie that would cross the new end extends the growth past it (the copies' ties stay whole)
    std::vector<Lane> l9;
    PatternShape tie = simplePattern(16, 1, l9);
    l9[0].tie(14, 4);                                 // wraps over the loop end
    tie.lanes[0].steps = l9[0].b.data();
    PatternPlan tp = planPattern(tie, 0, 1920.0 + 3 * 120.0, 2048, fakeResToPPQ);   // 19 steps: the copy ends inside a tie
    CHECK(tp.result == PlanResult::Built && tp.info.newSteps >= 19);

    // the default plan of a failed result carries no targets
    CHECK(planPattern(empty, 0, 100.0, 2048, fakeResToPPQ).laneTarget.empty());
}

void testDragDecisions()
{
    double lens[] = { 1000.0, 2000.0, 3000.0 };
    std::vector<double> v(lens, lens + 3);
    std::vector<size_t> idx;
    CHECK(countAffectedEvents(v, 1500.0, &idx) == 2);
    CHECK(idx.size() == 2 && idx[0] == 1 && idx[1] == 2);
    CHECK(countAffectedEvents(v, 3000.0, nullptr) == 0);
    CHECK(countAffectedEvents(v, 3000.0 - 1e-7, nullptr) == 0);   // within the tolerance: not past it

    bool dup = true;
    CHECK(decideUnrollMode(true, false, false, false, &dup) && !dup);   // Alt: overwrite
    CHECK(decideUnrollMode(true, true, false, false, &dup) && dup);     // Shift+Alt: duplicate
    CHECK(decideUnrollMode(true, false, false, true, &dup) && dup);     // swapped
    CHECK(decideUnrollMode(true, true, false, true, &dup) && !dup);
    CHECK(!decideUnrollMode(false, true, false, false, &dup));          // no Alt
    CHECK(!decideUnrollMode(true, false, true, false, &dup));           // Ctrl leaves the resize alone

    CHECK(isRightEdgeFlags(4));
    CHECK(!isRightEdgeFlags(5));
    CHECK(!isRightEdgeFlags(1));
    CHECK(!isRightEdgeFlags(0));
    CHECK(sizeCommandMayUnroll(0x04));
    CHECK(!sizeCommandMayUnroll(0x06));                                 // start changed too
    CHECK(!sizeCommandMayUnroll(0x02));
    CHECK(!sizeCommandMayUnroll(0x00));
    CHECK(lengthChanged(1920.0, 2400.0));
    CHECK(!lengthChanged(1920.0, 1920.0 + 5e-7));

    CHECK(inPlaceShouldRun(false, false, false));                       // released in place
    CHECK(!inPlaceShouldRun(true, true, true));                         // a normal resize recorded it already
    CHECK(inPlaceShouldRun(true, false, true));                         // dragged back to the old length
    CHECK(!inPlaceShouldRun(true, false, false));

    CHECK(dragPreviewApplicable(true, false, 1, 20));
    CHECK(!dragPreviewApplicable(false, false, 1, 20));
    CHECK(dragPreviewApplicable(false, true, 1, 20));
    CHECK(!dragPreviewApplicable(true, true, 21, 20));
}

std::u16string tip(const DragImpact& d, bool zh)
{
    char16_t buf[96];
    int n = buildTipLine(d, zh, buf);
    return std::u16string(buf, buf + n);
}

void testTipLine()
{
    DragImpact o;
    CHECK(tip(o, false).empty());                    // default: nothing to say
    o.changes = true;
    CHECK(tip(o, false).empty());                    // changes but no others
    o.others = 1;
    CHECK(tip(o, false) == u"Also changes 1 other event");
    o.others = 12;
    CHECK(tip(o, false) == u"Also changes 12 other events");
    CHECK(tip(o, true) == u"另外 12 个事件也会变");
    o.changes = false;
    CHECK(tip(o, false).empty());
    DragImpact d;
    d.duplicate = true;
    CHECK(tip(d, false).empty());
    d.others = 2;
    CHECK(tip(d, false) == u"New pattern copy, others unchanged");
    CHECK(tip(d, true) == u"复制出新 Pattern，其他事件不变");
    o.changes = true; o.others = -3;
    CHECK(tip(o, false).empty());
}

// A tree the way MSVC lays it out: a head node (the nil sentinel) whose left / right are the smallest / largest and whose
// parent is the root. Built as a right-leaning chain, which is enough for the walks the hooks do.
struct FakeSel {
    std::vector<RbNode> nodes; // [0] head, then the chain
    RbTree tree{};
    explicit FakeSel(const std::vector<std::pair<int32_t, std::pair<uint64_t, uint64_t>>>& entries)
    {
        nodes.resize(entries.size() + 1);
        RbNode* head = &nodes[0];
        std::memset(head, 0, sizeof *head);
        head->isNil = 1; head->color = 1;
        head->left = head->right = head->parent = head;
        for (size_t i = 0; i < entries.size(); ++i) {
            RbNode* n = &nodes[i + 1];
            std::memset(n, 0, sizeof *n);
            n->key = entries[i].first;
            n->bits[0] = entries[i].second.first;
            n->bits[1] = entries[i].second.second;
            n->left = head;
            n->right = head;
            n->parent = i == 0 ? head : &nodes[i];
            if (i > 0) nodes[i].right = n;
        }
        if (!entries.empty()) {
            head->parent = &nodes[1];
            head->left = &nodes[1];
            head->right = &nodes.back();
        }
        tree.head = head;
        tree.size = entries.size();
    }
};

void testSelectionStore()
{
    CHECK(encodeKey(3, 0) == 3);
    CHECK(encodeKey(3, 127) == 3);
    CHECK(encodeKey(3, 128) == 3 + 0x10000);
    CHECK(encodeKey(5, 300) == 5 + 2 * 0x10000);
    CHECK(decodeLane(encodeKey(5, 300)) == 5);
    CHECK(decodeChunk(encodeKey(5, 300)) == 2);
    CHECK(decodeLane(encodeKey(0xFFFF, 65535)) == 0xFFFF);
    CHECK(decodeChunk(encodeKey(0xFFFF, 65535)) == 511);

    // lane 2: steps 1 and 66 of chunk 0; lane 2 chunk 1: step 128 + 5; lane 7 chunk 0: step 0 (sorted by key)
    std::vector<std::pair<int32_t, std::pair<uint64_t, uint64_t>>> sorted = {
        { 2, { (1ull << 1), (1ull << 2) } },
        { 7, { 1ull, 0ull } },
        { 2 + 0x10000, { (1ull << 5), 0ull } },
    };
    FakeSel t(sorted);
    CHECK(treeIsStepSelected(&t.tree, 2, 1));
    CHECK(treeIsStepSelected(&t.tree, 2, 66));
    CHECK(!treeIsStepSelected(&t.tree, 2, 2));
    CHECK(treeIsStepSelected(&t.tree, 7, 0));
    CHECK(treeIsStepSelected(&t.tree, 2, 128 + 5));
    CHECK(!treeIsStepSelected(&t.tree, 2, 128 + 6));
    CHECK(!treeIsStepSelected(&t.tree, 3, 1));
    CHECK(!treeIsStepSelected(&t.tree, -1, 1));
    CHECK(!treeIsStepSelected(&t.tree, 0x10000, 1));
    CHECK(!treeIsStepSelected(&t.tree, 2, kMaxSelectionSteps));
    CHECK(!treeIsStepSelected(nullptr, 2, 1));
    RbTree emptyTree{};
    CHECK(!treeIsStepSelected(&emptyTree, 2, 1));

    CHECK(treeHasSelectedInLane(&t.tree, 2));
    CHECK(treeHasSelectedInLane(&t.tree, 7));
    CHECK(!treeHasSelectedInLane(&t.tree, 3));
    CHECK(!treeHasSelectedInLane(&t.tree, -1));
    CHECK(!treeHasSelectedInLane(nullptr, 2));
    // a node with no bit set does not count
    FakeSel z({ { 4, { 0ull, 0ull } } });
    CHECK(!treeHasSelectedInLane(&z.tree, 4));

    // in-order walk through the chain
    int count = 0;
    for (RbNode* n = t.tree.head->left; n != t.tree.head; n = rbNext(n)) ++count;
    CHECK(count == 3);

    CHECK(nudgeDelta(0) == 1);
    CHECK(nudgeDelta(1) == -1);
    CHECK(nudgedStep(15, 1, 16) == 0);
    CHECK(nudgedStep(0, -1, 16) == 15);
    CHECK(nudgedStep(5, 1, 16) == 6);
}

void testPlaybackLoop()
{
    CHECK(loopStartApplicable(16, 1920.0, 100.0, 200.0));
    CHECK(!loopStartApplicable(0, 1920.0, 100.0, 200.0));
    CHECK(!loopStartApplicable(16, 0.0, 100.0, 200.0));
    CHECK(!loopStartApplicable(16, 1920.0, -1.0, 200.0));
    CHECK(!loopStartApplicable(16, 1920.0, 200.0, 200.0));

    LoopPos p = computeLoopStart(16, 1920.0, 0.0, 0);
    CHECK(p.loopIdx == 0 && p.step == 0 && p.dir == 0 && p.loopBase == 0.0);
    p = computeLoopStart(16, 1920.0, 1000.0, 0);        // step 8 + 3 steps of margin back: 5
    CHECK(p.loopIdx == 0 && p.step == 8 - 3);
    p = computeLoopStart(16, 1920.0, 2000.0, 0);        // second loop
    CHECK(p.loopIdx == 1 && p.loopBase == 1920.0 && p.step == 0);
    p = computeLoopStart(16, 1920.0, 2000.0, 2);        // alternating: odd loops run backwards
    CHECK(p.loopIdx == 1 && p.dir == 1);
    p = computeLoopStart(16, 1920.0, 2000.0, 1);
    CHECK(p.dir == 1);

    p = computeLoopStart(16, 1920.0, 1800.0, 2);
    p.step = 15;
    advanceLoopStep(p, 16, 1920.0, 2);
    CHECK(p.loopIdx == 1 && p.step == 0 && p.loopBase == 1920.0 && p.dir == 1);
    advanceLoopStep(p, 16, 1920.0, 2);
    CHECK(p.loopIdx == 1 && p.step == 1);
    LoopPos q;
    q.step = 15; q.dir = 0;
    advanceLoopStep(q, 16, 1920.0, 0);                  // not alternating: direction unchanged
    CHECK(q.loopIdx == 1 && q.dir == 0);

    CHECK(storageIndex(3, 16, 0) == 3);
    CHECK(storageIndex(3, 16, 1) == 12);
    CHECK(tieHeadStep(10, 4, 2, 0) == 8);               // forward: head = step - index
    CHECK(tieHeadStep(10, 4, 1, 1) == 8);               // backward: head = step - (length - 1 - index)

    StepPlayInfo info{};
    info.stepDur = 100.0; info.tieDur = 150.0; info.onsetInLoop = -10.0;
    double actual = -10.0;
    clampNegativeOnset(0, info, actual);
    CHECK(actual == 0.0 && info.onsetInLoop == 0.0 && info.stepDur == 90.0 && info.tieDur == 140.0);
    StepPlayInfo auto1{};
    auto1.stepDur = 100.0;
    actual = -5.0;
    clampNegativeOnset(1, auto1, actual);
    CHECK(actual == 0.0 && auto1.stepDur == 100.0);
    actual = 12.0;
    clampNegativeOnset(0, info, actual);
    CHECK(actual == 12.0);
}

// cubase.json beside mod.json is generated from the touchpoint table (src/cubase/touchpoints.cpp): the two must agree.
// CUBASE_JSON_PATH is set by CMakeLists.txt.
void testCubaseJson()
{
#ifdef CUBASE_JSON_PATH
    const std::string why = currentern::cubase::compareCubaseJson(CUBASE_JSON_PATH);
    if (!why.empty()) std::fprintf(stderr, "%s\n", why.c_str());
    CHECK(why.empty());
#else
    std::fprintf(stderr, "CUBASE_JSON_PATH is not defined: build the self-test through CMakeLists.txt\n");
    CHECK(false);
#endif
}

} // namespace

int main()
{
    testLimits();
    testSwingLcm();
    testNativeShrinkSim();
    testRepairLaneTies();
    testGuardKeepsShrinkInside();
    testEndCrossingTies();
    testClearTieOrphans();
    testPrepareLaneCut();
    testSanitizeAndFill();
    testPlanGrowAndCut();
    testDragDecisions();
    testTipLine();
    testSelectionStore();
    testPlaybackLoop();
    testCubaseJson();

    std::printf("currentern-selftest: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
