#include "currentern.h"

#include <algorithm>
#include <cstring>

namespace currentern {

const CuHost* g_host = nullptr;
Syms g_syms{};
std::atomic<bool>     g_active{ false };
std::atomic<bool>     g_exiting{ false };
std::atomic<int32_t>  g_maxPatternSteps{ kDefaultSteps };
std::atomic<bool>     g_followEventLength{ true };
std::atomic<bool>     g_swapAltShift{ false };
std::atomic<bool>     g_clearOrphanTies{ true };
std::atomic<bool>     g_wrapCutTies{ false };
std::atomic<uint32_t> g_diagDisableMask{ 0 };
std::atomic<int32_t>  g_diagForceUnroll{ 0 };
std::atomic<int32_t>  g_diagForceSource{ 0 };

namespace {

int g_settingSubToken = 0;

bool resolveOne(void*& dst, const char* name)
{
    dst = g_host->resolve(name);
    if (!dst) {
        g_host->log(g_host, CU_LOG_ERROR, "unresolved symbol: %s", name);
        return false;
    }
    return true;
}

bool resolveAllSymbols()
{
    bool ok = true;
    auto R = [&](void*& slot, const char* name) {
        if (!resolveOne(slot, name)) ok = false;
    };

    // Caps & Controllers
    R(g_syms.setNrOfSteps,          "PatternEditorModel::setNrOfSteps");
    R(g_syms.setLaneNrOfSteps,      "PatternEditorModel::setLaneNrOfSteps");
    R(g_syms.createSetNrOfStepsCmd, "PatternEdits::createSetNrOfStepsCommand");
    R(g_syms.getValueByTag,         "UValueContainer::getValueByTag");

    // Selection & Pattern Model helpers
    R(g_syms.cubaseNew,         "Cubase::operatorNew");
    R(g_syms.selClear,          "StepSelection::clear");
    R(g_syms.selCopyAssign,     "StepSelection::copyAssign");
    R(g_syms.getActivePattern,  "PatternEditorModel::getActivePattern");
    R(g_syms.getPatternCount,   "PatternEditorModel::getPatternCount");
    R(g_syms.getPatternByNr,    "PatternEditorModel::getPatternByNr");
    R(g_syms.getLaneCount,      "Pattern::getLaneCount");
    R(g_syms.getLaneNrOfSteps,  "Pattern::getLaneNrOfSteps");
    R(g_syms.getStepLane,       "Pattern::getStepLane");
    R(g_syms.getStep,           "Pattern::getStep");
    R(g_syms.stepLaneGetStep,   "StepLane::getStep");
    R(g_syms.stepIsActive,      "Step::isActive");
    R(g_syms.tieViewCtor,       "TieView::ctor");
    R(g_syms.tieViewIsTied,     "TieView::isTied");
    R(g_syms.tieViewIsInterior, "TieView::isTieInterior");
    R(g_syms.tieViewGetStart,   "TieView::getTieStart");
    R(g_syms.tieViewGetEnd,     "TieView::getTieEnd");

    // Playback helpers
    R(g_syms.emitStep,               "PatternPlayback::emitStep");
    R(g_syms.getStepInfoForPlayback, "Pattern::getStepInfoForPlayback");
    R(g_syms.getStepUnswungPos,      "Pattern::getStepUnswungPos");
    R(g_syms.getAutoActualPos,       "Pattern::getAutoActualPos");
    R(g_syms.getAutoUnswungPos,      "Pattern::getAutoUnswungPos");
    R(g_syms.getCCActualPos,         "Pattern::getCCActualPos");
    R(g_syms.getCCUnswungPos,        "Pattern::getCCUnswungPos");
    R(g_syms.autoCCLaneGetStep,      "AutoCCLane::getStep");

    // Paint helpers
    R(g_syms.stepsInitColors,        "StepsViewRenderer::initColors");
    R(g_syms.stepsGetStepRect,       "StepsView::getStepRect");
    R(g_syms.stepsDrawTieDividers,   "StepsViewRenderer::drawTieDividers");
    R(g_syms.stepsDrawProbability,   "StepsViewRenderer::drawProbability");
    R(g_syms.stepsDrawOffset,        "StepsViewRenderer::drawOffset");
    R(g_syms.stepsDrawRepeats,       "StepsViewRenderer::drawRepeats");
    R(g_syms.stepsDrawPlayhead,      "StepsViewRenderer::drawPlayhead");
    R(g_syms.stepsDrawMidiStepInput, "StepsViewRenderer::drawMidiStepInput");
    R(g_syms.propDrawLabelString,    "PropertyViewRenderer::drawLabelString");
    R(g_syms.propGetStepRectSimple,  "PropertyView::getStepRectSimple");
    R(g_syms.propGetStepRectTied,    "PropertyView::getStepRectTied");
    R(g_syms.uiVisibleLaneCount,     "PatternEditorUIModel::visibleLaneCount");
    R(g_syms.uiRowToLane,            "PatternEditorUIModel::rowToLane");
    R(g_syms.uiIsLaneMutedOrDim,     "PatternEditorUIModel::isLaneMutedOrDim");
    R(g_syms.uiGetActiveStepProp,    "PatternEditorUIModel::getActiveStepProp");
    R(g_syms.uiGetActiveProp,        "PatternEditorUIModel::getActiveProp");
    R(g_syms.uiGetSelectedLane,      "PatternEditorUIModel::getSelectedLane");
    R(g_syms.geomGetLaneMetrics,     "PatternEditorGeom::getLaneMetrics");
    R(g_syms.geomGetLaneYBounds,     "PatternEditorGeom::getLaneYBounds");
    R(g_syms.geomIsStepAtPlayhead,   "PatternEditorGeom::isStepAtPlayhead");
    R(g_syms.geomIsDrawableStepHead, "PatternEditorGeom::isDrawableStepHead");
    R(g_syms.geomIsWrapTieRight,     "PatternEditorGeom::isWrapTieRight");
    R(g_syms.geomIsWrapTieLeft,      "PatternEditorGeom::isWrapTieLeft");
    R(g_syms.geomDrawWrapRightTri,   "PatternEditorGeom::drawWrapRightTri");
    R(g_syms.geomDrawWrapLeftTri,    "PatternEditorGeom::drawWrapLeftTri");
    R(g_syms.getLaneStepResolution,  "Pattern::getLaneStepResolution");
    R(g_syms.isTripletResolution,    "Pattern::isTripletResolution");
    R(g_syms.findActiveLaneAtStep,   "Pattern::findActiveLaneAtStep");
    R(g_syms.playheadGetGlobalStep,  "PlayheadState::getGlobalStep");
    R(g_syms.playheadGetLaneStep,    "PlayheadState::getLaneStep");
    R(g_syms.urectIntersects,        "URect::intersects");
    R(g_syms.urectIsEmpty,           "URect::isEmpty");
    R(g_syms.urectInsetUniform,      "URect::insetUniform");
    R(g_syms.urectInsetEdges,        "URect::insetEdges");
    R(g_syms.uviewGetBounds,         "UView::getBounds");
    R(g_syms.ddMakeBrush,            "DrawDevice::makeBrush");
    R(g_syms.ddMakePen,              "DrawDevice::makePen");
    R(g_syms.ddFillRect,             "DrawDevice::fillRect");
    R(g_syms.ddStrokeRect,           "DrawDevice::strokeRect");
    R(g_syms.ddMoveTo,               "DrawDevice::moveTo");
    R(g_syms.ddLineTo,               "DrawDevice::lineTo");
    R(g_syms.ddSetFont,              "DrawDevice::setFont");
    R(g_syms.ddMeasureText,          "DrawDevice::measureText");
    R(g_syms.ddDrawText,             "DrawDevice::drawText");
    R(g_syms.ddDestroyFont,          "DrawDevice::destroyFont");
    R(g_syms.ddMakeColor,            "DrawDevice::makeColor");
    R(g_syms.ubrushCtorColor,        "UBrush::ctorColor");
    R(g_syms.ubrushCtorTheme,        "UBrush::ctorTheme");
    R(g_syms.ubrushDtor,             "UBrush::dtor");
    R(g_syms.ubrushVftable,          "UBrush::vftable");
    R(g_syms.upenCtor,               "UPen::ctor");
    R(g_syms.upenDtor,               "UPen::dtor");
    R(g_syms.upenDestroySimple,      "UPen::destroySimple");
    R(g_syms.ufontCtor,              "UFont::ctor");
    R(g_syms.fobjCopyBase,           "FObject::copyBase");
    R(g_syms.ucolorDtor,             "UColorObj::dtor");
    R(g_syms.fstringCtor,            "FString::ctor");
    R(g_syms.fstringDtor,            "FString::dtor");
    R(g_syms.gFontManager,           "gFontManager");

    // Follows-event helpers
    R(g_syms.msizeDoUndo,              "MSizeCommand::doUndo");
    R(g_syms.eventGetTrack,            "MEvent::getTrack");
    R(g_syms.dlistIterNext,            "CmDLinkedList::iterNext");
    R(g_syms.stepResToPPQ,             "Pattern::stepResToPPQ");
    R(g_syms.getAutoLaneBoundStepLane, "PatternEditorModel::getAutoLaneBoundStepLane");
    R(g_syms.patternCopyCtor,          "Pattern::copyCtor");
    R(g_syms.patternDefaultCtor,       "Pattern::defaultCtor");
    R(g_syms.patternDtor,              "Pattern::dtor");
    R(g_syms.stepLaneResize,           "StepLane::resize");
    R(g_syms.autoCCLaneResize,         "AutoCCLane::resize");
    R(g_syms.velIntToDouble,           "Pattern::velIntToDouble");
    R(g_syms.patternCmdBaseCtor,       "PatternCommand::baseCtor");
    R(g_syms.vtReplacePatCmd0,         "ReplaceExistingPatternCommand::vftable0");
    R(g_syms.vtReplacePatCmd16,        "ReplaceExistingPatternCommand::vftable16");
    R(g_syms.gactionAddCommand,        "GAction::addCommand");
    R(g_syms.resizeLaneRepairTies,     "Pattern::resizeLaneRepairTies");
    R(g_syms.switchPatternCmdCtor,     "MSwitchPatternCommand::ctor");
    R(g_syms.vtAppendPatCmd0,          "AppendExistingPatternCommand::vftable0");
    R(g_syms.vtAppendPatCmd16,         "AppendExistingPatternCommand::vftable16");
    R(g_syms.patternDefaultsCacheInst, "PatternDefaultsCache::instance");

    // In-place trigger: optional, without them follows-event still works and only the in-place hook stays off.
    g_syms.sizeEventManipulate = g_host->resolve("PSizeEventManipulator::manipulate");
    g_syms.gactionCtor         = g_host->resolve("GAction::ctor");
    g_syms.trackViewDocContext = g_host->resolve("TrackViewList::getDocContext");
    g_syms.gactionUndo         = g_host->resolve("EditStep::undo");

    // Drag tip: optional as well, without them the drag text stays Cubase's.
    g_syms.sizingGetString     = g_host->resolve("PSizingStringFeedback::getString");
    g_syms.fstringAssign       = g_host->resolve("FString::assign");

    return ok;
}

int32_t clampMaxSteps(int32_t v)
{
    if (v < kMinCapSteps)  return kMinCapSteps;
    if (v > kHardMaxSteps) return kHardMaxSteps;
    return v;
}

void readInitialSettings()
{
    int32_t maxSteps = clampMaxSteps(g_host->settingGetInt(g_host, "maxPatternSteps", kDefaultSteps));
    bool followEv = g_host->settingGetBool(g_host, "followEventLength", 1) != 0;
    bool swapKeys = g_host->settingGetBool(g_host, "swapAltShift", 0) != 0;
    bool clearOrph = g_host->settingGetBool(g_host, "clearOrphanTies", 1) != 0;
    bool wrapTies = g_host->settingGetBool(g_host, "wrapCutTies", 0) != 0;

    g_maxPatternSteps.store(maxSteps, std::memory_order_relaxed);
    g_followEventLength.store(followEv, std::memory_order_relaxed);
    g_swapAltShift.store(swapKeys, std::memory_order_relaxed);
    g_clearOrphanTies.store(clearOrph, std::memory_order_relaxed);
    g_wrapCutTies.store(wrapTies, std::memory_order_relaxed);

    // Undeclared diagnostic keys (not shown in Settings > Mods) for A/B testing speed-ups.
    uint32_t diag = 0;
    if (g_host->settingGetBool(g_host, "diag.disableStepsPaintOpt", 0)) diag |= kDiagDisableStepsPaintOpt;
    if (g_host->settingGetBool(g_host, "diag.disablePropPaintOpt",  0)) diag |= kDiagDisablePropPaintOpt;
    if (g_host->settingGetBool(g_host, "diag.disablePlaybackOpt",   0)) diag |= kDiagDisablePlaybackOpt;
    g_diagDisableMask.store(diag, std::memory_order_relaxed);
}

void onSettingChanged(void*, const char* key)
{
    if (!g_host || !key || !isActive() || isExiting()) return;
    if (std::strcmp(key, "maxPatternSteps") == 0) {
        int32_t v = clampMaxSteps(g_host->settingGetInt(g_host, "maxPatternSteps", kDefaultSteps));
        int32_t prev = g_maxPatternSteps.load(std::memory_order_relaxed);
        if (onMaxPatternStepsChanged(v)) {
            g_maxPatternSteps.store(v, std::memory_order_relaxed);
            g_host->log(g_host, CU_LOG_INFO, "setting maxPatternSteps changed: %d -> %d", prev, v);
        } else {
            g_host->log(g_host, CU_LOG_ERROR,
                        "setting maxPatternSteps change %d -> %d failed; keeping active cap=%d",
                        prev, v, prev);
            // Put the stored value (and the value box on Settings > Mods) back to the cap that is in effect,
            // so a restart does not silently apply a value that never took effect. settingSetInt does not
            // notify subscribers, so this does not re-enter.
            if (g_host->settingSetInt(g_host, "maxPatternSteps", prev) != 0) {
                g_host->log(g_host, CU_LOG_ERROR, "could not restore setting maxPatternSteps to %d", prev);
            }
        }
    } else if (std::strcmp(key, "followEventLength") == 0) {
        bool v = g_host->settingGetBool(g_host, "followEventLength", 1) != 0;
        bool prev = g_followEventLength.exchange(v, std::memory_order_relaxed);
        g_host->log(g_host, CU_LOG_INFO, "setting followEventLength changed: %d -> %d", prev ? 1 : 0, v ? 1 : 0);
    } else if (std::strcmp(key, "swapAltShift") == 0) {
        bool v = g_host->settingGetBool(g_host, "swapAltShift", 0) != 0;
        bool prev = g_swapAltShift.exchange(v, std::memory_order_relaxed);
        g_host->log(g_host, CU_LOG_INFO, "setting swapAltShift changed: %d -> %d", prev ? 1 : 0, v ? 1 : 0);
    } else if (std::strcmp(key, "clearOrphanTies") == 0) {
        bool v = g_host->settingGetBool(g_host, "clearOrphanTies", 1) != 0;
        bool prev = g_clearOrphanTies.exchange(v, std::memory_order_relaxed);
        g_host->log(g_host, CU_LOG_INFO, "setting clearOrphanTies changed: %d -> %d", prev ? 1 : 0, v ? 1 : 0);
    } else if (std::strcmp(key, "wrapCutTies") == 0) {
        bool v = g_host->settingGetBool(g_host, "wrapCutTies", 0) != 0;
        bool prev = g_wrapCutTies.exchange(v, std::memory_order_relaxed);
        g_host->log(g_host, CU_LOG_INFO, "setting wrapCutTies changed: %d -> %d", prev ? 1 : 0, v ? 1 : 0);
    }
}

} // namespace

// Acceptance tests: stores the swap setting and takes it through the same read as a Settings > Mods edit.
void diagSetSwapAltShift(bool on)
{
    if (!g_host || !isActive() || isExiting() || !CU_HOST_HAS_FN(g_host, settingSetBool)) return;
    g_host->settingSetBool(g_host, "swapAltShift", on ? 1 : 0);
    onSettingChanged(nullptr, "swapAltShift");
}

// Acceptance tests: the same for the clearOrphanTies setting.
void diagSetClearOrphanTies(bool on)
{
    if (!g_host || !isActive() || isExiting() || !CU_HOST_HAS_FN(g_host, settingSetBool)) return;
    g_host->settingSetBool(g_host, "clearOrphanTies", on ? 1 : 0);
    onSettingChanged(nullptr, "clearOrphanTies");
}

// Acceptance tests: the same for the wrapCutTies setting.
void diagSetWrapCutTies(bool on)
{
    if (!g_host || !isActive() || isExiting() || !CU_HOST_HAS_FN(g_host, settingSetBool)) return;
    g_host->settingSetBool(g_host, "wrapCutTies", on ? 1 : 0);
    onSettingChanged(nullptr, "wrapCutTies");
}

} // namespace currentern

