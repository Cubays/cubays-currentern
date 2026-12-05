#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cubays/cubays.h>

namespace currentern {

constexpr int32_t kMinCapSteps  = 128;
constexpr int32_t kDefaultSteps = 2048;
constexpr int32_t kHardMaxSteps = 16384;
// Selection key layout: lane (0..65535) + chunk * 0x10000, 128 steps per chunk.
constexpr int32_t kMaxSelectionSteps = 65536;

// Undeclared diagnostic disable bitmask (read from settings JSON at startup or toggled via export).
enum DiagFlags : uint32_t {
    kDiagDisableStepsPaintOpt = 1u << 0,
    kDiagDisablePropPaintOpt  = 1u << 1,
    kDiagDisablePlaybackOpt   = 1u << 2,
    kDiagDisableTieGuard      = 1u << 3,
};

struct alignas(8) StepPlayInfo {
    double  onsetInLoop;   // +0x00
    double  stepDur;       // +0x08
    uint8_t isTied;        // +0x10
    uint8_t pad11[7];      // +0x11..+0x17
    double  lastStepDur;   // +0x18
    double  tieDur;        // +0x20
    double  clampedDur;    // +0x28
    double  extra30;       // +0x30
};
static_assert(sizeof(StepPlayInfo) == 0x38, "StepPlayInfo size must be 0x38");

struct alignas(8) PlaybackLoopCtx {
    double   sliceStartPPQ;    // +0x00
    double   sliceEndPPQ;      // +0x08
    double   eventLenPPQ;      // +0x10
    void*    eventCreator;     // +0x18
    int32_t  kind;             // +0x20 (0=StepLane, 1=AutoLane, 2=CCLane)
    int32_t  laneIdx;          // +0x24
    int32_t  boundStepLaneIdx; // +0x28
    int32_t  pad2c;            // +0x2C
    void*    stepLane;         // +0x30
    void*    autoLane;         // +0x38
    void*    ccLane;           // +0x40
    double   stepDurPPQ;       // +0x48
    int32_t  laneNrOfSteps;    // +0x50
    int32_t  pad54;            // +0x54
    double   laneLoopLenPPQ;   // +0x58
    int32_t  pitchOrCC;        // +0x60
    int32_t  playDirection;    // +0x64 (0=Fwd, 1=Bwd, 2=Alt)
};
static_assert(sizeof(PlaybackLoopCtx) == 0x68, "PlaybackLoopCtx size must be 0x68");

// MSVC std::_Tree<int, std::bitset<128>> layout (Cubase 16 x64 release ABI)
struct RbNode {
    RbNode*  left;
    RbNode*  parent;
    RbNode*  right;
    uint8_t  color;
    uint8_t  isNil;
    uint8_t  pad1a[6];
    int32_t  key;
    uint32_t pad24;
    uint64_t bits[2];
};
static_assert(sizeof(RbNode) == 0x38, "RbNode size must be 0x38");

struct RbTree {
    RbNode*  head;
    uint64_t size;
};

struct Syms {
    // --- Caps & Controllers ---
    void* setNrOfSteps = nullptr;
    void* setLaneNrOfSteps = nullptr;
    void* createSetNrOfStepsCmd = nullptr;
    void* getValueByTag = nullptr;

    // --- Selection & Pattern Model helpers ---
    void* cubaseNew = nullptr;
    void* selClear = nullptr;
    void* selCopyAssign = nullptr;
    void* getActivePattern = nullptr;
    void* getPatternCount = nullptr;
    void* getPatternByNr = nullptr;
    void* getLaneCount = nullptr;
    void* getLaneNrOfSteps = nullptr;
    void* getStepLane = nullptr;
    void* getStep = nullptr;
    void* stepLaneGetStep = nullptr;
    void* stepIsActive = nullptr;
    void* tieViewCtor = nullptr;
    void* tieViewIsTied = nullptr;
    void* tieViewIsInterior = nullptr;
    void* tieViewGetStart = nullptr;
    void* tieViewGetEnd = nullptr;

    // --- Playback helpers ---
    void* emitStep = nullptr;
    void* getStepInfoForPlayback = nullptr;
    void* getStepUnswungPos = nullptr;
    void* getAutoActualPos = nullptr;
    void* getAutoUnswungPos = nullptr;
    void* getCCActualPos = nullptr;
    void* getCCUnswungPos = nullptr;
    void* autoCCLaneGetStep = nullptr;

