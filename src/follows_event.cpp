#include "currentern.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

namespace currentern {

namespace {

constexpr int32_t kStepResFitToPatternLength = 0x12; // 18: Pattern::getLaneStepDur (0x34F1250)
constexpr int32_t kMaxMacroChildren          = 1000000;
constexpr int32_t kMaxTopLevelCommands       = 65536;   // GAction command count; selecting many events can pass 256

using UndoAddDoneFn = uint8_t (__fastcall*)(void* undoMgr, void* action);
UndoAddDoneFn g_origUndoAddDone = nullptr;

thread_local bool g_inFollowsEvent = false;
thread_local bool g_unrolledByAddDone = false; // the undo action path saw a resized pattern event (see hkEndManipulation)

constexpr int32_t kMaxPatterns = 1000; // PatternEditorModel::appendPattern (0x34EB3E0) silently refuses at >= 1000

// Native ReplaceExistingPatternCommand editKind (+0x42C), see attachReplacePattern.
constexpr int32_t kEditKindKeepSelection  = 7;
constexpr int32_t kEditKindClearSelection = 8;

// One resized pattern event (right edge / length changed).
struct ResizeTarget {
    void*   ev     = nullptr;
    void*   model  = nullptr;
    int32_t patNr  = -1;
    double  lenPPQ = 0.0;
};

enum class UnrollMode { Overwrite, Duplicate };
enum class PlanResult { NoChange, Built, Skipped };

struct PlanInfo {
    int32_t oldSteps    = 0;
    int32_t newSteps    = 0;
    bool    truncated   = false;
    bool    fitScaled   = false;
    double  stepDur     = 0.0; // PPQ of one pattern step (set by the dry plan: the drag tip compares event lengths with it)
    // From this event length on (PPQ) an event of the pattern plays something other than before: the new loop is shorter
    // than the old one from there. Infinity: nothing changes.
    double  changeFrom  = std::numeric_limits<double>::infinity();
    int32_t orphansCleared = 0; // truncated, "clear leftover tie steps" on: silent tie steps made plain before the cut
    int32_t tiesEnded   = 0;    // truncated: ties that crossed the cut and now end at it
};

// The sizing tip asks the planners below what a drag would do on every mouse move: with g_planDry set they stop before
// they copy the pattern (PlanResult::Built then only says "a change would be built", `out` stays empty, `out.live`
// false: the real callers treat that as a failure) and say nothing. Per thread, so a plan on another thread is never dry.
thread_local bool g_planDry = false;

bool g_highlightOn = false; // the highlight (highlight.cpp) is installed

template <class... A>
void planWarn(const char* fmt, A... a)
{
    if (!g_planDry) g_host->log(g_host, CU_LOG_WARN, fmt, a...);
}

// Stack storage for one Pattern (0x1D8 bytes); destroys it when it was filled.
struct PatternBuf {
    alignas(16) uint8_t b[0x1D8]{};
    bool live = false;
    PatternBuf() = default;
    PatternBuf(const PatternBuf&) = delete;
    PatternBuf& operator=(const PatternBuf&) = delete;
    void copyFrom(void* src)
    {
        reinterpret_cast<void*(__fastcall*)(void*, void*)>(g_syms.patternCopyCtor)(b, src);
        live = true;
    }
    ~PatternBuf()
    {
        if (live) reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.patternDtor)(b);
    }
};

inline bool isTypeOf(void* fobj, const char* typeName)
{
    return fobj && vcall<bool>(fobj, 7, typeName, true);
}

int64_t safeLcm(int64_t a, int64_t b, int64_t limit)
{
    if (a <= 0 || b <= 0) return limit + 1;
    int64_t g = std::gcd(a, b);
    int64_t q = a / g;
    if (q > (limit + 1) / b) return limit + 1;
    return q * b;
}

// Native swing (0x34F0C40 lanes, 0x34F0AB0 / 0x34F00F0 global lanes) is decided by the loop-local step position:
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

// Sanitize tie metadata after cyclical loop repetition dst[i] = src[i % oldSteps] for i in [oldSteps, newSteps).
// Note: when newSteps is extended past any crossing tie (default unless capped by maxPatternSteps),
// phase 2 is a no-op and every tie in [0, newSteps) retains its original length, gate, and repeats.
void sanitizeSeamTies(uint8_t* stepsBase, int32_t oldSteps, int32_t newSteps)
{
    if (!stepsBase || oldSteps <= 0 || newSteps <= oldSteps) return;
    constexpr size_t kStepSize = 0x50;

    // When newSteps is an exact multiple of oldSteps, every seam (including final wrap-around
    // from newSteps-1 back to 0) preserves all ties verbatim.
    if (newSteps % oldSteps == 0) return;

    // 1. Orphaned wrap-around tie tail at step 0: originally wrapped from oldSteps-1 -> 0,
    //    now disconnected from the new end. Clear its tail steps to inactive untied so t=0
    //    playback stays identical (non-head tie steps never triggered a note at t=0).
    uint8_t* s0 = stepsBase;
    int32_t t0Len = *reinterpret_cast<int32_t*>(s0 + 0x38);
    int32_t t0Idx = *reinterpret_cast<int32_t*>(s0 + 0x3C);
    if (t0Len >= 2 && t0Idx > 0 && t0Idx < t0Len) {
        int32_t tailCount = std::min(newSteps, t0Len - t0Idx);
        for (int32_t k = 0; k < tailCount; ++k) {
            uint8_t* sk = stepsBase + static_cast<size_t>(k) * kStepSize;
            sk[0] = 0; // inactive
            *reinterpret_cast<int32_t*>(sk + 0x38) = 1; // tieLength = 1 (untied)
            *reinterpret_cast<int32_t*>(sk + 0x3C) = 0; // tieIndex = 0
        }
    }

    // 2. Tie cut short at the new end (only reachable if maxPatternSteps prevented extending past the tie):
    //    shorten it cleanly to end at newSteps - 1 so Cubase tie invariants remain valid.
    uint8_t* sEnd = stepsBase + static_cast<size_t>(newSteps - 1) * kStepSize;
    int32_t teLen = *reinterpret_cast<int32_t*>(sEnd + 0x38);
    int32_t teIdx = *reinterpret_cast<int32_t*>(sEnd + 0x3C);
    if (teLen >= 2 && teIdx >= 0 && teIdx < teLen - 1) {
        int32_t head = (newSteps - 1) - teIdx;
        if (head < 0) head = 0;
        int32_t truncLen = newSteps - head;
        if (truncLen <= 1) {
            uint8_t* sh = stepsBase + static_cast<size_t>(head) * kStepSize;
            *reinterpret_cast<int32_t*>(sh + 0x38) = 1;
            *reinterpret_cast<int32_t*>(sh + 0x3C) = 0;
        } else {
            for (int32_t k = head; k < newSteps; ++k) {
                uint8_t* sk = stepsBase + static_cast<size_t>(k) * kStepSize;
                *reinterpret_cast<int32_t*>(sk + 0x38) = truncLen;
                *reinterpret_cast<int32_t*>(sk + 0x3C) = k - head;
            }
        }
    }
}

// The MIDI track event of a pattern event `ev`, its live document PatternEditorModel and the event's pattern number.
bool patternEventModel(void* ev, void*& trk, void*& model, int32_t& patNr)
{
    auto fnEvToTrk = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.eventGetTrack);
    trk = fnEvToTrk(ev);
    if (!trk || !isTypeOf(trk, "MMidiTrackEvent")) return false;

    // Live document PatternEditorModel at track+0x1E0 -> +0x10 (NOT audio snapshot at +0x1F8).
    void* seq = *reinterpret_cast<void**>(static_cast<char*>(trk) + 0x1E0);
    if (!seq) return false;
    model = *reinterpret_cast<void**>(static_cast<char*>(seq) + 0x10);
    if (!model) return false;

    patNr = *reinterpret_cast<const int32_t*>(static_cast<const char*>(ev) + 0x60);
    return patNr >= 0;
}

// Adds the pattern event `ev` (an MPatternEvent, length at ev+0x50) to the targets, or refreshes its length when it is
// already there.
void addPatternTarget(void* ev, std::vector<ResizeTarget>& targets)
{
    double curLen = *reinterpret_cast<const double*>(static_cast<const char*>(ev) + 0x50);

    void* trk = nullptr; void* model = nullptr; int32_t patNr = -1;
    if (!patternEventModel(ev, trk, model, patNr)) return;

    for (auto& t : targets) {
        if (t.ev == ev) { t.lenPPQ = curLen; return; } // same event resized by two commands
    }
    targets.push_back(ResizeTarget{ ev, model, patNr, curLen });
}

void collectResizeTargets(void* fobj, int depth, std::vector<ResizeTarget>& targets)
{
    if (!fobj || depth > 6) return;

    if (isTypeOf(fobj, "MMacroCommand")) {
        auto fnNext = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.dlistIterNext);
        struct RawIter { void* vt; void* list; void* cur; };
        RawIter it{ nullptr, static_cast<char*>(fobj) + 0x30,
                    *reinterpret_cast<void**>(static_cast<char*>(fobj) + 0x48) };
        int32_t guard = 0;
        while (it.cur && guard < kMaxMacroChildren) {
            ++guard;
            void* child = fnNext(&it);
            if (!child) break;
            collectResizeTargets(child, depth + 1, targets);
        }
        if (it.cur && guard >= kMaxMacroChildren && g_host) {
            g_host->log(g_host, CU_LOG_WARN,
                        "follows-event: MMacroCommand child walk hit safety limit (%d)", kMaxMacroChildren);
        }
        return;
    }

    // Detect all size-end/length commands via vslot 25 == MSizeCommand::doUndo
    // (MMoveEndCommand shares doUndo but fails isTypeOf("MSizeCommand")).
    void** vt = *reinterpret_cast<void***>(fobj);
    if (!vt || vt[25] != g_syms.msizeDoUndo) return;

    // Only right-edge / end / length changes trigger follows-event; left-edge / start changes do NOT.
    // MSizeCommand flags (+0x20): bit 1 (0x02) = start changed, bit 2 (0x04) = length changed.
    uint16_t flags = *reinterpret_cast<const uint16_t*>(static_cast<const char*>(fobj) + 0x20);
    if ((flags & 0x04) == 0 || (flags & 0x02) != 0) return;
    if (isTypeOf(fobj, "MSizeStartCommand")) return;

    double savedLen = *reinterpret_cast<const double*>(static_cast<const char*>(fobj) + 0x30);
    void*  ev       = *reinterpret_cast<void* const*>(static_cast<const char*>(fobj) + 0x50);
    if (!ev || !isTypeOf(ev, "MPatternEvent")) return;

    // The event length is the pattern's play time: live playback (0x2700110 -> 0x34F43D0) measures the slice from the
    // event start and passes the event length, no start phase. ev+0x58 / +0x5C (vslots 47-50) are generic event
    // properties (the pattern -> MIDI converter 0x26E7B80 copies them to the new part), not a phase. A split's right
    // half therefore restarts the pattern at its own start, like any event.
    double curLen = *reinterpret_cast<const double*>(static_cast<const char*>(ev) + 0x50);
    if (std::fabs(curLen - savedLen) <= 1e-6) return; // length not changed

    addPatternTarget(ev, targets);
}

