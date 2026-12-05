#include "currentern.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace currentern {

namespace {

// Project window event highlight. While an overwrite drag (follows_event.cpp) would change other events that share the
// dragged event's pattern, those events get a two-pixel frame in Cubase's warning orange (sequencer.warning, the colour of
// the write lock and of unbound controls), painted over the event after Cubase has drawn it, so the content stays visible.
//
// Mechanism: a post-hook on MEventViewer::drawEvent (vslot 227 of the Project window's per-track views), which runs once
// per drawn event with the event's pixel rect and the PortDevice, so scrolling, zooming, folded and hidden tracks and the
// dirty region are Cubase's own business: an event that is not drawn is not framed. Changes of the set repaint the track
// view list (UView::invalidRect), once per change. The set is dropped when the drag manipulator is destroyed
// (released or cancelled; PSizeEventManipulator's destructor) and when the size is committed.
//
// All of it runs on the UI thread; the lock only keeps a paint on another thread from reading a vector being replaced.

// MEventViewer::drawEvent(viewer, MEvent*, MEditContext*, GTK::PortDevice*, const int32 rect[4], dirty rect*, ...): the
// event's rect is in the viewer's coordinates, which is what the port draws in.
using DrawEventFn    = uint64_t (__fastcall*)(void* viewer, void* ev, void* ctx, void* port, const int32_t* rect,
                                              const int32_t* dirty, const void* extra);
using SizeManipDtorFn = void* (__fastcall*)(void* self, uint32_t flags);
using PenCtorFn      = void* (__fastcall*)(void* pen, const uint16_t* rgba16, int32_t width, uint8_t pattern);
using DrawRectFn     = void  (__fastcall*)(void* drawSubobject, const int32_t* rect);

// GTK::PortDevice (as Cuantify's ghost paints it): +0x30 PhysicalDevice (virtual base at +8 + vbtable[2]) owns setPen
// (vslot 16); +0x88 the drawing subobject that frameRect takes.
constexpr size_t  kOffPortPhysical = 0x30;
constexpr size_t  kOffPortDraw     = 0x88;
constexpr int     kVslotDevSetPen  = 16;
constexpr int     kVslotInvalidRect = 33; // UView::invalidRect(const int32 rect[4])
constexpr int32_t kDirtyPad        = 4;   // MEventViewer::drawEvents widens the dirty rect by the event margins
constexpr CuColor kWarningFallback = 0xFFF2973Du; // sequencer.warning (242,151,61)

DrawEventFn     g_origDrawEvent = nullptr;
SizeManipDtorFn g_origDtor      = nullptr;
PenCtorFn       g_penCtor       = nullptr;
DrawRectFn      g_frameRect     = nullptr;
void**          g_vtList        = nullptr; // PTrackViewList's vtable: the only list class the repaint is known to work on

SRWLOCK            g_lock = SRWLOCK_INIT;
std::vector<void*> g_events;               // sorted
void*              g_list  = nullptr;      // the track view list to repaint
uint16_t           g_rgba[4] = { 0xF2F2, 0x9797, 0x3D3D, 0xFFFF };
std::atomic<int32_t> g_count{ 0 };
std::atomic<int32_t> g_repaints{ 0 };      // track view list repaints requested (acceptance tests)
std::atomic<int32_t> g_painted{ 0 };       // frames painted since the last reset (acceptance tests)
constexpr int32_t  kPaintedLog = 512;
struct PaintedFrame { void* ev; int32_t r[4]; };
PaintedFrame       g_paintedLog[kPaintedLog]; // the first frames since the last reset: event and rect
bool               g_ready = false;
bool               g_loggedFirst = false;
bool               g_warnedRepaint = false; // the repaint-target warning went out for this drag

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

// The two-pixel frame, inside the event rect. Cubase's port is clipped to the part of the view being repainted (the dirty
// region and the view's own area), so a side of the event that is scrolled out of the view gets no line without help.
// False when anything about the port looked wrong or reading faulted.
bool sehPaintFrame(void* port, const int32_t* rect, const uint16_t* rgba)
{
    __try {
        uint8_t* phys = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(port) + kOffPortPhysical);
        if (!phys) return false;
        uint8_t* vbt = *reinterpret_cast<uint8_t* const*>(phys + 8);
        if (!vbt) return false;
        void* dev     = phys + 8 + *reinterpret_cast<const int32_t*>(vbt + 8);
        void* drawSub = static_cast<uint8_t*>(port) + kOffPortDraw;

        alignas(16) unsigned char pen[0x40] = {};
        g_penCtor(pen, rgba, 1, 0);
        vcall<void>(dev, kVslotDevSetPen, static_cast<const void*>(pen));
        int32_t frame[4] = { rect[0], rect[1], rect[2], rect[3] };
        g_frameRect(drawSub, frame);
        if (frame[2] - frame[0] > 4 && frame[3] - frame[1] > 4) {
            int32_t inner[4] = { rect[0] + 1, rect[1] + 1, rect[2] - 1, rect[3] - 1 };
            g_frameRect(drawSub, inner);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool sehReadRect(const int32_t* src, int32_t* dst)
{
    __try {
        for (int i = 0; i < 4; ++i) dst[i] = src[i];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool isMember(void* ev)
{
    bool found;
    AcquireSRWLockShared(&g_lock);
    found = std::binary_search(g_events.begin(), g_events.end(), ev);
    ReleaseSRWLockShared(&g_lock);
    return found;
}

uint64_t __fastcall hkDrawEvent(void* viewer, void* ev, void* ctx, void* port, const int32_t* rect, const int32_t* dirty,
                                const void* extra)
{
    // The result is passed on as it came (the callers ignore it, and nothing here changes the return register).
    uint64_t ret = g_origDrawEvent(viewer, ev, ctx, port, rect, dirty, extra);
    // The hot path for every event of every viewer: one load while no drag highlights anything.
    if (g_count.load(std::memory_order_relaxed) == 0 || !ev || !port || !rect) return ret;
    if (!isActive() || isExiting() || !isMember(ev)) return ret;

    int32_t r[4];
    if (!sehReadRect(rect, r) || r[2] <= r[0] || r[3] <= r[1]) return ret;
    int32_t d[4];
    if (dirty && sehReadRect(dirty, d) && d[2] > d[0] && d[3] > d[1]) {
        // Not in this repaint: its pixels are not being redrawn, nothing to put the frame on.
        if (r[2] < d[0] - kDirtyPad || r[0] > d[2] + kDirtyPad || r[3] < d[1] - kDirtyPad || r[1] > d[3] + kDirtyPad) return ret;
    }
    if (sehPaintFrame(port, r, g_rgba)) {
        int32_t i = g_painted.fetch_add(1, std::memory_order_relaxed);
        if (i >= 0 && i < kPaintedLog) { g_paintedLog[i].ev = ev; std::memcpy(g_paintedLog[i].r, r, sizeof r); }
    }
    return ret;
}

// Repaints the whole track view list: the events of the set that changed are not known as rects here (the draw hook is
// the only place that gets them), so the list is invalidated once per change. Only the PTrackViewList class is repainted
// (the whole vtable is compared, not one slot). UView::getBounds (+0x1F0 of the view data) is in the view's own drawing
// space, the one UView::invalidRect takes and the one the events are drawn in.
bool sehInvalidate(void* list)
{
    __try {
        void** vt = *reinterpret_cast<void***>(list);
        if (!vt || vt != g_vtList) return false; // not the view class the repaint was checked on
        const int32_t* b = reinterpret_cast<const int32_t*(__fastcall*)(void*)>(g_syms.uviewGetBounds)(list);
        if (!b) return false;
        int32_t r[4] = { b[0], b[1], b[2], b[3] };
        if (r[2] <= r[0] || r[3] <= r[1]) return false;
        vcall<void>(list, kVslotInvalidRect, static_cast<const int32_t*>(r));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void repaint(void* list)
{
    if (!list || isExiting()) return;
    g_repaints.fetch_add(1, std::memory_order_relaxed);
    if (!sehInvalidate(list)) {
        if (g_warnedRepaint) return; // once per drag, not on every mouse move
        g_warnedRepaint = true;
        g_host->log(g_host, CU_LOG_WARN, "highlight: could not repaint the track view list %p (not a PTrackViewList, or it faulted)", list);
    }
}

void* __fastcall hkSizeManipDtor(void* self, uint32_t flags)
{
    // The drag is over, released or cancelled: the highlight goes before the manipulator does (the list is still alive).
    if (g_ready && !isExiting()) {
        highlightClear();
        dragMemosForget();
        g_warnedRepaint = false;
    }
    return g_origDtor(self, flags);
}

} // namespace

bool initHighlight()
{
    g_syms.eventDrawEvent  = g_host->resolve("MEventViewer::drawEvent");
    g_syms.sizeManipDtor   = g_host->resolve("PSizeEventManipulator::dtor");
    g_syms.uviewInvalidRect = g_host->resolve("UView::invalidRect");
    g_penCtor   = reinterpret_cast<PenCtorFn>(g_host->resolve("GTK::Pen::ctor"));
    g_frameRect = reinterpret_cast<DrawRectFn>(g_host->resolve("GTK::PortDevice::frameRect"));
    if (!g_syms.eventDrawEvent || !g_syms.sizeManipDtor || !g_syms.uviewInvalidRect || !g_syms.uviewGetBounds ||
        !g_penCtor || !g_frameRect) {
        g_host->log(g_host, CU_LOG_WARN, "highlight: symbols unresolved, event highlight off");
        return false;
    }
    if (!CU_HOST_HAS_FN(g_host, vtable)) return false;
    void** vt = static_cast<void**>(g_host->vtable(".?AVPSizeEventManipulator@Steinberg@@", 0));
    if (!vt || vt[4] != g_syms.sizeManipDtor) {
        g_host->log(g_host, CU_LOG_WARN, "highlight: PSizeEventManipulator vtable slot 4 is not the destructor, event highlight off");
        return false;
    }
    void** vtList = static_cast<void**>(g_host->vtable(".?AVPTrackViewList@Steinberg@@", 0));
    if (!vtList || vtList[kVslotInvalidRect] != g_syms.uviewInvalidRect) {
        g_host->log(g_host, CU_LOG_WARN, "highlight: PTrackViewList vtable slot %d is not invalidRect, event highlight off", kVslotInvalidRect);
        return false;
    }
    g_vtList = vtList;
    // The destructor first: a highlight that is set must always have its way to be cleared.
    int rc = g_host->hookSymbol(g_host, "PSizeEventManipulator::dtor", (void*)&hkSizeManipDtor, (void**)&g_origDtor);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_WARN, "hookSymbol(PSizeEventManipulator::dtor) failed: rc=%d, event highlight off", rc);
        return false;
    }
    rc = g_host->hookSymbol(g_host, "MEventViewer::drawEvent", (void*)&hkDrawEvent, (void**)&g_origDrawEvent);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_WARN, "hookSymbol(MEventViewer::drawEvent) failed: rc=%d, event highlight off", rc);
        return false; // the destructor hook only clears an empty set
    }
    g_ready = true;
    g_host->log(g_host, CU_LOG_INFO, "event highlight initialized (MEventViewer::drawEvent, PSizeEventManipulator::dtor)");
    return true;
}

void highlightPublish(void* manip, void* list, void* const* events, int32_t n)
{
    if (!g_ready || isExiting()) return;
    if (n <= 0 || !events || !list) { highlightClear(); return; }

    std::vector<void*> next(events, events + n);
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
    g_host->log(g_host, CU_LOG_DEBUG, "highlight: set changed, %d event(s), repainting list %p", static_cast<int>(n), list);

    if (!g_loggedFirst) {
        g_loggedFirst = true;
        g_host->log(g_host, CU_LOG_INFO, "highlight: first set of %d event(s) for the drag %p, repainting list %p", static_cast<int>(n), manip, list);
    }
    repaint(list);
}

void highlightClear()
{
    if (!g_ready || g_count.load(std::memory_order_relaxed) == 0) return; // every mouse move of an Alt-less drag comes here
    void* list;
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
