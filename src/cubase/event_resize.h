#pragma once

// Adapter, category event_resize (ER): Project window event size drags - the drag loop, its tip text, its end, the
// resize's undo action, the in-place action, the event overlay paint and the track view list repaint.
//
// The six hooks are thin detours that call the mod's handlers (ResizeHandlers); the decisions (Alt / Shift, the pattern
// planners, the highlight set, the tip wording) stay in the mod. GSizeManipulator::endManipulation is hooked by Cuantify
// as well (chained, load order); batch 2's fine split replaces both with one core dispatcher.
//
// Threads: every hook and every function here runs on the UI thread (inside Cubase's own call that hands the handle out).
// Handles (handles.h) are borrowed for the call or callback that hands them out unless stated otherwise.
//
// Drag lifetime: PSizeEventManipulator::manipulate is Cubase's modal drag loop; it pumps messages until the mouse is
// released, and the tip, paint and destroy hooks run inside it. A `drag` handed to dragLoop stays valid until dragLoop
// returns, across those pumps, and so do the CuEvent handles it sizes (sizeDragPatternEvents) and its CuTrackList
// (sizeDragTrackList): the mod keeps them for the drag (the drag in progress, the tip memos, the highlight set) and drops
// them when dragLoop returns or dragDestroyed runs.

#include <cstdint>
#include <vector>

#include <cubays/cubays.h>

#include "handles.h"

namespace currentern::cubase {

// The mod's side of the hooks. Every member is required once its hook is installed. All run on the UI thread.
struct ResizeHandlers {
    // GUndoManager::addDoneAction (every undoable edit of Cubase): called before Cubase records `action`. `action` is
    // borrowed for the call and may be null.
    void (*actionRecording)(CuAction* action);
    // GSizeManipulator::endManipulation (any size manipulator, not only the Project window's): called instead of it;
    // `runOriginal(drag)` runs Cubase's own once and returns its result, which the handler returns. `drag` is borrowed for
    // the call and may be null.
    uint8_t (*sizeEnd)(CuSizeDrag* drag, uint8_t (*runOriginal)(CuSizeDrag*));
    // PSizeEventManipulator::manipulate (the Project window's modal size drag loop): called instead of it, like sizeEnd.
    // `drag` stays valid until the handler returns, across the loop's message pumps (see Drag lifetime above).
    uint64_t (*dragLoop)(CuSizeDrag* drag, uint64_t (*runOriginal)(CuSizeDrag*));
    // PSizingStringFeedback::getString: after Cubase built the drag tip text into `out` (`result`: Cubase's return value,
    // low byte 0 = no text). `fb` and `out` are borrowed for the call and may be null.
    void (*tipText)(CuSizeFeedback* fb, uint64_t result, CuText* out);
    // MEventViewer::drawEvent: after Cubase drew `ev` into `port` (`rect`: the event's rect, `dirty`: the repainted
    // rect or null). All borrowed for the call; read `rect` / `dirty` with copyRect (paint.h).
    void (*eventPainted)(CuEvent* ev, CuPaintPort* port, const int32_t* rect, const int32_t* dirty);
    // PSizeEventManipulator's deleting destructor: called before it runs (the drag is over, released or cancelled).
    void (*dragDestroyed)(CuSizeDrag* drag);
};

enum class ResizeHook { ActionRecording, SizeEnd, DragLoop, TipText, EventPainted, DragDestroyed };

// Sets the handlers the hooks call (copied). UI thread, before the first installResizeHook.
void setResizeHandlers(const ResizeHandlers& h);

// Installs one hook (chained, through its touchpoint row). Returns the host's hookSymbol code: 0 = installed; on failure
// logs "hookSymbol(<symbol>) failed: rc=<code><consequence>" at `logLevel`. UI thread, in CubaysModMain.
int installResizeHook(ResizeHook which, CuLogLevel logLevel, const char* consequence);

// --- Size drags ---------------------------------------------------------------------------------------------------------

struct SizeDragFacts {
    bool    match;        // a Project window event size drag (PSizeEventManipulator: vtable slot 25 is its manipulate)
    bool    rightEdge;    // sizing the end edge only
    bool    rectChanged;  // the new size rect differs from the old one
    int32_t entries;      // events being sized
    int32_t liveEntries;  // how many of them (the first ones) the drag keeps up to date while it runs
};

// Reads the facts of `drag`; false when reading faulted (`f` then says no match).
bool sizeDragFacts(CuSizeDrag* drag, SizeDragFacts* f);

// The pattern events among the events `drag` sizes (mixed selections hold other kinds), at most `cap`, into `out`
// (borrowed like `drag`). Returns the count, -1 when reading faulted. Only for a drag whose facts match.
int sizeDragPatternEvents(CuSizeDrag* drag, CuEvent** out, int cap);

// The track view list the drag was started from; null when reading faulted. Only for a drag whose facts match.
CuTrackList* sizeDragTrackList(CuSizeDrag* drag);

// The document's undo manager, found through the drag's track view list the way the resize's own action finds it (not the
// global manager the native code falls back to: it outlives the project while the pattern commands point into it). Null
// when the document path does not give one. Valid while the project is open. Only for a drag whose facts match.
CuUndoManager* sizeDragUndoManager(CuSizeDrag* drag);

// The event the tip text is about; null when reading faulted.
CuEvent* feedbackEvent(CuSizeFeedback* fb);

// The text of `text` when it is a wide string of at most `cap` chars, copied into `dst` (not terminated). Returns its
// length, -1 when it is not one, does not fit or reading faulted.
int readWideText(const CuText* text, char16_t* dst, int cap);

// Sets `text` to the `len` chars at `src` (Cubase's FString::assign); false when it faulted.
bool assignText(CuText* text, const char16_t* src, int len);

// Repaints the whole of `list` (a PTrackViewList; the whole vtable is compared, not one slot). False when it is not one,
// its bounds are empty or it faulted. `list` must be the list of a drag in progress (borrowed).
bool repaintTrackList(CuTrackList* list);

// --- Undo actions -------------------------------------------------------------------------------------------------------

constexpr int32_t kMaxMacroChildren = 1000000;  // a macro command's child walk stops (and logs) here

// Number of commands in `action`.
int32_t actionCommandCount(CuAction* action);

// The pattern events whose length a size command of `action` changed on the right edge / length (MSizeCommand family,
// also inside macro commands, depth <= 6), in command order, with repeats, into `out` (borrowed like `action`): only
// commands with flags that may unroll (sizeCommandMayUnroll), not MSizeStartCommand, whose length really changed.
// `count`: actionCommandCount's result.
void actionSizedPatternEvents(CuAction* action, int32_t count, std::vector<CuEvent*>& out);

// Performs `command` (a pattern or switch command built by pattern.h, holding one reference) and adds it to `action`;
// the local reference is dropped either way (the action keeps its own when performed). False when it did not perform.
bool actionPerformAndAdd(CuAction* action, void* command);

// A new "Edit" / "Size" action (the names Cubase's own resize action has); null when out of memory. The caller owns one
// reference: releaseAction drops it.
CuAction* newSizeAction();
void      releaseAction(CuAction* action);

// Records the already performed `action` on `mgr` (IUndoManager addDoneAction); false when it refused (undo disabled,
// inside an undo / redo).
bool undoManagerAddDone(CuUndoManager* mgr, CuAction* action);

// Reverts the performed `action` (GAction::undo).
void undoAction(CuAction* action);

} // namespace currentern::cubase