// Builds a copy of the pattern repeated cyclically up to the length of lenPPQ in `out`. Returns false when the
// growth has to be skipped (guards below, logged).
bool buildGrownPattern(void* model, int32_t patNr, void* pat, double lenPPQ, int32_t maxCap,
                       PatternBuf& out, PlanInfo& info)
{
    struct { void* model; int32_t patNr; double maxLenPPQ; } tgt{ model, patNr, lenPPQ };
    auto fnBoundStepLane = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.getAutoLaneBoundStepLane);
    auto fnResToPPQ      = reinterpret_cast<double(__fastcall*)(int32_t)>(g_syms.stepResToPPQ);
    auto fnResizeLane    = reinterpret_cast<void(__fastcall*)(void*, int32_t, double)>(g_syms.stepLaneResize);
    auto fnResizeAuto    = reinterpret_cast<void(__fastcall*)(void*, int32_t, double)>(g_syms.autoCCLaneResize);
    auto fnVelDouble     = reinterpret_cast<double*(__fastcall*)(double*, uint8_t)>(g_syms.velIntToDouble);

    int32_t oldSteps = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x90);
    int32_t stepRes  = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x94);
    int32_t patDir   = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x68);
    double  stepDur  = fnResToPPQ(stepRes);
    if (oldSteps <= 0 || stepDur <= 0.0) return false;
    if (oldSteps >= maxCap) {
        planWarn(
                    "follows-event skipped pattern %d: already at maxPatternSteps=%d", tgt.patNr, maxCap);
        return false;
    }

    int32_t rawNewSteps = static_cast<int32_t>(std::ceil((tgt.maxLenPPQ - 1e-6) / stepDur));
    if (rawNewSteps <= oldSteps) return false; // already long enough (never shrinks)

    // Inspect all StepLanes first to determine Fit-to-Pattern-Length (stepResolution == 0x12)
    // and play-direction constraints so playback inside the original event length stays exact.
    char* origLanesBeg = *reinterpret_cast<char**>(static_cast<char*>(pat) + 0x08);
    char* origLanesEnd = *reinterpret_cast<char**>(static_cast<char*>(pat) + 0x10);
    int32_t nLanesOrig = (origLanesBeg && origLanesEnd >= origLanesBeg)
        ? static_cast<int32_t>((origLanesEnd - origLanesBeg) / 0x60) : 0;

    struct LanePlan {
        int32_t curL     = 0;
        int32_t dir      = 0;
        bool    isFit    = false;
        bool    willGrow = false;
        int32_t newL     = 0;
    };
    std::vector<LanePlan> plans(static_cast<size_t>(nLanesOrig));

    int64_t stepUnit        = 1;
    int32_t maxAllowedSteps = maxCap;
    bool    hasFitMismatch  = false;
    bool    swingBlocksGrowth = false;

    for (int32_t l = 0; l < nLanesOrig; ++l) {
        char* lane = origLanesBeg + static_cast<size_t>(l) * 0x60;
        char* sBeg = *reinterpret_cast<char**>(lane + 0x00);
        char* sEnd = *reinterpret_cast<char**>(lane + 0x08);
        int32_t curL = (sBeg && sEnd >= sBeg) ? static_cast<int32_t>((sEnd - sBeg) / 0x50) : 0;
        int32_t lRes = *reinterpret_cast<const int32_t*>(lane + 0x30);
        int32_t lDir = *reinterpret_cast<const int32_t*>(lane + 0x34);
        double  lSwing = *reinterpret_cast<const double*>(lane + 0x20);
        bool isFit   = (lRes == kStepResFitToPatternLength);
        // Native playback (0x34F4440 / 0x34F1250): a lane loops after curL * stepDur, where stepDur is
        // stepResToPPQ(lane resolution) for a normal lane and patternStepDur * patternSteps / curL for a Fit lane.
        // A Fit lane therefore always follows the pattern (it has to scale with it to keep its stepDur). A normal
        // lane follows the pattern only if its loop equals the pattern loop, i.e. same step count AND same step
        // duration. One with another resolution has its own loop (polymeter) that does not depend on the
        // pattern's step count, so it is left alone and keeps looping exactly as before.
        bool sameLoop = isFit || (curL == oldSteps && nearlyEqual(fnResToPPQ(lRes), stepDur));
        bool willGrow = (curL > 0) && sameLoop;
        if (willGrow && lSwing != 0.0 && !swingKeepsPhase(curL, lRes, isFit)) {
            if (isFit) {
                // stepDur depends on the pattern's step count, so a Fit lane cannot stay behind.
                swingBlocksGrowth = true;
                planWarn(
                            "follows-event skipped pattern %d: Fit lane %d (%d steps) has swing and its length does not keep the swing phase of copies",
                            tgt.patNr, l, curL);
            } else {
                willGrow = false;
                planWarn(
                            "follows-event pattern %d: lane %d (%d steps) has swing and its length does not keep the swing phase of copies; lane keeps its own length",
                            tgt.patNr, l, curL);
            }
        }
        plans[static_cast<size_t>(l)] = { curL, lDir, isFit, willGrow, 0 };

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
    // than the pattern: 0x34EC070 resizes every one of them with the pattern, and load (0x3505390 / 0x34EB160)
    // recreates them at the stored pattern count. So they must grow with the pattern or the pattern must not
    // grow. They cannot grow exactly while the pattern swing does not keep its phase in copies (odd step count,
    // or not a multiple of 3 at a triplet resolution); with such a lane present the whole growth is skipped,
    // like for a swung Fit lane.
    double patSwing = *reinterpret_cast<const double*>(static_cast<const char*>(pat) + 0x70);
    auto countGlobalLanes = [&](size_t vecOff, bool autoLanes, bool& sameCountAsPattern) {
        char* beg = *reinterpret_cast<char**>(static_cast<char*>(pat) + vecOff);
        char* end = *reinterpret_cast<char**>(static_cast<char*>(pat) + vecOff + 8);
        int32_t n = (beg && end >= beg) ? static_cast<int32_t>((end - beg) / 0x20) : 0;
        int32_t found = 0;
        for (int32_t a = 0; a < n; ++a) {
            if (autoLanes) {
                int32_t bl = fnBoundStepLane(tgt.model, tgt.patNr, a);
                if (bl >= 0 && bl < nLanesOrig) continue; // bound lanes follow their StepLane
            }
            char* al = beg + static_cast<size_t>(a) * 0x20;
            char* eB = *reinterpret_cast<char**>(al + 0x00);
            char* eE = *reinterpret_cast<char**>(al + 0x08);
            int32_t cur = (eB && eE >= eB) ? static_cast<int32_t>((eE - eB) / 0x10) : 0;
            if (cur == oldSteps) sameCountAsPattern = true;
            ++found;
        }
        return found;
    };
    bool anyGlobalLane = false;
    int32_t nGlobal = countGlobalLanes(0x20, true, anyGlobalLane) + countGlobalLanes(0x38, false, anyGlobalLane);
    if (nGlobal > 0 && patSwing != 0.0 && !swingKeepsPhase(oldSteps, stepRes, false)) {
        planWarn(
                    "follows-event skipped pattern %d: pattern swing and %d steps do not keep the swing phase of copies, and global AutoLanes/CCLanes cannot stay shorter than the pattern",
                    tgt.patNr, oldSteps);
        return false;
    }
    if (patDir == 1 || patDir == 2) {
        // Global AutoLanes / CCLanes read Pattern+0x68 (patDir) in PatternPlayback.
        if (anyGlobalLane) stepUnit = safeLcm(stepUnit, oldSteps, maxCap);
    }
    if (swingBlocksGrowth) return false;

    if (stepUnit > maxAllowedSteps) {
        planWarn(
                    "follows-event skipped pattern %d: Fit-to-Pattern-Length/direction unit (%lld) exceeds allowed cap (%d)",
                    tgt.patNr, (long long)stepUnit, maxAllowedSteps);
        return false;
    }

    int64_t rounded = ((static_cast<int64_t>(rawNewSteps) + stepUnit - 1) / stepUnit) * stepUnit;
    int32_t newSteps = 0;
    if (rounded > maxAllowedSteps) {
        int64_t bestFit = (static_cast<int64_t>(maxAllowedSteps) / stepUnit) * stepUnit;
        if (bestFit <= oldSteps) {
            planWarn(
                        "follows-event skipped pattern %d: cannot scale %d -> %d within maxPatternSteps=%d without stretching Fit-to-Pattern-Length / direction timing (unit=%lld, maxAllowed=%d)",
                        tgt.patNr, oldSteps, rawNewSteps, maxCap, (long long)stepUnit, maxAllowedSteps);
            return false;
        }
        newSteps = static_cast<int32_t>(bestFit);
        planWarn(
                    "follows-event pattern %d: growth to %d steps clamped to %d (maxPatternSteps=%d, unit=%lld); the event is longer than the pattern",
                    tgt.patNr, static_cast<int32_t>(rounded), newSteps, maxCap, (long long)stepUnit);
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
            char* lane = origLanesBeg + static_cast<size_t>(l) * 0x60;
            const uint8_t* srcBase = *reinterpret_cast<const uint8_t* const*>(lane + 0x00);
            if (!srcBase) continue;
            const uint8_t* sEnd = srcBase + static_cast<size_t>((newL - 1) % pl.curL) * 0x50;
            int32_t teLen = *reinterpret_cast<const int32_t*>(sEnd + 0x38);
            int32_t teIdx = *reinterpret_cast<const int32_t*>(sEnd + 0x3C);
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
            planWarn(
                        "follows-event pattern %d: cap %d prevents extending past boundary tie (needed %lld, clamped to %d)",
                        tgt.patNr, maxCap, (long long)nextNeeded, newSteps);
            break;
        }
        newSteps = static_cast<int32_t>(nextNeeded);
    }

    if (g_planDry) {
        info.oldSteps  = oldSteps;
        info.newSteps  = newSteps;
        info.truncated = false;
        info.fitScaled = hasFitMismatch;
        info.stepDur   = stepDur;
        info.changeFrom = newSteps * stepDur;
        return true;
    }

    // Clone pattern and grow planned StepLanes + matching/bound AutoLanes + global CCLanes.
    out.copyFrom(pat);
    uint8_t* tmpPat = out.b;

    int32_t patMode = *reinterpret_cast<const int32_t*>(tmpPat + 0x00);
    double defVel = 1.0;
    if (patMode != 0) {
        double tmpV = 1.0;
        defVel = *fnVelDouble(&tmpV, 100);
    }

    char* lanesBeg = *reinterpret_cast<char**>(tmpPat + 0x08);
    char* lanesEnd = *reinterpret_cast<char**>(tmpPat + 0x10);
    int32_t nLanes = (lanesBeg && lanesEnd >= lanesBeg) ? static_cast<int32_t>((lanesEnd - lanesBeg) / 0x60) : 0;
    for (int32_t l = 0; l < nLanes && l < nLanesOrig; ++l) {
        auto& pl = plans[static_cast<size_t>(l)];
        if (!pl.willGrow) continue;
        int32_t newL = static_cast<int32_t>((static_cast<int64_t>(pl.curL) * newSteps) / oldSteps);
        if (newL <= pl.curL) continue;
        pl.newL = newL;

        char* lane = lanesBeg + static_cast<size_t>(l) * 0x60;
        fnResizeLane(lane, newL, defVel);
        uint8_t* stepsBase = *reinterpret_cast<uint8_t**>(lane + 0x00);
        for (int32_t i = pl.curL; i < newL; ++i) {
            int32_t rep = i / pl.curL;
            int32_t pos = i % pl.curL;
            bool reverseCopy = (pl.dir == 2 && (rep & 1) != 0);
            int32_t srcIdx = reverseCopy ? (pl.curL - 1 - pos) : pos;
            uint8_t* dst = stepsBase + static_cast<size_t>(i) * 0x50;
            std::memcpy(dst, stepsBase + static_cast<size_t>(srcIdx) * 0x50, 0x50);
            if (reverseCopy) {
                int32_t tLen = *reinterpret_cast<int32_t*>(dst + 0x38);
                int32_t tIdx = *reinterpret_cast<int32_t*>(dst + 0x3C);
                if (tLen >= 2 && tIdx >= 0 && tIdx < tLen) {
                    *reinterpret_cast<int32_t*>(dst + 0x3C) = (tLen - 1) - tIdx;
                }
            }
        }
        sanitizeSeamTies(stepsBase, pl.curL, newL);
    }

    // AutoLanes (+0x20, stride 0x20): check binding via PatternEditorModel::getAutoLaneBoundStepLane.
    // A bound AutoLane uses its bound StepLane's step count & stepDur (0x34F4050), so it grows
    // iff its bound StepLane grew (and to that StepLane's newL). Global AutoLanes (bound < 0)
    // grow iff curA == oldSteps (a pattern with pattern swing that does not keep its phase and such lanes
    // never gets here, see the skip above).
    {
        char* aBeg = *reinterpret_cast<char**>(tmpPat + 0x20);
        char* aEnd = *reinterpret_cast<char**>(tmpPat + 0x28);
        int32_t nA = (aBeg && aEnd >= aBeg) ? static_cast<int32_t>((aEnd - aBeg) / 0x20) : 0;
        for (int32_t a = 0; a < nA; ++a) {
            char* al = aBeg + static_cast<size_t>(a) * 0x20;
            char* eBeg = *reinterpret_cast<char**>(al + 0x00);
            char* eEnd = *reinterpret_cast<char**>(al + 0x08);
            int32_t curA = (eBeg && eEnd >= eBeg) ? static_cast<int32_t>((eEnd - eBeg) / 0x10) : 0;
            if (curA <= 0) continue;

            int32_t boundLane = fnBoundStepLane(tgt.model, tgt.patNr, a);
            int32_t targetA   = 0;
            int32_t effDir    = patDir;
            if (boundLane >= 0 && boundLane < nLanesOrig) {
                targetA = plans[static_cast<size_t>(boundLane)].newL;
                effDir  = plans[static_cast<size_t>(boundLane)].dir;
            } else if (curA == oldSteps) {
                targetA = newSteps;
            }
            if (targetA > curA) {
                fnResizeAuto(al, targetA, 0.0);
                uint8_t* elems = *reinterpret_cast<uint8_t**>(al + 0x00);
                for (int32_t i = curA; i < targetA; ++i) {
                    int32_t rep = i / curA;
                    int32_t pos = i % curA;
                    int32_t srcIdx = (effDir == 2 && (rep & 1) != 0) ? (curA - 1 - pos) : pos;
                    std::memcpy(elems + static_cast<size_t>(i) * 0x10,
                                elems + static_cast<size_t>(srcIdx) * 0x10, 0x10);
                }
            }
        }
    }

    // Global CCLanes (+0x38, stride 0x20) matching oldSteps.
    {
        char* cBeg = *reinterpret_cast<char**>(tmpPat + 0x38);
        char* cEnd = *reinterpret_cast<char**>(tmpPat + 0x40);
        int32_t nC = (cBeg && cEnd >= cBeg) ? static_cast<int32_t>((cEnd - cBeg) / 0x20) : 0;
        for (int32_t c = 0; c < nC; ++c) {
            char* cl = cBeg + static_cast<size_t>(c) * 0x20;
            char* eBeg = *reinterpret_cast<char**>(cl + 0x00);
            char* eEnd = *reinterpret_cast<char**>(cl + 0x08);
            int32_t curC = (eBeg && eEnd >= eBeg) ? static_cast<int32_t>((eEnd - eBeg) / 0x10) : 0;
            if (curC == oldSteps && newSteps > curC) {
                fnResizeAuto(cl, newSteps, 0.0);
                uint8_t* elems = *reinterpret_cast<uint8_t**>(cl + 0x00);
                for (int32_t i = curC; i < newSteps; ++i) {
                    int32_t rep = i / curC;
                    int32_t pos = i % curC;
                    int32_t srcIdx = (patDir == 2 && (rep & 1) != 0) ? (curC - 1 - pos) : pos;
                    std::memcpy(elems + static_cast<size_t>(i) * 0x10,
                                elems + static_cast<size_t>(srcIdx) * 0x10, 0x10);
                }
            }
        }
    }
    *reinterpret_cast<int32_t*>(tmpPat + 0x90) = newSteps;

    info.oldSteps  = oldSteps;
    info.newSteps  = newSteps;
    info.truncated = false;
    info.fitScaled = hasFitMismatch;
    info.stepDur   = stepDur;
    info.changeFrom = newSteps * stepDur;
    return true;
}