    // --- Paint helpers (StepsView & PropertyView) ---
    void* stepsInitColors = nullptr;
    void* stepsGetStepRect = nullptr;
    void* stepsDrawTieDividers = nullptr;
    void* stepsDrawProbability = nullptr;
    void* stepsDrawOffset = nullptr;
    void* stepsDrawRepeats = nullptr;
    void* stepsDrawPlayhead = nullptr;
    void* stepsDrawMidiStepInput = nullptr;
    void* propDrawLabelString = nullptr;
    void* propGetStepRectSimple = nullptr;
    void* propGetStepRectTied = nullptr;
    void* uiVisibleLaneCount = nullptr;
    void* uiRowToLane = nullptr;
    void* uiIsLaneMutedOrDim = nullptr;
    void* uiGetActiveStepProp = nullptr;
    void* uiGetActiveProp = nullptr;
    void* uiGetSelectedLane = nullptr;
    void* geomGetLaneMetrics = nullptr;
    void* geomGetLaneYBounds = nullptr;
    void* geomIsStepAtPlayhead = nullptr;
    void* geomIsDrawableStepHead = nullptr;
    void* geomIsWrapTieRight = nullptr;
    void* geomIsWrapTieLeft = nullptr;
    void* geomDrawWrapRightTri = nullptr;
    void* geomDrawWrapLeftTri = nullptr;
    void* getLaneStepResolution = nullptr;
    void* isTripletResolution = nullptr;
    void* findActiveLaneAtStep = nullptr;
    void* playheadGetGlobalStep = nullptr;
    void* playheadGetLaneStep = nullptr;
    void* urectIntersects = nullptr;
    void* urectIsEmpty = nullptr;
    void* urectInsetUniform = nullptr;
    void* urectInsetEdges = nullptr;
    void* uviewGetBounds = nullptr;
    void* ddMakeBrush = nullptr;
    void* ddMakePen = nullptr;
    void* ddFillRect = nullptr;
    void* ddStrokeRect = nullptr;
    void* ddMoveTo = nullptr;
    void* ddLineTo = nullptr;
    void* ddSetFont = nullptr;
    void* ddMeasureText = nullptr;
    void* ddDrawText = nullptr;
    void* ddDestroyFont = nullptr;
    void* ddMakeColor = nullptr;
    void* ubrushCtorColor = nullptr;
    void* ubrushCtorTheme = nullptr;
    void* ubrushDtor = nullptr;
    void* ubrushVftable = nullptr;
    void* upenCtor = nullptr;
    void* upenDtor = nullptr;
    void* upenDestroySimple = nullptr;
    void* ufontCtor = nullptr;
    void* fobjCopyBase = nullptr;
    void* ucolorDtor = nullptr;
    void* fstringCtor = nullptr;
    void* fstringDtor = nullptr;
    void* gFontManager = nullptr;

    // --- Follows-event helpers ---
    void* msizeDoUndo = nullptr;
    void* eventGetTrack = nullptr;
    void* dlistIterNext = nullptr;
    void* stepResToPPQ = nullptr;
    void* getAutoLaneBoundStepLane = nullptr;
    void* patternCopyCtor = nullptr;
    void* patternDefaultCtor = nullptr;
    void* patternDtor = nullptr;
    void* stepLaneResize = nullptr;
    void* autoCCLaneResize = nullptr;
    void* velIntToDouble = nullptr;
    void* patternCmdBaseCtor = nullptr;
    void* vtReplacePatCmd0 = nullptr;
    void* vtReplacePatCmd16 = nullptr;
    void* gactionAddCommand = nullptr;
    void* resizeLaneRepairTies = nullptr;
    void* switchPatternCmdCtor = nullptr;
    void* vtAppendPatCmd0 = nullptr;
    void* vtAppendPatCmd16 = nullptr;
    void* patternDefaultsCacheInst = nullptr;

    // --- In-place trigger helpers (optional: a missing one only keeps the in-place hook off) ---
    void* sizeEventManipulate = nullptr; // PSizeEventManipulator::manipulate (drag loop, vslot 25)
    void* gactionCtor = nullptr;
    void* trackViewDocContext = nullptr;
    void* gactionUndo = nullptr;         // "EditStep::undo" in the map: GAction::undo

    // --- Drag tip (optional: a missing one only keeps the tip off) ---
    void* sizingGetString = nullptr;     // PSizingStringFeedback::getString (vslot 2)
    void* fstringAssign = nullptr;       // FString::assign(fstr, const char16_t*, len, nulTerminated)

