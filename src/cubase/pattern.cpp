#include "pattern.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cubays/internals.hpp>

#include "../currentern.h"
#include "event_resize.h"
#include "layout.h"
#include "touchpoints.h"

namespace currentern::cubase {

namespace {

using cubays::native::vcall;

inline bool isTypeOf(void* fobj, const char* typeName)
{
    return cubays::native::isTypeOf(fobj, typeName, vslot::FObject::isTypeOf);
}

template <class T>
inline T& at(void* base, size_t off) { return *reinterpret_cast<T*>(static_cast<char*>(base) + off); }
template <class T>
inline const T& at(const void* base, size_t off) { return *reinterpret_cast<const T*>(static_cast<const char*>(base) + off); }

// The entries of an AutoLane / CC lane (0x10 bytes each).
int32_t entryLaneCount(const char* lane)
{
    const char* eB = at<char*>(lane, off::AutoCCLane::entries + off::StdVector::begin);
    const char* eE = at<char*>(lane, off::AutoCCLane::entries + off::StdVector::end);
    return (eB && eE >= eB) ? static_cast<int32_t>((eE - eB) / off::LaneEntry::size) : 0;
}

// A velocity pattern's default step value (1.0 for a step pattern).
double defaultStepValue(int32_t mode)
{
    double defValue = 1.0;
    if (mode != 0) {
        double tmpV = 1.0;
        defValue = *reinterpret_cast<double*(__fastcall*)(double*, uint8_t)>(g_syms.velIntToDouble)(&tmpV, val::Pattern::defaultVelocity);
    }
    return defValue;
}

// An empty StepSelection (std::map) at `mapAddr`: a fresh head node from Cubase's allocator.
void initEmptySelection(void* mapAddr)
{
    auto fnNew = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    auto* node = static_cast<RbNode*>(fnNew(sizeof(RbNode)));
    node->left   = node;
    node->parent = node;
    node->right  = node;
    node->color  = 1;
    node->isNil  = 1;
    node->key    = 0;
    node->bits[0] = 0;
    node->bits[1] = 0;
    at<RbNode*>(mapAddr, off::StdMap::head) = node;
    at<uint64_t>(mapAddr, off::StdMap::count) = 0;
}

// PatternCommand::baseCtor with an empty name (an FString on the stack, built and destroyed by Cubase).
void patternCommandBase(void* cmd, CuPatternModel* model)
{
    auto fnBaseCtor = reinterpret_cast<void*(__fastcall*)(void*, void*, void*)>(g_syms.patternCmdBaseCtor);
    auto fnFStrCtor = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.fstringCtor);
    auto fnFStrDtor = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.fstringDtor);
    alignas(16) uint8_t emptyFStr[off::FString::stackBuffer]{};
    fnFStrCtor(emptyFStr);
    fnBaseCtor(cmd, model, emptyFStr);
    fnFStrDtor(emptyFStr);
}

} // namespace

// --- Pattern events -----------------------------------------------------------------------------------------------------

bool isPatternEvent(CuEvent* ev)
{
    return isTypeOf(ev, "MPatternEvent");
}

bool patternEventModel(CuEvent* ev, CuTrack*& trk, CuPatternModel*& model, int32_t& patNr)
{
    auto fnEvToTrk = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.eventGetTrack);
    void* t = fnEvToTrk(ev);
    trk = static_cast<CuTrack*>(t);
    if (!t || !isTypeOf(t, "MMidiTrackEvent")) return false;

    // Live document PatternEditorModel at track+0x1E0 -> +0x10 (NOT audio snapshot at +0x1F8).
    void* seq = at<void*>(t, off::MMidiTrackEvent::patternSequencer);
    if (!seq) return false;
    void* m = at<void*>(seq, off::PatternEditorModelSequencer::model);
    model = static_cast<CuPatternModel*>(m);
    if (!m) return false;

    patNr = at<int32_t>(static_cast<const void*>(ev), off::MPatternEvent::patternNr);
    return patNr >= 0;
}

double patternEventLength(CuEvent* ev)
{
    return at<double>(static_cast<const void*>(ev), off::MPatternEvent::length);
}