// One lane of a cut (all counts in the lane's own steps).
struct CutLane {
    int32_t curL = 0;
    int32_t nl   = 0;    // steps the lane keeps; 0: the lane is not cut (it keeps its own loop)
};

// A plain, silent step with the values the native tie repair writes into the steps it frees (0x34F3250).
void clearStepPlain(uint8_t* st, double defValue)
{
    const double half = 0.5, one = 1.0;
    const int64_t zero = 0;
    st[0] = 0;
    std::memcpy(st + 0x08, &defValue, 8);
    std::memcpy(st + 0x10, &half, 8);
    std::memcpy(st + 0x18, &zero, 8);
    std::memcpy(st + 0x20, &one, 8);
    *reinterpret_cast<int32_t*>(st + 0x28) = 1;
    std::memcpy(st + 0x30, &one, 8);
    *reinterpret_cast<int32_t*>(st + 0x38) = 1;
    *reinterpret_cast<int32_t*>(st + 0x3C) = 0;
}

// Builds a copy of the pattern cut to exactly newSteps (< current steps) in `out`. It follows the lane loops, not the
// native PatternEditorModel::setNrOfSteps (0x34EC070), which cuts every lane whose step count equals the pattern's: here a
// lane with its own resolution keeps its loop, and a Fit-to-Pattern-Length lane is cut proportionally to keep its
// step duration (when that is not exact the whole cut is skipped). Every cut lane goes through the native tie repair
// (0x34F2AD0, behind the tie guard), the same call as the Pattern Editor's step count boxes, nothing is kept past the new
// length. By default a tie that crosses the cut ends at the cut instead of wrapping to the start of the lane as the step count
// boxes make it: endCrossingTies rewrites it on the copy first, in every lane that is actually cut (Fit lanes by their own new
// length; lanes with their own loop are not cut; the lane data is read in lane order whatever the pattern's direction). With
// the "wrapCutTies" setting on that is skipped and the native repair wraps the tie, as the step count boxes do. Bound
// AutoLanes follow their StepLane, global AutoLanes and CC lanes follow the pattern like the native rule.
//
// With the "clearOrphanTies" setting on (the default), the silent leftovers of broken ties that would make the native repair
// silence a note inside the new length (or turn a single note into a longer tie) are made plain first (clearTieOrphans);
// off, they are left to the native repair, as in stock Cubase. Never done by the dry plan: it only touches silent steps.
// The two settings are independent: wrapCutTies off + clearOrphanTies off is the step count boxes' result except that the
// crossing tie ends at the cut; both on is the native wrap on a lane without the leftovers that would silence a note.
bool buildTruncatedPattern(void* model, int32_t patNr, void* pat, int32_t newSteps, PatternBuf& out, PlanInfo& info)
{
    auto fnBoundStepLane = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.getAutoLaneBoundStepLane);
    auto fnResToPPQ      = reinterpret_cast<double(__fastcall*)(int32_t)>(g_syms.stepResToPPQ);
    auto fnResizeAuto    = reinterpret_cast<void(__fastcall*)(void*, int32_t, double)>(g_syms.autoCCLaneResize);
    auto fnCutLane       = reinterpret_cast<void(__fastcall*)(void*, int32_t, int32_t)>(g_syms.resizeLaneRepairTies);
    auto fnVelDouble     = reinterpret_cast<double*(__fastcall*)(double*, uint8_t)>(g_syms.velIntToDouble);

    int32_t oldSteps = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x90);
    int32_t stepRes  = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x94);
    double  stepDur  = fnResToPPQ(stepRes);
    if (oldSteps <= 0 || newSteps < 1 || newSteps >= oldSteps || stepDur <= 0.0) return false;

    char* lanesBeg = *reinterpret_cast<char**>(static_cast<char*>(pat) + 0x08);
    char* lanesEnd = *reinterpret_cast<char**>(static_cast<char*>(pat) + 0x10);
    int32_t nLanes = (lanesBeg && lanesEnd >= lanesBeg) ? static_cast<int32_t>((lanesEnd - lanesBeg) / 0x60) : 0;

    std::vector<CutLane> cut(static_cast<size_t>(nLanes));
    bool fitScaled = false;
    for (int32_t l = 0; l < nLanes; ++l) {
        char* lane = lanesBeg + static_cast<size_t>(l) * 0x60;
        char* sBeg = *reinterpret_cast<char**>(lane + 0x00);
        char* sEnd = *reinterpret_cast<char**>(lane + 0x08);
        int32_t curL = (sBeg && sEnd >= sBeg) ? static_cast<int32_t>((sEnd - sBeg) / 0x50) : 0;
        int32_t lRes = *reinterpret_cast<const int32_t*>(lane + 0x30);
        bool isFit   = (lRes == kStepResFitToPatternLength);
        // Same loop rule as growth: a Fit lane always follows the pattern, a normal lane only with the pattern's
        // step count and step duration; the others (polymeter) keep their own loop and stay untouched.
        bool sameLoop = isFit || (curL == oldSteps && nearlyEqual(fnResToPPQ(lRes), stepDur));
        if (curL <= 0 || !sameLoop) continue;

        int64_t prod = static_cast<int64_t>(curL) * newSteps;
        if (prod % oldSteps != 0) {
            planWarn(
                        "follows-event skipped pattern %d: Fit lane %d (%d steps) cannot be cut exactly with the pattern (%d -> %d steps)",
                        patNr, l, curL, oldSteps, newSteps);
            return false;
        }
        int32_t nl = static_cast<int32_t>(prod / oldSteps);
        if (nl < 1 || nl >= curL) continue;
        CutLane& c = cut[static_cast<size_t>(l)];
        c.curL = curL; c.nl = nl;
        if (isFit && curL != oldSteps) fitScaled = true;
    }

    // From which event length on an event of the pattern sounds different: the new loop is shorter than the old one.
    const double changeFrom = newSteps * stepDur;
    if (g_planDry) {
        info.oldSteps   = oldSteps;
        info.newSteps   = newSteps;
        info.truncated  = true;
        info.fitScaled  = fitScaled;
        info.stepDur    = stepDur;
        info.changeFrom = changeFrom;
        return true;
    }

    double defValue = 1.0;
    if (*reinterpret_cast<const int32_t*>(static_cast<const char*>(pat)) != 0) { // a velocity pattern: the default velocity
        double tmpV = 1.0;
        defValue = *fnVelDouble(&tmpV, 100);
    }
    out.copyFrom(pat);
    uint8_t* tmpPat = out.b;
    int32_t orphans = 0, ended = 0;
    const bool clearOrphans = getClearOrphanTies();
    const bool wrapTies = getWrapCutTies();
    for (int32_t l = 0; l < nLanes; ++l) {
        const CutLane& c = cut[static_cast<size_t>(l)];
        if (c.nl <= 0) continue;
        uint8_t* steps = *reinterpret_cast<uint8_t**>(*reinterpret_cast<char**>(tmpPat + 0x08) + static_cast<size_t>(l) * 0x60);
        // 1. a tie across the cut ends at the cut (setting wrapCutTies off); on: left to the native repair, which wraps it
        if (!wrapTies) ended += endCrossingTies(steps, c.curL, defValue, c.nl);
        // 2. the orphan clear (setting on), planned on the lane as it is now, applied right before the cut
        if (clearOrphans) {
            std::vector<uint8_t> clr(static_cast<size_t>(c.curL), 0);
            if (!clearTieOrphans(steps, c.curL, defValue, c.nl, clr.data())) {
                planWarn(
                            "follows-event pattern %d lane %d: a tie fragment in the new length is still repaired by the native cut, a sounding step may change",
                            patNr, l);
            }
            for (int32_t i = 0; i < c.curL; ++i) {
                if (!clr[static_cast<size_t>(i)]) continue;
                clearStepPlain(steps + static_cast<size_t>(i) * 0x50, defValue);
                ++orphans;
            }
        }
        // 3. the native cut (behind the tie guard)
        fnCutLane(tmpPat, l, c.nl);
    }

    auto entryCount = [](char* lane) {
        char* eB = *reinterpret_cast<char**>(lane + 0x00);
        char* eE = *reinterpret_cast<char**>(lane + 0x08);
        return (eB && eE >= eB) ? static_cast<int32_t>((eE - eB) / 0x10) : 0;
    };
    {
        // AutoLanes (+0x20, stride 0x20): a bound one follows its StepLane, a global one the pattern.
        char* aBeg = *reinterpret_cast<char**>(tmpPat + 0x20);
        char* aEnd = *reinterpret_cast<char**>(tmpPat + 0x28);
        int32_t nA = (aBeg && aEnd >= aBeg) ? static_cast<int32_t>((aEnd - aBeg) / 0x20) : 0;
        for (int32_t a = 0; a < nA; ++a) {
            char* al = aBeg + static_cast<size_t>(a) * 0x20;
            int32_t curA = entryCount(al);
            int32_t bound = fnBoundStepLane(model, patNr, a);
            int32_t target = (bound >= 0 && bound < nLanes) ? cut[static_cast<size_t>(bound)].nl : newSteps;
            if (target > 0 && curA > target) fnResizeAuto(al, target, 0.0);
        }
    }
    {
        // Global CCLanes (+0x38, stride 0x20) follow the pattern.
        char* cBeg = *reinterpret_cast<char**>(tmpPat + 0x38);
        char* cEnd = *reinterpret_cast<char**>(tmpPat + 0x40);
        int32_t nC = (cBeg && cEnd >= cBeg) ? static_cast<int32_t>((cEnd - cBeg) / 0x20) : 0;
        for (int32_t c = 0; c < nC; ++c) {
            char* cl = cBeg + static_cast<size_t>(c) * 0x20;
            if (entryCount(cl) > newSteps) fnResizeAuto(cl, newSteps, 0.0);
        }
    }
    *reinterpret_cast<int32_t*>(tmpPat + 0x90) = newSteps;

    info.oldSteps   = oldSteps;
    info.newSteps   = newSteps;
    info.truncated  = true;
    info.fitScaled  = fitScaled;
    info.stepDur    = stepDur;
    info.changeFrom = changeFrom;
    info.orphansCleared = orphans;
    info.tiesEnded  = ended;
    return true;
}

