#include "currentern.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace currentern {

namespace {

// Step (0x50 bytes): +0x00 active, +0x38 tieLength, +0x3C tieIndex. A tie of N steps (N >= 2) is the run of steps
// head, head+1 ... head+N-1 (mod the lane length) where step k holds (N, k). An untied step holds (1, 0).
//
// Why this exists: native tie writing (0x34F3BB0) stores at most 127: a tie of N >= 128 steps is written on all N steps
// with tieLength 127 and tieIndex min(k, 127), so every step from the 128th on holds (127, 127), an index that no tie of
// at most 127 steps has. Stock Cubase never gets there (128 steps per lane), but with the step cap lifted,
// Pattern::resizeLaneRepairTies (0x34F2AD0) writes such a tie when it grows a lane that has a tie across the loop end
// past 128 steps (the tie is extended to the new end). Shortening a lane that holds one makes the same function
// compute a negative step index (lastStep - tieIndex, wrapped once) and write a step 0x50 bytes before the lane buffer:
// heap corruption.
//
// What the guard leaves alone: every tie that is merely incomplete (a head whose run is not all there, a continuation
// whose head is gone, stock Half Resolution leftovers such as (1,1) or (2,2): states stock Cubase writes itself) keeps
// its steps, notes and lengths, because playback (0x34F4810, and the reverse / ping-pong directions) reads them as they
// are, and a step with tieLength < 2 is audible whatever its tieIndex. Only data native code can never have written is
// made plain at any resize: an index of 127 or more (the saturated steps), one beyond its length, a negative index or
// length, a tie longer than 127 steps or than its lane.
//
// An incomplete tie is touched only when the native shrink would otherwise index outside the lane. That is decided
// by simulating the native shrink (0x34F2AD0: its step 0 branch into 0x34F3250, the cut, then 0x34F3250 / 0x34F3E10 at the
// new last step, with 0x34F3BB0 and 0x34F05E0 underneath) on a copy of the lane's (active, tieLength, tieIndex) fields
// and looking at every index it computes (NativeShrinkSim, which follows Cubase's own behaviour). The simulation was
// compared offline with Cubase's own shrink on random and hand-made lanes, once raw and once after this guard: both agree
// on every out-of-range access, and with the guard Cubase's own shrink never faults (0.7 million random lanes); no test
// inside the mod proves it, and the live probe only checks the resulting lane data. If the simulation says the shrink would leave the
// lane, the incomplete ties are made plain, then they are put back one at a time (greedy, in lane order, the first 256
// of them; not necessarily the largest set that is safe) while the simulation stays inside the lane; if even the plain lane
// is not safe every tie of the lane is made plain. A lane the simulation accepts is never changed beyond the impossible
// data above, and the guard logs when it had to go further.
constexpr size_t  kStepSize    = 0x50;
constexpr int32_t kMaxTieSteps = 127;

inline int32_t& tieLen(uint8_t* steps, int32_t i) { return *reinterpret_cast<int32_t*>(steps + static_cast<size_t>(i) * kStepSize + 0x38); }
inline int32_t& tieIdx(uint8_t* steps, int32_t i) { return *reinterpret_cast<int32_t*>(steps + static_cast<size_t>(i) * kStepSize + 0x3C); }

// A plain, silent step with the values the native tie repair writes into the steps it frees (0x34F3250); `defValue` is its
// default +0x08 value (1.0, or the default velocity of a velocity pattern).
void writePlainStep(uint8_t* steps, int32_t s, double defValue)
{
    uint8_t* st = steps + static_cast<size_t>(s) * kStepSize;
    const double half = 0.5, one = 1.0;
    const int64_t zero = 0;
    st[0] = 0;
    std::memcpy(st + 0x08, &defValue, 8);
    std::memcpy(st + 0x10, &half, 8);
    std::memcpy(st + 0x18, &zero, 8);
    std::memcpy(st + 0x20, &one, 8);
    *reinterpret_cast<int32_t*>(st + 0x28) = 1;
    std::memcpy(st + 0x30, &one, 8);
    tieLen(steps, s) = 1;
    tieIdx(steps, s) = 0;
}

// The native shrink of one lane to m steps (Pattern::resizeLaneRepairTies, shrink branch), reduced to what decides
// where it reads and writes: the (active, tieLength, tieIndex) of every step. `oob` is set as soon as any index it
// computes lies outside the lane (the repair then writes before the buffer: heap corruption). Index arithmetic keeps the
// native signed 32-bit semantics (% truncates toward zero).
struct SimStep { uint8_t a; int32_t l, i; };

class NativeShrinkSim {
public:
    std::vector<SimStep> L;
    bool oob = false;

