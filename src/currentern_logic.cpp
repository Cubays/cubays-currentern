#include "currentern_logic.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <numeric>

namespace currentern {

namespace {

namespace Step  = cubase::off::Step;       // the step buffer layout (cubase/pattern_data.h)
namespace Entry = cubase::off::LaneEntry;

inline int32_t& tieLen(uint8_t* steps, int32_t i) { return *reinterpret_cast<int32_t*>(steps + static_cast<size_t>(i) * kStepSize + Step::tieLength); }
inline int32_t& tieIdx(uint8_t* steps, int32_t i) { return *reinterpret_cast<int32_t*>(steps + static_cast<size_t>(i) * kStepSize + Step::tieIndex); }

void warnf(PatternPlan& plan, const char* fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    plan.warnings.emplace_back(buf);
}

} // namespace

// --- Settings and step-count limits -----------------------------------------------------------------------------------

int32_t clampMaxSteps(int32_t v)
{
    if (v < kMinCapSteps)  return kMinCapSteps;
    if (v > kHardMaxSteps) return kHardMaxSteps;
    return v;
}

bool stepCountInHardRange(int32_t n)
{
    return !(n < 1 || n > kHardMaxSteps);
}

int32_t effectiveStepLimit(int32_t cur, int32_t cap)
{
    return std::min(kHardMaxSteps, std::max(cur, cap));
}

bool stepCountAllowed(int32_t n, int32_t cur, int32_t cap)
{
    return !(n < 1 || n > effectiveStepLimit(cur, cap));
}

// --- Swing, lcm, tolerance --------------------------------------------------------------------------------------------

int64_t safeLcm(int64_t a, int64_t b, int64_t limit)
{
    if (a <= 0 || b <= 0) return limit + 1;
    int64_t g = std::gcd(a, b);
    int64_t q = a / g;
    if (q > (limit + 1) / b) return limit + 1;
    return q * b;
}

// Native swing (0x34F7850 lanes, 0x34F76C0 / 0x34F6D00 global lanes) is decided by the loop-local step position:
// odd positions, or position % 3 == 2 for triplet resolutions 6..11 (Fit-to-Pattern-Length lanes always use odd
// positions). Copies placed at a multiple of the old length keep their swing only if that length is a multiple of
// the period (2, or 3 for triplets); otherwise every copy would get the opposite swing.
bool swingKeepsPhase(int32_t length, int32_t res, bool fitLane)
{
    bool triplet = !fitLane && res >= 6 && res <= 11;
    return triplet ? (length % 3 == 0) : (length % 2 == 0);
}

bool nearlyEqual(double a, double b)
{
    return std::fabs(a - b) <= 1e-9 * std::max(std::fabs(a), std::fabs(b));
}

// --- Tie logic ----------------------------------------------------------------------------------------------------------
//
// Step (0x50 bytes): +0x00 active, +0x38 tieLength, +0x3C tieIndex. A tie of N steps (N >= 2) is the run of steps
// head, head+1 ... head+N-1 (mod the lane length) where step k holds (N, k). An untied step holds (1, 0).
//
// Why the guard exists: native tie writing (0x34FA7C0) stores at most 127: a tie of N >= 128 steps is written on all N steps
// with tieLength 127 and tieIndex min(k, 127), so every step from the 128th on holds (127, 127), an index that no tie of
// at most 127 steps has. Stock Cubase never gets there (128 steps per lane), but with the step cap lifted,
// Pattern::resizeLaneRepairTies (0x34F96E0) writes such a tie when it grows a lane that has a tie across the loop end
// past 128 steps (the tie is extended to the new end). Shortening a lane that holds one makes the same function
// compute a negative step index (lastStep - tieIndex, wrapped once) and write a step 0x50 bytes before the lane buffer:
// heap corruption.
//
// What the guard leaves alone: every tie that is merely incomplete (a head whose run is not all there, a continuation
// whose head is gone, stock Half Resolution leftovers such as (1,1) or (2,2): states stock Cubase writes itself) keeps
// its steps, notes and lengths, because playback (0x34FB420, and the reverse / ping-pong directions) reads them as they
// are, and a step with tieLength < 2 is audible whatever its tieIndex. Only data native code can never have written is
// made plain at any resize: an index of 127 or more (the saturated steps), one beyond its length, a negative index or
// length, a tie longer than 127 steps or than its lane.
//
// An incomplete tie is touched only when the native shrink would otherwise index outside the lane. That is decided
// by simulating the native shrink (0x34F96E0: its step 0 branch into 0x34F9E60, the cut, then 0x34F9E60 / 0x34FAA20 at the
// new last step, with 0x34FA7C0 and 0x34F71F0 underneath) on a copy of the lane's (active, tieLength, tieIndex) fields
// and looking at every index it computes (NativeShrinkSim, which follows Cubase's own behaviour). The simulation was
// compared offline with Cubase's own shrink on random and hand-made lanes, once raw and once after this guard: both agree
// on every out-of-range access, and with the guard Cubase's own shrink never faults (0.7 million random lanes); the
// selftest checks the simulation's own rules, the live probe only the resulting lane data. If the simulation says the shrink would leave the
// lane, the incomplete ties are made plain, then they are put back one at a time (greedy, in lane order, the first 256
// of them; not necessarily the largest set that is safe) while the simulation stays inside the lane; if even the plain lane
// is not safe every tie of the lane is made plain. A lane the simulation accepts is never changed beyond the impossible
// data above, and the guard logs when it had to go further.

void writePlainStep(uint8_t* st, double defValue)
{
    const double half = 0.5, one = 1.0;
    const int64_t zero = 0;
    st[Step::active] = 0;
    std::memcpy(st + Step::value, &defValue, 8);
    std::memcpy(st + Step::velVar, &half, 8);
    std::memcpy(st + Step::offset, &zero, 8);
    std::memcpy(st + Step::probability, &one, 8);
    *reinterpret_cast<int32_t*>(st + Step::repeats) = 1;
    std::memcpy(st + Step::gate, &one, 8);
    *reinterpret_cast<int32_t*>(st + Step::tieLength) = 1;
    *reinterpret_cast<int32_t*>(st + Step::tieIndex) = 0;
}

bool NativeShrinkSim::shrinkStaysInside(int32_t m)
{
    oob = false;
    const int32_t n = static_cast<int32_t>(L.size());
    if (m <= 0 || m >= n) return true;
    if (L[0].i > 0) {
        int32_t h = -L[0].i;
        if (h < 0) h += n;
        if (m <= h) f3250(h, 1, h, 1);
    }
    if (oob) return false;
    L.resize(static_cast<size_t>(m));
    const int32_t last = m - 1;
    if (L[static_cast<size_t>(last)].l < 2) f3250(last, 1, last, 1);
    else f3e10(last);
    return !oob;
}

bool NativeShrinkSim::bad(int64_t j)
{
    if (j < 0 || j >= static_cast<int64_t>(L.size())) oob = true;
    return oob;
}

// 0x34FA7C0(start, length, src): writes a tie of `length` steps from start, copying src's note
void NativeShrinkSim::f3bb0(int32_t start, int32_t length, int32_t src)
{
    if (length <= 0) return;
    const int32_t n = static_cast<int32_t>(L.size());
    if (bad(src)) return;
    if (length > 100000) { oob = true; return; }
    const uint8_t a = L[static_cast<size_t>(src)].a;
    for (int32_t k = 0; k < length; ++k) {
        const int32_t j = cmod(k + start, n);
        if (bad(j)) return;
        SimStep& s = L[static_cast<size_t>(j)];
        if (j != src) s.a = a;
        if (length < 128) { s.l = length; s.i = std::max(0, std::min(k, 127)); }
        else              { s.l = 127;    s.i = std::min(k, 127); }
    }
}

// 0x34F71F0: the last step of the tie that step p belongs to
int32_t NativeShrinkSim::f05e0(int32_t p)
{
    if (bad(p)) return 0;
    const int32_t idx = L[static_cast<size_t>(p)].i, ln = L[static_cast<size_t>(p)].l;
    if (idx == 0) return p - 1 + ln;
    const int32_t q = p - idx;
    if (q < 0) return static_cast<int32_t>(L.size()) - 1 + q + ln;
    return ln - 1 + q;
}

void NativeShrinkSim::plain(int32_t j)
{
    if (bad(j)) return;
    L[static_cast<size_t>(j)] = SimStep{ 0, 1, 0 };
}

// 0x34F9E60(p2, p3, p4, mode). Only valid for p2 == p4, which is how every call of the shrink path makes it (step 0 branch:
// (h, 1, h, 1); the new last step: (last, 1, last, 1)): the port reads the old length at p4 and writes the tie at p2 with
// the same index.
void NativeShrinkSim::f3250(int32_t p2, int32_t p3, int32_t p4, int32_t mode)
{
    const int32_t n = static_cast<int32_t>(L.size());
    const int32_t newL = p3 < n ? p3 : n;
    if (bad(p4)) return;
    const int32_t oldLen = L[static_cast<size_t>(p4)].l;
    f3bb0(p2, newL, p2);
    if (oob) return;
    if (newL == n) return;
    if (oldLen > newL && mode == 1) {
        const int32_t i13 = cmod(f05e0(p2), n);
        if (oob) return;
        for (int32_t k = 0; k < oldLen - newL && !oob; ++k) plain(cmod(i13 + 1 + k, n));
        if (oob) return;
    }
    const int32_t s = cmod(p2 + newL, n);
    if (bad(s)) return;
    if (L[static_cast<size_t>(s)].i > 0) {
        const int32_t cnt = L[static_cast<size_t>(s)].l - L[static_cast<size_t>(s)].i;
        for (int32_t k = 0; k < cnt && !oob; ++k) plain(cmod(k + s, n));
        if (oob) return;
    }
    const int32_t pre = (p2 != 0 ? p2 : n) - 1;
    if (bad(pre)) return;
    const SimStep& ps = L[static_cast<size_t>(pre)];
    const int32_t rem = ps.l - ps.i - 1;
    if (rem > 0) {
        int32_t hp = pre;
        if (ps.i != 0) {
            hp = pre - ps.i;
            if (hp < 0) hp += n;
        }
        f3bb0(hp, ps.l - rem, hp);
    }
}

// 0x34FAA20(p5): the tie that ends at the new last step
void NativeShrinkSim::f3e10(int32_t p5)
{
    const int32_t m = static_cast<int32_t>(L.size());
    const int32_t i1 = L[static_cast<size_t>(p5)].i;
    int32_t i7 = p5;
    if (i1 != 0) {
        i7 = p5 - i1;
        if (i7 < 0) i7 += m;
    }
    int32_t i9 = -1;
    if (L[0].l > 1 && L[0].i != 0) {
        i9 = -L[0].i;
        if (i9 < 0) i9 += m;
        i9 = cmod(L[0].l - 1 + i9, m);
    }
    if (i9 + 1 < i7) {
        int32_t j = i9 + 1;
        for (;;) {
            i9 = j;
            if (bad(j)) return;
            if (L[static_cast<size_t>(j)].a || L[static_cast<size_t>(j)].l > 1) { i9 -= 1; break; }
            j = i9 + 1;
            if (!(i9 + 1 < i7)) break;
        }
    }
    int32_t ln = p5 + 2 + (i9 - i7);
    if (L[static_cast<size_t>(p5)].l < ln) ln = L[static_cast<size_t>(p5)].l;
    f3bb0(i7, ln, i7);
}

// Makes the lane's tie data safe for the native resize and returns how many steps it changed. Complete ties of at most
// 127 steps (wrapping ones included) and untied steps are never touched; see the top of this section for what else is and
// is not. A step with tieLength < 2 or a head (index 0) that is made plain keeps its note and only loses the tie data; a
// continuation step (tieLength >= 2, index != 0) is not played anyway and becomes a cleared plain step with the values
// the native repair writes into the steps it frees when it cuts a tie short (0x34F9E60). `defValue` is that step's
// default +0x08 value (1.0, or the default velocity of a velocity pattern). `shrinkTo` > 0 and < n: the lane is about to
// be cut to that many steps. `strictOut` (optional) receives whether the guard had to touch incomplete ties for it.
int32_t repairLaneTiesData(uint8_t* steps, int32_t n, double defValue, int32_t shrinkTo, bool* strictOut)
{
    if (strictOut) *strictOut = false;
    std::vector<uint8_t> claimed(static_cast<size_t>(n), 0);
    for (int32_t h = 0; h < n; ++h) {
        int32_t len = tieLen(steps, h);
        if (tieIdx(steps, h) != 0 || len < 2 || len > kMaxTieSteps || len > n) continue;
        bool run = true;
        for (int32_t k = 0; k < len && run; ++k) {
            int32_t s = (h + k) % n;
            run = tieLen(steps, s) == len && tieIdx(steps, s) == k;
        }
        if (!run) continue;
        for (int32_t k = 0; k < len; ++k) claimed[static_cast<size_t>((h + k) % n)] = 1;
    }

    auto impossible = [&](int32_t len, int32_t idx) {
        return idx < 0 || idx >= kMaxTieSteps || idx > len || len < 0 || len > kMaxTieSteps || len > n;
    };
    // the plain form of one step (what the native repair leaves where it frees a tie)
    auto makePlain = [&](int32_t s) {
        const int32_t len = tieLen(steps, s), idx = tieIdx(steps, s);
        if (len >= 2 && idx != 0) {
            writePlainStep(steps + static_cast<size_t>(s) * kStepSize, defValue);
        } else {
            tieLen(steps, s) = 1;
            tieIdx(steps, s) = 0;
        }
    };

    int32_t changed = 0;
    for (int32_t s = 0; s < n; ++s) {
        if (claimed[static_cast<size_t>(s)]) continue;
        const int32_t len = tieLen(steps, s), idx = tieIdx(steps, s);
        if (len < 2 && idx == 0) continue; // plain (a length of 0 or 1 both mean untied)
        if (!impossible(len, idx)) continue; // an incomplete tie native code wrote itself: keep it as it is
        makePlain(s);
        ++changed;
    }
    if (!(shrinkTo > 0 && shrinkTo < n)) return changed;

    // Would the native shrink to shrinkTo steps stay inside the lane with what is left?
    NativeShrinkSim sim;
    auto load = [&]() {
        sim.L.resize(static_cast<size_t>(n));
        for (int32_t s = 0; s < n; ++s) {
            const uint8_t* st = steps + static_cast<size_t>(s) * kStepSize;
            sim.L[static_cast<size_t>(s)] = SimStep{ st[0], tieLen(steps, s), tieIdx(steps, s) };
        }
    };
    load();
    if (sim.shrinkStaysInside(shrinkTo)) return changed;
    if (strictOut) *strictOut = true;

    // Not safe. Level 1: the incomplete ties (unclaimed steps that still carry tie data) are made plain, then put back one
    // at a time as long as the shrink stays inside the lane.
    std::vector<int32_t> cand;
    std::vector<uint8_t> saved;
    for (int32_t s = 0; s < n; ++s) {
        if (claimed[static_cast<size_t>(s)]) continue;
        if (tieLen(steps, s) < 2 && tieIdx(steps, s) == 0) continue;
        cand.push_back(s);
    }
    saved.resize(cand.size() * kStepSize);
    for (size_t c = 0; c < cand.size(); ++c) {
        std::memcpy(&saved[c * kStepSize], steps + static_cast<size_t>(cand[c]) * kStepSize, kStepSize);
        makePlain(cand[c]);
    }
    load();
    if (sim.shrinkStaysInside(shrinkTo)) {
        constexpr size_t kMaxRestore = 256;
        for (size_t c = 0; c < cand.size() && c < kMaxRestore; ++c) {
            uint8_t* st = steps + static_cast<size_t>(cand[c]) * kStepSize;
            uint8_t now[kStepSize];
            std::memcpy(now, st, kStepSize);
            std::memcpy(st, &saved[c * kStepSize], kStepSize);
            load();
            if (!sim.shrinkStaysInside(shrinkTo)) std::memcpy(st, now, kStepSize);
        }
        int32_t diff = 0;
        for (size_t c = 0; c < cand.size(); ++c) {
            if (std::memcmp(steps + static_cast<size_t>(cand[c]) * kStepSize, &saved[c * kStepSize], kStepSize) != 0) ++diff;
        }
        return changed + diff;
    }

    // Level 2: no tie of the lane is left (complete ones included); steps that sound keep their notes.
    for (int32_t s = 0; s < n; ++s) {
        if (tieLen(steps, s) < 2 && tieIdx(steps, s) == 0) continue;
        makePlain(s);
        ++changed;
    }
    return changed + static_cast<int32_t>(cand.size());
}

int32_t repairLaneTies(uint8_t* steps, int32_t n, double defValue, int32_t shrinkTo)
{
    if (!steps || n <= 0) return 0;
    return repairLaneTiesData(steps, n, defValue, shrinkTo, nullptr);
}

// The Alt cut to nl steps that follows runs the guard and then the native repair (0x34F96E0), which also repairs incomplete tie
// fragments left in [0, nl): an orphan continuation step at the start of the lane (or near the new end) makes it silence the
// steps it believes still belong to that tie, notes inside the event length included, and a silent continuation step near the
// new end makes it turn the sounding single step it claims into the head of a longer tie. That is stock Cubase; the setting
// "clearOrphanTies" (default on; off leaves it to Cubase) is what asks for more. Predict it on a copy (the guard, then NativeShrinkSim, as the hook will
// run them) and set in `clr` (n bytes, zero on entry) the steps that remove the cause: continuation steps (tieLength >= 2,
// tieIndex != 0, never played) whose nominal head lies in [nl, n) (the cut region), then, if that is not enough, every such
// step in [0, nl) except the tails of complete ties with their head in [0, nl). Silent steps only, so no sound changes by clearing them (clearing one resets its +0x18 field to 0, which can
// shift the length of the note before it slightly). true: the prediction keeps every sounding step of [0, nl) sounding, a
// single step single and a tie head whose run lies inside nl at its length. Called on the lane after endCrossingTies (setting
// "wrapCutTies" off): no tie head crosses the cut then (a head that is not covered by its length check is one that is longer than
// 127 steps, which the guard makes plain). With "wrapCutTies" on it is called on the lane as it is: a head whose run reaches past nl
// is left to the native repair, which wraps it as in stock Cubase (and may shorten it at a leftover it meets at the start of the
// lane); only the sounding steps and the lengths of ties inside nl are guaranteed. false: some change remains (clr is extended as
// far as it goes).
bool clearTieOrphans(const uint8_t* steps, int32_t n, double defValue, int32_t nl, uint8_t* clr)
{
    if (!steps || !clr || n <= 0 || nl <= 0 || nl >= n) return true;
    std::vector<uint8_t> work(steps, steps + static_cast<size_t>(n) * kStepSize);
    const auto plainStep = [&](int32_t s) { // only the fields the prediction reads
        work[static_cast<size_t>(s) * kStepSize] = 0;
        tieLen(work.data(), s) = 1;
        tieIdx(work.data(), s) = 0;
    };
    const auto sounds = [](uint8_t a, int32_t len, int32_t idx) { return a != 0 && (len < 2 || idx == 0); };
    for (int32_t s = 0; s < n; ++s) {
        if (clr[s]) plainStep(s);
    }
    const auto changes = [&]() {
        std::vector<uint8_t> c(work);
        repairLaneTiesData(c.data(), n, defValue, nl, nullptr);
        NativeShrinkSim sim;
        sim.L.resize(static_cast<size_t>(n));
        for (int32_t s = 0; s < n; ++s) sim.L[static_cast<size_t>(s)] = SimStep{ c[static_cast<size_t>(s) * kStepSize], tieLen(c.data(), s), tieIdx(c.data(), s) };
        if (!sim.shrinkStaysInside(nl)) return true;
        for (int32_t s = 0; s < nl; ++s) {
            const SimStep& r = sim.L[static_cast<size_t>(s)];
            const uint8_t a0 = work[static_cast<size_t>(s) * kStepSize];
            const int32_t l0 = tieLen(work.data(), s), i0 = tieIdx(work.data(), s);
            if (sounds(a0, l0, i0) != sounds(r.a, r.l, r.i)) return true;
            // The duration of a sounding step: a single step must stay single (the native repair turns it into the head of a
            // longer tie when silent continuation steps elsewhere claim it), a tie head whose run lies inside the event length
            // keeps its length. Not tested: a tie longer than 127 steps (data native code never writes: the guard makes it
            // plain at any resize).
            if (sounds(a0, l0, i0) &&
                (l0 < 2 ? r.l >= 2 : (l0 <= kMaxTieSteps && s + l0 <= nl && (r.l != l0 || r.i != i0)))) return true;
        }
        return false;
    };
    if (!changes()) return true;
    // The steps of complete ties whose head lies in [0, nl) are tails, not leftovers (an Alt cut ends a tie that crosses the cut at
    // the cut, so its tail steps are the last steps of the lane): never cleared.
    std::vector<uint8_t> tail(static_cast<size_t>(n), 0);
    for (int32_t h = 0; h < nl; ++h) {
        const int32_t len = tieLen(work.data(), h);
        if (tieIdx(work.data(), h) != 0 || len < 2 || len > kMaxTieSteps || len > n) continue;
        bool run = true;
        for (int32_t k = 0; k < len && run; ++k) run = tieLen(work.data(), (h + k) % n) == len && tieIdx(work.data(), (h + k) % n) == k;
        if (run) for (int32_t k = 1; k < len; ++k) tail[static_cast<size_t>((h + k) % n)] = 1;
    }
    for (int32_t pass = 0; pass < 2; ++pass) {
        for (int32_t s = 0; s < nl; ++s) {
            if (clr[s] || tail[static_cast<size_t>(s)]) continue;
            const int32_t len = tieLen(work.data(), s), idx = tieIdx(work.data(), s);
            if (len < 2 || idx <= 0) continue;
            if (pass == 0 && (((s - idx) % n + n) % n) < nl) continue; // nominal head inside the event length
            clr[s] = 1;
            plainStep(s);
        }
        if (!changes()) return true;
    }
    return false;
}

// The Alt cut to nl steps (0 < nl < n) ends a tie that crosses the cut at the cut (setting "wrapCutTies" off, the default; on, this is
// not called and the native repair wraps the tie as it does for the step count boxes). Stock Cubase wraps such a tie round to the start
// of the lane (its tail is written over the free steps there, see the step count boxes, which keep doing that); an Alt cut leaves
// the steps in front of the head alone instead. Called on the lane before the guard and the native cut, which then find a tie that
// lies inside the new length and keep it. A crossing tie: a head (tieIndex 0, tieLength 2..127, within the lane) in [0, nl) whose
// run reaches past nl, complete or not (a head whose tail is missing, as left by Half Resolution, rings to the cut too). It
// becomes the tie head .. nl-1 of nl - head steps written as the native tie writer does (0x34FA7C0: every step takes the
// head's active flag), or a plain note when that is one step. If a step that sounds or belongs to another tie lies in the way,
// the tie ends in front of it (stock stops there too). The rest of the old run (its own continuation steps, never sounding) is
// made plain: in [that step, nl) it would let the native repair take it for the head's tail and rewrite the tie from the head
// over the obstacle, round to the start of the lane; the steps of it that wrapped round the old end of the lane (at the start
// of the lane, claiming the head) are no longer part of a tie either. Returns the number of ties changed. Pure data on the lane.
int32_t endCrossingTies(uint8_t* steps, int32_t n, double defValue, int32_t nl)
{
    if (!steps || n <= 0 || nl <= 0 || nl >= n) return 0;
    const std::vector<uint8_t> orig(steps, steps + static_cast<size_t>(n) * kStepSize); // the lane as it was: reads
    const auto oLen = [&](int32_t s) { return *reinterpret_cast<const int32_t*>(orig.data() + static_cast<size_t>(s) * kStepSize + Step::tieLength); };
    const auto oIdx = [&](int32_t s) { return *reinterpret_cast<const int32_t*>(orig.data() + static_cast<size_t>(s) * kStepSize + Step::tieIndex); };
    int32_t changed = 0;
    for (int32_t h = 0; h < nl; ++h) {
        const int32_t len = oLen(h);
        if (oIdx(h) != 0 || len < 2 || len > kMaxTieSteps || len > n || h + len <= nl) continue;
        int32_t e = nl; // the tie runs over [h, e)
        for (int32_t p = h + 1; p < nl; ++p) {
            const bool mine = oLen(p) == len && oIdx(p) == p - h;
            if (!mine && (orig[static_cast<size_t>(p) * kStepSize] != 0 || oLen(p) > 1)) { e = p; break; }
        }
        const int32_t newLen = e - h;
        const uint8_t active = orig[static_cast<size_t>(h) * kStepSize];
        for (int32_t k = 0; k < len; ++k) {
            const int32_t p = (h + k) % n;
            if (k < newLen) {
                if (k > 0) steps[static_cast<size_t>(p) * kStepSize] = active;
                tieLen(steps, p) = newLen < 2 ? 1 : newLen;
                tieIdx(steps, p) = newLen < 2 ? 0 : k;
            } else if ((h + k >= n || h + k < nl) && oLen(p) == len && oIdx(p) == k) {
                writePlainStep(steps + static_cast<size_t>(p) * kStepSize, defValue);
            }
        }
        ++changed;
    }
    return changed;
}

LaneCutPrep prepareLaneCut(uint8_t* steps, int32_t curL, int32_t nl, double defValue, bool wrapTies, bool clearOrphans)
{
    LaneCutPrep r;
    // 1. a tie across the cut ends at the cut (setting wrapCutTies off); on: left to the native repair, which wraps it
    if (!wrapTies) r.tiesEnded = endCrossingTies(steps, curL, defValue, nl);
    // 2. the orphan clear (setting on), planned on the lane as it is now, applied right before the cut
    if (clearOrphans) {
        std::vector<uint8_t> clr(static_cast<size_t>(curL), 0);
        if (!clearTieOrphans(steps, curL, defValue, nl, clr.data())) r.fragmentLeft = true;
        for (int32_t i = 0; i < curL; ++i) {
            if (!clr[static_cast<size_t>(i)]) continue;
            writePlainStep(steps + static_cast<size_t>(i) * kStepSize, defValue);
            ++r.orphansCleared;
        }
    }
    return r;
}

// Sanitize tie metadata after cyclical loop repetition dst[i] = src[i % oldSteps] for i in [oldSteps, newSteps).
// Note: when newSteps is extended past any crossing tie (default unless capped by maxPatternSteps),
// phase 2 is a no-op and every tie in [0, newSteps) retains its original length, gate, and repeats.
void sanitizeSeamTies(uint8_t* stepsBase, int32_t oldSteps, int32_t newSteps)
{
    if (!stepsBase || oldSteps <= 0 || newSteps <= oldSteps) return;

    // When newSteps is an exact multiple of oldSteps, every seam (including final wrap-around
    // from newSteps-1 back to 0) preserves all ties verbatim.
    if (newSteps % oldSteps == 0) return;

    // 1. Orphaned wrap-around tie tail at step 0: originally wrapped from oldSteps-1 -> 0,
    //    now disconnected from the new end. Clear its tail steps to inactive untied so t=0
    //    playback stays identical (non-head tie steps never triggered a note at t=0).
    uint8_t* s0 = stepsBase;
    int32_t t0Len = *reinterpret_cast<int32_t*>(s0 + Step::tieLength);
    int32_t t0Idx = *reinterpret_cast<int32_t*>(s0 + Step::tieIndex);
    if (t0Len >= 2 && t0Idx > 0 && t0Idx < t0Len) {
        int32_t tailCount = std::min(newSteps, t0Len - t0Idx);
        for (int32_t k = 0; k < tailCount; ++k) {
            uint8_t* sk = stepsBase + static_cast<size_t>(k) * kStepSize;
            sk[0] = 0; // inactive
            *reinterpret_cast<int32_t*>(sk + Step::tieLength) = 1; // tieLength = 1 (untied)
            *reinterpret_cast<int32_t*>(sk + Step::tieIndex) = 0; // tieIndex = 0
        }
    }

    // 2. Tie cut short at the new end (only reachable if maxPatternSteps prevented extending past the tie):
    //    shorten it cleanly to end at newSteps - 1 so Cubase tie invariants remain valid.
    uint8_t* sEnd = stepsBase + static_cast<size_t>(newSteps - 1) * kStepSize;
    int32_t teLen = *reinterpret_cast<int32_t*>(sEnd + Step::tieLength);
    int32_t teIdx = *reinterpret_cast<int32_t*>(sEnd + Step::tieIndex);
    if (teLen >= 2 && teIdx >= 0 && teIdx < teLen - 1) {
        int32_t head = (newSteps - 1) - teIdx;
        if (head < 0) head = 0;
        int32_t truncLen = newSteps - head;
        if (truncLen <= 1) {
            uint8_t* sh = stepsBase + static_cast<size_t>(head) * kStepSize;
            *reinterpret_cast<int32_t*>(sh + Step::tieLength) = 1;
            *reinterpret_cast<int32_t*>(sh + Step::tieIndex) = 0;
        } else {
            for (int32_t k = head; k < newSteps; ++k) {
                uint8_t* sk = stepsBase + static_cast<size_t>(k) * kStepSize;
                *reinterpret_cast<int32_t*>(sk + Step::tieLength) = truncLen;
                *reinterpret_cast<int32_t*>(sk + Step::tieIndex) = k - head;
            }
        }
    }
}

void fillGrownStepLane(uint8_t* stepsBase, int32_t curL, int32_t newL, int32_t dir)
{
    for (int32_t i = curL; i < newL; ++i) {
        int32_t rep = i / curL;
        int32_t pos = i % curL;
        bool reverseCopy = (dir == 2 && (rep & 1) != 0);
        int32_t srcIdx = reverseCopy ? (curL - 1 - pos) : pos;
        uint8_t* dst = stepsBase + static_cast<size_t>(i) * kStepSize;
        std::memcpy(dst, stepsBase + static_cast<size_t>(srcIdx) * kStepSize, kStepSize);
        if (reverseCopy) {
            int32_t tLen = *reinterpret_cast<int32_t*>(dst + Step::tieLength);
            int32_t tIdx = *reinterpret_cast<int32_t*>(dst + Step::tieIndex);
            if (tLen >= 2 && tIdx >= 0 && tIdx < tLen) {
                *reinterpret_cast<int32_t*>(dst + Step::tieIndex) = (tLen - 1) - tIdx;
            }
        }
    }
    sanitizeSeamTies(stepsBase, curL, newL);
}

void fillGrownEntryLane(uint8_t* elems, int32_t curA, int32_t targetA, int32_t effDir)
{
    for (int32_t i = curA; i < targetA; ++i) {
        int32_t rep = i / curA;
        int32_t pos = i % curA;
        int32_t srcIdx = (effDir == 2 && (rep & 1) != 0) ? (curA - 1 - pos) : pos;
        std::memcpy(elems + static_cast<size_t>(i) * Entry::size,
                    elems + static_cast<size_t>(srcIdx) * Entry::size, Entry::size);
    }
}

// --- Planners ---------------------------------------------------------------------------------------------------------

namespace {

// Plans a copy of the pattern repeated cyclically up to the length of lenPPQ. false when the growth has to be skipped
// (guards below, with their warnings).
bool planGrow(const PatternShape& shape, int32_t patNr, double lenPPQ, int32_t maxCap, StepResToPPQFn resToPPQ, PatternPlan& plan)
{
    const int32_t oldSteps = shape.steps;
    const int32_t stepRes  = shape.res;
    const int32_t patDir   = shape.dir;
    const double  stepDur  = resToPPQ(stepRes);
    if (oldSteps <= 0 || stepDur <= 0.0) return false;
    if (oldSteps >= maxCap) {
        warnf(plan, "follows-event skipped pattern %d: already at maxPatternSteps=%d", patNr, maxCap);
        return false;
    }

    int32_t rawNewSteps = static_cast<int32_t>(std::ceil((lenPPQ - 1e-6) / stepDur));
    if (rawNewSteps <= oldSteps) return false; // already long enough (never shrinks)

    // Inspect all StepLanes first to determine Fit-to-Pattern-Length (stepResolution == 0x12)
    // and play-direction constraints so playback inside the original event length stays exact.
    const int32_t nLanesOrig = static_cast<int32_t>(shape.lanes.size());

    struct LanePlan {
        int32_t curL     = 0;
        int32_t dir      = 0;
        bool    isFit    = false;
        bool    willGrow = false;
    };
    std::vector<LanePlan> plans(static_cast<size_t>(nLanesOrig));

    int64_t stepUnit        = 1;
    int32_t maxAllowedSteps = maxCap;
    bool    hasFitMismatch  = false;
    bool    swingBlocksGrowth = false;

    for (int32_t l = 0; l < nLanesOrig; ++l) {
        const LaneShape& ls = shape.lanes[static_cast<size_t>(l)];
        const int32_t curL = ls.curL;
        const int32_t lRes = ls.res;
        const int32_t lDir = ls.dir;
        const double  lSwing = ls.swing;
        bool isFit   = (lRes == kStepResFitToPatternLength);
        // Native playback (0x34FB050 / 0x34F7E60): a lane loops after curL * stepDur, where stepDur is
        // stepResToPPQ(lane resolution) for a normal lane and patternStepDur * patternSteps / curL for a Fit lane.
        // A Fit lane therefore always follows the pattern (it has to scale with it to keep its stepDur). A normal
        // lane follows the pattern only if its loop equals the pattern loop, i.e. same step count AND same step
        // duration. One with another resolution has its own loop (polymeter) that does not depend on the
        // pattern's step count, so it is left alone and keeps looping exactly as before.
        bool sameLoop = isFit || (curL == oldSteps && nearlyEqual(resToPPQ(lRes), stepDur));
        bool willGrow = (curL > 0) && sameLoop;
        if (willGrow && lSwing != 0.0 && !swingKeepsPhase(curL, lRes, isFit)) {
            if (isFit) {
                // stepDur depends on the pattern's step count, so a Fit lane cannot stay behind.
                swingBlocksGrowth = true;
                warnf(plan,
                      "follows-event skipped pattern %d: Fit lane %d (%d steps) has swing and its length does not keep the swing phase of copies",
                      patNr, l, curL);
            } else {
                willGrow = false;
                warnf(plan,
                      "follows-event pattern %d: lane %d (%d steps) has swing and its length does not keep the swing phase of copies; lane keeps its own length",
                      patNr, l, curL);
            }
        }
        plans[static_cast<size_t>(l)] = { curL, lDir, isFit, willGrow };

        if (!willGrow) continue;
        if (isFit && curL != oldSteps) {
            hasFitMismatch = true;
            int64_t reqUnit = static_cast<int64_t>(oldSteps) / std::gcd(oldSteps, curL);
            stepUnit = safeLcm(stepUnit, reqUnit, maxCap);
            int64_t capForLane = (static_cast<int64_t>(maxCap) * oldSteps) / curL;
            if (capForLane < maxAllowedSteps) maxAllowedSteps = static_cast<int32_t>(capForLane);
        }
        if (lDir == 1 || lDir == 2) {
            // Backward (1) needs newL % curL == 0 so storageIdx(0) = newL - 1 maps to curL - 1;
            // Alternating (2) mirrors odd copies cleanly on exact multiples of oldSteps.
            stepUnit = safeLcm(stepUnit, oldSteps, maxCap);
        }
    }

    // Global AutoLanes (not bound to a StepLane) and CCLanes loop after count * patternStepDur and use the
    // pattern's own direction (+0x68) and swing (+0x70). Native code never has such a lane at another length
    // than the pattern: 0x34F2C80 resizes every one of them with the pattern, and load (0x350BFA0 / 0x34F1D70)
    // recreates them at the stored pattern count. So they must grow with the pattern or the pattern must not
    // grow. They cannot grow exactly while the pattern swing does not keep its phase in copies (odd step count,
    // or not a multiple of 3 at a triplet resolution); with such a lane present the whole growth is skipped,
    // like for a swung Fit lane.
    const double patSwing = shape.swing;
    int32_t nGlobal = 0;
    bool anyGlobalLane = false;
    for (size_t a = 0; a < shape.autoLen.size(); ++a) {
        int32_t bl = a < shape.autoBound.size() ? shape.autoBound[a] : -1;
        if (bl >= 0 && bl < nLanesOrig) continue; // bound lanes follow their StepLane
        if (shape.autoLen[a] == oldSteps) anyGlobalLane = true;
        ++nGlobal;
    }
    for (size_t c = 0; c < shape.ccLen.size(); ++c) {
        if (shape.ccLen[c] == oldSteps) anyGlobalLane = true;
        ++nGlobal;
    }
    if (nGlobal > 0 && patSwing != 0.0 && !swingKeepsPhase(oldSteps, stepRes, false)) {
        warnf(plan,
              "follows-event skipped pattern %d: pattern swing and %d steps do not keep the swing phase of copies, and global AutoLanes/CCLanes cannot stay shorter than the pattern",
              patNr, oldSteps);
        return false;
    }
    if (patDir == 1 || patDir == 2) {
        // Global AutoLanes / CCLanes read Pattern+0x68 (patDir) in PatternPlayback.
        if (anyGlobalLane) stepUnit = safeLcm(stepUnit, oldSteps, maxCap);
    }
    if (swingBlocksGrowth) return false;

    if (stepUnit > maxAllowedSteps) {
        warnf(plan,
              "follows-event skipped pattern %d: Fit-to-Pattern-Length/direction unit (%lld) exceeds allowed cap (%d)",
              patNr, (long long)stepUnit, maxAllowedSteps);
        return false;
    }

    int64_t rounded = ((static_cast<int64_t>(rawNewSteps) + stepUnit - 1) / stepUnit) * stepUnit;
    int32_t newSteps = 0;
    if (rounded > maxAllowedSteps) {
        int64_t bestFit = (static_cast<int64_t>(maxAllowedSteps) / stepUnit) * stepUnit;
        if (bestFit <= oldSteps) {
            warnf(plan,
                  "follows-event skipped pattern %d: cannot scale %d -> %d within maxPatternSteps=%d without stretching Fit-to-Pattern-Length / direction timing (unit=%lld, maxAllowed=%d)",
                  patNr, oldSteps, rawNewSteps, maxCap, (long long)stepUnit, maxAllowedSteps);
            return false;
        }
        newSteps = static_cast<int32_t>(bestFit);
        warnf(plan,
              "follows-event pattern %d: growth to %d steps clamped to %d (maxPatternSteps=%d, unit=%lld); the event is longer than the pattern",
              patNr, static_cast<int32_t>(rounded), newSteps, maxCap, (long long)stepUnit);
    } else {
        newSteps = static_cast<int32_t>(rounded);
    }
    if (newSteps <= oldSteps) return false;

    // Extend newSteps forward (up to maxAllowedSteps) past any copied tie that would otherwise
    // cross the new end step (newL - 1). Cutting a tie short changes its total tieDur, which
    // shifts note-repeat spacing and gate length inside the original event span.
    // Bounded because reaching the next exact multiple of oldSteps leaves zero ties cut on any lane.
    for (int iter = 0; iter <= oldSteps + 1 && newSteps < maxAllowedSteps; ++iter) {
        int64_t nextNeeded = newSteps;
        for (int32_t l = 0; l < nLanesOrig; ++l) {
            const auto& pl = plans[static_cast<size_t>(l)];
            if (!pl.willGrow) continue;
            int32_t newL = static_cast<int32_t>((static_cast<int64_t>(pl.curL) * newSteps) / oldSteps);
            if (newL % pl.curL == 0) continue; // exact multiple: all ties (incl. wrap-around) stay intact
            const uint8_t* srcBase = shape.lanes[static_cast<size_t>(l)].steps;
            if (!srcBase) continue;
            const uint8_t* sEnd = srcBase + static_cast<size_t>((newL - 1) % pl.curL) * kStepSize;
            int32_t teLen = *reinterpret_cast<const int32_t*>(sEnd + Step::tieLength);
            int32_t teIdx = *reinterpret_cast<const int32_t*>(sEnd + Step::tieIndex);
            if (teLen >= 2 && teIdx >= 0 && teIdx < teLen - 1) {
                int32_t remStepsL   = (teLen - 1) - teIdx;
                int64_t minNewL     = static_cast<int64_t>(newL) + remStepsL;
                int64_t minPatSteps = (minNewL * oldSteps + pl.curL - 1) / pl.curL;
                minPatSteps = ((minPatSteps + stepUnit - 1) / stepUnit) * stepUnit;
                if (minPatSteps > nextNeeded) nextNeeded = minPatSteps;
            }
        }
        if (nextNeeded == newSteps) break;
        if (nextNeeded > maxAllowedSteps) {
            int64_t capped = (static_cast<int64_t>(maxAllowedSteps) / stepUnit) * stepUnit;
            if (capped > newSteps) newSteps = static_cast<int32_t>(capped);
            warnf(plan,
                  "follows-event pattern %d: cap %d prevents extending past boundary tie (needed %lld, clamped to %d)",
                  patNr, maxCap, (long long)nextNeeded, newSteps);
            break;
        }
        newSteps = static_cast<int32_t>(nextNeeded);
    }

    // Targets: every StepLane that follows the pattern grows to curL * newSteps / oldSteps.
    plan.laneTarget.assign(static_cast<size_t>(nLanesOrig), 0);
    plan.laneDir.assign(static_cast<size_t>(nLanesOrig), 0);
    for (int32_t l = 0; l < nLanesOrig; ++l) {
        const auto& pl = plans[static_cast<size_t>(l)];
        plan.laneDir[static_cast<size_t>(l)] = pl.dir;
        if (!pl.willGrow) continue;
        int32_t newL = static_cast<int32_t>((static_cast<int64_t>(pl.curL) * newSteps) / oldSteps);
        if (newL <= pl.curL) continue;
        plan.laneTarget[static_cast<size_t>(l)] = newL;
    }
    // AutoLanes: a bound AutoLane uses its bound StepLane's step count & stepDur (0x34FAC60), so it grows
    // iff its bound StepLane grew (and to that StepLane's newL). Global AutoLanes (bound < 0)
    // grow iff curA == oldSteps (a pattern with pattern swing that does not keep its phase and such lanes
    // never gets here, see the skip above).
    plan.patDir = patDir;
    plan.autoTarget.assign(shape.autoLen.size(), 0);
    plan.autoDir.assign(shape.autoLen.size(), patDir);
    for (size_t a = 0; a < shape.autoLen.size(); ++a) {
        const int32_t curA = shape.autoLen[a];
        if (curA <= 0) continue;
        const int32_t boundLane = a < shape.autoBound.size() ? shape.autoBound[a] : -1;
        int32_t targetA = 0;
        int32_t effDir  = patDir;
        if (boundLane >= 0 && boundLane < nLanesOrig) {
            targetA = plan.laneTarget[static_cast<size_t>(boundLane)];
            effDir  = plan.laneDir[static_cast<size_t>(boundLane)];
        } else if (curA == oldSteps) {
            targetA = newSteps;
        }
        plan.autoDir[a] = effDir;
        if (targetA > curA) plan.autoTarget[a] = targetA;
    }
    // Global CCLanes matching oldSteps.
    plan.ccTarget.assign(shape.ccLen.size(), 0);
    for (size_t c = 0; c < shape.ccLen.size(); ++c) {
        if (shape.ccLen[c] == oldSteps && newSteps > shape.ccLen[c]) plan.ccTarget[c] = newSteps;
    }

    plan.kind = PlanKind::Grow;
    plan.info.oldSteps  = oldSteps;
    plan.info.newSteps  = newSteps;
    plan.info.truncated = false;
    plan.info.fitScaled = hasFitMismatch;
    plan.info.stepDur   = stepDur;
    plan.info.changeFrom = newSteps * stepDur;
    return true;
}

// Plans a copy of the pattern cut to exactly newSteps (< current steps). It follows the lane loops, not the
// native PatternEditorModel::setNrOfSteps (0x34F2C80), which cuts every lane whose step count equals the pattern's: here a
// lane with its own resolution keeps its loop, and a Fit-to-Pattern-Length lane is cut proportionally to keep its
// step duration (when that is not exact the whole cut is skipped). Every cut lane then goes through the native tie repair
// (0x34F96E0, behind the tie guard), the same call as the Pattern Editor's step count boxes, nothing is kept past the new
// length (prepareLaneCut and the native cut run in the caller). Bound AutoLanes follow their StepLane, global AutoLanes and CC
// lanes follow the pattern like the native rule.
bool planCut(const PatternShape& shape, int32_t patNr, int32_t newSteps, StepResToPPQFn resToPPQ, PatternPlan& plan)
{
    const int32_t oldSteps = shape.steps;
    const int32_t stepRes  = shape.res;
    const double  stepDur  = resToPPQ(stepRes);
    if (oldSteps <= 0 || newSteps < 1 || newSteps >= oldSteps || stepDur <= 0.0) return false;

    const int32_t nLanes = static_cast<int32_t>(shape.lanes.size());
    plan.laneTarget.assign(static_cast<size_t>(nLanes), 0);
    plan.laneDir.assign(static_cast<size_t>(nLanes), 0);
    bool fitScaled = false;
    for (int32_t l = 0; l < nLanes; ++l) {
        const LaneShape& ls = shape.lanes[static_cast<size_t>(l)];
        const int32_t curL = ls.curL;
        bool isFit   = (ls.res == kStepResFitToPatternLength);
        // Same loop rule as growth: a Fit lane always follows the pattern, a normal lane only with the pattern's
        // step count and step duration; the others (polymeter) keep their own loop and stay untouched.
        bool sameLoop = isFit || (curL == oldSteps && nearlyEqual(resToPPQ(ls.res), stepDur));
        if (curL <= 0 || !sameLoop) continue;

        int64_t prod = static_cast<int64_t>(curL) * newSteps;
        if (prod % oldSteps != 0) {
            warnf(plan,
                  "follows-event skipped pattern %d: Fit lane %d (%d steps) cannot be cut exactly with the pattern (%d -> %d steps)",
                  patNr, l, curL, oldSteps, newSteps);
            return false;
        }
        int32_t nl = static_cast<int32_t>(prod / oldSteps);
        if (nl < 1 || nl >= curL) continue;
        plan.laneTarget[static_cast<size_t>(l)] = nl;
        if (isFit && curL != oldSteps) fitScaled = true;
    }

    // AutoLanes: a bound one follows its StepLane, a global one the pattern. Global CCLanes follow the pattern.
    plan.autoTarget.assign(shape.autoLen.size(), 0);
    plan.autoDir.assign(shape.autoLen.size(), 0);
    for (size_t a = 0; a < shape.autoLen.size(); ++a) {
        const int32_t curA = shape.autoLen[a];
        const int32_t bound = a < shape.autoBound.size() ? shape.autoBound[a] : -1;
        const int32_t target = (bound >= 0 && bound < nLanes) ? plan.laneTarget[static_cast<size_t>(bound)] : newSteps;
        if (target > 0 && curA > target) plan.autoTarget[a] = target;
    }
    plan.ccTarget.assign(shape.ccLen.size(), 0);
    for (size_t c = 0; c < shape.ccLen.size(); ++c) {
        if (shape.ccLen[c] > newSteps) plan.ccTarget[c] = newSteps;
    }

    plan.kind = PlanKind::Cut;
    plan.info.oldSteps   = oldSteps;
    plan.info.newSteps   = newSteps;
    plan.info.truncated  = true;
    plan.info.fitScaled  = fitScaled;
    plan.info.stepDur    = stepDur;
    // From which event length on an event of the pattern sounds different: the new loop is shorter than the old one.
    plan.info.changeFrom = newSteps * stepDur;
    return true;
}

} // namespace

PatternPlan planPattern(const PatternShape& shape, int32_t patNr, double lenPPQ, int32_t maxCap, StepResToPPQFn resToPPQ)
{
    PatternPlan plan;
    const int32_t oldSteps = shape.steps;
    const double  stepDur  = resToPPQ(shape.res);
    if (oldSteps <= 0 || stepDur <= 0.0) return plan; // Skipped

    int64_t want = static_cast<int64_t>(std::ceil((lenPPQ - 1e-6) / stepDur));
    if (want < 1) want = 1;
    if (want > kHardMaxSteps) want = kHardMaxSteps;
    const int32_t newSteps = static_cast<int32_t>(want);

    if (newSteps > oldSteps) {
        plan.result = planGrow(shape, patNr, lenPPQ, maxCap, resToPPQ, plan) ? PlanResult::Built : PlanResult::Skipped;
    } else if (newSteps < oldSteps) {
        plan.result = planCut(shape, patNr, newSteps, resToPPQ, plan) ? PlanResult::Built : PlanResult::Skipped;
    } else {
        plan.result = PlanResult::NoChange;
    }
    if (plan.result != PlanResult::Built) {
        plan.kind = PlanKind::None;
        plan.info = PlanInfo{};
    }
    return plan;
}

bool planChangesSound(PlanResult r, const PlanInfo& info)
{
    return r == PlanResult::Built &&
           (info.truncated || info.oldSteps <= 0 || info.newSteps % info.oldSteps != 0);
}

int32_t countAffectedEvents(const std::vector<double>& lens, double changeFrom, std::vector<size_t>* idx)
{
    int32_t n = 0;
    for (size_t i = 0; i < lens.size(); ++i) {
        if (lens[i] > changeFrom + 1e-6) {
            ++n;
            if (idx) idx->push_back(i);
        }
    }
    return n;
}

// --- Unroll gate ----------------------------------------------------------------------------------------------------------

bool decideUnrollMode(bool alt, bool shift, bool ctrl, bool swap, bool* duplicate)
{
    if (!alt || ctrl) return false;
    if (swap) shift = !shift;
    *duplicate = shift;
    return true;
}

bool isRightEdgeFlags(uint32_t flags)
{
    return (flags & 1) == 0 && (flags & 4) != 0; // the start edge is never unrolled
}

bool sizeCommandMayUnroll(uint16_t flags)
{
    // Only right-edge / end / length changes trigger follows-event; left-edge / start changes do NOT.
    return !((flags & 0x04) == 0 || (flags & 0x02) != 0);
}

bool lengthChanged(double curLen, double savedLen)
{
    return !(std::fabs(curLen - savedLen) <= 1e-6);
}

bool inPlaceShouldRun(bool rectChanged, bool unrolledByAddDone, bool allLengthsBack)
{
    // Rects equal: the original recorded nothing. Rects differ but every length is back where it was (a drag
    // that came back to within a pixel or two of the start, snapped to the same length): the original records a
    // resize with no length change, which the undo action path does not unroll either (unrolledByAddDone).
    bool go = !rectChanged;
    if (rectChanged && !unrolledByAddDone) go = allLengthsBack;
    return go;
}

bool dragPreviewApplicable(bool rectChanged, bool inPlaceOn, int32_t entries, int32_t liveEntries)
{
    // Back at the size it started with: only the in-place trigger would still do something on release.
    if (!rectChanged && !inPlaceOn) return false;
    // The drag keeps only its first entries' lengths up to date while it runs; with more, the lengths are stale.
    if (entries > liveEntries) return false;
    return true;
}

// --- Drag tip text ----------------------------------------------------------------------------------------------------------

namespace {

// Appends the decimal number to dst[at..], returns the new length.
int appendNumber(char16_t* dst, int at, int32_t v)
{
    char16_t digits[12];
    int n = 0;
    if (v < 0) v = 0;
    do { digits[n++] = static_cast<char16_t>(u'0' + v % 10); v /= 10; } while (v > 0 && n < 11);
    while (n > 0) dst[at++] = digits[--n];
    return at;
}

int appendText(char16_t* dst, int at, const char16_t* s)
{
    while (*s) dst[at++] = *s++;
    return at;
}

} // namespace

// The extra line for what the drag would do, or 0 chars when there is nothing to say. Compact on purpose: it sits in
// the cursor text, which has one colour and no icons.
int buildTipLine(const DragImpact& d, bool zh, char16_t* dst)
{
    int n = 0;
    if (d.duplicate) {
        if (d.others <= 0) return 0;
        n = appendText(dst, n, zh ? u"复制出新 Pattern，其他事件不变"
                                  : u"New pattern copy, others unchanged");
    } else {
        if (!d.changes || d.others <= 0) return 0;
        if (zh) {
            n = appendText(dst, n, u"另外 ");
            n = appendNumber(dst, n, d.others);
            n = appendText(dst, n, u" 个事件也会变");
        } else {
            n = appendText(dst, n, u"Also changes ");
            n = appendNumber(dst, n, d.others);
            n = appendText(dst, n, d.others == 1 ? u" other event" : u" other events");
        }
    }
    dst[n] = 0;
    return n;
}

// --- Step selection store ---------------------------------------------------------------------------------------------

RbNode* rbNext(RbNode* n)
{
    if (!n->right->isNil) {
        n = n->right;
        while (!n->left->isNil) n = n->left;
        return n;
    }
    RbNode* p = n->parent;
    while (!p->isNil && n == p->right) {
        n = p;
        p = p->parent;
    }
    return p;
}

bool treeIsStepSelected(const RbTree* sel, int32_t lane, int32_t step)
{
    if (!sel || !sel->head || sel->size == 0 || lane < 0 || lane > 0xFFFF ||
        step < 0 || step >= kMaxSelectionSteps) {
        return false;
    }
    int32_t key = encodeKey(lane, step);
    uint32_t bit = (uint32_t)(step & 0x7F);
    const RbNode* cur = sel->head->parent;
    while (!cur->isNil) {
        if (key < cur->key) {
            cur = cur->left;
        } else if (cur->key < key) {
            cur = cur->right;
        } else {
            return ((cur->bits[bit >> 6] >> (bit & 63u)) & 1ull) != 0;
        }
    }
    return false;
}

bool treeHasSelectedInLane(const RbTree* sel, int32_t lane)
{
    if (!sel || !sel->head || sel->size == 0 || lane < 0 || lane > 0xFFFF) return false;
    RbNode* maxNode = sel->head->right;
    if (!maxNode || maxNode->isNil) return false;
    int32_t maxChunk = decodeChunk(maxNode->key);
    if (maxChunk < 0) return false;

    // Adaptive: probe per-chunk when chunk range is small (fast path: maxChunk == 0 -> 1 lookup),
    // otherwise walk the small tree directly (avoids 128 probes when only 1 high step is selected).
    if ((uint64_t)(maxChunk + 1) <= sel->size) {
        for (int32_t c = 0; c <= maxChunk; ++c) {
            int32_t key = lane + c * 0x10000;
            const RbNode* cur = sel->head->parent;
            while (!cur->isNil) {
                if (key < cur->key) {
                    cur = cur->left;
                } else if (cur->key < key) {
                    cur = cur->right;
                } else {
                    if (cur->bits[0] != 0 || cur->bits[1] != 0) return true;
                    break;
                }
            }
        }
        return false;
    }

    for (RbNode* n = sel->head->left; n != sel->head; n = rbNext(n)) {
        if (decodeLane(n->key) == lane && (n->bits[0] != 0 || n->bits[1] != 0)) {
            return true;
        }
    }
    return false;
}

int32_t nudgeDelta(uint8_t left)
{
    return ((int32_t)((left & 1u) ^ 1u) * 2) - 1; // left==0 -> +1, left==1 -> -1
}

int32_t nudgedStep(int32_t step, int32_t delta, int32_t laneLen)
{
    return (step + delta + laneLen) % laneLen;
}

// --- Pattern playback loop start --------------------------------------------------------------------------------------------

bool loopStartApplicable(int32_t N, double loopLen, double sliceS, double sliceE)
{
    return !(N <= 0 || loopLen <= 0.0 || sliceS < 0.0 || sliceS >= sliceE);
}

LoopPos computeLoopStart(int32_t N, double loopLen, double sliceS, int32_t playDirection)
{
    LoopPos p;
    p.loopIdx  = static_cast<int32_t>(static_cast<uint32_t>(sliceS / loopLen));
    p.dir      = (playDirection == 2) ? (p.loopIdx & 1) : playDirection;
    p.loopBase = static_cast<double>(p.loopIdx) * loopLen;

    // Effective step duration derived directly from loopLen / N so Fit-to-Pattern-Length stays exact.
    const double effStepDur = loopLen / static_cast<double>(N);
    int32_t f  = static_cast<int32_t>(std::floor((sliceS - p.loopBase) / effStepDur));
    // Margin of 3 steps covers max combined swing (+1) + lane/step offsets (+1) + untied step repeats (+1).
    p.step = std::clamp(f - 3, 0, N - 1);
    return p;
}

void advanceLoopStep(LoopPos& p, int32_t N, double loopLen, int32_t playDirection)
{
    ++p.step;
    if (p.step >= N) {
        ++p.loopIdx;
        p.step = 0;
        p.loopBase = static_cast<double>(p.loopIdx) * loopLen;
        if (playDirection == 2) {
            p.dir = p.loopIdx & 1;
        }
    }
}

int32_t storageIndex(int32_t step, int32_t N, int32_t dir)
{
    return (dir == 1) ? (N - 1 - step) : step;
}

int32_t tieHeadStep(int32_t step, int32_t tieLen_, int32_t tieIdx_, int32_t dir)
{
    return (dir == 1) ? (step - (tieLen_ - 1 - tieIdx_)) : (step - tieIdx_);
}

void clampNegativeOnset(int32_t kind, StepPlayInfo& info, double& actual)
{
    if (actual < 0.0) {
        if (kind == 0) {
            info.stepDur += actual;
            info.tieDur  += actual;
            info.onsetInLoop = 0.0;
        }
        actual = 0.0;
    }
}

} // namespace currentern
