#include "currentern.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

#include "cubase/event_resize.h"
#include "cubase/pattern.h"

namespace currentern {

using cubase::CuAction;
using cubase::CuEvent;
using cubase::CuPattern;
using cubase::CuPatternModel;
using cubase::CuPatternNode;
using cubase::CuSizeDrag;
using cubase::CuTrack;
using cubase::CuUndoManager;
using cubase::PatternCopy;

namespace {

constexpr int32_t kMaxTopLevelCommands       = 65536;   // GAction command count; selecting many events can pass 256

thread_local bool g_inFollowsEvent = false;
thread_local bool g_unrolledByAddDone = false; // the undo action path saw a resized pattern event (see onSizeEnd)

// One resized pattern event (right edge / length changed).
struct ResizeTarget {
    CuEvent*        ev     = nullptr;
    CuPatternModel* model  = nullptr;
    int32_t         patNr  = -1;
    double          lenPPQ = 0.0;
};

enum class UnrollMode { Overwrite, Duplicate };

// The sizing tip asks planLive below what a drag would do on every mouse move: with g_planDry set it stops before it
// copies the pattern (PlanResult::Built then only says "a change would be built", `out` stays empty, `out.live()` false:
// the real callers treat that as a failure) and says nothing. Per thread, so a plan on another thread is never dry.
thread_local bool g_planDry = false;

bool g_highlightOn = false; // the highlight (highlight.cpp) is installed

// Adds the pattern event `ev` to the targets, or refreshes its length when it is already there.
void addPatternTarget(CuEvent* ev, std::vector<ResizeTarget>& targets)
{
    double curLen = cubase::patternEventLength(ev);

    CuTrack* trk = nullptr; CuPatternModel* model = nullptr; int32_t patNr = -1;
    if (!cubase::patternEventModel(ev, trk, model, patNr)) return;

    for (auto& t : targets) {
        if (t.ev == ev) { t.lenPPQ = curLen; return; } // same event resized by two commands
    }
    targets.push_back(ResizeTarget{ ev, model, patNr, curLen });
}

// Decides what one event's pattern needs for the event length lenPPQ (currentern_logic.cpp planPattern on what the pattern
// holds) and, unless dry, builds the new pattern in `out`: grown (unrolled), cut, or nothing.
PlanResult planLive(CuPatternModel* model, int32_t patNr, double lenPPQ, int32_t maxCap, PatternCopy& out, PlanInfo& info)
{
    if (patNr < 0 || patNr >= cubase::patternCount(model)) return PlanResult::Skipped;
    CuPattern* pat = cubase::patternByNr(model, patNr);
    if (!pat) return PlanResult::Skipped;

    const PatternShape shape = cubase::readPatternShape(model, patNr, pat);
    PatternPlan plan = planPattern(shape, patNr, lenPPQ, maxCap, &cubase::stepResToPPQ);
    if (!g_planDry) {
        for (const std::string& w : plan.warnings) g_host->log(g_host, CU_LOG_WARN, "%s", w.c_str());
    }
    if (plan.result != PlanResult::Built) return plan.result;
    if (g_planDry) { info = plan.info; return PlanResult::Built; }
    cubase::buildPlannedPattern(shape, plan, patNr, pat, out, info, getClearOrphanTies(), getWrapCutTies());
    return PlanResult::Built;
}

// Alt: overwrite the pattern with exactly the event length (unroll when longer, cut when shorter). A cut clears the step
// selection while the pattern is the active one, so no selected step can lie past a shortened lane; growth keeps it.
bool attachOverwrite(CuAction* action, CuPatternModel* model, int32_t patNr, double lenPPQ, int32_t maxCap)
{
    PatternCopy out;
    PlanInfo info;
    if (planLive(model, patNr, lenPPQ, maxCap, out, info) != PlanResult::Built || !out.live()) return false;

    bool ok = cubase::replacePatternInAction(action, model, patNr, out, !info.truncated);
    if (ok) {
        g_host->log(g_host, CU_LOG_INFO,
                    "follows-event %s pattern %d: %d -> %d steps (lenPPQ=%.1f, fitScaled=%d, tiesEndedAtCut=%d, orphanClear=%d step(s))",
                    info.truncated ? "cut" : "grew", patNr, info.oldSteps, info.newSteps, lenPPQ, info.fitScaled ? 1 : 0, info.tiesEnded,
                    info.orphansCleared);
    }
    return ok;
}

// Shift+Alt: append a copy of the event's pattern (unrolled / cut to the event length) and point only this event at
// it. Same action: the append, a Replace of the new pattern when its length changes (clearing the selection), then the
// switch. Undo runs them in reverse, so the switch is undone before the append removes the pattern. The append makes the
// new pattern the active one (an open Pattern Editor follows it).
bool attachDuplicate(CuAction* action, const ResizeTarget& t, int32_t maxCap)
{
    int32_t count = cubase::patternCount(t.model);
    if (t.patNr < 0 || t.patNr >= count) return false;
    CuPattern*     pat  = cubase::patternByNr(t.model, t.patNr);
    CuPatternNode* node = cubase::patternEventNode(t.ev);
    if (!pat || !node) return false;
    if (count >= kMaxPatterns) {
        g_host->log(g_host, CU_LOG_WARN,
                    "follows-event duplicate skipped for pattern %d: the project already has %d patterns (limit %d)",
                    t.patNr, count, kMaxPatterns);
        return false;
    }

    PatternCopy mod;
    PlanInfo info;
    PlanResult plan = planLive(t.model, t.patNr, t.lenPPQ, maxCap, mod, info);
    if (plan == PlanResult::Skipped || (plan == PlanResult::Built && !mod.live())) return false;
    const int32_t srcSteps = cubase::patternNrOfSteps(pat);

    // Patterns live by value in the model's array, so the append below can reallocate it and leave `pat` dangling.
    // Everything that is needed from the source is taken before it: the plain copy here, the length above, and the
    // Append command's own copy of the pattern. Nothing reads `pat` after the append.
    PatternCopy plain;
    if (plan != PlanResult::Built) plain.copyFrom(pat);

    // 1. Append a plain copy of the source pattern.
    if (!cubase::appendPatternToAction(action, t.model, pat)) return false;

    int32_t newNr = cubase::patternCount(t.model) - 1;
    if (newNr != count) {
        // Cannot happen below the pattern limit. The append is already in the action (undo removes the last
        // pattern), so stop here: no switch, no replace.
        g_host->log(g_host, CU_LOG_ERROR, "follows-event duplicate: pattern count %d -> %d after append", count, newNr + 1);
        return true;
    }

    // 2. Unroll / cut the copy to the event length (the original and its other events stay untouched). At an
    // unchanged length the Replace still goes in, with the plain copy: it clears the selection on do, undo and redo while
    // the new pattern is the active one, so keys of the previously active pattern (other lane lengths) are never applied
    // to it.
    const PatternCopy& newContent = (plan == PlanResult::Built) ? mod : plain;
    if (!cubase::replacePatternInAction(action, t.model, newNr, newContent, false)) {
        g_host->log(g_host, CU_LOG_ERROR,
                    "follows-event duplicate: could not resize new pattern %d (left as a plain copy)", newNr);
    }

    // 3. Point this event at the copy.
    int sw = cubase::switchEventPatternInAction(action, t.ev, node, newNr);
    if (sw < 0) return true;
    if (sw == 0) {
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
    bool alt = false, shift = false, ctrl = false;
    int32_t forced = g_diagForceUnroll.load(std::memory_order_relaxed);
    if (forced == 1 || forced == 2) {
        alt = true;
        shift = forced == 2;
    } else {
        auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        alt = down(VK_MENU);
        ctrl = down(VK_CONTROL);
        shift = down(VK_SHIFT);
    }
    bool duplicate = false;
    if (!decideUnrollMode(alt, shift, ctrl, getSwapAltShift(), &duplicate)) return false;
    mode = duplicate ? UnrollMode::Duplicate : UnrollMode::Overwrite;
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
void attachForTargets(CuAction* action, const std::vector<ResizeTarget>& targets, UnrollMode mode)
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
void applyUnroll(CuAction* action, UnrollMode mode)
{
    int32_t cnt = cubase::actionCommandCount(action);
    if (cnt > kMaxTopLevelCommands) {
        // A selection of > 255 pattern events can put one command per event into the action (the old 256 limit
        // skipped such resizes silently).
        g_host->log(g_host, CU_LOG_WARN,
                    "follows-event: action has %d commands (> %d), pattern change skipped", cnt, kMaxTopLevelCommands);
        return;
    }
    if (cnt <= 0) return;

    // The event length is the pattern's play time: live playback measures the slice from the event start and passes the
    // event length, no start phase. A split's right half therefore restarts the pattern at its own start, like any event.
    std::vector<CuEvent*> sized;
    cubase::actionSizedPatternEvents(action, cnt, sized);
    std::vector<ResizeTarget> targets;
    for (CuEvent* ev : sized) addPatternTarget(ev, targets);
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

// In place: an edge size drag that ends at the old size (pressed and released without moving, or moved and brought
// back) records no resize (cubase/event_resize.cpp). Alt (Shift+Alt) at that moment is the only signal left, so the
// pattern commands go into an action of their own ("Edit" / "Size", like the resize's).
constexpr int kMaxInPlaceEvents = 4096;

// Holds the one reference of a freshly built action; released on every way out.
struct ActionRef {
    CuAction* a;
    explicit ActionRef(CuAction* action) : a(action) {}
    ~ActionRef() { if (a) cubase::releaseAction(a); }
    ActionRef(const ActionRef&) = delete;
    ActionRef& operator=(const ActionRef&) = delete;
};

void applyInPlace(CuSizeDrag* manip, UnrollMode mode, const std::vector<ResizeTarget>& targets)
{
    if (currentInputSource() == InputSource::Keyboard) return;
    CuUndoManager* mgr = cubase::sizeDragUndoManager(manip);
    if (!mgr) {
        g_host->log(g_host, CU_LOG_WARN, "follows-event: in-place unroll skipped, no document undo manager");
        return;
    }
    g_host->log(g_host, CU_LOG_DEBUG, "follows-event: in-place %s, %d pattern event(s), document undo manager %p",
                mode == UnrollMode::Duplicate ? "duplicate" : "overwrite", static_cast<int>(targets.size()),
                static_cast<void*>(mgr));

    CuAction* action = cubase::newSizeAction();
    if (!action) return;
    ActionRef ref(action);

    // Whatever was performed before an exception still has to be recorded, so the commit below runs either way.
    try {
        attachForTargets(action, targets, mode);
    } catch (...) {
        g_host->log(g_host, CU_LOG_ERROR, "follows-event: exception while attaching in-place pattern commands");
    }

    // The commands are already performed, so the action only has to be recorded; an empty one (pattern already at the
    // event length, limits) is dropped.
    int32_t cnt = cubase::actionCommandCount(action);
    if (cnt <= 0) return;
    bool recorded;
    {
        ReentryGuard guard; // the undo manager runs addDoneAction on it, which would look for a resize in it
        recorded = cubase::undoManagerAddDone(mgr, action);
    }
    g_host->log(g_host, CU_LOG_DEBUG, "follows-event: in-place action with %d command(s), undo manager returned %d",
                static_cast<int>(cnt), recorded ? 1 : 0);
    if (!recorded) {
        // Refused (undo disabled, or inside an undo / redo): do not leave a change without an undo record.
        cubase::undoAction(action);
        g_host->log(g_host, CU_LOG_WARN, "follows-event: undo manager refused the in-place action, change reverted");
    }
}

// --- Drag tip: what the Project window size drag in progress would do to the other events of the pattern. The text
// itself is sizing_tip.cpp's; this is the part that knows the drag and the pattern planners. All of it runs on the UI
// thread, inside the drag loop.
constexpr int kMaxTipEvents = 512; // events resized together; more than that and the tip stays out of it

CuSizeDrag* g_dragManip = nullptr; // the size drag in progress, null outside the drag loop
bool        g_inPlaceOn = false;   // the in-place trigger (onSizeEnd) is installed: a drag back at its start can still unroll

// The events that share the dragged event's pattern, as far as the drag is concerned: worked out once per drag, so the
// part that runs on every mouse move only reads their lengths.
struct OthersMemo {
    CuSizeDrag*           manip = nullptr;
    CuEvent*              ev    = nullptr;
    std::vector<double>   otherLens; // length of every event using the pattern that the drag does not resize
    std::vector<CuEvent*> otherEvs;  // the same events, in the same order (the highlight paints them)
    std::vector<CuEvent*> group;     // the resized events that use the same pattern (Alt sizes it once, to the longest)
};
// The last dry plan of every (model, pattern) the drag asks about: a drag moves on in snapped steps, so the planner (it
// still reads the whole lane layout) only has to run again when the length it is asked for changes, and a drag over several
// patterns does not make them throw each other's plan out.
struct PlanMemo {
    CuPatternModel* model  = nullptr;
    int32_t         patNr  = -1;
    int32_t         cap    = 0;
    double          len    = 0.0;
    PlanResult      result = PlanResult::Skipped;
    PlanInfo        info;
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

// The drag memos belong to one drag: they are dropped when the drag loop starts and ends (onDragLoop) and when it is torn
// down (onSizeEnd, the drag's destructor), so a drag allocated at the same address again never finds the last drag's
// lists. The acceptance tests have no loop: highlightDiagRefresh drops them when the stand-in changes.
CuSizeDrag* g_memoManip = nullptr;
uint64_t    g_diagRefreshTick = 0; // acceptance tests only (highlightDiagRefresh)

void refreshHighlightImpl(CuSizeDrag* manip);

// The highlight of the drag in progress; false on a fault (what was published stays as it is).
bool refreshHighlight(CuSizeDrag* manip)
{
    __try {
        refreshHighlightImpl(manip);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_planDry = false; // a fault inside the dry plan skips its reset
        return false;
    }
}

// What the resize would do to the pattern: the same planners as the resize itself, stopped before they copy the pattern.
PlanResult dryPlan(CuPatternModel* model, int32_t patNr, double lenPPQ, PlanInfo& info)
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
    PatternCopy unused;
    info = PlanInfo{};
    PlanResult r = planLive(model, patNr, lenPPQ, cap, unused, info);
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
const OthersMemo* othersMemoFor(CuSizeDrag* manip, CuEvent* ev, CuTrack* trk, int32_t patNr)
{
    for (const OthersMemo& m : g_othersMemos) {
        if (m.manip == manip && m.ev == ev) return &m;
    }
    // The events resized together (the grabbed one is one of them).
    CuEvent* sized[kMaxTipEvents + 1];
    int n = cubase::sizeDragPatternEvents(manip, sized, kMaxTipEvents);
    if (n < 0 || n >= kMaxTipEvents) return nullptr;
    bool listed = false;
    for (int i = 0; i < n; ++i) listed = listed || sized[i] == ev;
    if (!listed) sized[n++] = ev;

    OthersMemo m;
    m.manip = manip;
    m.ev    = ev;
    if (cubase::patternEventUsers(trk, patNr, sized, n, &m.otherLens, &m.otherEvs) < 0) return nullptr;
    for (int i = 0; i < n; ++i) {
        CuEvent* e = sized[i];
        CuTrack* t2 = nullptr; CuPatternModel* m2 = nullptr; int32_t p2 = -1;
        if (e == ev || (cubase::patternEventModel(e, t2, m2, p2) && t2 == trk && p2 == patNr)) m.group.push_back(e);
    }
    if (g_othersMemos.size() >= kMaxOthersMemos) g_othersMemos.erase(g_othersMemos.begin());
    g_othersMemos.push_back(std::move(m));
    return &g_othersMemos.back();
}

// What the drag in progress would do to the events that share `ev`'s pattern. `affected`, when given, receives the events
// that would sound different (out.changes; empty otherwise). `group`, when given, receives the resized events that use the
// same pattern.
bool dragImpactFor(CuSizeDrag* manip, const cubase::SizeDragFacts& f, UnrollMode mode, CuEvent* ev, DragImpact& out,
                   std::vector<CuEvent*>* affected, const std::vector<CuEvent*>** group)
{
    if (!dragPreviewApplicable(f.rectChanged, g_inPlaceOn, f.entries, f.liveEntries)) return false;
    if (!cubase::isPatternEvent(ev)) return false;

    CuTrack* trk = nullptr; CuPatternModel* model = nullptr; int32_t patNr = -1;
    if (!cubase::patternEventModel(ev, trk, model, patNr)) return false;

    const OthersMemo* omp = othersMemoFor(manip, ev, trk, patNr);
    if (!omp) return false;
    const OthersMemo& om = *omp;
    if (group) *group = &om.group;
    const int32_t others = static_cast<int32_t>(om.otherLens.size());

    out = DragImpact{};
    out.duplicate = mode == UnrollMode::Duplicate;

    // Alt changes the pattern once, to the longest of the resized events that share it (attachForTargets).
    double lenMax = 0.0;
    for (CuEvent* e : om.group) {
        double len = 0.0;
        if (!cubase::patternEventLengthSafe(e, &len)) return false;
        lenMax = std::max(lenMax, len);
    }
    PlanInfo info;
    PlanResult r = dryPlan(model, patNr, lenMax, info);

    if (out.duplicate) {
        // Shift+Alt leaves the others alone, but the copy has to be possible: attachDuplicate refuses at the pattern
        // limit and where the planner skips.
        if (r == PlanResult::Skipped || cubase::patternCount(model) >= kMaxPatterns) return false;
        out.others = others;
        return true;
    }

    // Alt: the pattern changes when it is cut, or grown to something that is not a whole number of its own lengths
    // (growing by whole lengths repeats exactly what they play). An event is only affected when it plays past the new
    // length: when cut, what is left is the start of the old loop; when grown, the lanes loop on their own length and
    // the new steps repeat the old loop, so the sound only differs once the new, longer loop restarts.
    bool changes = planChangesSound(r, info);
    if (!changes) { out.others = others; return true; }
    // changeFrom: the new length, for a grow and for a cut (an event that ends before it sounds the same).
    std::vector<size_t> affectedIdx;
    const int32_t affectedCount = countAffectedEvents(om.otherLens, info.changeFrom, &affectedIdx);
    if (affected) {
        for (size_t i : affectedIdx) affected->push_back(om.otherEvs[i]);
    }
    out.others  = affectedCount;
    out.changes = affectedCount > 0;
    return true;
}

// The facts every preview needs: Alt state, a size drag of the Project window on its right edge. False when there is
// nothing to say.
bool dragPreviewGate(CuSizeDrag* manip, UnrollMode& mode, cubase::SizeDragFacts& f)
{
    if (!manip || !isActive() || isExiting() || !getFollowEventLength()) return false;
    if (!readUnrollMode(mode)) return false;
    return cubase::sizeDragFacts(manip, &f) && f.match && f.rightEdge;
}

bool previewDragImpactImpl(CuEvent* ev, DragImpact& out)
{
    CuSizeDrag* manip = g_dragManip;
    UnrollMode mode = UnrollMode::Overwrite;
    cubase::SizeDragFacts f{};
    if (!ev || !dragPreviewGate(manip, mode, f)) return false;
    return dragImpactFor(manip, f, mode, ev, out, nullptr, nullptr);
}

// The highlight of the drag in progress, refreshed from inside the drag loop on every size feedback update (dragMoveTick):
// in overwrite mode, every event that would sound different, over all the patterns the drag resizes; anything else
// (duplicate, no modifier, a drag that is not a right-edge size drag of a pattern event) clears it.
constexpr int kMaxHighlightGroups = 16;

void refreshHighlightImpl(CuSizeDrag* manip)
{
    UnrollMode mode = UnrollMode::Overwrite;
    cubase::SizeDragFacts f{};
    std::vector<CuEvent*> affected;
    if (dragPreviewGate(manip, mode, f) && mode == UnrollMode::Overwrite) {
        CuEvent* sized[kMaxTipEvents + 1];
        int n = cubase::sizeDragPatternEvents(manip, sized, kMaxTipEvents);
        if (n >= 0 && n < kMaxTipEvents) {
            std::vector<CuEvent*> covered; // events that belong to a pattern already looked at
            int groups = 0;
            for (int i = 0; i < n && groups < kMaxHighlightGroups; ++i) {
                if (std::find(covered.begin(), covered.end(), sized[i]) != covered.end()) continue;
                DragImpact impact;
                const std::vector<CuEvent*>* group = nullptr;
                ++groups;
                if (!dragImpactFor(manip, f, mode, sized[i], impact, &affected, &group)) {
                    covered.push_back(sized[i]);
                    continue;
                }
                if (group) covered.insert(covered.end(), group->begin(), group->end());
            }
        }
    }
    cubase::CuTrackList* list = nullptr;
    if (!affected.empty()) list = cubase::sizeDragTrackList(manip);
    highlightPublish(manip, list, affected.empty() ? nullptr : affected.data(), static_cast<int32_t>(affected.size()));
}

} // namespace

// The undo action path: every undoable edit of Cubase passes here before it is recorded.
void onActionRecording(CuAction* action)
{
    if (!isActive() || isExiting()) return;
    UnrollMode mode = UnrollMode::Overwrite;
    if (action && getFollowEventLength() && !g_inFollowsEvent && readUnrollMode(mode)) {
        try {
            applyUnroll(action, mode);
        } catch (...) {
            // The resize itself must always be recorded, whatever went wrong while attaching the pattern commands.
            g_host->log(g_host, CU_LOG_ERROR, "follows-event: exception while attaching pattern commands, resize left as is");
        }
    }
}

uint8_t onSizeEnd(CuSizeDrag* manip, uint8_t (*runOriginal)(CuSizeDrag*))
{
    UnrollMode mode = UnrollMode::Overwrite;
    std::vector<ResizeTarget> targets; // lengths as they are before the original runs
    bool candidate = false, rectChanged = false;
    if (manip && isActive() && !isExiting() && getFollowEventLength() && !g_inFollowsEvent) {
        cubase::SizeDragFacts f{};
        if (cubase::sizeDragFacts(manip, &f) && f.match && f.rightEdge && readUnrollMode(mode)) {
            CuEvent* evs[kMaxInPlaceEvents];
            int n = cubase::sizeDragPatternEvents(manip, evs, kMaxInPlaceEvents);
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
    uint8_t r = runOriginal(manip);
    if (g_highlightOn) highlightClear(); // the size is settled (or was cancelled): nothing left to warn about
    dragMemosForget();
    if (candidate && r && !isExiting()) {
        // Rects equal: the original recorded nothing. Rects differ but every length is back where it was (a drag
        // that came back to within a pixel or two of the start, snapped to the same length): the original records a
        // resize with no length change, which the undo action path does not unroll either (g_unrolledByAddDone).
        bool allLengthsBack = true;
        if (rectChanged && !g_unrolledByAddDone) {
            for (const auto& t : targets) {
                double now = 0.0;
                if (!cubase::patternEventLengthSafe(t.ev, &now) || !nearlyEqual(now, t.lenPPQ)) { allLengthsBack = false; break; }
            }
        }
        if (inPlaceShouldRun(rectChanged, g_unrolledByAddDone, allLengthsBack)) {
            try {
                applyInPlace(manip, mode, targets);
            } catch (...) {
                g_host->log(g_host, CU_LOG_ERROR, "follows-event: exception during in-place unroll");
            }
        }
    }
    return r;
}

uint64_t onDragLoop(CuSizeDrag* manip, uint64_t (*runOriginal)(CuSizeDrag*))
{
    // A stand-in left behind by an aborted acceptance test must not outlive the next real drag, so the drag does not
    // restore what was there before it.
    g_dragManip = manip;
    g_memoManip = nullptr;
    forgetTipMemos();
    struct Scope {
        // The highlight goes with the loop too: on cancel the drag's destructor hook is what clears it otherwise, and a
        // late or missing destructor must not leave frames behind.
        ~Scope() { g_dragManip = nullptr; g_memoManip = nullptr; forgetTipMemos(); if (g_highlightOn) highlightClear(); }
    } scope;
    // This is the whole modal drag loop: the highlight is kept up to date from inside it (dragMoveTick, called after each
    // size feedback update), not after it returns.
    return runOriginal(manip);
}

bool initDragImpact()
{
    if (cubase::installResizeHook(cubase::ResizeHook::DragLoop, CU_LOG_WARN, ", drag tip off") != 0) return false;
    g_highlightOn = initHighlight(); // logs why it stays off; the tip does not depend on it
    return true;
}

// Reads the event under the drag; false when there is nothing to say (no Alt, no size drag in progress, anything
// unexpected): the caller leaves the native text alone.
bool previewDragImpact(CuEvent* ev, DragImpact* out)
{
    __try {
        return previewDragImpactImpl(ev, *out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_planDry = false; // a fault inside the dry plan skips its reset
        return false;
    }
}

// Called from the size feedback (sizing_tip.cpp) after Cubase has moved the events to the size of this loop iteration, so
// the highlight follows the drag, the modifier keys included (the loop runs the update on every iteration once the mouse
// has moved, not only when it moves again). The feedback itself (phase 2) only runs when the mouse point changes, so a
// modifier change without a horizontal move takes effect on the next move.
void dragMoveTick()
{
    CuSizeDrag* manip = g_dragManip;
    if (!manip || !g_highlightOn) return;
    if (!refreshHighlight(manip)) highlightClear();
}

// Acceptance tests have no drag: they stand in for the size drag the tip looks at (null = none).
void tipDiagSetManip(void* manip)
{
    g_dragManip = static_cast<CuSizeDrag*>(manip);
    g_memoManip = nullptr;
    forgetTipMemos();
}

// Acceptance tests have no drag loop either: this is the refresh dragMoveTick does on every feedback update, on the
// stand-in (null clears). The stand-in's controller is the track view list whose events are repainted.
void highlightDiagRefresh(void* manipArg)
{
    CuSizeDrag* manip = static_cast<CuSizeDrag*>(manipArg);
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
    if (cubase::installResizeHook(cubase::ResizeHook::ActionRecording, CU_LOG_ERROR, "") != 0) return false;

    // Without its hook the rest of follows-event stays as it is.
    if (cubase::installResizeHook(cubase::ResizeHook::SizeEnd, CU_LOG_WARN, ", in-place trigger off") != 0) {
        g_host->log(g_host, CU_LOG_INFO, "follows-event initialized (GUndoManager::addDoneAction)");
        return true;
    }
    g_inPlaceOn = true;
    g_host->log(g_host, CU_LOG_INFO,
                "follows-event initialized (GUndoManager::addDoneAction, GSizeManipulator::endManipulation)");
    return true;
}

} // namespace currentern