// Decides what one event's pattern needs for the event length lenPPQ: grown (unrolled), cut, or nothing.
PlanResult planPattern(void* model, int32_t patNr, double lenPPQ, int32_t maxCap, PatternBuf& out, PlanInfo& info)
{
    auto fnPatCnt   = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getPatternCount);
    auto fnPatByNr  = reinterpret_cast<void*(__fastcall*)(void*, int32_t)>(g_syms.getPatternByNr);
    auto fnResToPPQ = reinterpret_cast<double(__fastcall*)(int32_t)>(g_syms.stepResToPPQ);

    if (patNr < 0 || patNr >= fnPatCnt(model)) return PlanResult::Skipped;
    void* pat = fnPatByNr(model, patNr);
    if (!pat) return PlanResult::Skipped;

    int32_t oldSteps = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x90);
    int32_t stepRes  = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x94);
    double  stepDur  = fnResToPPQ(stepRes);
    if (oldSteps <= 0 || stepDur <= 0.0) return PlanResult::Skipped;

    int64_t want = static_cast<int64_t>(std::ceil((lenPPQ - 1e-6) / stepDur));
    if (want < 1) want = 1;
    if (want > kHardMaxSteps) want = kHardMaxSteps;
    int32_t newSteps = static_cast<int32_t>(want);

    if (newSteps > oldSteps) {
        return buildGrownPattern(model, patNr, pat, lenPPQ, maxCap, out, info) ? PlanResult::Built : PlanResult::Skipped;
    }
    if (newSteps < oldSteps) {
        return buildTruncatedPattern(model, patNr, pat, newSteps, out, info) ? PlanResult::Built : PlanResult::Skipped;
    }
    return PlanResult::NoChange;
}

// new -> perform -> add to the action, then drop the local reference (the action keeps its own when performed).
// Slot 3 of the GCommand sub-object (+0x10) is GCommand::perform for the pattern commands and MCommand::perform
// (change-follower scopes + command notification) for MSwitchPatternCommand, so call it virtually.
bool performAndAttach(void* action, void* cmd)
{
    auto fnAddCmd = reinterpret_cast<void(__fastcall*)(void*, void*, uint8_t)>(g_syms.gactionAddCommand);
    char* sub = static_cast<char*>(cmd) + 0x10;
    uint8_t perfOk = vcall<uint8_t>(sub, 3, static_cast<int32_t>(0));
    if (perfOk) fnAddCmd(action, sub, 1);
    vcall<void>(cmd, 2);
    return perfOk != 0;
}

