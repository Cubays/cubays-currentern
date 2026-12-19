#pragma once

// Opaque handles the adapter hands to the rest of the mod. Each stands for a Cubase object; only src/cubase knows what
// is behind it. Lifetimes are stated per function in the category headers; none may be kept across a Cubase message
// pump unless a header says so (event_resize.h: a size drag's handles stay valid across its drag loop's pumps).

namespace currentern::cubase {

struct CuEvent;         // an event of the Project window (MEvent; MPatternEvent where a function says so)
struct CuTrack;         // the MIDI track event an event belongs to
struct CuPatternModel;  // the live document pattern model of a track (PatternEditorModel)
struct CuPattern;       // a pattern inside a pattern model (lives by value in the model's array)
struct CuPatternNode;   // the owner node of a pattern event (what the switch command takes)
struct CuAction;        // an undo action (GAction)
struct CuUndoManager;   // a document undo manager (IUndoManager)
struct CuSizeDrag;      // a size manipulator (GSizeManipulator; PSizeEventManipulator for Project window size drags)
struct CuSizeFeedback;  // the text feedback of a size drag (PSizingStringFeedback)
struct CuText;          // a Cubase string (FString)
struct CuTrackList;     // the Project window's track view list (PTrackViewList)
struct CuPaintPort;     // a GTK::PortDevice of a paint pass

} // namespace currentern::cubase
