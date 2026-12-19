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

#include "currentern_logic.h"
#include "cubase/handles.h"

namespace currentern {

// Undeclared diagnostic disable bitmask (read from settings JSON at startup or toggled via export).
enum DiagFlags : uint32_t {
    kDiagDisableStepsPaintOpt = 1u << 0,
    kDiagDisablePropPaintOpt  = 1u << 1,
    kDiagDisablePlaybackOpt   = 1u << 2,
    kDiagDisableTieGuard      = 1u << 3,
};

extern const CuHost* g_host;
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

// Module lifecycle (the Cubase side of each is in src/cubase/: pattern_editor.h installs the step cap, the selection
// store, the tie guard and the fast paths; event_resize.h the size drag hooks whose handlers are below).
bool initTieGuard();
bool initFollowsEvent();
bool initSizingTip();

// Handlers of the event_resize.h hooks (cubase::ResizeHandlers), set in CubaysModMain. UI thread.
void     onActionRecording(cubase::CuAction* action);                                            // follows_event.cpp
uint8_t  onSizeEnd(cubase::CuSizeDrag* drag, uint8_t (*runOriginal)(cubase::CuSizeDrag*));       // follows_event.cpp
uint64_t onDragLoop(cubase::CuSizeDrag* drag, uint64_t (*runOriginal)(cubase::CuSizeDrag*));     // follows_event.cpp
void     onTipText(cubase::CuSizeFeedback* fb, uint64_t result, cubase::CuText* out);            // sizing_tip.cpp
void     onEventPainted(cubase::CuEvent* ev, cubase::CuPaintPort* port, const int32_t* rect, const int32_t* dirty); // highlight.cpp
void     onDragDestroyed(cubase::CuSizeDrag* drag);                                               // highlight.cpp

// Drag tip (follows_event.cpp -> sizing_tip.cpp): what the Project window size drag in progress would do to the other
// events that use the dragged event's pattern (DragImpact: currentern_logic.h).
bool initDragImpact();
bool previewDragImpact(cubase::CuEvent* ev, DragImpact* out);
void tipDiagSetManip(void* manip);
void dragMemosForget();                    // the drag is over: drop what the previews worked out for it
void dragMoveTick();                        // a size feedback update of the drag in progress: refresh the highlight
void highlightDiagRefresh(void* manip);    // acceptance tests: the refresh a mouse move does, on a stand-in manipulator

// Highlight (highlight.cpp): the events the Project window size drag in progress would change are framed in the Project
// window while it runs. The set is published by follows_event.cpp after every mouse move and dropped when the drag ends.
bool initHighlight();
// Replaces the set (`n` == 0 or no events: clears it). `list` is the Project window's track view list, repainted where
// the set changed.
void highlightPublish(cubase::CuSizeDrag* manip, cubase::CuTrackList* list, cubase::CuEvent* const* events, int32_t n);
void highlightClear();
int32_t highlightCount();                  // acceptance tests
int32_t highlightRepaints();                // acceptance tests: repaints of the track view list requested so far
int32_t highlightPaintedTake(void** evOut, int32_t* rectOut, int32_t cap); // acceptance tests: frames painted since the last call (events, rects), resets the count

} // namespace currentern