// Construct ReplaceExistingPatternCommand (0x430 bytes, matches 0x34E0640) that replaces pattern patNr by newPat
// and attach it to the same GAction. keepSelection: editKind 7, the user's step selection survives (growth only).
// Otherwise editKind 8: 0x34E61F0 (applySelectionAfterDo) clears the selection when the pattern is the active one
// (bit 8 is set in its mask 0x15B), so no selected step can lie past a shortened lane. Kind 8 is otherwise treated
// like 7 (0x34D8C60 / 0x34E4B60 notify for kinds > 5; 0x34E5A80 never merges for kinds != 3).
bool attachReplacePattern(void* action, void* model, int32_t patNr, const uint8_t* newPat, bool keepSelection)
{
    auto fnNew      = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    auto fnPatCopy  = reinterpret_cast<void*(__fastcall*)(void*, void*)>(g_syms.patternCopyCtor);
    auto fnPatDef   = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.patternDefaultCtor);
    auto fnBaseCtor = reinterpret_cast<void*(__fastcall*)(void*, void*, void*)>(g_syms.patternCmdBaseCtor);
    auto fnCopySel  = reinterpret_cast<void(__fastcall*)(void*, void*)>(g_syms.selCopyAssign);
    auto fnFStrCtor = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.fstringCtor);
    auto fnFStrDtor = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.fstringDtor);

    void* cmd = fnNew(0x430);
    if (!cmd) return false;

    alignas(16) uint8_t emptyFStr[32]{};
    fnFStrCtor(emptyFStr);
    fnBaseCtor(cmd, model, emptyFStr);
    fnFStrDtor(emptyFStr);

    *reinterpret_cast<void**>(static_cast<char*>(cmd) + 0x00) = g_syms.vtReplacePatCmd0;
    *reinterpret_cast<void**>(static_cast<char*>(cmd) + 0x10) = g_syms.vtReplacePatCmd16;
    fnPatCopy(static_cast<char*>(cmd) + 0x58, const_cast<uint8_t*>(newPat));

    auto initEmptyMap = [&](void* mapAddr) {
        auto* node = static_cast<RbNode*>(fnNew(sizeof(RbNode)));
        node->left   = node;
        node->parent = node;
        node->right  = node;
        node->color  = 1;
        node->isNil  = 1;
        node->key    = 0;
        node->bits[0] = 0;
        node->bits[1] = 0;
        *reinterpret_cast<RbNode**>(static_cast<char*>(mapAddr) + 0x00) = node;
        *reinterpret_cast<uint64_t*>(static_cast<char*>(mapAddr) + 0x08) = 0;
    };

    // Preserve the user's current step selection on both do/redo (+0x230) and undo (+0x418).
    // editKind = 7 is verified in Cubase 16.0.5.174:
    //   - 0x34D8C60 (do) / 0x34E4B60 (undo): (editKind - 1) > 4 -> fires notify(model, 1) to refresh UI/scrollbars
    //   - 0x34E5A80 (mergeWith): editKind != 3 -> never merges across commands
    //   - 0x34E61F0 (applySelectionAfterDo): bit 7 is 0 in mask 0x15B -> copies selection instead of clearing it
    // The model's StepSelection (+0x110) belongs to the ACTIVE pattern (activePatternIdx at model+0x70, read by
    // 0x34E61F0 via 0x161BEC0); 0x34E61F0 only applies the command's snapshot while the pattern it grew is
    // active. So snapshot it only when this pattern is the active one; otherwise keep empty snapshots so another
    // pattern's keys can never be applied to this one on Do/Redo/Undo.
    const bool snapshotSelection = keepSelection &&
        (*reinterpret_cast<const int32_t*>(static_cast<const char*>(model) + 0x70) == patNr);
    initEmptyMap(static_cast<char*>(cmd) + 0x230);
    if (snapshotSelection) fnCopySel(static_cast<char*>(cmd) + 0x230, static_cast<char*>(model) + 0x110);
    fnPatDef(static_cast<char*>(cmd) + 0x240);
    initEmptyMap(static_cast<char*>(cmd) + 0x418);
    if (snapshotSelection) fnCopySel(static_cast<char*>(cmd) + 0x418, static_cast<char*>(model) + 0x110);
    *reinterpret_cast<int32_t*>(static_cast<char*>(cmd) + 0x428) = patNr;
    *reinterpret_cast<int32_t*>(static_cast<char*>(cmd) + 0x42C) = keepSelection ? kEditKindKeepSelection : kEditKindClearSelection;

    return performAndAttach(action, cmd);
}

// Alt: overwrite the pattern with exactly the event length (unroll when longer, cut when shorter).
bool attachOverwrite(void* action, void* model, int32_t patNr, double lenPPQ, int32_t maxCap)
{
    PatternBuf out;
    PlanInfo info;
    if (planPattern(model, patNr, lenPPQ, maxCap, out, info) != PlanResult::Built || !out.live) return false;

    bool ok = attachReplacePattern(action, model, patNr, out.b, !info.truncated);
    if (ok) {
        g_host->log(g_host, CU_LOG_INFO,
                    "follows-event %s pattern %d: %d -> %d steps (lenPPQ=%.1f, fitScaled=%d, tiesEndedAtCut=%d, orphanClear=%d step(s))",
                    info.truncated ? "cut" : "grew", patNr, info.oldSteps, info.newSteps, lenPPQ, info.fitScaled ? 1 : 0, info.tiesEnded,
                    info.orphansCleared);
    }
    return ok;
}

// Shift+Alt: append a copy of the event's pattern (unrolled / cut to the event length) and point only this event at
// it. Same GAction: AppendExistingPatternCommand (0x238 bytes, matches 0x34D5840), a Replace of the new pattern
// when its length changes (kind 8), then MSwitchPatternCommand. Undo runs them in reverse, so the switch is undone
// before the append removes the pattern. The append makes the new pattern the active one (an open Pattern Editor
// follows it).
bool attachDuplicate(void* action, const ResizeTarget& t, int32_t maxCap)
{
    auto fnPatCnt     = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getPatternCount);
    auto fnPatByNr    = reinterpret_cast<void*(__fastcall*)(void*, int32_t)>(g_syms.getPatternByNr);
    auto fnNew        = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    auto fnPatCopy    = reinterpret_cast<void*(__fastcall*)(void*, void*)>(g_syms.patternCopyCtor);
    auto fnBaseCtor   = reinterpret_cast<void*(__fastcall*)(void*, void*, void*)>(g_syms.patternCmdBaseCtor);
    auto fnFStrCtor   = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.fstringCtor);
    auto fnFStrDtor   = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.fstringDtor);
    auto fnSwitchCtor = reinterpret_cast<void*(__fastcall*)(void*, void*, void*, int32_t)>(g_syms.switchPatternCmdCtor);

    int32_t count = fnPatCnt(t.model);
    if (t.patNr < 0 || t.patNr >= count) return false;
    void* pat  = fnPatByNr(t.model, t.patNr);
    void* node = *reinterpret_cast<void**>(static_cast<char*>(t.ev) + 0x38); // MPatternEvent vslot 75
    if (!pat || !node) return false;
    if (count >= kMaxPatterns) {
        g_host->log(g_host, CU_LOG_WARN,
                    "follows-event duplicate skipped for pattern %d: the project already has %d patterns (limit %d)",
                    t.patNr, count, kMaxPatterns);
        return false;
    }

    PatternBuf mod;
    PlanInfo info;
    PlanResult plan = planPattern(t.model, t.patNr, t.lenPPQ, maxCap, mod, info);
    if (plan == PlanResult::Skipped || (plan == PlanResult::Built && !mod.live)) return false;
    const int32_t srcSteps = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + 0x90);

    // Patterns live by value in the model's array (model+0x10..+0x18), so the append below can reallocate it and
    // leave `pat` dangling. Everything that is needed from the source is taken before it: the plain copy here,
    // the length above, and the Append command's own copy of the pattern. Nothing reads `pat` after the append.
    PatternBuf plain;
    if (plan != PlanResult::Built) plain.copyFrom(pat);

    // 1. Append a plain copy of the source pattern.
    void* app = fnNew(0x238);
    if (!app) return false;
    alignas(16) uint8_t emptyFStr[32]{};
    fnFStrCtor(emptyFStr);
    fnBaseCtor(app, t.model, emptyFStr);
    fnFStrDtor(emptyFStr);
    *reinterpret_cast<void**>(static_cast<char*>(app) + 0x00) = g_syms.vtAppendPatCmd0;
    *reinterpret_cast<void**>(static_cast<char*>(app) + 0x10) = g_syms.vtAppendPatCmd16;
    fnPatCopy(static_cast<char*>(app) + 0x58, pat);
    *reinterpret_cast<int32_t*>(static_cast<char*>(app) + 0x230) =
        *reinterpret_cast<const int32_t*>(static_cast<const char*>(t.model) + 0x70);
    if (!performAndAttach(action, app)) return false;

    int32_t newNr = fnPatCnt(t.model) - 1;
    if (newNr != count) {
        // Cannot happen below the pattern limit. The append is already in the action (undo removes the last
        // pattern), so stop here: no switch, no replace.
        g_host->log(g_host, CU_LOG_ERROR, "follows-event duplicate: pattern count %d -> %d after append", count, newNr + 1);
        return true;
    }

    // 2. Unroll / cut the copy to the event length (the original and its other events stay untouched). At an
    // unchanged length the Replace still goes in, with the plain copy: it is a kind 8 command, so on do, undo and
    // redo the selection is cleared while the new pattern is the active one, and keys of the previously active
    // pattern (other lane lengths) are never applied to it.
    const uint8_t* newContent = (plan == PlanResult::Built) ? mod.b : plain.b;
    if (!attachReplacePattern(action, t.model, newNr, newContent, false)) {
        g_host->log(g_host, CU_LOG_ERROR,
                    "follows-event duplicate: could not resize new pattern %d (left as a plain copy)", newNr);
    }

    // 3. Point this event at the copy.
    void* sw = fnNew(0x40);
    if (!sw) return true;
    fnSwitchCtor(sw, t.ev, node, newNr);
    if (!performAndAttach(action, sw)) {
        g_host->log(g_host, CU_LOG_ERROR, "follows-event duplicate: could not switch event to new pattern %d", newNr);
        return true;
    }
    g_host->log(g_host, CU_LOG_INFO,
                "follows-event duplicated pattern %d -> %d: %d -> %d steps (lenPPQ=%.1f)",
                t.patNr, newNr, srcSteps, plan == PlanResult::Built ? info.newSteps : srcSteps, t.lenPPQ);
    return true;
}

// Where the message being processed came from. A key-command nudge (Alt+Right = Nudge End Right, Alt+Shift+Left =
// Nudge End Left ...) is processed while its WM_SYSKEYDOWN is the current input message, so
// GetCurrentInputMessageSource reports the keyboard there: that is the one source that must not unroll. A drag
// commit is not reliably reported as a pointer (live: SendInput drags report "unavailable"), and programmatic
// commits report "unavailable" too, so everything but the keyboard is accepted.
enum class InputSource { Pointer, Keyboard, Unknown };

InputSource currentInputSource()
{
    int32_t forced = g_diagForceSource.load(std::memory_order_relaxed);
    if (forced == 1) return InputSource::Pointer;
    if (forced == 2) return InputSource::Keyboard;
    if (g_diagForceUnroll.load(std::memory_order_relaxed) != 0) return InputSource::Pointer; // resize from test code

    INPUT_MESSAGE_SOURCE src{};
    if (!GetCurrentInputMessageSource(&src)) return InputSource::Unknown;
    switch (src.deviceType) {
        case IMDT_MOUSE:
        case IMDT_PEN:
        case IMDT_TOUCH:
        case IMDT_TOUCHPAD:
            return InputSource::Pointer;
        case IMDT_KEYBOARD:
            return InputSource::Keyboard;
        default:
            return InputSource::Unknown;
    }
}

// Modifiers at the moment the resize is recorded: Alt alone = overwrite, Shift+Alt = duplicate (swapped by the
// swapAltShift setting, read live: the one place both are decided, so release, in place and the drag tip agree). Anything
// else (including Ctrl) leaves the resize exactly as Cubase does it.
bool readUnrollMode(UnrollMode& mode)
{
    bool shift = false;
    int32_t forced = g_diagForceUnroll.load(std::memory_order_relaxed);
    if (forced == 1 || forced == 2) {
        shift = forced == 2;
    } else {
        auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        if (!down(VK_MENU) || down(VK_CONTROL)) return false;
        shift = down(VK_SHIFT);
    }
    if (getSwapAltShift()) shift = !shift;
    mode = shift ? UnrollMode::Duplicate : UnrollMode::Overwrite;
    return true;
}