bool patternEventLengthSafe(CuEvent* ev, double* len)
{
    __try {
        *len = *reinterpret_cast<const double*>(reinterpret_cast<const char*>(ev) + off::MPatternEvent::length);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

CuPatternNode* patternEventNode(CuEvent* ev)
{
    return static_cast<CuPatternNode*>(at<void*>(ev, off::MPatternEvent::node)); // MPatternEvent vslot 75
}

// Walks the track's event list the way MMidiTrackEvent::collectPatternEvents (0x26EB170) does, without its std::vector.
int patternEventUsers(CuTrack* trkHandle, int32_t patNr, CuEvent* const* excl, int nExcl, std::vector<double>* lens,
                      std::vector<CuEvent*>* evs)
{
    void* trk = trkHandle;
    __try {
        void* list = vcall<void*>(trk, vslot::MMidiTrackEvent::events);
        if (!list) return 0;
        void* it = vcall<void*>(list, vslot::EventList::iterator, static_cast<int32_t>(0));
        if (!it) return 0;
        int count = 0;
        for (int guard = 0; guard < 4 * 1000 * 1000 &&
                            !vcall<uint8_t>(static_cast<char*>(it) + off::EventIterator::cursor, vslot::EventCursor::atEnd);
             ++guard) {
            void* e = vcall<void*>(it, vslot::EventIterator::next);
            if (!e || !isTypeOf(e, "MPatternEvent")) continue;
            if (*reinterpret_cast<const int32_t*>(static_cast<const char*>(e) + off::MPatternEvent::patternNr) != patNr) continue;
            bool skip = false;
            for (int i = 0; i < nExcl; ++i) {
                if (excl[i] == e) { skip = true; break; }
            }
            if (skip) continue;
            lens->push_back(*reinterpret_cast<const double*>(static_cast<const char*>(e) + off::MPatternEvent::length));
            evs->push_back(static_cast<CuEvent*>(e));
            ++count;
        }
        vcall<void>(it, vslot::EventIterator::release);
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// --- Patterns of a model ------------------------------------------------------------------------------------------------

int32_t patternCount(CuPatternModel* model)
{
    return reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getPatternCount)(model);
}

CuPattern* patternByNr(CuPatternModel* model, int32_t patNr)
{
    return static_cast<CuPattern*>(reinterpret_cast<void*(__fastcall*)(void*, int32_t)>(g_syms.getPatternByNr)(model, patNr));
}

int32_t patternNrOfSteps(const CuPattern* pat)
{
    return at<int32_t>(static_cast<const void*>(pat), off::Pattern::nrOfSteps);
}

// What the planners read of one Pattern (Pattern: +0x00 mode, +0x08 StepLanes of 0x60 bytes (+0x00 steps, +0x20 swing,
// +0x30 resolution, +0x34 direction), +0x20 AutoLanes and +0x38 CC lanes of 0x20 bytes, +0x68 direction, +0x70 swing,
// +0x90 steps, +0x94 resolution).
PatternShape readPatternShape(CuPatternModel* model, int32_t patNr, CuPattern* pat)
{
    auto fnBoundStepLane = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.getAutoLaneBoundStepLane);
    const char* p = reinterpret_cast<const char*>(pat);
    PatternShape s;
    s.mode  = at<int32_t>(p, off::Pattern::mode);
    s.steps = at<int32_t>(p, off::Pattern::nrOfSteps);
    s.res   = at<int32_t>(p, off::Pattern::resolution);
    s.dir   = at<int32_t>(p, off::Pattern::direction);
    s.swing = at<double>(p, off::Pattern::swing);

    const char* lBeg = at<char*>(p, off::Pattern::stepLanes + off::StdVector::begin);
    const char* lEnd = at<char*>(p, off::Pattern::stepLanes + off::StdVector::end);
    const int32_t nLanes = (lBeg && lEnd >= lBeg) ? static_cast<int32_t>((lEnd - lBeg) / off::StepLane::size) : 0;
    s.lanes.resize(static_cast<size_t>(nLanes));
    for (int32_t l = 0; l < nLanes; ++l) {
        const char* lane = lBeg + static_cast<size_t>(l) * off::StepLane::size;
        const uint8_t* sBeg = at<uint8_t*>(lane, off::StepLane::steps + off::StdVector::begin);
        const uint8_t* sEnd = at<uint8_t*>(lane, off::StepLane::steps + off::StdVector::end);
        LaneShape& ls = s.lanes[static_cast<size_t>(l)];
        ls.steps = sBeg;
        ls.curL  = (sBeg && sEnd >= sBeg) ? static_cast<int32_t>((sEnd - sBeg) / off::Step::size) : 0;
        ls.res   = at<int32_t>(lane, off::StepLane::resolution);
        ls.dir   = at<int32_t>(lane, off::StepLane::direction);
        ls.swing = at<double>(lane, off::StepLane::swing);
    }
    const char* aBeg = at<char*>(p, off::Pattern::autoLanes + off::StdVector::begin);
    const char* aEnd = at<char*>(p, off::Pattern::autoLanes + off::StdVector::end);
    const int32_t nA = (aBeg && aEnd >= aBeg) ? static_cast<int32_t>((aEnd - aBeg) / off::AutoCCLane::size) : 0;
    for (int32_t a = 0; a < nA; ++a) {
        s.autoLen.push_back(entryLaneCount(aBeg + static_cast<size_t>(a) * off::AutoCCLane::size));
        s.autoBound.push_back(fnBoundStepLane(model, patNr, a));
    }
    const char* cBeg = at<char*>(p, off::Pattern::ccLanes + off::StdVector::begin);
    const char* cEnd = at<char*>(p, off::Pattern::ccLanes + off::StdVector::end);
    const int32_t nC = (cBeg && cEnd >= cBeg) ? static_cast<int32_t>((cEnd - cBeg) / off::AutoCCLane::size) : 0;
    for (int32_t c = 0; c < nC; ++c) s.ccLen.push_back(entryLaneCount(cBeg + static_cast<size_t>(c) * off::AutoCCLane::size));
    return s;
}

double stepResToPPQ(int32_t res)
{
    return reinterpret_cast<double(__fastcall*)(int32_t)>(g_syms.stepResToPPQ)(res);
}

// --- Pattern copies -----------------------------------------------------------------------------------------------------

static_assert(PatternCopy::kBytes == off::Pattern::size, "PatternCopy holds one Pattern");

void PatternCopy::copyFrom(CuPattern* src)
{
    reinterpret_cast<void*(__fastcall*)(void*, void*)>(g_syms.patternCopyCtor)(b_, src);
    live_ = true;
}

PatternCopy::~PatternCopy()
{
    if (live_) reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.patternDtor)(b_);
}

void buildPlannedPattern(const PatternShape& shape, const PatternPlan& plan, int32_t patNr, CuPattern* pat, PatternCopy& out,
                         PlanInfo& info, bool clearOrphans, bool wrapTies)
{
    auto fnResizeLane = reinterpret_cast<void(__fastcall*)(void*, int32_t, double)>(g_syms.stepLaneResize);
    auto fnResizeAuto = reinterpret_cast<void(__fastcall*)(void*, int32_t, double)>(g_syms.autoCCLaneResize);
    auto fnCutLane    = reinterpret_cast<void(__fastcall*)(void*, int32_t, int32_t)>(g_syms.resizeLaneRepairTies);

    out.copyFrom(pat);
    uint8_t* tmpPat = out.b_;
    const double defValue = defaultStepValue(shape.mode); // a velocity pattern: the default velocity
    char* lanesBeg = at<char*>(tmpPat, off::Pattern::stepLanes + off::StdVector::begin);
    char* aBeg     = at<char*>(tmpPat, off::Pattern::autoLanes + off::StdVector::begin);
    char* cBeg     = at<char*>(tmpPat, off::Pattern::ccLanes + off::StdVector::begin);
    const size_t nLanes = plan.laneTarget.size();
    info = plan.info;

    if (plan.kind == PlanKind::Grow) {
        for (size_t l = 0; l < nLanes; ++l) {
            const int32_t newL = plan.laneTarget[l];
            if (newL <= 0) continue;
            char* lane = lanesBeg + l * off::StepLane::size;
            fnResizeLane(lane, newL, defValue);
            fillGrownStepLane(at<uint8_t*>(lane, off::StepLane::steps + off::StdVector::begin), shape.lanes[l].curL, newL,
                              plan.laneDir[l]);
        }
        for (size_t a = 0; a < plan.autoTarget.size(); ++a) {
            const int32_t t = plan.autoTarget[a];
            if (t <= 0) continue;
            char* al = aBeg + a * off::AutoCCLane::size;
            fnResizeAuto(al, t, 0.0);
            fillGrownEntryLane(at<uint8_t*>(al, off::AutoCCLane::entries + off::StdVector::begin), shape.autoLen[a], t,
                               plan.autoDir[a]);
        }
        for (size_t c = 0; c < plan.ccTarget.size(); ++c) {
            const int32_t t = plan.ccTarget[c];
            if (t <= 0) continue;
            char* cl = cBeg + c * off::AutoCCLane::size;
            fnResizeAuto(cl, t, 0.0);
            fillGrownEntryLane(at<uint8_t*>(cl, off::AutoCCLane::entries + off::StdVector::begin), shape.ccLen[c], t,
                               plan.patDir);
        }
    } else {
        int32_t orphans = 0, ended = 0;
        for (size_t l = 0; l < nLanes; ++l) {
            const int32_t nl = plan.laneTarget[l];
            if (nl <= 0) continue;
            uint8_t* steps = at<uint8_t*>(lanesBeg + l * off::StepLane::size, off::StepLane::steps + off::StdVector::begin);
            LaneCutPrep prep = prepareLaneCut(steps, shape.lanes[l].curL, nl, defValue, wrapTies, clearOrphans);
            ended += prep.tiesEnded;
            orphans += prep.orphansCleared;
            if (prep.fragmentLeft) {
                g_host->log(g_host, CU_LOG_WARN,
                            "follows-event pattern %d lane %d: a tie fragment in the new length is still repaired by the native cut, a sounding step may change",
                            patNr, static_cast<int>(l));
            }
            fnCutLane(tmpPat, static_cast<int32_t>(l), nl); // the native cut (behind the tie guard)
        }
        for (size_t a = 0; a < plan.autoTarget.size(); ++a) {
            if (plan.autoTarget[a] > 0) fnResizeAuto(aBeg + a * off::AutoCCLane::size, plan.autoTarget[a], 0.0);
        }
        for (size_t c = 0; c < plan.ccTarget.size(); ++c) {
            if (plan.ccTarget[c] > 0) fnResizeAuto(cBeg + c * off::AutoCCLane::size, plan.ccTarget[c], 0.0);
        }
        info.orphansCleared = orphans;
        info.tiesEnded = ended;
    }
    at<int32_t>(tmpPat, off::Pattern::nrOfSteps) = plan.info.newSteps;
}

// --- Pattern commands ---------------------------------------------------------------------------------------------------

// Construct ReplaceExistingPatternCommand (0x430 bytes, matches 0x34E7250) that replaces pattern patNr by newPat
// and attach it to the same GAction. keepSelection: editKind 7, the user's step selection survives (growth only).
// Otherwise editKind 8: 0x34ECE00 (applySelectionAfterDo) clears the selection when the pattern is the active one
// (bit 8 is set in its mask 0x15B), so no selected step can lie past a shortened lane. Kind 8 is otherwise treated
// like 7 (0x34DF870 / 0x34EB770 notify for kinds > 5; 0x34EC690 never merges for kinds != 3).
bool replacePatternInAction(CuAction* action, CuPatternModel* model, int32_t patNr, const PatternCopy& newPat, bool keepSelection)
{
    auto fnNew      = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    auto fnPatCopy  = reinterpret_cast<void*(__fastcall*)(void*, void*)>(g_syms.patternCopyCtor);
    auto fnPatDef   = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.patternDefaultCtor);
    auto fnCopySel  = reinterpret_cast<void(__fastcall*)(void*, void*)>(g_syms.selCopyAssign);

    void* cmd = fnNew(off::ReplaceExistingPatternCommand::size);
    if (!cmd) return false;

    patternCommandBase(cmd, model);

    at<void*>(cmd, off::PatternCommand::vtable)   = g_syms.vtReplacePatCmd0;
    at<void*>(cmd, off::PatternCommand::gcommand) = g_syms.vtReplacePatCmd16;
    fnPatCopy(static_cast<char*>(cmd) + off::PatternCommand::pattern, const_cast<uint8_t*>(newPat.b_));

    // Preserve the user's current step selection on both do/redo (+0x230) and undo (+0x418).
    // editKind = 7 is verified in Cubase 16.0.10.208:
    //   - 0x34DF870 (do) / 0x34EB770 (undo): (editKind - 1) > 4 -> fires notify(model, 1) to refresh UI/scrollbars
    //   - 0x34EC690 (mergeWith): editKind != 3 -> never merges across commands
    //   - 0x34ECE00 (applySelectionAfterDo): bit 7 is 0 in mask 0x15B -> copies selection instead of clearing it
    // The model's StepSelection (+0x110) belongs to the ACTIVE pattern (activePatternIdx at model+0x70, read by
    // 0x34ECE00 via 0x161C2A0); 0x34ECE00 only applies the command's snapshot while the pattern it grew is
    // active. So snapshot it only when this pattern is the active one; otherwise keep empty snapshots so another
    // pattern's keys can never be applied to this one on Do/Redo/Undo.
    const bool snapshotSelection = keepSelection &&
        (at<int32_t>(static_cast<const void*>(model), off::PatternEditorModel::activePattern) == patNr);
    char* selection = reinterpret_cast<char*>(model) + off::PatternEditorModel::selection;
    initEmptySelection(static_cast<char*>(cmd) + off::ReplaceExistingPatternCommand::selectionDo);
    if (snapshotSelection) fnCopySel(static_cast<char*>(cmd) + off::ReplaceExistingPatternCommand::selectionDo, selection);
    fnPatDef(static_cast<char*>(cmd) + off::ReplaceExistingPatternCommand::patternUndo);
    initEmptySelection(static_cast<char*>(cmd) + off::ReplaceExistingPatternCommand::selectionUndo);
    if (snapshotSelection) fnCopySel(static_cast<char*>(cmd) + off::ReplaceExistingPatternCommand::selectionUndo, selection);
    at<int32_t>(cmd, off::ReplaceExistingPatternCommand::patternNr) = patNr;
    at<int32_t>(cmd, off::ReplaceExistingPatternCommand::editKind) =
        keepSelection ? val::ReplaceExistingPatternCommand::editKindKeepSelection
                      : val::ReplaceExistingPatternCommand::editKindClearSelection;

    return actionPerformAndAdd(action, cmd);
}