extern "C" CU_EXPORT void CurrenternDiagSet(uint32_t mask)
{
    currentern::g_diagDisableMask.store(mask, std::memory_order_relaxed);
    if (currentern::g_host && !currentern::isExiting()) {
        currentern::g_host->log(currentern::g_host, CU_LOG_INFO, "diag disable mask set to 0x%x", mask);
    }
}

extern "C" CU_EXPORT uint32_t CurrenternDiagGet(void)
{
    return currentern::g_diagDisableMask.load(std::memory_order_relaxed);
}

// Acceptance tests resize events from code, so no key is held: force the modifiers the unroll sees
// (0 = read the keyboard, 1 = Alt, 2 = Shift+Alt).
extern "C" CU_EXPORT void CurrenternDiagForceUnroll(int32_t mode)
{
    currentern::g_diagForceUnroll.store(mode, std::memory_order_relaxed);
}

// Sets the swapAltShift setting from code (no Settings page click): written to the settings file, then read back the way
// a Settings > Mods edit is.
extern "C" CU_EXPORT void CurrenternDiagSetSwap(int32_t on)
{
    currentern::diagSetSwapAltShift(on != 0);
}

// Sets the clearOrphanTies setting from code, the same way.
extern "C" CU_EXPORT void CurrenternDiagSetClearOrphans(int32_t on)
{
    currentern::diagSetClearOrphanTies(on != 0);
}