struct ReentryGuard {
    bool prev;
    ReentryGuard() : prev(g_inFollowsEvent) { g_inFollowsEvent = true; }
    ~ReentryGuard() { g_inFollowsEvent = prev; }
    ReentryGuard(const ReentryGuard&) = delete;
    ReentryGuard& operator=(const ReentryGuard&) = delete;
};

// Attaches the pattern commands for the resized events to the action: Alt changes a pattern once, to the longest
// length of its events; Shift+Alt gives every event its own copy.
void attachForTargets(void* action, const std::vector<ResizeTarget>& targets, UnrollMode mode)
{
    ReentryGuard guard;
    int32_t cap = getMaxPatternSteps();
    if (mode == UnrollMode::Duplicate) {
        // Every resized event gets its own copy at its own length.
        for (const auto& t : targets) attachDuplicate(action, t, cap);
    } else {
        // Events sharing a pattern: the pattern is changed once, to the longest of their new lengths,
        // so no resized event is cut shorter than it is.
        std::vector<ResizeTarget> perPattern;
        for (const auto& t : targets) {
            bool merged = false;
            for (auto& p : perPattern) {
                if (p.model == t.model && p.patNr == t.patNr) {
                    if (t.lenPPQ > p.lenPPQ) p.lenPPQ = t.lenPPQ;
                    merged = true;
                    break;
                }
            }
            if (!merged) perPattern.push_back(t);
        }
        for (const auto& p : perPattern) attachOverwrite(action, p.model, p.patNr, p.lenPPQ, cap);
    }
}

// Looks at the commands of a finished action and attaches the pattern commands to it.
void applyUnroll(void* action, UnrollMode mode)
{
    int32_t cnt = vcall<int32_t>(static_cast<char*>(action) + 0x18, 2);
    if (cnt > kMaxTopLevelCommands) {
        // A selection of > 255 pattern events can put one command per event into the action (the old 256 limit
        // skipped such resizes silently).
        g_host->log(g_host, CU_LOG_WARN,
                    "follows-event: action has %d commands (> %d), pattern change skipped", cnt, kMaxTopLevelCommands);
        return;
    }
    if (cnt <= 0) return;

    std::vector<ResizeTarget> targets;
    for (int32_t i = 0; i < cnt; ++i) {
        void** slot = vcall<void**>(static_cast<char*>(action) + 0x18, 10, i);
        if (!slot || !*slot) continue;
        void* fobj = static_cast<char*>(*slot) - 0x10;
        collectResizeTargets(fobj, 0, targets);
    }
    if (targets.empty()) return;
    g_unrolledByAddDone = true;

    InputSource src = currentInputSource();
    if (src == InputSource::Keyboard) {
        g_host->log(g_host, CU_LOG_INFO,
                    "follows-event: pattern event resized with Alt held by the keyboard (input source: keyboard), left as Cubase does it");
        return;
    }
    g_host->log(g_host, CU_LOG_DEBUG, "follows-event: unrolling, input source: %s",
                src == InputSource::Pointer ? "pointer" : "unavailable");

    attachForTargets(action, targets, mode);
}

uint8_t __fastcall hkUndoAddDoneAction(void* undoMgr, void* action)
{
    if (!isActive() || isExiting()) {
        return g_origUndoAddDone(undoMgr, action);
    }
    UnrollMode mode = UnrollMode::Overwrite;
    if (action && getFollowEventLength() && !g_inFollowsEvent && readUnrollMode(mode)) {
        try {
            applyUnroll(action, mode);
        } catch (...) {
            // The resize itself must always be recorded, whatever went wrong while attaching the pattern commands.
            g_host->log(g_host, CU_LOG_ERROR, "follows-event: exception while attaching pattern commands, resize left as is");
        }
    }
    return g_origUndoAddDone(undoMgr, action);
}

// In place: an edge size drag that ends at the old size (pressed and released without moving, or moved and brought
// back) records no resize, because GSizeManipulator::endManipulation (vslot 26, 0x36844F0) returns before it builds
// the "Interpret" action when the new and old size rects are equal. Alt (Shift+Alt) at that moment is the only
// signal left, so the pattern commands go into an action of their own ("Edit" / "Size", like the resize's).
//
// PSizeEventManipulator (Project window, Cubase 16.0.5.174): +0x18 controller (the track view list), +0xA8 flags
// (bit 0 = start edge, bit 2 = end edge), +0x180 / +0x188 vector of entries whose +0x08 is the MEvent being sized.
constexpr size_t kManipController   = 0x18;
constexpr size_t kManipFlags        = 0xA8;
constexpr size_t kManipEntries      = 0x180; // begin, end
constexpr size_t kManipLiveEntries  = 0x1A0; // int32: entries updated while dragging (the first ones; the rest only at the end)
constexpr size_t kEntryEvent        = 0x08;
constexpr size_t kControllerViewMap = 0x138; // TrackViewList::getDocContext argument
constexpr int    kVslotNewSize      = 32;    // fills the 4 ints endManipulation sends as "NewSize"
constexpr int    kVslotOldSize      = 33;    // ... and "OldSize"
constexpr int    kVslotManipulate   = 25;    // the drag loop
constexpr int    kVslotUndoAdd      = 4;     // GUndoManager: add an already performed action (0x2721450 does this)
constexpr int    kMaxInPlaceEvents  = 4096;

// Cubase's own "Edit" / "Size" strings (what endManipulation passes to the GAction constructor).
constexpr uintptr_t kRvaStrEdit = 0x41A0C78;
constexpr uintptr_t kRvaStrSize = 0x41A3774;

using EndManipulationFn = uint8_t (__fastcall*)(void* manip);
using GActionCtorFn     = void*   (__fastcall*)(void* self, const char* category, const char* name);
using DocContextFn      = void*   (__fastcall*)(void* viewMap);
using GActionUndoFn     = uint8_t (__fastcall*)(void* action);

EndManipulationFn g_origEndManip = nullptr;

// What the hook needs to know about the manipulator. Read under SEH (below): the layout is only known for the
// Project window's PSizeEventManipulator, and an AV here must not reach Cubase's drag handling.
struct ManipFacts {
    bool    match;        // vtable slot 25 is PSizeEventManipulator::manipulate
    bool    rightEdge;
    bool    rectChanged;
    int32_t entries;      // events being sized
    int32_t liveEntries;  // how many of them the drag keeps up to date while it runs (+0x1A0, 20 from the constructor)
};