// AppendExistingPatternCommand (0x238 bytes, matches 0x34DC450).
bool appendPatternToAction(CuAction* action, CuPatternModel* model, CuPattern* src)
{
    auto fnNew     = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    auto fnPatCopy = reinterpret_cast<void*(__fastcall*)(void*, void*)>(g_syms.patternCopyCtor);

    void* app = fnNew(off::AppendExistingPatternCommand::size);
    if (!app) return false;
    patternCommandBase(app, model);
    at<void*>(app, off::PatternCommand::vtable)   = g_syms.vtAppendPatCmd0;
    at<void*>(app, off::PatternCommand::gcommand) = g_syms.vtAppendPatCmd16;
    fnPatCopy(static_cast<char*>(app) + off::PatternCommand::pattern, src);
    at<int32_t>(app, off::AppendExistingPatternCommand::activeIndex) =
        at<int32_t>(static_cast<const void*>(model), off::PatternEditorModel::activePattern);
    return actionPerformAndAdd(action, app);
}

int switchEventPatternInAction(CuAction* action, CuEvent* ev, CuPatternNode* node, int32_t newNr)
{
    auto fnNew        = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    auto fnSwitchCtor = reinterpret_cast<void*(__fastcall*)(void*, void*, void*, int32_t)>(g_syms.switchPatternCmdCtor);
    void* sw = fnNew(off::MSwitchPatternCommand::size);
    if (!sw) return -1;
    fnSwitchCtor(sw, ev, node, newNr);
    return actionPerformAndAdd(action, sw) ? 1 : 0;
}