    // true when the shrink to m steps (0 < m < size) stays inside the lane
    bool shrinkStaysInside(int32_t m)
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

private:
    bool bad(int64_t j)
    {
        if (j < 0 || j >= static_cast<int64_t>(L.size())) oob = true;
        return oob;
    }
    static int32_t cmod(int32_t a, int32_t b) { return a % b; }

    // 0x34F3BB0(start, length, src): writes a tie of `length` steps from start, copying src's note
    void f3bb0(int32_t start, int32_t length, int32_t src)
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

    // 0x34F05E0: the last step of the tie that step p belongs to
    int32_t f05e0(int32_t p)
    {
        if (bad(p)) return 0;
        const int32_t idx = L[static_cast<size_t>(p)].i, ln = L[static_cast<size_t>(p)].l;
        if (idx == 0) return p - 1 + ln;
        const int32_t q = p - idx;
        if (q < 0) return static_cast<int32_t>(L.size()) - 1 + q + ln;
        return ln - 1 + q;
    }

    void plain(int32_t j)
    {
        if (bad(j)) return;
        L[static_cast<size_t>(j)] = SimStep{ 0, 1, 0 };
    }

    // 0x34F3250(p2, p3, p4, mode). Only valid for p2 == p4, which is how every call of the shrink path makes it (step 0 branch:
    // (h, 1, h, 1); the new last step: (last, 1, last, 1)): the port reads the old length at p4 and writes the tie at p2 with
    // the same index.
    void f3250(int32_t p2, int32_t p3, int32_t p4, int32_t mode)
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

    // 0x34F3E10(p5): the tie that ends at the new last step
    void f3e10(int32_t p5)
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
};

// Makes the lane's tie data safe for the native resize and returns how many steps it changed. Complete ties of at most
// 127 steps (wrapping ones included) and untied steps are never touched; see the top of the file for what else is and
// is not. A step with tieLength < 2 or a head (index 0) that is made plain keeps its note and only loses the tie data; a
// continuation step (tieLength >= 2, index != 0) is not played anyway and becomes a cleared plain step with the values
// the native repair writes into the steps it frees when it cuts a tie short (0x34F3250). `defValue` is that step's
// default +0x08 value (1.0, or the default velocity of a velocity pattern). `shrinkTo` > 0 and < n: the lane is about to
// be cut to that many steps. `strictOut` (optional) receives whether the guard had to touch incomplete ties for it.
int32_t repairLaneTiesImpl(uint8_t* steps, int32_t n, double defValue, int32_t shrinkTo, bool* strictOut)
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
            uint8_t* st = steps + static_cast<size_t>(s) * kStepSize;
            const double half = 0.5, one = 1.0;
            const int64_t zero = 0;
            st[0] = 0;
            std::memcpy(st + 0x08, &defValue, 8);
            std::memcpy(st + 0x10, &half, 8);
            std::memcpy(st + 0x18, &zero, 8);
            std::memcpy(st + 0x20, &one, 8);
            *reinterpret_cast<int32_t*>(st + 0x28) = 1;
            std::memcpy(st + 0x30, &one, 8);
        }
        tieLen(steps, s) = 1;
        tieIdx(steps, s) = 0;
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