// Sets the wrapCutTies setting from code, the same way.
extern "C" CU_EXPORT void CurrenternDiagSetWrapCutTies(int32_t on)
{
    currentern::diagSetWrapCutTies(on != 0);
}

// Forces the input source the unroll sees (0 = ask Windows, 1 = pointer drag, 2 = keyboard nudge).
extern "C" CU_EXPORT void CurrenternDiagForceSource(int32_t source)
{
    currentern::g_diagForceSource.store(source, std::memory_order_relaxed);
}

// The drag tip only speaks inside a Project window size drag, which acceptance tests cannot start: they hand over a
// stand-in PSizeEventManipulator here for the duration of a check (null = none).
extern "C" CU_EXPORT void CurrenternDiagTipManip(void* manip)
{
    currentern::tipDiagSetManip(manip);
}

// Acceptance tests: the refresh the drag loop does after each mouse move, on a stand-in PSizeEventManipulator (null clears
// the highlight), and the number of events currently highlighted / frames painted since the last call.
extern "C" CU_EXPORT void CurrenternDiagHighlightRefresh(void* manip)
{
    currentern::highlightDiagRefresh(manip);
}

extern "C" CU_EXPORT int32_t CurrenternDiagHighlightCount(void)
{
    return currentern::highlightCount();
}