// --- Lane step buffers --------------------------------------------------------------------------------------------------

// Lane `lane` of the Pattern (lanes: vector at +0x08, 0x60 bytes each, whose first member is the steps vector).
// Reads and writes only inside the lane's own step buffer.
int32_t repairLaneTies(CuPattern* patHandle, int32_t lane, int32_t shrinkTo, int32_t* lenOut, bool* strictOut)
{
    void* pat = patHandle;
    __try {
        *lenOut = 0;
        *strictOut = false;
        if (!pat || lane < 0) return -1;
        const char* lBeg = *reinterpret_cast<char* const*>(static_cast<const char*>(pat) + off::Pattern::stepLanes + off::StdVector::begin);
        const char* lEnd = *reinterpret_cast<char* const*>(static_cast<const char*>(pat) + off::Pattern::stepLanes + off::StdVector::end);
        if (!lBeg || lEnd < lBeg || lane >= (lEnd - lBeg) / static_cast<ptrdiff_t>(off::StepLane::size)) return -1;
        const char* l = lBeg + static_cast<size_t>(lane) * off::StepLane::size;
        uint8_t* sBeg = *reinterpret_cast<uint8_t* const*>(l + off::StepLane::steps + off::StdVector::begin);
        const uint8_t* sEnd = *reinterpret_cast<const uint8_t* const*>(l + off::StepLane::steps + off::StdVector::end);
        if (!sBeg || sEnd <= sBeg) return 0;
        int64_t n = (sEnd - sBeg) / static_cast<int64_t>(off::Step::size);
        if (n <= 0 || n > kHardMaxSteps * 4) return -1; // far beyond any lane the mod lets exist: not a step buffer
        *lenOut = static_cast<int32_t>(n);
        double defValue = 1.0;
        if (*reinterpret_cast<const int32_t*>(static_cast<const char*>(pat) + off::Pattern::mode) != 0 && g_syms.velIntToDouble) {
            double tmp = 1.0; // a velocity pattern: default velocity
            defValue = *reinterpret_cast<double*(__fastcall*)(double*, uint8_t)>(g_syms.velIntToDouble)(&tmp, val::Pattern::defaultVelocity);
        }
        return repairLaneTiesData(sBeg, static_cast<int32_t>(n), defValue, shrinkTo, strictOut);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

} // namespace currentern::cubase
