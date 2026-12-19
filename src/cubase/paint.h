#pragma once

// Adapter, category paint (PA; currentern's part): drawing inside a Cubase paint pass. Used by the event highlight
// (highlight.cpp) from the MEventViewer::drawEvent callback of event_resize.h.

#include <cstdint>

#include "handles.h"

namespace currentern::cubase {

// CuPaintPort (handles.h): borrowed for the paint callback that hands it out, never stored.

// The highlight frame: a 1-pixel rectangle on `rect` and, when the rect is wider and taller than 4 px, a second one inside
// it, in `rgba` (16 bits per channel), with a GTK pen set on the port's physical device. False when the port looked wrong
// or drawing faulted (nothing or part of the frame drawn). UI thread, inside the paint callback that handed out `port`;
// `rect` and `rgba` are the caller's, read during the call.
bool paintFrame(CuPaintPort* port, const int32_t rect[4], const uint16_t rgba[4]);

// Copies a rect Cubase handed over (4 int32, e.g. drawEvent's event or dirty rect) into `out`; false when reading it
// faulted. Any thread; `src` is borrowed for the call.
bool copyRect(const int32_t* src, int32_t out[4]);

} // namespace currentern::cubase