extern "C" CU_EXPORT int32_t CurrenternDiagHighlightRepaints(void)
{
    return currentern::highlightRepaints();
}

extern "C" CU_EXPORT int32_t CurrenternDiagHighlightPainted(void** evOut, int32_t* rectOut, int32_t cap)
{
    return currentern::highlightPaintedTake(evOut, rectOut, cap);
}

extern "C" CU_EXPORT int CubaysModMain(const CuHost* host)
{
    using namespace currentern;
    if (!host || host->apiVersion < 1) return 1;
    if (!CU_HOST_HAS_FN(host, resolve) ||
        !CU_HOST_HAS_FN(host, hookSymbol) ||
        !CU_HOST_HAS_FN(host, patchSymbol) ||
        !CU_HOST_HAS_FN(host, repatchCodeBatch) ||
        !CU_HOST_HAS_FN(host, unpatchCode) ||
        !CU_HOST_HAS_FN(host, settingGetInt) ||
        !CU_HOST_HAS_FN(host, settingGetBool) ||
        !CU_HOST_HAS_FN(host, settingSubscribe)) {
        if (host->log) {
            host->log(host, CU_LOG_ERROR, "CubaysCore missing required patch/settings API");
        }
        return 1;
    }

    g_host = host;
    g_active.store(false, std::memory_order_relaxed);
    g_exiting.store(false, std::memory_order_relaxed);
    readInitialSettings();

    if (!resolveAllSymbols()) {
        g_host->log(g_host, CU_LOG_ERROR, "aborting init: missing symbols (leaving Cubase untouched)");
        return 2;
    }

    // Install verified byte patches FIRST so offset protection (!sym::trusted()) aborts cleanly
    // before any MinHook detours are installed. g_active remains false until EVERY subsystem
    // succeeds, so any partial-init failure leaves all earlier hooks as transparent pass-throughs
    // and reverts all byte patches back to stock.
    auto failInit = [](const char* stage, int code) -> int {
        g_host->log(g_host, CU_LOG_ERROR, "%s failed; reverting patches and leaving hooks inactive", stage);
        revertCapsPatches();
        return code;
    };

    if (!initCaps())         return failInit("initCaps", 3);
    if (!initTieGuard())     return failInit("initTieGuard", 8);
    if (!initSelection())    return failInit("initSelection", 4);
    if (!initPaintOpt())     return failInit("initPaintOpt", 5);
    if (!initPlaybackOpt())  return failInit("initPlaybackOpt", 6);
    if (!initFollowsEvent()) return failInit("initFollowsEvent", 7);
    initSizingTip(); // cosmetic: it logs why it stays off and never fails the mod

    g_active.store(true, std::memory_order_release);
    g_settingSubToken = g_host->settingSubscribe(g_host, onSettingChanged, nullptr);
    g_host->log(g_host, CU_LOG_INFO,
                "Currentern active on Cubase %s (maxPatternSteps=%d, followEventLength=%d, swapAltShift=%d, clearOrphanTies=%d, wrapCutTies=%d, diagMask=0x%x)",
                g_host->hostVersion ? g_host->hostVersion : "?",
                getMaxPatternSteps(),
                getFollowEventLength() ? 1 : 0,
                getSwapAltShift() ? 1 : 0,
                getClearOrphanTies() ? 1 : 0,
                getWrapCutTies() ? 1 : 0,
                g_diagDisableMask.load(std::memory_order_relaxed));
    return 0;
}

extern "C" CU_EXPORT void CubaysModExit(void)
{
    using namespace currentern;
    // Mark exiting so follows-event and settings callbacks stop mutating/logging after core
    // teardown begins, while keeping g_active == true so StepSelection / paint / playback
    // detours remain protective (and log-free) until final process exit.
    g_exiting.store(true, std::memory_order_release);
    if (g_settingSubToken > 0 && g_host && CU_HOST_HAS_FN(g_host, settingUnsubscribe)) {
        g_host->settingUnsubscribe(g_settingSubToken);
        g_settingSubToken = 0;
    }
}
