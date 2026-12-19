#include "currentern.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "cubase/event_resize.h"
#include "cubase/paint.h"

namespace currentern {

using cubase::CuEvent;
using cubase::CuSizeDrag;
using cubase::CuTrackList;

namespace {

// Project window event highlight. While an overwrite drag (follows_event.cpp) would change other events that share the
// dragged event's pattern, those events get a two-pixel frame in Cubase's warning orange (sequencer.warning, the colour of
// the write lock and of unbound controls), painted over the event after Cubase has drawn it, so the content stays visible.
//
// Mechanism: the event_resize.h paint callback, which runs once per drawn event with the event's pixel rect and the port,
// so scrolling, zooming, folded and hidden tracks and the dirty region are Cubase's own business: an event that is not
// drawn is not framed. Changes of the set repaint the track view list, once per change. The set is dropped when the drag
// is destroyed (released or cancelled) and when the size is committed.
//
// All of it runs on the UI thread; the lock only keeps a paint on another thread from reading a vector being replaced.

constexpr int32_t kDirtyPad        = 4;   // Cubase widens the dirty rect by the event margins when it draws the events
constexpr CuColor kWarningFallback = 0xFFF2973Du; // sequencer.warning (242,151,61)

SRWLOCK               g_lock = SRWLOCK_INIT;
std::vector<CuEvent*> g_events;               // sorted
CuTrackList*          g_list  = nullptr;      // the track view list to repaint
uint16_t              g_rgba[4] = { 0xF2F2, 0x9797, 0x3D3D, 0xFFFF };
std::atomic<int32_t>  g_count{ 0 };
std::atomic<int32_t>  g_repaints{ 0 };      // track view list repaints requested (acceptance tests)
std::atomic<int32_t>  g_painted{ 0 };       // frames painted since the last reset (acceptance tests)
constexpr int32_t     kPaintedLog = 512;
struct PaintedFrame { CuEvent* ev; int32_t r[4]; };
PaintedFrame          g_paintedLog[kPaintedLog]; // the first frames since the last reset: event and rect
bool                  g_ready = false;
bool                  g_loggedFirst = false;
bool                  g_warnedRepaint = false; // the repaint-target warning went out for this drag

uint16_t to16(uint32_t c8) { return static_cast<uint16_t>(c8 * 257u); }

void readColor()
{
    CuColor c = kWarningFallback;
    if (g_host && CU_HOST_HAS_FN(g_host, skinColor)) c = g_host->skinColor("sequencer.warning", kWarningFallback);
    g_rgba[0] = to16((c >> 16) & 0xFF);
    g_rgba[1] = to16((c >> 8) & 0xFF);
    g_rgba[2] = to16(c & 0xFF);
    g_rgba[3] = 0xFFFF;
}

bool isMember(CuEvent* ev)
{
    bool found;
    AcquireSRWLockShared(&g_lock);
    found = std::binary_search(g_events.begin(), g_events.end(), ev);
    ReleaseSRWLockShared(&g_lock);
    return found;
}

// Repaints the whole track view list: the events of the set that changed are not known as rects here (the paint callback
// is the only place that gets them), so the list is invalidated once per change.
void repaint(CuTrackList* list)
{
    if (!list || isExiting()) return;
    g_repaints.fetch_add(1, std::memory_order_relaxed);
    if (!cubase::repaintTrackList(list)) {
        if (g_warnedRepaint) return; // once per drag, not on every mouse move
        g_warnedRepaint = true;
        g_host->log(g_host, CU_LOG_WARN, "highlight: could not repaint the track view list %p (not a PTrackViewList, or it faulted)",
                    static_cast<void*>(list));
    }
}

} // namespace

// The two-pixel frame, inside the event rect, after Cubase has drawn the event.
void onEventPainted(CuEvent* ev, cubase::CuPaintPort* port, const int32_t* rect, const int32_t* dirty)
{
    // The hot path for every event of every viewer: one load while no drag highlights anything.
    if (g_count.load(std::memory_order_relaxed) == 0 || !ev || !port || !rect) return;
    if (!isActive() || isExiting() || !isMember(ev)) return;

    int32_t r[4];
    if (!cubase::copyRect(rect, r) || r[2] <= r[0] || r[3] <= r[1]) return;
    int32_t d[4];
    if (dirty && cubase::copyRect(dirty, d) && d[2] > d[0] && d[3] > d[1]) {
        // Not in this repaint: its pixels are not being redrawn, nothing to put the frame on.
        if (r[2] < d[0] - kDirtyPad || r[0] > d[2] + kDirtyPad || r[3] < d[1] - kDirtyPad || r[1] > d[3] + kDirtyPad) return;
    }
    if (cubase::paintFrame(port, r, g_rgba)) {
        int32_t i = g_painted.fetch_add(1, std::memory_order_relaxed);
        if (i >= 0 && i < kPaintedLog) { g_paintedLog[i].ev = ev; std::memcpy(g_paintedLog[i].r, r, sizeof r); }
    }
}

void onDragDestroyed(CuSizeDrag*)
{
    // The drag is over, released or cancelled: the highlight goes before the drag does (the list is still alive).
    if (g_ready && !isExiting()) {
        highlightClear();
        dragMemosForget();
        g_warnedRepaint = false;
    }
}

bool initHighlight()
{
    // The destructor first: a highlight that is set must always have its way to be cleared.
    if (cubase::installResizeHook(cubase::ResizeHook::DragDestroyed, CU_LOG_WARN, ", event highlight off") != 0) return false;
    if (cubase::installResizeHook(cubase::ResizeHook::EventPainted, CU_LOG_WARN, ", event highlight off") != 0) {
        return false; // the destructor hook only clears an empty set
    }
    g_ready = true;
    g_host->log(g_host, CU_LOG_INFO, "event highlight initialized (MEventViewer::drawEvent, PSizeEventManipulator::dtor)");
    return true;
}

void highlightPublish(CuSizeDrag* manip, CuTrackList* list, CuEvent* const* events, int32_t n)
{
    if (!g_ready || isExiting()) return;
    if (n <= 0 || !events || !list) { highlightClear(); return; }

    std::vector<CuEvent*> next(events, events + n);
    std::sort(next.begin(), next.end());
    next.erase(std::unique(next.begin(), next.end()), next.end());

    bool changed;
    AcquireSRWLockExclusive(&g_lock);
    changed = next != g_events;
    g_list  = list;
    if (changed) {
        if (g_events.empty()) readColor();
        g_events.swap(next);
        g_count.store(static_cast<int32_t>(g_events.size()), std::memory_order_relaxed);
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!changed) return;
    g_host->log(g_host, CU_LOG_DEBUG, "highlight: set changed, %d event(s), repainting list %p", static_cast<int>(n),
                static_cast<void*>(list));

    if (!g_loggedFirst) {
        g_loggedFirst = true;
        g_host->log(g_host, CU_LOG_INFO, "highlight: first set of %d event(s) for the drag %p, repainting list %p", static_cast<int>(n),
                    static_cast<void*>(manip), static_cast<void*>(list));
    }
    repaint(list);
}

void highlightClear()
{
    if (!g_ready || g_count.load(std::memory_order_relaxed) == 0) return; // every mouse move of an Alt-less drag comes here
    CuTrackList* list;
    AcquireSRWLockExclusive(&g_lock);
    bool had = !g_events.empty();
    list = g_list;
    g_events.clear();
    g_list  = nullptr;
    g_count.store(0, std::memory_order_relaxed);
    ReleaseSRWLockExclusive(&g_lock);
    if (had) repaint(list);
}

int32_t highlightCount()
{
    return g_count.load(std::memory_order_relaxed);
}

int32_t highlightRepaints()
{
    return g_repaints.load(std::memory_order_relaxed);
}

int32_t highlightPaintedTake(void** evOut, int32_t* rectOut, int32_t cap)
{
    int32_t n = g_painted.exchange(0, std::memory_order_relaxed);
    for (int32_t i = 0; i < n && i < cap && i < kPaintedLog && evOut && rectOut; ++i) {
        evOut[i] = g_paintedLog[i].ev;
        std::memcpy(rectOut + 4 * i, g_paintedLog[i].r, sizeof g_paintedLog[i].r);
    }
    return n;
}

} // namespace currentern
