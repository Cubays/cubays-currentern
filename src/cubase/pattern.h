#pragma once

// Adapter, category pattern (PT): Pattern Editor data - pattern events, the patterns of a track's pattern model, plain
// copies of a pattern, the lanes' step buffers - and the pattern commands that go into an undo action. No hooks.
//
// Threads: every function runs on the UI thread (in the hooks of event_resize.h / pattern_editor.h, or in the mod's
// own handlers of them) unless it says otherwise. Handles (handles.h) are borrowed: a CuEvent / CuTrack / CuPatternModel
// for as long as the Cubase call that handed it out runs (a hook callback) or until the project changes; a CuPattern only
// until its model changes (patterns live by value in the model's array, so appending one can move them all).

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../currentern_logic.h"
#include "handles.h"

namespace currentern::cubase {

// --- Pattern events -----------------------------------------------------------------------------------------------------

// True when `ev` is an MPatternEvent (Cubase's class check). `ev` may be null (false).
bool isPatternEvent(CuEvent* ev);

// The MIDI track event of the pattern event `ev`, its live document pattern model and the event's pattern number. False
// when `ev` is not on a MIDI track, the model is missing or the number is negative. `ev` must be a live MPatternEvent.
bool patternEventModel(CuEvent* ev, CuTrack*& trk, CuPatternModel*& model, int32_t& patNr);

// The length of the pattern event `ev` in PPQ (a live MPatternEvent).
double patternEventLength(CuEvent* ev);

// The same, false when reading `ev` faulted (an event that may be gone).
bool patternEventLengthSafe(CuEvent* ev, double* len);

// The owner node of the pattern event `ev` that the switch command takes; null when it has none. Borrowed like `ev`.
CuPatternNode* patternEventNode(CuEvent* ev);

// The pattern events of the track `trk` that use pattern `patNr`, leaving out the `nExcl` events in `excl`: their
// lengths go to `lens`, the events to `evs` (same order; borrowed like `trk`). Returns how many, -1 when reading faulted.
int patternEventUsers(CuTrack* trk, int32_t patNr, CuEvent* const* excl, int nExcl, std::vector<double>* lens,
                      std::vector<CuEvent*>* evs);

// --- Patterns of a model ------------------------------------------------------------------------------------------------

int32_t    patternCount(CuPatternModel* model);
CuPattern* patternByNr(CuPatternModel* model, int32_t patNr);  // null when there is none
int32_t    patternNrOfSteps(const CuPattern* pat);              // the pattern's own step count

// What the planners need of one pattern (currentern_logic.h PatternShape). The lane step pointers in it stay valid
// while the pattern is not modified.
PatternShape readPatternShape(CuPatternModel* model, int32_t patNr, CuPattern* pat);

// Cubase's step duration of a resolution in PPQ (Pattern::stepResToPPQ), as the plain function the planner takes. Any
// thread (pure).
double stepResToPPQ(int32_t resolution);

// --- Pattern copies -----------------------------------------------------------------------------------------------------

// A plain copy of a pattern on the caller's stack (copy-constructed by Cubase, destroyed with the object). Owned by the
// caller; a pattern command copies it again, so it may go once the command is built.
class PatternCopy {
public:
    static constexpr size_t kBytes = 0x1D8;  // one Pattern (layout.h off::Pattern::size, checked in pattern.cpp)
    PatternCopy() = default;
    PatternCopy(const PatternCopy&) = delete;
    PatternCopy& operator=(const PatternCopy&) = delete;
    ~PatternCopy();
    void copyFrom(CuPattern* src);        // Cubase's copy constructor
    bool live() const { return live_; }   // copied (the destructor runs Cubase's)

private:
    friend void buildPlannedPattern(const PatternShape&, const PatternPlan&, int32_t, CuPattern*, PatternCopy&, PlanInfo&,
                                    bool, bool);
    friend bool replacePatternInAction(CuAction*, CuPatternModel*, int32_t, const PatternCopy&, bool);
    alignas(16) uint8_t b_[kBytes]{};
    bool live_ = false;
};

// Builds the copy of `pat` the plan describes in `out`: grown (the lanes resized natively, the new steps filled from the
// cyclic source) or cut (crossing ties ended unless `wrapTies`, orphans cleared when `clearOrphans`, then the native cut
// behind the tie guard). `info` gets the plan's info plus what the cut did. Logs a tie fragment the cut still repairs.
void buildPlannedPattern(const PatternShape& shape, const PatternPlan& plan, int32_t patNr, CuPattern* pat, PatternCopy& out,
                         PlanInfo& info, bool clearOrphans, bool wrapTies);

// --- Pattern commands (each one performed and added to `action`; false when it could not be built or performed) ---------

// ReplaceExistingPatternCommand: pattern `patNr` of `model` becomes `newPat`. keepSelection: the user's step selection
// survives (edit kind 7, snapshot taken only while the pattern is the active one); otherwise edit kind 8 clears it on do,
// undo and redo while the pattern is the active one.
bool replacePatternInAction(CuAction* action, CuPatternModel* model, int32_t patNr, const PatternCopy& newPat, bool keepSelection);

// AppendExistingPatternCommand: a plain copy of `src` is appended to `model` (and becomes the active pattern). `src` is
// not read after the call (the append may move it).
bool appendPatternToAction(CuAction* action, CuPatternModel* model, CuPattern* src);

// MSwitchPatternCommand: the pattern event `ev` (owner node `node`) plays pattern `newNr`. 1 performed and added, 0 not
// performed, -1 out of memory.
int switchEventPatternInAction(CuAction* action, CuEvent* ev, CuPatternNode* node, int32_t newNr);

// --- Lane step buffers --------------------------------------------------------------------------------------------------

// Runs repairLaneTiesData (currentern_logic.h) on lane `lane` of `pat`, in place: reads and writes only inside the lane's
// own step buffer. -1 when the lane is not there or reading faulted. `lenOut` receives the lane's step count, `strictOut`
// whether the shrink case had to touch incomplete ties. `pat` is borrowed for the call (the tie guard hook hands it out).
int32_t repairLaneTies(CuPattern* pat, int32_t lane, int32_t shrinkTo, int32_t* lenOut, bool* strictOut);

} // namespace currentern::cubase
