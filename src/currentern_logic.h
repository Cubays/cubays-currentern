#pragma once

// Currentern's decisions as plain data: no Cubase function, no host call, no Windows header. The adapter (src/cubase/)
// reads what they need out of Cubase's memory, the mod calls these and the adapter applies the result. Offline tests:
// tests/currentern_selftest.cpp.
//
// Memory layouts these functions work on are Cubase's own data, not code: a lane's step buffer and an AutoLane / CC lane's
// entries, named in cubase/pattern_data.h (rows of the touchpoint table).

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "cubase/pattern_data.h"

namespace currentern {

constexpr int32_t kMinCapSteps  = 128;
constexpr int32_t kDefaultSteps = 2048;
constexpr int32_t kHardMaxSteps = 16384;
// Selection key layout: lane (0..65535) + chunk * 0x10000, 128 steps per chunk.
constexpr int32_t kMaxSelectionSteps = 65536;

constexpr size_t  kStepSize                  = cubase::off::Step::size;
constexpr int32_t kMaxTieSteps               = 127;
constexpr int32_t kStepResFitToPatternLength = 0x12; // 18: Pattern::getLaneStepDur
constexpr int32_t kMaxPatterns               = 1000; // PatternEditorModel::appendPattern silently refuses at >= 1000

// --- Settings and step-count limits (cubase/pattern_editor.cpp, currentern.cpp) --------------------------------------

int32_t clampMaxSteps(int32_t v);                                  // the maxPatternSteps setting: 128..16384
bool    stepCountInHardRange(int32_t n);                           // the model setters: 1..kHardMaxSteps
int32_t effectiveStepLimit(int32_t cur, int32_t cap);              // min(kHardMaxSteps, max(cur, cap)): box max / command limit
bool    stepCountAllowed(int32_t n, int32_t cur, int32_t cap);     // createSetNrOfStepsCommand: 1..effectiveStepLimit

// --- Swing, lcm, tolerance -------------------------------------------------------------------------------------------

int64_t safeLcm(int64_t a, int64_t b, int64_t limit);              // limit + 1 when it exceeds `limit` or an argument is <= 0
// Copies placed at a multiple of `length` keep their swing only when length is a multiple of the period (2, or 3 for
// triplet resolutions 6..11; Fit-to-Pattern-Length lanes always use 2).
bool    swingKeepsPhase(int32_t length, int32_t res, bool fitLane);
bool    nearlyEqual(double a, double b);

// --- Tie logic on a lane's step buffer (tie_guard.cpp, cubase/pattern.cpp) -------------------------------------------
// A tie of N steps (N >= 2) is the run head, head+1 ... head+N-1 (mod the lane length) where step k holds (tieLength N,
// tieIndex k). An untied step holds (1, 0).

// A plain, silent step with the values the native tie repair writes into the steps it frees (0x34F9E60 on 16.0.10.208);
// `defValue` is its default +0x08 value (1.0, or the default velocity of a velocity pattern).
void writePlainStep(uint8_t* step, double defValue);

struct SimStep { uint8_t a; int32_t l, i; };

// The native shrink of one lane to m steps (Pattern::resizeLaneRepairTies, shrink branch), reduced to what decides where
// it reads and writes: the (active, tieLength, tieIndex) of every step. `oob` is set as soon as any index it computes lies
// outside the lane. Index arithmetic keeps the native signed 32-bit semantics (% truncates toward zero).
class NativeShrinkSim {
public:
    std::vector<SimStep> L;
    bool oob = false;
    bool shrinkStaysInside(int32_t m); // true when the shrink to m steps (0 < m < size) stays inside the lane

private:
    bool bad(int64_t j);
    static int32_t cmod(int32_t a, int32_t b) { return a % b; }
    void    f3bb0(int32_t start, int32_t length, int32_t src); // native tie write (start, length, src)
    int32_t f05e0(int32_t p);                                  // last step of the tie that step p belongs to
    void    plain(int32_t j);
    void    f3250(int32_t p2, int32_t p3, int32_t p4, int32_t mode); // tie repair at a position (p2 == p4 on every call of the shrink)
    void    f3e10(int32_t p5);                                 // the tie that ends at the new last step
};

// Makes the tie data of one lane's steps (n steps of 0x50 bytes) safe for the native resize: complete ties of up to 127 steps
// and incomplete ones native code wrote itself stay, data native code cannot write (and, for a shrink to `shrinkTo` steps
// that would index below the lane, any incomplete tie) becomes plain steps (steps that sound stay active). Returns the
// number of steps it changed. `strictOut` (optional) receives whether the shrink case had to touch incomplete ties.
int32_t repairLaneTiesData(uint8_t* steps, int32_t n, double defValue, int32_t shrinkTo, bool* strictOut);
int32_t repairLaneTies(uint8_t* steps, int32_t n, double defValue = 1.0, int32_t shrinkTo = 0);

// Ends the ties of one lane (n steps) that cross the Alt cut to nl steps (0 < nl < n) at the cut: a tie whose head lies in [0, nl) and
// whose run reaches past nl becomes the tie head .. nl-1 (a plain note when that is one step) instead of wrapping to the start of the
// lane as the native shrink writes it. Returns the number of ties changed.
int32_t endCrossingTies(uint8_t* steps, int32_t n, double defValue, int32_t nl);

// Orphan clear of one lane (n steps) that an Alt cut is about to cut to nl steps (0 < nl < n): sets in clr (n bytes, zeroed by the
// caller) the silent tie continuation steps of [0, nl) whose repair by the native cut would silence a step of [0, nl) or turn a
// single step into a longer tie. false: some change remains (clr is extended as far as it goes).
bool clearTieOrphans(const uint8_t* steps, int32_t n, double defValue, int32_t nl, uint8_t* clr);

// What an Alt cut does to one lane's copy before the native cut: the crossing ties end at the cut (unless `wrapTies`), the
// orphan clear when `clearOrphans`.
struct LaneCutPrep {
    int32_t tiesEnded      = 0;
    int32_t orphansCleared = 0;
    bool    fragmentLeft   = false; // clearOrphans: a tie fragment in the new length is still repaired by the native cut
};
LaneCutPrep prepareLaneCut(uint8_t* steps, int32_t curL, int32_t nl, double defValue, bool wrapTies, bool clearOrphans);

// Sanitizes tie metadata after cyclical loop repetition dst[i] = src[i % oldSteps] for i in [oldSteps, newSteps).
void sanitizeSeamTies(uint8_t* stepsBase, int32_t oldSteps, int32_t newSteps);

// A grown StepLane (already resized natively to newL steps, the new steps uninitialised copies): fills steps [curL, newL)
// from the cyclic source; direction 2 (alternating) mirrors the odd copies, and their tie index with them.
void fillGrownStepLane(uint8_t* stepsBase, int32_t curL, int32_t newL, int32_t dir);
// The same for an AutoLane / CC lane (entries of 0x10 bytes).
void fillGrownEntryLane(uint8_t* elems, int32_t curA, int32_t targetA, int32_t effDir);

// --- Planners (follows_event.cpp) ------------------------------------------------------------------------------------

struct LaneShape {
    const uint8_t* steps = nullptr; // the lane's step buffer (0x50 bytes per step), read only
    int32_t        curL  = 0;
    int32_t        res   = 0;
    int32_t        dir   = 0;
    double         swing = 0.0;
};

// What the planners need to know about one Pattern, read from Cubase's memory by the caller.
struct PatternShape {
    int32_t                mode  = 0;   // 0: step pattern, else velocity pattern
    int32_t                steps = 0;
    int32_t                res   = 0;
    int32_t                dir   = 0;
    double                 swing = 0.0;
    std::vector<LaneShape> lanes;
    std::vector<int32_t>   autoLen;     // entries per AutoLane
    std::vector<int32_t>   autoBound;   // bound StepLane of every AutoLane, < 0: none (PatternEditorModel::getAutoLaneBoundStepLane)
    std::vector<int32_t>   ccLen;       // entries per CC lane
};

enum class PlanResult { NoChange, Built, Skipped };
enum class PlanKind   { None, Grow, Cut };

struct PlanInfo {
    int32_t oldSteps    = 0;
    int32_t newSteps    = 0;
    bool    truncated   = false;
    bool    fitScaled   = false;
    double  stepDur     = 0.0; // PPQ of one pattern step (the drag tip compares event lengths with it)
    // From this event length on (PPQ) an event of the pattern plays something other than before: the new loop is shorter
    // than the old one from there. Infinity: nothing changes.
    double  changeFrom  = std::numeric_limits<double>::infinity();
    int32_t orphansCleared = 0; // truncated, "clear leftover tie steps" on: silent tie steps made plain before the cut
    int32_t tiesEnded   = 0;    // truncated: ties that crossed the cut and now end at it
};

struct PatternPlan {
    PlanResult result = PlanResult::Skipped;
    PlanKind   kind   = PlanKind::None;
    PlanInfo   info;
    // Per StepLane: the length it gets (grow: > curL; cut: < curL), 0 = the lane keeps its own loop.
    std::vector<int32_t> laneTarget;
    std::vector<int32_t> laneDir;    // the lane's play direction (grow: needed for the copies)
    std::vector<int32_t> autoTarget; // per AutoLane, 0 = not resized
    std::vector<int32_t> autoDir;    // grow: the direction its copies follow
    std::vector<int32_t> ccTarget;   // per CC lane, 0 = not resized
    int32_t patDir = 0;              // grow: direction of the global lanes' copies
    std::vector<std::string> warnings; // what the caller logs (never for a dry plan), in the order they came up
};

using StepResToPPQFn = double (*)(int32_t resolution);

// Decides what one event's pattern needs for the event length lenPPQ: grown (unrolled), cut, or nothing. `maxCap` is the
// maxPatternSteps setting. Lane targets are the lanes' own steps; nothing is read or written outside `shape`.
PatternPlan planPattern(const PatternShape& shape, int32_t patNr, double lenPPQ, int32_t maxCap, StepResToPPQFn resToPPQ);

// The drag tip / highlight: does the plan change what an event of the pattern plays? (a cut, or a grow to something that is not
// a whole number of the pattern's own lengths)
bool planChangesSound(PlanResult r, const PlanInfo& info);
// Events (lengths) that play past the point where the new pattern differs; `idx` (optional) receives their indexes.
int32_t countAffectedEvents(const std::vector<double>& lens, double changeFrom, std::vector<size_t>* idx);

// --- Unroll gate (follows_event.cpp) ---------------------------------------------------------------------------------

// Alt alone = overwrite, Shift+Alt = duplicate (swapped by `swap`); anything else (no Alt, or Ctrl) leaves the resize as Cubase does it.
bool decideUnrollMode(bool alt, bool shift, bool ctrl, bool swap, bool* duplicate);
// PSizeEventManipulator flags (+0xA8): bit 0 = start edge, bit 2 = end edge; only the right edge is unrolled.
bool isRightEdgeFlags(uint32_t flags);
// MSizeCommand flags (+0x20): bit 1 = start changed, bit 2 = length changed. Only right-edge / length changes unroll.
bool sizeCommandMayUnroll(uint16_t flags);
bool lengthChanged(double curLen, double savedLen);
// In place (released at the old size, or back to it): the pattern commands still go in unless a normal resize recorded them already.
bool inPlaceShouldRun(bool rectChanged, bool unrolledByAddDone, bool allLengthsBack);
// Drag tip preview preconditions: the drag keeps only its first `liveEntries` entries' lengths up to date while it runs.
bool dragPreviewApplicable(bool rectChanged, bool inPlaceOn, int32_t entries, int32_t liveEntries);

// --- Drag tip text (sizing_tip.cpp) ----------------------------------------------------------------------------------

struct DragImpact {
    bool    duplicate = false; // duplicate (Shift+Alt, Alt when swapped): the resize goes onto a new copy of the pattern, the others are not touched
    int32_t others    = 0;     // duplicate: events using the pattern that the drag does not resize; overwrite: those among
                               // them that would sound different
    bool    changes   = false; // overwrite: others > 0 (the pattern would change so that some of them sound different)
};
// The extra tip line for what the drag would do, 0 chars when there is nothing to say. dst needs 96 chars.
int buildTipLine(const DragImpact& d, bool zh, char16_t* dst);

// --- Step selection store (cubase/pattern_editor.cpp) ----------------------------------------------------------------

inline int32_t encodeKey(int32_t lane, int32_t step) { return lane + ((step >> 7) * 0x10000); }
inline int32_t decodeLane(int32_t key)  { return key & 0xFFFF; }
inline int32_t decodeChunk(int32_t key) { return key >> 16; }
RbNode* rbNext(RbNode* n);
bool    treeIsStepSelected(const RbTree* sel, int32_t lane, int32_t step);
bool    treeHasSelectedInLane(const RbTree* sel, int32_t lane);
int32_t nudgeDelta(uint8_t left);                                  // left == 0 -> +1, left == 1 -> -1
int32_t nudgedStep(int32_t step, int32_t delta, int32_t laneLen);  // wraps inside the lane

// --- Pattern playback loop start (cubase/pattern_editor.cpp) ---------------------------------------------------------

struct LoopPos {
    int32_t loopIdx  = 0;
    int32_t step     = 0;
    int32_t dir      = 0;
    double  loopBase = 0.0;
};
// false: the slice cannot be started in O(1), the caller runs Cubase's own loop.
bool loopStartApplicable(int32_t N, double loopLen, double sliceS, double sliceE);
// Loop and first step to look at for a slice starting at sliceS (3 steps of margin cover swing, offsets and repeats).
LoopPos computeLoopStart(int32_t N, double loopLen, double sliceS, int32_t playDirection);
void    advanceLoopStep(LoopPos& p, int32_t N, double loopLen, int32_t playDirection);
int32_t storageIndex(int32_t step, int32_t N, int32_t dir);        // direction 1 (backward) stores the lane reversed
// The head step of the tie that step `step` sits in, in loop order (head < step means the head sounds earlier).
int32_t tieHeadStep(int32_t step, int32_t tieLen, int32_t tieIdx, int32_t dir);
void    clampNegativeOnset(int32_t kind, StepPlayInfo& info, double& actual);

} // namespace currentern
