#pragma once

// Adapter, category pattern_editor (PE): the Pattern Editor's limits and engine paths - the step cap (22 code patches,
// the step count setters and value boxes), the chunked step selection store, the tie guard around Cubase's lane resize,
// and the fast paths for long patterns (steps and property paint, playback loop start). These are core-owned behaviour
// with a mod switch: the detours here read the mod's state (currentern.h: active / exiting, the step cap setting, the
// diagnostic switches) and call its Cubase-free logic (currentern_logic.h).
//
// Threads: install / revert / setStepCap run on the UI thread (CubaysModMain, the settings callback, CubaysModExit's
// caller). The detours run where Cubase calls them: the Pattern Editor's UI thread, except PatternPlayback::stepLoop,
// whose thread is not verified (no mod callback runs there).

#include <cstdint>

#include "handles.h"

namespace currentern::cubase {

// --- Step cap -----------------------------------------------------------------------------------------------------------

// Applies the 4 static patches and the 18 step cap patches at `cap`, then hooks the three step count setters and the two
// controllers' initValues / update / dtorImpl (value box maximum). False (and every patch reverted, logged) on any
// failure; hooks installed before a failure stay as pass-throughs while the mod is inactive.
bool installStepCap(int32_t cap);

// Reverts every patch (static and cap). Idempotent.
void revertStepCap();

// Re-patches the 18 cap sites atomically to `newCap` (all or none) and raises the maximum of every step count box that
// is open. False when the re-patch failed (the old cap stays everywhere).
bool setStepCap(int32_t newCap);

// --- Step selection store -----------------------------------------------------------------------------------------------

// Hooks the 8 StepSelection functions: keys are lane + chunk * 0x10000 (128 steps per chunk), the readers walk the tree.
bool installSelectionStore();

// --- Tie guard ----------------------------------------------------------------------------------------------------------

// Called around Pattern::resizeLaneRepairTies (every native lane resize of a pattern: the step count boxes, their other
// callers and the mod's own cut): before = true before Cubase's resize, false after. `pat` is borrowed for the call
// (repairLaneTies in pattern.h works on it). UI thread.
using LaneResizeFn = void (*)(CuPattern* pat, int32_t lane, int32_t newLen, bool before);

// Hooks Pattern::resizeLaneRepairTies; `fn` runs only while the mod is active and the guard is not switched off.
bool installTieGuard(LaneResizeFn fn);

// --- Fast paths ---------------------------------------------------------------------------------------------------------

// Hooks StepsViewRenderer::draw and PropertyViewRenderer::draw: copies of Cubase's draw code that start at the first
// visible step (O(visible) instead of O(steps)); off (Cubase's own) while inactive or switched off by the diag mask.
bool installFastPaint();

// Hooks PatternPlayback::stepLoop: the loop starts at the slice's step instead of step 0 (O(1)); Cubase's own while
// inactive, switched off, or when the slice cannot be started that way.
bool installFastPlayback();

} // namespace currentern::cubase
