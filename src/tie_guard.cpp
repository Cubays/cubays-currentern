#include "currentern.h"

#include "cubase/pattern.h"
#include "cubase/pattern_editor.h"

namespace currentern {

namespace {

// The tie logic (NativeShrinkSim, repairLaneTiesData, endCrossingTies, clearTieOrphans) and the design notes for the guard
// are in currentern_logic.cpp (offline tests: tests/currentern_selftest.cpp). This file is the guard around Cubase's lane
// resize (cubase/pattern_editor.h) and its log; the lane is read and repaired in place by cubase/pattern.h.

void guardLane(cubase::CuPattern* pat, int32_t lane, const char* when, int32_t newLen, bool beforeResize)
{
    int32_t n = 0;
    bool strict = false;
    int32_t changed = cubase::repairLaneTies(pat, lane, beforeResize ? newLen : 0, &n, &strict);
    if (changed > 0 && g_host && !isExiting()) {
        g_host->log(g_host, CU_LOG_INFO, "tie guard: lane %d (%d steps, resize to %d): %d step(s) with %s tie data made plain %s the resize",
                    lane, n, newLen, changed, strict ? "incomplete or impossible" : "impossible", when);
    }
}

// Every native lane resize goes through here: the Pattern Editor's step count boxes, the other native callers, and
// Currentern's own cut. Not covered: undo / redo (they restore a snapshot of the lanes), Double / Half Resolution, Undo
// Double Length and loading a lane, which do not call it. Before it, the lane is made safe for the native repair so it
// never meets tie data it would index out of the lane with (this is what keeps a lane that was grown past 128 steps
// earlier, or one saved by such a session, from corrupting memory when it is shortened); after it, the ties the repair
// itself writes are checked, which is where growing past 128 leaves the unstorable (127, 127) steps. Ties that are only
// incomplete are left as they are (see currentern_logic.cpp).
void onLaneResize(cubase::CuPattern* pat, int32_t lane, int32_t newLen, bool before)
{
    guardLane(pat, lane, before ? "before" : "after", newLen, before);
}

} // namespace

bool initTieGuard()
{
    return cubase::installTieGuard(&onLaneResize);
}

} // namespace currentern