    // --- Highlight (optional: a missing one only keeps the highlight off) ---
    void* eventDrawEvent = nullptr;      // MEventViewer::drawEvent(viewer, ev, ctx, PortDevice*, rect, dirty, ...)
    void* sizeManipDtor = nullptr;       // PSizeEventManipulator deleting destructor (vslot 4)
    void* uviewInvalidRect = nullptr;    // UView::invalidRect(view, const int32 rect[4]) (vslot 33)
};

extern const CuHost* g_host;
extern Syms g_syms;
extern std::atomic<bool>     g_active;
extern std::atomic<bool>     g_exiting;
extern std::atomic<int32_t>  g_maxPatternSteps;
extern std::atomic<bool>     g_followEventLength;
extern std::atomic<bool>     g_swapAltShift;     // Alt alone duplicates, Shift+Alt overwrites
extern std::atomic<bool>     g_clearOrphanTies;  // Alt cut: make silent tie leftovers plain first (default on; off: left to Cubase)
extern std::atomic<bool>     g_wrapCutTies;      // Alt cut: a tie that crosses the cut wraps round as in Cubase (default off: it ends at the cut)
extern std::atomic<uint32_t> g_diagDisableMask;
extern std::atomic<int32_t>  g_diagForceSource; // acceptance tests: 0 = ask Windows, 1 = pointer, 2 = keyboard
extern std::atomic<int32_t>  g_diagForceUnroll; // acceptance tests: 0 = read the keyboard, 1 = Alt, 2 = Shift+Alt

inline bool    isActive()  { return g_active.load(std::memory_order_acquire); }
inline bool    isExiting() { return g_exiting.load(std::memory_order_acquire); }
inline int32_t getMaxPatternSteps() { return g_maxPatternSteps.load(std::memory_order_relaxed); }
inline bool    getFollowEventLength() { return g_followEventLength.load(std::memory_order_relaxed); }
inline bool    getSwapAltShift() { return g_swapAltShift.load(std::memory_order_relaxed); }
inline bool    getClearOrphanTies() { return g_clearOrphanTies.load(std::memory_order_relaxed); }
inline bool    getWrapCutTies() { return g_wrapCutTies.load(std::memory_order_relaxed); }
inline bool    diagDisabled(uint32_t bit) { return (g_diagDisableMask.load(std::memory_order_relaxed) & bit) != 0; }

template <class R, class... A>
inline R vcall(void* obj, int slot, A... a)
{
    auto fn = reinterpret_cast<R(__fastcall*)(void*, A...)>((*reinterpret_cast<void***>(obj))[slot]);
    return fn(obj, a...);
}

// Module lifecycle hooks
bool initCaps();
void revertCapsPatches();
bool onMaxPatternStepsChanged(int32_t newCap);
bool initSelection();
uint8_t __fastcall selectionIsStepSelected(void* sel, int32_t lane, int32_t step);
bool initPaintOpt();
bool initPlaybackOpt();
bool initFollowsEvent();
bool initSizingTip();
bool initTieGuard();

// Makes the tie data of one lane's steps (n steps of 0x50 bytes) safe for the native resize: complete ties of up to 127 steps
// and incomplete ones native code wrote itself stay, data native code cannot write (and, for a shrink to `shrinkTo` steps
// that would index below the lane, any incomplete tie) becomes plain steps (steps that sound stay active). Returns the
// number of steps it changed (tie_guard.cpp).
int32_t repairLaneTies(uint8_t* steps, int32_t n, double defValue = 1.0, int32_t shrinkTo = 0);

// Ends the ties of one lane (n steps) that cross the Alt cut to nl steps (0 < nl < n) at the cut: a tie whose head lies in [0, nl) and
// whose run reaches past nl becomes the tie head .. nl-1 (a plain note when that is one step) instead of wrapping to the start of the
// lane as the native shrink writes it. Returns the number of ties changed (tie_guard.cpp).
int32_t endCrossingTies(uint8_t* steps, int32_t n, double defValue, int32_t nl);

// Orphan clear of one lane (n steps) that an Alt cut is about to cut to nl steps (0 < nl < n): sets in clr (n bytes, zeroed by the
// caller) the silent tie continuation steps of [0, nl) whose repair by the native cut would silence a step of [0, nl) or turn a
// single step into a longer tie. false: some change remains (clr is extended as far as it goes). tie_guard.cpp.
bool clearTieOrphans(const uint8_t* steps, int32_t n, double defValue, int32_t nl, uint8_t* clr);

// Drag tip (follows_event.cpp -> sizing_tip.cpp): what the Project window size drag in progress would do to the other
// events that use the dragged event's pattern.
struct DragImpact {
    bool    duplicate = false; // duplicate (Shift+Alt, Alt when swapped): the resize goes onto a new copy of the pattern, the others are not touched
    int32_t others    = 0;     // duplicate: events using the pattern that the drag does not resize; overwrite: those among
                               // them that would sound different
    bool    changes   = false; // overwrite: others > 0 (the pattern would change so that some of them sound different)
};
bool initDragImpact();
bool previewDragImpact(void* ev, DragImpact* out);
void tipDiagSetManip(void* manip);
void dragMemosForget();                    // the drag is over: drop what the previews worked out for it
void dragMoveTick();                        // a size feedback update of the drag in progress: refresh the highlight
void highlightDiagRefresh(void* manip);    // acceptance tests: the refresh a mouse move does, on a stand-in manipulator

// Highlight (highlight.cpp): the events the Project window size drag in progress would change are framed in the Project
// window while it runs. The set is published by follows_event.cpp after every mouse move and dropped when the drag ends.
bool initHighlight();
// Replaces the set (`n` == 0 or no events: clears it). `list` is the Project window's track view list, repainted where
// the set changed.
void highlightPublish(void* manip, void* list, void* const* events, int32_t n);
void highlightClear();
int32_t highlightCount();                  // acceptance tests
int32_t highlightRepaints();                // acceptance tests: repaints of the track view list requested so far
int32_t highlightPaintedTake(void** evOut, int32_t* rectOut, int32_t cap); // acceptance tests: frames painted since the last call (events, rects), resets the count

} // namespace currentern