// SEH helpers: plain functions without C++ objects with destructors.
bool sehReadManipFacts(void* manip, ManipFacts* f)
{
    __try {
        f->match = f->rightEdge = f->rectChanged = false;
        f->entries = f->liveEntries = 0;
        void** vt = *reinterpret_cast<void***>(manip);
        if (!vt || vt[kVslotManipulate] != g_syms.sizeEventManipulate) return true;
        f->match = true;
        uint32_t flags = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(manip) + kManipFlags);
        f->rightEdge = (flags & 1) == 0 && (flags & 4) != 0; // the start edge is never unrolled
        int32_t a[4] = {}, b[4] = {};
        vcall<void>(manip, kVslotNewSize, a);
        vcall<void>(manip, kVslotOldSize, b);
        f->rectChanged = std::memcmp(a, b, sizeof a) != 0;
        void** beg = *reinterpret_cast<void***>(static_cast<char*>(manip) + kManipEntries);
        void** end = *reinterpret_cast<void***>(static_cast<char*>(manip) + kManipEntries + 8);
        f->entries = (beg && end >= beg) ? static_cast<int32_t>(end - beg) : 0;
        f->liveEntries = *reinterpret_cast<const int32_t*>(static_cast<const char*>(manip) + kManipLiveEntries);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Collects the MPatternEvent entries of the manipulator (mixed selections hold other event kinds). Returns the count,
// -1 when reading faulted.
int sehCollectPatternEvents(void* manip, void** out, int cap)
{
    __try {
        void** beg = *reinterpret_cast<void***>(static_cast<char*>(manip) + kManipEntries);
        void** end = *reinterpret_cast<void***>(static_cast<char*>(manip) + kManipEntries + 8);
        if (!beg || end < beg) return 0;
        int n = 0;
        for (void** e = beg; e != end && n < cap; ++e) {
            if (!*e) continue;
            void* ev = *reinterpret_cast<void**>(static_cast<char*>(*e) + kEntryEvent);
            if (ev && isTypeOf(ev, "MPatternEvent")) out[n++] = ev;
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool sehReadEventLength(void* ev, double* len)
{
    __try {
        *len = *reinterpret_cast<const double*>(static_cast<const char*>(ev) + 0x50);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The controller (the Project window's track view list) the manipulator was started from, nullptr when reading faulted.
void* sehReadManipController(void* manip)
{
    __try {
        return *reinterpret_cast<void**>(static_cast<char*>(manip) + kManipController);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// The document's undo manager, found through the controller's context like the resize's own action does it
// (0x271F440 / 0x2721450). The global manager the native code falls back to is not used: it outlives the project
// while the pattern commands hold pointers into it. nullptr when the document path does not give one.
void* findDocUndoManager(void* manip)
{
    void* ctl = *reinterpret_cast<void**>(static_cast<char*>(manip) + kManipController);
    if (!ctl) return nullptr;
    void* ctx = reinterpret_cast<DocContextFn>(g_syms.trackViewDocContext)(static_cast<char*>(ctl) + kControllerViewMap);
    if (!ctx) return nullptr;
    void* doc = *reinterpret_cast<void**>(static_cast<char*>(ctx) + 0x178);
    if (!doc) return nullptr;
    return *reinterpret_cast<void**>(static_cast<char*>(doc) + 0xC0);
}

// Cubase's own string at the RVA when it still reads as expected (offset protection already pins the build).
const char* cubaseString(uintptr_t rva, const char* expected)
{
    const char* p = reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + rva);
    return std::strcmp(p, expected) == 0 ? p : expected;
}

// Holds the one reference of a freshly built GAction; released on every way out.
struct ActionRef {
    void* a;
    explicit ActionRef(void* action) : a(action) {}
    ~ActionRef() { if (a) vcall<void>(a, 2); }
    ActionRef(const ActionRef&) = delete;
    ActionRef& operator=(const ActionRef&) = delete;
};

void applyInPlace(void* manip, UnrollMode mode, const std::vector<ResizeTarget>& targets)
{
    if (currentInputSource() == InputSource::Keyboard) return;
    void* mgr = findDocUndoManager(manip);
    if (!mgr) {
        g_host->log(g_host, CU_LOG_WARN, "follows-event: in-place unroll skipped, no document undo manager");
        return;
    }
    g_host->log(g_host, CU_LOG_DEBUG, "follows-event: in-place %s, %d pattern event(s), document undo manager %p",
                mode == UnrollMode::Duplicate ? "duplicate" : "overwrite", static_cast<int>(targets.size()), mgr);

    auto fnNew = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    void* action = fnNew(0xC0);
    if (!action) return;
    reinterpret_cast<GActionCtorFn>(g_syms.gactionCtor)(action, cubaseString(kRvaStrEdit, "Edit"),
                                                        cubaseString(kRvaStrSize, "Size"));
    ActionRef ref(action);

    // Whatever was performed before an exception still has to be recorded, so the commit below runs either way.
    try {
        attachForTargets(action, targets, mode);
    } catch (...) {
        g_host->log(g_host, CU_LOG_ERROR, "follows-event: exception while attaching in-place pattern commands");
    }

    // The commands are already performed (performAndAttach), so the action only has to be recorded; an empty one
    // (pattern already at the event length, limits) is dropped.
    int32_t cnt = vcall<int32_t>(static_cast<char*>(action) + 0x18, 2);
    if (cnt <= 0) return;
    bool recorded;
    {
        ReentryGuard guard; // the undo manager runs addDoneAction on it, which would look for a resize in it
        recorded = vcall<uint8_t>(mgr, kVslotUndoAdd, action) != 0;
    }
    g_host->log(g_host, CU_LOG_DEBUG, "follows-event: in-place action with %d command(s), undo manager returned %d",
                static_cast<int>(cnt), recorded ? 1 : 0);
    if (!recorded) {
        // Refused (undo disabled, or inside an undo / redo): do not leave a change without an undo record.
        reinterpret_cast<GActionUndoFn>(g_syms.gactionUndo)(action);
        g_host->log(g_host, CU_LOG_WARN, "follows-event: undo manager refused the in-place action, change reverted");
    }
}

uint8_t __fastcall hkEndManipulation(void* manip)
{
    UnrollMode mode = UnrollMode::Overwrite;
    std::vector<ResizeTarget> targets; // lengths as they are before the original runs
    bool candidate = false, rectChanged = false;
    if (manip && isActive() && !isExiting() && getFollowEventLength() && !g_inFollowsEvent) {
        ManipFacts f{};
        if (sehReadManipFacts(manip, &f) && f.match && f.rightEdge && readUnrollMode(mode)) {
            void* evs[kMaxInPlaceEvents];
            int n = sehCollectPatternEvents(manip, evs, kMaxInPlaceEvents);
            if (n > 0) {
                try {
                    for (int i = 0; i < n; ++i) addPatternTarget(evs[i], targets);
                } catch (...) {
                    targets.clear();
                }
            }
            candidate = !targets.empty();
            rectChanged = f.rectChanged;
        }
    }
    g_unrolledByAddDone = false;
    uint8_t r = g_origEndManip(manip);
    if (g_highlightOn) highlightClear(); // the size is settled (or was cancelled): nothing left to warn about
    dragMemosForget();
    if (candidate && r && !isExiting()) {
        // Rects equal: the original recorded nothing. Rects differ but every length is back where it was (a drag
        // that came back to within a pixel or two of the start, snapped to the same length): the original records a
        // resize with no length change, which the undo action path does not unroll either (g_unrolledByAddDone).
        bool go = !rectChanged;
        if (rectChanged && !g_unrolledByAddDone) {
            go = true;
            for (const auto& t : targets) {
                double now = 0.0;
                if (!sehReadEventLength(t.ev, &now) || !nearlyEqual(now, t.lenPPQ)) { go = false; break; }
            }
        }
        if (go) {
            try {
                applyInPlace(manip, mode, targets);
            } catch (...) {
                g_host->log(g_host, CU_LOG_ERROR, "follows-event: exception during in-place unroll");
            }
        }
    }
    return r;
}

// --- Drag tip: what the Project window size drag in progress would do to the other events of the pattern. The text
// itself is sizing_tip.cpp's; this is the part that knows the drag (PSizeEventManipulator) and the pattern planners.
// All of it runs on the UI thread, inside the drag loop.
constexpr int kMaxTipEvents = 512; // events resized together; more than that and the tip stays out of it

using ManipulateFn = uint64_t (__fastcall*)(void* manip);
ManipulateFn g_origManipulate = nullptr;

void* g_dragManip = nullptr; // the size drag in progress, null outside the drag loop
bool  g_inPlaceOn = false;   // the in-place trigger (hkEndManipulation) is installed: a drag back at its start can still unroll

// The events that share the dragged event's pattern, as far as the drag is concerned: worked out once per drag, so the
// part that runs on every mouse move only reads their lengths.
struct OthersMemo {
    void*               manip = nullptr;
    void*               ev    = nullptr;
    std::vector<double> otherLens; // length of every event using the pattern that the drag does not resize
    std::vector<void*>  otherEvs;  // the same events, in the same order (the highlight paints them)
    std::vector<void*>  group;     // the resized events that use the same pattern (Alt sizes it once, to the longest)
};
// The last dry plan of every (model, pattern) the drag asks about: a drag moves on in snapped steps, so the planner (it
// still reads the whole lane layout) only has to run again when the length it is asked for changes, and a drag over several
// patterns does not make them throw each other's plan out.
struct PlanMemo {
    void*      model  = nullptr;
    int32_t    patNr  = -1;
    int32_t    cap    = 0;
    double     len    = 0.0;
    PlanResult result = PlanResult::Skipped;
    PlanInfo   info;
};
// One entry per event the preview was asked about: the tip asks about the one under the cursor, the highlight about the
// first event of every pattern the drag resizes (a few at most).
// The others memo must hold every highlight group (kMaxHighlightGroups, 16) plus the hovered event, or the 17th key
// evicts the oldest on every pixel and each refresh recomputes everything.
constexpr size_t kMaxOthersMemos = 32;
constexpr size_t kMaxPlanMemos   = 16;
std::vector<OthersMemo> g_othersMemos;
std::vector<PlanMemo>   g_planMemos;

void forgetTipMemos()
{
    g_othersMemos.clear();
    g_planMemos.clear();
}

// The drag memos belong to one drag: they are dropped when the drag loop starts and ends (hkManipulate) and when it is torn
// down (hkEndManipulation, PSizeEventManipulator's destructor), so a manipulator allocated at the same address again never
// finds the last drag's lists. The acceptance tests have no loop: highlightDiagRefresh drops them when the stand-in changes.
void*    g_memoManip = nullptr;
uint64_t g_diagRefreshTick = 0; // acceptance tests only (highlightDiagRefresh)

void refreshHighlightImpl(void* manip);

// The highlight of the drag in progress; false on a fault (what was published stays as it is).
bool refreshHighlight(void* manip)
{
    __try {
        refreshHighlightImpl(manip);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_planDry = false; // a fault inside the dry plan skips its reset
        return false;
    }
}

uint64_t __fastcall hkManipulate(void* manip)
{
    // A stand-in left behind by an aborted acceptance test must not outlive the next real drag, so the drag does not
    // restore what was there before it.
    g_dragManip = manip;
    g_memoManip = nullptr;
    forgetTipMemos();
    struct Scope {
        // The highlight goes with the loop too: on cancel the manipulator's destructor hook is what clears it otherwise,
        // and a late or missing destructor must not leave frames behind.
        ~Scope() { g_dragManip = nullptr; g_memoManip = nullptr; forgetTipMemos(); if (g_highlightOn) highlightClear(); }
    } scope;
    // This is the whole modal drag loop: the highlight is kept up to date from inside it (dragMoveTick, called after each
    // size feedback update), not after it returns.
    return g_origManipulate(manip);
}

// The MPatternEvents of the track that use pattern patNr, not counting the `nExcl` events in `excl`: their lengths go to
// `lens`. Walks the track's event list the way MMidiTrackEvent::collectPatternEvents (0x26E5AE0) does, without its
// std::vector. -1 when reading faulted.
int sehCollectPatternUsers(void* trk, int32_t patNr, void* const* excl, int nExcl, std::vector<double>* lens, std::vector<void*>* evs)
{
    __try {
        void* list = vcall<void*>(trk, 0x230 / 8);
        if (!list) return 0;
        void* it = vcall<void*>(list, 0xE8 / 8, static_cast<int32_t>(0));
        if (!it) return 0;
        int count = 0;
        for (int guard = 0; guard < 4 * 1000 * 1000 && !vcall<uint8_t>(static_cast<char*>(it) + 0x10, 0x20 / 8); ++guard) {
            void* e = vcall<void*>(it, 200 / 8);
            if (!e || !isTypeOf(e, "MPatternEvent")) continue;
            if (*reinterpret_cast<const int32_t*>(static_cast<const char*>(e) + 0x60) != patNr) continue;
            bool skip = false;
            for (int i = 0; i < nExcl; ++i) {
                if (excl[i] == e) { skip = true; break; }
            }
            if (skip) continue;
            lens->push_back(*reinterpret_cast<const double*>(static_cast<const char*>(e) + 0x50));
            evs->push_back(e);
            ++count;
        }
        vcall<void>(it, 0x10 / 8);
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// What the resize would do to the pattern: the same planners as the resize itself, stopped before they copy the pattern.
PlanResult dryPlan(void* model, int32_t patNr, double lenPPQ, PlanInfo& info)
{
    int32_t cap = getMaxPatternSteps();
    PlanMemo* slot = nullptr;
    for (PlanMemo& m : g_planMemos) {
        if (m.model == model && m.patNr == patNr) { slot = &m; break; }
    }
    if (slot && slot->cap == cap && slot->len == lenPPQ) {
        info = slot->info;
        return slot->result;
    }
    struct Dry {
        Dry() { g_planDry = true; }
        ~Dry() { g_planDry = false; }
    } dry;
    PatternBuf unused;
    info = PlanInfo{};
    PlanResult r = planPattern(model, patNr, lenPPQ, cap, unused, info);
    if (!slot) {
        if (g_planMemos.size() >= kMaxPlanMemos) g_planMemos.erase(g_planMemos.begin());
        g_planMemos.emplace_back();
        slot = &g_planMemos.back();
    }
    *slot = PlanMemo{ model, patNr, cap, lenPPQ, r, info };
    return r;
}

// The events that share `ev`'s pattern and that the drag does not resize, worked out once per drag and event. nullptr when
// the track's event list could not be read.
const OthersMemo* othersMemoFor(void* manip, void* ev, void* trk, int32_t patNr)
{
    for (const OthersMemo& m : g_othersMemos) {
        if (m.manip == manip && m.ev == ev) return &m;
    }
    // The events resized together (the grabbed one is one of them).
    void* sized[kMaxTipEvents + 1];
    int n = sehCollectPatternEvents(manip, sized, kMaxTipEvents);
    if (n < 0 || n >= kMaxTipEvents) return nullptr;
    bool listed = false;
    for (int i = 0; i < n; ++i) listed = listed || sized[i] == ev;
    if (!listed) sized[n++] = ev;

    OthersMemo m;
    m.manip = manip;
    m.ev    = ev;
    if (sehCollectPatternUsers(trk, patNr, sized, n, &m.otherLens, &m.otherEvs) < 0) return nullptr;
    for (int i = 0; i < n; ++i) {
        void* e = sized[i];
        void* t2 = nullptr; void* m2 = nullptr; int32_t p2 = -1;
        if (e == ev || (patternEventModel(e, t2, m2, p2) && t2 == trk && p2 == patNr)) m.group.push_back(e);
    }
    if (g_othersMemos.size() >= kMaxOthersMemos) g_othersMemos.erase(g_othersMemos.begin());
    g_othersMemos.push_back(std::move(m));
    return &g_othersMemos.back();
}

// What the drag in progress would do to the events that share `ev`'s pattern. `affected`, when given, receives the events
// that would sound different (out.changes; empty otherwise). `group`, when given, receives the resized events that use the
// same pattern.
bool dragImpactFor(void* manip, const ManipFacts& f, UnrollMode mode, void* ev, DragImpact& out,
                   std::vector<void*>* affected, const std::vector<void*>** group)
{
    // Back at the size it started with: only the in-place trigger would still do something on release.
    if (!f.rectChanged && !g_inPlaceOn) return false;
    // The drag keeps only its first entries' lengths up to date while it runs; with more, the lengths read below are stale.
    if (f.entries > f.liveEntries) return false;
    if (!isTypeOf(ev, "MPatternEvent")) return false;

    void* trk = nullptr; void* model = nullptr; int32_t patNr = -1;
    if (!patternEventModel(ev, trk, model, patNr)) return false;

    const OthersMemo* omp = othersMemoFor(manip, ev, trk, patNr);
    if (!omp) return false;
    const OthersMemo& om = *omp;
    if (group) *group = &om.group;
    const int32_t others = static_cast<int32_t>(om.otherLens.size());

    out = DragImpact{};
    out.duplicate = mode == UnrollMode::Duplicate;

    // Alt changes the pattern once, to the longest of the resized events that share it (attachForTargets).
    double lenMax = 0.0;
    for (void* e : om.group) {
        double len = 0.0;
        if (!sehReadEventLength(e, &len)) return false;
        lenMax = std::max(lenMax, len);
    }
    PlanInfo info;
    PlanResult r = dryPlan(model, patNr, lenMax, info);

    if (out.duplicate) {
        // Shift+Alt leaves the others alone, but the copy has to be possible: attachDuplicate refuses at the pattern
        // limit and where the planner skips.
        auto fnPatCnt = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getPatternCount);
        if (r == PlanResult::Skipped || fnPatCnt(model) >= kMaxPatterns) return false;
        out.others = others;
        return true;
    }

    // Alt: the pattern changes when it is cut, or grown to something that is not a whole number of its own lengths
    // (growing by whole lengths repeats exactly what they play). An event is only affected when it plays past the new
    // length: when cut, what is left is the start of the old loop; when grown, the lanes loop on their own length and
    // the new steps repeat the old loop, so the sound only differs once the new, longer loop restarts.
    bool changes = r == PlanResult::Built &&
                   (info.truncated || info.oldSteps <= 0 || info.newSteps % info.oldSteps != 0);
    if (!changes) { out.others = others; return true; }
    // changeFrom: the new length, for a grow and for a cut (an event that ends before it sounds the same).
    const double keep = info.changeFrom;
    int32_t affectedCount = 0;
    for (size_t i = 0; i < om.otherLens.size(); ++i) {
        if (om.otherLens[i] > keep + 1e-6) {
            ++affectedCount;
            if (affected) affected->push_back(om.otherEvs[i]);
        }
    }
    out.others  = affectedCount;
    out.changes = affectedCount > 0;
    return true;
}

// The facts every preview needs: Alt state, a size drag of the Project window on its right edge. False when there is
// nothing to say.
bool dragPreviewGate(void* manip, UnrollMode& mode, ManipFacts& f)
{
    if (!manip || !isActive() || isExiting() || !getFollowEventLength()) return false;
    if (!readUnrollMode(mode)) return false;
    return sehReadManipFacts(manip, &f) && f.match && f.rightEdge;
}

bool previewDragImpactImpl(void* ev, DragImpact& out)
{
    void* manip = g_dragManip;
    UnrollMode mode = UnrollMode::Overwrite;
    ManipFacts f{};
    if (!ev || !dragPreviewGate(manip, mode, f)) return false;
    return dragImpactFor(manip, f, mode, ev, out, nullptr, nullptr);
}

// The highlight of the drag in progress, refreshed from inside the drag loop on every size feedback update (dragMoveTick):
// in overwrite mode, every event that would sound different, over all the patterns the drag resizes; anything else
// (duplicate, no modifier, a drag that is not a right-edge size drag of a pattern event) clears it.
constexpr int kMaxHighlightGroups = 16;

void refreshHighlightImpl(void* manip)
{
    UnrollMode mode = UnrollMode::Overwrite;
    ManipFacts f{};
    std::vector<void*> affected;
    if (dragPreviewGate(manip, mode, f) && mode == UnrollMode::Overwrite) {
        void* sized[kMaxTipEvents + 1];
        int n = sehCollectPatternEvents(manip, sized, kMaxTipEvents);
        if (n >= 0 && n < kMaxTipEvents) {
            std::vector<void*> covered; // events that belong to a pattern already looked at
            int groups = 0;
            for (int i = 0; i < n && groups < kMaxHighlightGroups; ++i) {
                if (std::find(covered.begin(), covered.end(), sized[i]) != covered.end()) continue;
                DragImpact impact;
                const std::vector<void*>* group = nullptr;
                ++groups;
                if (!dragImpactFor(manip, f, mode, sized[i], impact, &affected, &group)) {
                    covered.push_back(sized[i]);
                    continue;
                }
                if (group) covered.insert(covered.end(), group->begin(), group->end());
            }
        }
    }
    void* list = nullptr;
    if (!affected.empty()) list = sehReadManipController(manip);
    highlightPublish(manip, list, affected.empty() ? nullptr : affected.data(), static_cast<int32_t>(affected.size()));
}

} // namespace

bool initDragImpact()
{
    if (!g_syms.sizeEventManipulate) return false;
    int rc = g_host->hookSymbol(g_host, "PSizeEventManipulator::manipulate",
                                (void*)&hkManipulate, (void**)&g_origManipulate);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_WARN, "hookSymbol(PSizeEventManipulator::manipulate) failed: rc=%d, drag tip off", rc);
        return false;
    }
    g_highlightOn = initHighlight(); // logs why it stays off; the tip does not depend on it
    return true;
}

// Reads the event under the drag; false when there is nothing to say (no Alt, no size drag in progress, anything
// unexpected): the caller leaves the native text alone.
bool previewDragImpact(void* ev, DragImpact* out)
{
    __try {
        return previewDragImpactImpl(ev, *out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_planDry = false; // a fault inside the dry plan skips its reset
        return false;
    }
}

// Called from the size feedback (PSizingStringFeedback::getString, sizing_tip.cpp) after Cubase has moved the events to the
// size of this loop iteration, so the highlight follows the drag, the modifier keys included (the loop runs the update
// on every iteration once the mouse has moved, not only when it moves again). The feedback itself (phase 2) only runs when
// the mouse point changes, so a modifier change without a horizontal move takes effect on the next move.
void dragMoveTick()
{
    void* manip = g_dragManip;
    if (!manip || !g_highlightOn) return;
    if (!refreshHighlight(manip)) highlightClear();
}

// Acceptance tests have no drag: they stand in for the size drag the tip looks at (null = none).
void tipDiagSetManip(void* manip)
{
    g_dragManip = manip;
    g_memoManip = nullptr;
    forgetTipMemos();
}

// Acceptance tests have no drag loop either: this is the refresh dragMoveTick does on every feedback update, on the
// stand-in (null clears). The stand-in's controller is the track view list whose events are repainted.
void highlightDiagRefresh(void* manip)
{
    if (!manip) { highlightClear(); return; }
    if (!g_highlightOn) return;
    // A stand-in lives at the same address from one test command to the next (a real drag forgets at its loop's start and
    // end): a pause since the last refresh, or another stand-in, starts a drag of its own.
    uint64_t now = GetTickCount64();
    if (g_memoManip != manip || now - g_diagRefreshTick > 1500) forgetTipMemos();
    g_memoManip = manip;
    g_diagRefreshTick = now;
    if (!refreshHighlight(manip)) highlightClear();
}

void dragMemosForget()
{
    g_memoManip = nullptr;
    forgetTipMemos();
}

bool initFollowsEvent()
{
    int rc = g_host->hookSymbol(g_host, "GUndoManager::addDoneAction",
                                (void*)&hkUndoAddDoneAction, (void**)&g_origUndoAddDone);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_ERROR, "hookSymbol(GUndoManager::addDoneAction) failed: rc=%d", rc);
        return false;
    }

    // The in-place hook needs four optional symbols; without them (or without its hook) the rest of follows-event
    // stays as it is.
    if (!g_syms.sizeEventManipulate || !g_syms.gactionCtor || !g_syms.trackViewDocContext || !g_syms.gactionUndo) {
        g_host->log(g_host, CU_LOG_WARN, "follows-event: in-place symbols unresolved, in-place trigger off");
        g_host->log(g_host, CU_LOG_INFO, "follows-event initialized (GUndoManager::addDoneAction)");
        return true;
    }
    rc = g_host->hookSymbol(g_host, "GSizeManipulator::endManipulation",
                            (void*)&hkEndManipulation, (void**)&g_origEndManip);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_WARN, "hookSymbol(GSizeManipulator::endManipulation) failed: rc=%d, in-place trigger off", rc);
        g_host->log(g_host, CU_LOG_INFO, "follows-event initialized (GUndoManager::addDoneAction)");
        return true;
    }
    g_inPlaceOn = true;
    g_host->log(g_host, CU_LOG_INFO,
                "follows-event initialized (GUndoManager::addDoneAction, GSizeManipulator::endManipulation)");
    return true;
}

} // namespace currentern