// Lane `lane` of the Pattern (lanes: vector at +0x08, 0x60 bytes each, whose first member is the steps vector).
// Reads and writes only inside the lane's own step buffer. -1 when the lane is not there or reading faulted.
// `shrinkTo` as for repairLaneTiesImpl; `strictOut` receives whether the shrink case was taken.
int32_t sehRepairLane(void* pat, int32_t lane, int32_t shrinkTo, int32_t* lenOut, bool* strictOut)
{
    __try {
        *lenOut = 0;
        *strictOut = false;
        if (!pat || lane < 0) return -1;
        const char* lBeg = *reinterpret_cast<char* const*>(static_cast<const char*>(pat) + 0x08);
        const char* lEnd = *reinterpret_cast<char* const*>(static_cast<const char*>(pat) + 0x10);
        if (!lBeg || lEnd < lBeg || lane >= (lEnd - lBeg) / 0x60) return -1;
        const char* l = lBeg + static_cast<size_t>(lane) * 0x60;
        uint8_t* sBeg = *reinterpret_cast<uint8_t* const*>(l + 0x00);
        const uint8_t* sEnd = *reinterpret_cast<const uint8_t* const*>(l + 0x08);
        if (!sBeg || sEnd <= sBeg) return 0;
        int64_t n = (sEnd - sBeg) / static_cast<int64_t>(kStepSize);
        if (n <= 0 || n > kHardMaxSteps * 4) return -1; // far beyond any lane the mod lets exist: not a step buffer
        *lenOut = static_cast<int32_t>(n);
        double defValue = 1.0;
        if (*reinterpret_cast<const int32_t*>(pat) != 0 && g_syms.velIntToDouble) { // a velocity pattern: default velocity
            double tmp = 1.0;
            defValue = *reinterpret_cast<double*(__fastcall*)(double*, uint8_t)>(g_syms.velIntToDouble)(&tmp, 100);
        }
        return repairLaneTiesImpl(sBeg, static_cast<int32_t>(n), defValue, shrinkTo, strictOut);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

using ResizeLaneFn = void (__fastcall*)(void* pat, int32_t lane, int32_t newLen);
ResizeLaneFn g_origResizeLane = nullptr;

void guardLane(void* pat, int32_t lane, const char* when, int32_t newLen, bool beforeResize)
{
    int32_t n = 0;
    bool strict = false;
    int32_t changed = sehRepairLane(pat, lane, beforeResize ? newLen : 0, &n, &strict);
    if (changed > 0 && g_host && !isExiting()) {
        g_host->log(g_host, CU_LOG_INFO, "tie guard: lane %d (%d steps, resize to %d): %d step(s) with %s tie data made plain %s the resize",
                    lane, n, newLen, changed, strict ? "incomplete or impossible" : "impossible", when);
    }
}

// Every resize through Pattern::resizeLaneRepairTies goes through here: PatternEditorModel::setNrOfSteps /
// setLaneNrOfSteps (the Pattern Editor's step count boxes), its other native callers, and Currentern's own truncate.
// Not covered: undo / redo (they restore a snapshot of the lanes), Double / Half Resolution, Undo Double Length and
// loading a lane, which do not call it. Before it, the lane
// is made safe for the native repair so it never meets tie data it would index out of the lane with (this is what keeps a
// lane that was grown past 128 steps earlier, or one saved by such a session, from corrupting memory when it is
// shortened); after it, the ties the repair itself writes are checked, which is where growing past 128 leaves the
// unstorable (127, 127) steps. Ties that are only incomplete are left as they are (see the top of the file).
void __fastcall hkResizeLane(void* pat, int32_t lane, int32_t newLen)
{
    if (!isActive() || diagDisabled(kDiagDisableTieGuard)) { g_origResizeLane(pat, lane, newLen); return; }
    guardLane(pat, lane, "before", newLen, true);
    g_origResizeLane(pat, lane, newLen);
    guardLane(pat, lane, "after", newLen, false);
}

} // namespace

int32_t repairLaneTies(uint8_t* steps, int32_t n, double defValue, int32_t shrinkTo)
{
    if (!steps || n <= 0) return 0;
    return repairLaneTiesImpl(steps, n, defValue, shrinkTo, nullptr);
}

// The Alt cut to nl steps that follows runs the guard and then the native repair (0x34F2AD0), which also repairs incomplete tie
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
        repairLaneTiesImpl(c.data(), n, defValue, nl, nullptr);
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
// becomes the tie head .. nl-1 of nl - head steps written as the native tie writer does (0x34F3BB0: every step takes the
// head's active flag), or a plain note when that is one step. If a step that sounds or belongs to another tie lies in the way,
// the tie ends in front of it (stock stops there too). The rest of the old run (its own continuation steps, never sounding) is
// made plain: in [that step, nl) it would let the native repair take it for the head's tail and rewrite the tie from the head
// over the obstacle, round to the start of the lane; the steps of it that wrapped round the old end of the lane (at the start
// of the lane, claiming the head) are no longer part of a tie either. Returns the number of ties changed. Pure data on the lane.
int32_t endCrossingTies(uint8_t* steps, int32_t n, double defValue, int32_t nl)
{
    if (!steps || n <= 0 || nl <= 0 || nl >= n) return 0;
    const std::vector<uint8_t> orig(steps, steps + static_cast<size_t>(n) * kStepSize); // the lane as it was: reads
    const auto oLen = [&](int32_t s) { return *reinterpret_cast<const int32_t*>(orig.data() + static_cast<size_t>(s) * kStepSize + 0x38); };
    const auto oIdx = [&](int32_t s) { return *reinterpret_cast<const int32_t*>(orig.data() + static_cast<size_t>(s) * kStepSize + 0x3C); };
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
                writePlainStep(steps, p, defValue);
            }
        }
        ++changed;
    }
    return changed;
}

bool initTieGuard()
{
    if (!g_syms.resizeLaneRepairTies) return false;
    int rc = g_host->hookSymbol(g_host, "Pattern::resizeLaneRepairTies", (void*)&hkResizeLane, (void**)&g_origResizeLane);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_ERROR, "hookSymbol(Pattern::resizeLaneRepairTies) failed: rc=%d", rc);
        return false;
    }
    return true;
}

} // namespace currentern
