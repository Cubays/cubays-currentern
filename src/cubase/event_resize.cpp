#include "event_resize.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstring>

#include <cubays/internals.hpp>

#include "../currentern.h"
#include "layout.h"
#include "pattern.h"
#include "touchpoints.h"

namespace currentern::cubase {

namespace {

using cubays::native::vcall;

inline bool isTypeOf(void* fobj, const char* typeName)
{
    return cubays::native::isTypeOf(fobj, typeName, vslot::FObject::isTypeOf);
}

ResizeHandlers g_h{};

// --- Hooks ----------------------------------------------------------------------------------------------------------------

using UndoAddDoneFn   = uint8_t  (__fastcall*)(void* undoMgr, void* action);
using EndManipFn      = uint8_t  (__fastcall*)(void* manip);
using ManipulateFn    = uint64_t (__fastcall*)(void* manip);
using GetStringFn     = uint64_t (__fastcall*)(void* self, void* view, const int32_t* pt, void* out);
using DrawEventFn     = uint64_t (__fastcall*)(void* viewer, void* ev, void* ctx, void* port, const int32_t* rect,
                                               const int32_t* dirty, const void* extra);
using SizeManipDtorFn = void*    (__fastcall*)(void* self, uint32_t flags);

UndoAddDoneFn   g_origUndoAddDone = nullptr;
EndManipFn      g_origEndManip    = nullptr;
ManipulateFn    g_origManipulate  = nullptr;
GetStringFn     g_origGetString   = nullptr;
DrawEventFn     g_origDrawEvent   = nullptr;
SizeManipDtorFn g_origDtor        = nullptr;

uint8_t runOriginalEnd(CuSizeDrag* d) { return g_origEndManip(d); }
uint64_t runOriginalLoop(CuSizeDrag* d) { return g_origManipulate(d); }

uint8_t __fastcall hkUndoAddDoneAction(void* undoMgr, void* action)
{
    g_h.actionRecording(static_cast<CuAction*>(action));
    return g_origUndoAddDone(undoMgr, action);
}

// In place: an edge size drag that ends at the old size (pressed and released without moving, or moved and brought
// back) records no resize, because GSizeManipulator::endManipulation (vslot 26, 0x368B120) returns before it builds
// the "Interpret" action when the new and old size rects are equal.
uint8_t __fastcall hkEndManipulation(void* manip)
{
    return g_h.sizeEnd(static_cast<CuSizeDrag*>(manip), &runOriginalEnd);
}

uint64_t __fastcall hkManipulate(void* manip)
{
    return g_h.dragLoop(static_cast<CuSizeDrag*>(manip), &runOriginalLoop);
}

// Runs on every mouse move of a Project window edge drag (Cubase rebuilds the text each time the snapped position
// changes).
uint64_t __fastcall hkGetString(void* self, void* view, const int32_t* pt, void* out)
{
    uint64_t r = g_origGetString(self, view, pt, out);
    g_h.tipText(static_cast<CuSizeFeedback*>(self), r, static_cast<CuText*>(out));
    return r;
}

// MEventViewer::drawEvent(viewer, MEvent*, MEditContext*, GTK::PortDevice*, const int32 rect[4], dirty rect*, ...) (vslot
// 227 of the Project window's per-track views): runs once per drawn event with the event's pixel rect (in the viewer's
// coordinates, which is what the port draws in). The result is passed on as it came.
uint64_t __fastcall hkDrawEvent(void* viewer, void* ev, void* ctx, void* port, const int32_t* rect, const int32_t* dirty,
                                const void* extra)
{
    uint64_t ret = g_origDrawEvent(viewer, ev, ctx, port, rect, dirty, extra);
    g_h.eventPainted(static_cast<CuEvent*>(ev), static_cast<CuPaintPort*>(port), rect, dirty);
    return ret;
}

void* __fastcall hkSizeManipDtor(void* self, uint32_t flags)
{
    g_h.dragDestroyed(static_cast<CuSizeDrag*>(self));
    return g_origDtor(self, flags);
}

// Cubase's own "Edit" / "Size" strings (what endManipulation passes to the GAction constructor), read at their raw
// RVAs (rows "GSizeManipulator.strEdit" / ".strSize"), when they still read as expected.
const char* cubaseString(uintptr_t rva, const char* expected)
{
    const char* p = reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + rva);
    return std::strcmp(p, expected) == 0 ? p : expected;
}

// The raw RVA rows of the two strings (touchpoints.cpp).
uintptr_t rawRva(const char* id)
{
    for (size_t i = 0; i < kTouchpointCount; ++i) {
        const Touchpoint& t = kTouchpoints[i];
        if (t.kind == TpKind::Raw && std::strcmp(t.id, id) == 0) return t.rva;
    }
    return 0;
}

void collectSized(void* fobj, int depth, std::vector<CuEvent*>& out)
{
    if (!fobj || depth > 6) return;

    if (isTypeOf(fobj, "MMacroCommand")) {
        auto fnNext = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.dlistIterNext);
        struct RawIter { void* vt; void* list; void* cur; };
        static_assert(offsetof(RawIter, list) == off::CmDLinkedListIter::list && offsetof(RawIter, cur) == off::CmDLinkedListIter::cur,
                      "CmDLinkedList iterator layout");
        RawIter it{ nullptr, static_cast<char*>(fobj) + off::MMacroCommand::list,
                    *reinterpret_cast<void**>(static_cast<char*>(fobj) + off::MMacroCommand::listHead) };
        int32_t guard = 0;
        while (it.cur && guard < kMaxMacroChildren) {
            ++guard;
            void* child = fnNext(&it);
            if (!child) break;
            collectSized(child, depth + 1, out);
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
    if (!vt || vt[vslot::MSizeCommand::doUndo] != g_syms.msizeDoUndo) return;

    // Only right-edge / end / length changes trigger follows-event; left-edge / start changes do NOT.
    // MSizeCommand flags (+0x20): bit 1 (0x02) = start changed, bit 2 (0x04) = length changed.
    uint16_t flags = *reinterpret_cast<const uint16_t*>(static_cast<const char*>(fobj) + off::MSizeCommand::flags);
    if (!sizeCommandMayUnroll(flags)) return;
    if (isTypeOf(fobj, "MSizeStartCommand")) return;

    double savedLen = *reinterpret_cast<const double*>(static_cast<const char*>(fobj) + off::MSizeCommand::oldLength);
    void*  ev       = *reinterpret_cast<void* const*>(static_cast<const char*>(fobj) + off::MSizeCommand::event);
    if (!ev || !isTypeOf(ev, "MPatternEvent")) return;

    // The event length is the pattern's play time: live playback (0x27057A0 -> 0x34FAFE0) measures the slice from the
    // event start and passes the event length, no start phase. ev+0x58 / +0x5C (vslots 47-50) are generic event
    // properties (the pattern -> MIDI converter 0x26ED210 copies them to the new part), not a phase. A split's right
    // half therefore restarts the pattern at its own start, like any event.
    double curLen = patternEventLength(static_cast<CuEvent*>(ev));
    if (!lengthChanged(curLen, savedLen)) return;

    out.push_back(static_cast<CuEvent*>(ev));
}

} // namespace

void setResizeHandlers(const ResizeHandlers& h)
{
    g_h = h;
}

int installResizeHook(ResizeHook which, CuLogLevel logLevel, const char* consequence)
{
    const char* sym = nullptr;
    void* detour = nullptr;
    void** original = nullptr;
    switch (which) {
        case ResizeHook::ActionRecording:
            sym = "GUndoManager::addDoneAction"; detour = (void*)&hkUndoAddDoneAction; original = (void**)&g_origUndoAddDone;
            break;
        case ResizeHook::SizeEnd:
            sym = "GSizeManipulator::endManipulation"; detour = (void*)&hkEndManipulation; original = (void**)&g_origEndManip;
            break;
        case ResizeHook::DragLoop:
            sym = "PSizeEventManipulator::manipulate"; detour = (void*)&hkManipulate; original = (void**)&g_origManipulate;
            break;
        case ResizeHook::TipText:
            sym = "PSizingStringFeedback::getString"; detour = (void*)&hkGetString; original = (void**)&g_origGetString;
            break;
        case ResizeHook::EventPainted:
            sym = "MEventViewer::drawEvent"; detour = (void*)&hkDrawEvent; original = (void**)&g_origDrawEvent;
            break;
        case ResizeHook::DragDestroyed:
            sym = "PSizeEventManipulator::dtor"; detour = (void*)&hkSizeManipDtor; original = (void**)&g_origDtor;
            break;
    }
    if (!sym) return -1000;
    int rc = hookRow(g_host, sym, detour, original);
    if (rc != 0) g_host->log(g_host, logLevel, "hookSymbol(%s) failed: rc=%d%s", sym, rc, consequence ? consequence : "");
    return rc;
}

// --- Size drags ---------------------------------------------------------------------------------------------------------

// PSizeEventManipulator (Project window, Cubase 16.0.10.208): +0x18 controller (the track view list), +0xA8 flags
// (bit 0 = start edge, bit 2 = end edge), +0x180 / +0x188 vector of entries whose +0x08 is the MEvent being sized.
// Read under SEH: the layout is only known for the Project window's PSizeEventManipulator, and an AV here must not
// reach Cubase's drag handling.
bool sizeDragFacts(CuSizeDrag* drag, SizeDragFacts* f)
{
    void* manip = drag;
    __try {
        f->match = f->rightEdge = f->rectChanged = false;
        f->entries = f->liveEntries = 0;
        void** vt = *reinterpret_cast<void***>(manip);
        if (!vt || vt[vslot::PSizeEventManipulator::manipulate] != g_syms.sizeEventManipulate) return true;
        f->match = true;
        uint32_t flags = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(manip) + off::PSizeEventManipulator::flags);
        f->rightEdge = isRightEdgeFlags(flags);
        int32_t a[4] = {}, b[4] = {};
        vcall<void>(manip, vslot::PSizeEventManipulator::newSize, a);
        vcall<void>(manip, vslot::PSizeEventManipulator::oldSize, b);
        f->rectChanged = std::memcmp(a, b, sizeof a) != 0;
        void** beg = *reinterpret_cast<void***>(static_cast<char*>(manip) + off::PSizeEventManipulator::entries + off::StdVector::begin);
        void** end = *reinterpret_cast<void***>(static_cast<char*>(manip) + off::PSizeEventManipulator::entries + off::StdVector::end);
        f->entries = (beg && end >= beg) ? static_cast<int32_t>(end - beg) : 0;
        f->liveEntries = *reinterpret_cast<const int32_t*>(static_cast<const char*>(manip) + off::PSizeEventManipulator::liveEntries);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int sizeDragPatternEvents(CuSizeDrag* drag, CuEvent** out, int cap)
{
    void* manip = drag;
    __try {
        void** beg = *reinterpret_cast<void***>(static_cast<char*>(manip) + off::PSizeEventManipulator::entries + off::StdVector::begin);
        void** end = *reinterpret_cast<void***>(static_cast<char*>(manip) + off::PSizeEventManipulator::entries + off::StdVector::end);
        if (!beg || end < beg) return 0;
        int n = 0;
        for (void** e = beg; e != end && n < cap; ++e) {
            if (!*e) continue;
            void* ev = *reinterpret_cast<void**>(static_cast<char*>(*e) + off::SizeEntry::event);
            if (ev && isTypeOf(ev, "MPatternEvent")) out[n++] = static_cast<CuEvent*>(ev);
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

CuTrackList* sizeDragTrackList(CuSizeDrag* drag)
{
    __try {
        return *reinterpret_cast<CuTrackList**>(reinterpret_cast<char*>(drag) + off::PSizeEventManipulator::controller);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// Found through the controller's context like the resize's own action does it (0x2724AD0 / 0x2726AE0).
CuUndoManager* sizeDragUndoManager(CuSizeDrag* drag)
{
    using DocContextFn = void* (__fastcall*)(void* viewMap);
    void* ctl = *reinterpret_cast<void**>(reinterpret_cast<char*>(drag) + off::PSizeEventManipulator::controller);
    if (!ctl) return nullptr;
    void* ctx = reinterpret_cast<DocContextFn>(g_syms.trackViewDocContext)(static_cast<char*>(ctl) + off::TrackViewList::docContextArg);
    if (!ctx) return nullptr;
    // MRoot.impl in the core map: 0x180 on 16.0.10.208 (0x178 on 16.0.5.174); the map offers no offset lookup to mods.
    void* doc = *reinterpret_cast<void**>(static_cast<char*>(ctx) + off::MRoot::impl);
    if (!doc) return nullptr;
    return *reinterpret_cast<CuUndoManager**>(static_cast<char*>(doc) + off::MRootImpl::undoManager);
}

// PSizingStringFeedback (0x28 bytes): +0x10 the MEvent being sized.
CuEvent* feedbackEvent(CuSizeFeedback* fb)
{
    __try {
        return *reinterpret_cast<CuEvent**>(reinterpret_cast<char*>(fb) + off::PSizingStringFeedback::event);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// FString: +0x08 buffer, +0x10 flags (bits 0..29 length, bit 30 wide): the SDK's layout (cubays/internals.hpp).
int readWideText(const CuText* text, char16_t* dst, int cap)
{
    const void* fs = text;
    __try {
        uint32_t flags = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(fs) + cubays::native::kFStringFlags);
        const char16_t* buf = *reinterpret_cast<const char16_t* const*>(static_cast<const char*>(fs) + cubays::native::kFStringBuffer);
        int len = static_cast<int>(flags & cubays::native::kFStringLenMask);
        if ((flags & cubays::native::kFStringWideFlag) == 0 || !buf || len < 0 || len > cap) return -1;
        std::memcpy(dst, buf, static_cast<size_t>(len) * sizeof(char16_t));
        return len;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool assignText(CuText* text, const char16_t* src, int len)
{
    using FStringAssignFn = void (__fastcall*)(void* fstr, const char16_t* src, int32_t len, uint8_t nulTerminated);
    __try {
        reinterpret_cast<FStringAssignFn>(g_syms.fstringAssign)(text, src, len, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Only the PTrackViewList class is repainted. UView::getBounds (+0x1F0 of the view data) is in the view's own drawing
// space, the one UView::invalidRect takes and the one the events are drawn in.
bool repaintTrackList(CuTrackList* listHandle)
{
    void* list = listHandle;
    __try {
        void** vt = *reinterpret_cast<void***>(list);
        if (!vt || vt != g_syms.vtTrackViewList) return false; // not the view class the repaint was checked on
        const int32_t* b = reinterpret_cast<const int32_t*(__fastcall*)(void*)>(g_syms.uviewGetBounds)(list);
        if (!b) return false;
        int32_t r[4] = { b[0], b[1], b[2], b[3] };
        if (r[2] <= r[0] || r[3] <= r[1]) return false;
        vcall<void>(list, vslot::UView::invalidRect, static_cast<const int32_t*>(r));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// --- Undo actions -------------------------------------------------------------------------------------------------------

int32_t actionCommandCount(CuAction* action)
{
    return vcall<int32_t>(reinterpret_cast<char*>(action) + off::GAction::targets, vslot::TArray::count);
}

void actionSizedPatternEvents(CuAction* action, int32_t count, std::vector<CuEvent*>& out)
{
    for (int32_t i = 0; i < count; ++i) {
        void** slot = vcall<void**>(reinterpret_cast<char*>(action) + off::GAction::targets, vslot::TArray::at, i);
        if (!slot || !*slot) continue;
        void* fobj = static_cast<char*>(*slot) - off::MCommand::actionTarget;
        collectSized(fobj, 0, out);
    }
}

// new -> perform -> add to the action, then drop the local reference (the action keeps its own when performed).
// Slot 3 of the GCommand sub-object (+0x10) is GCommand::perform for the pattern commands and MCommand::perform
// (change-follower scopes + command notification) for MSwitchPatternCommand, so call it virtually.
bool actionPerformAndAdd(CuAction* action, void* cmd)
{
    auto fnAddCmd = reinterpret_cast<void(__fastcall*)(void*, void*, uint8_t)>(g_syms.gactionAddCommand);
    char* sub = static_cast<char*>(cmd) + off::MCommand::actionTarget;
    uint8_t perfOk = vcall<uint8_t>(sub, vslot::IActionTarget::perform, static_cast<int32_t>(0));
    if (perfOk) fnAddCmd(action, sub, 1);
    vcall<void>(cmd, vslot::FObject::release);
    return perfOk != 0;
}

CuAction* newSizeAction()
{
    using GActionCtorFn = void* (__fastcall*)(void* self, const char* category, const char* name);
    auto fnNew = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    void* action = fnNew(off::GAction::size);
    if (!action) return nullptr;
    reinterpret_cast<GActionCtorFn>(g_syms.gactionCtor)(action, cubaseString(rawRva("GSizeManipulator.strEdit"), "Edit"),
                                                        cubaseString(rawRva("GSizeManipulator.strSize"), "Size"));
    return static_cast<CuAction*>(action);
}

void releaseAction(CuAction* action)
{
    if (action) vcall<void>(action, vslot::FObject::release);
}

bool undoManagerAddDone(CuUndoManager* mgr, CuAction* action)
{
    return vcall<uint8_t>(mgr, vslot::IUndoManager::addDoneAction, static_cast<void*>(action)) != 0;
}

void undoAction(CuAction* action)
{
    using GActionUndoFn = uint8_t (__fastcall*)(void* action);
    reinterpret_cast<GActionUndoFn>(g_syms.gactionUndo)(action);
}

} // namespace currentern::cubase
