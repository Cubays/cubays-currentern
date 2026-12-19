#pragma once

// Currentern's touchpoint table (MODS.md "Rules for a mod's own internals" and "Merge-ready internals"): every map
// symbol, RTTI / class name, vtable slot, field offset, constant, raw RVA, hook and code patch the adapter uses is one row
// of kTouchpoints (touchpoints.cpp), in the core map's naming ("Class::method", "Class.field", "Class.vslot.name") with the
// map's RVA and signature (displacements as ?) for symbols, the check for offsets and slots, the adapter functions that
// use it, the Cubase builds it was verified on and the reason it is a private touchpoint. Internal to src/cubase.
//
// Anchor rungs (MODS.md ladder): 2 RTTI / FObject class names, 3 map symbols through resolve / hookSymbol / patchSymbol,
// 5 offsets, slots and constants read from Cubase's code (the row names the code and how it is checked), 6 raw RVAs.
//
// All or nothing: resolveTouchpoints runs before anything is installed; on one miss the mod installs nothing and stays
// inactive. The install code hooks and patches only rows of this table (hookRow / patchRows) and calls only g_syms.

#include <cstddef>
#include <cstdint>

#include <cubays/cubays.h>

namespace currentern::cubase {

enum class TpKind : uint8_t {
    Func,       // map symbol: a function entry (the map's F)
    Call,       // map symbol: the target of a call (the map's C)
    Global,     // map symbol: a global or vftable address (the map's G)
    Hook,       // hookSymbol on a map symbol
    Patch,      // patchSymbol: a map symbol + offset, expected bytes -> replacement
    Rtti,       // an RTTI class name, vtable() of subobject 0
    ClassName,  // an FObject class name for isTypeOf
    Vslot,      // a vtable slot index; with rtti + expect checked at start
    Offset,     // a field offset, element stride or object size
    Value,      // a constant of Cubase's code (value tag, kind)
    Raw,        // a raw RVA
};

struct Touchpoint {
    const char*    id;        // core map style: "Class::method", "Class.field", "Class.vslot.name"
    TpKind         kind;
    uint8_t        rung;      // MODS.md anchor ladder
    const char*    category;  // adapter unit: paint, event_resize, pattern, pattern_editor
    uint32_t       rva;       // Func / Call / Global / Raw: the 16.0.10.208 RVA (map symbols: the map's, resolved through it)
    const char*    sig;       // Func / Call / Global: the map's signature (displacements as ?)
    int32_t        adj;       // Call / Global: the map's adjustment
    int32_t        dispAt;    // Global: displacement position
    int32_t        len;       // Global: instruction length
    int64_t        value;     // Offset: bytes; Vslot: slot; Value: the constant; Patch: offset into the symbol
    const char*    rtti;      // Rtti, Vslot checked at start: RTTI class name (subobject 0)
    const char*    expect;    // Vslot checked at start: the map symbol in that slot; Hook / Patch: the target symbol
    const uint8_t* bytes;     // Patch: expected bytes
    const uint8_t* patched;   // Patch: replacement bytes; nullptr = the step cap, written from the setting
    uint32_t       nbytes;    // Patch: byte count
    const char*    users;     // adapter functions that use it
    const char*    check;     // where it was read / how it is checked
    const char*    builds;    // Cubase builds it was verified on
    const char*    reason;    // why it is a private touchpoint (MODS.md "Mods shipped by Cubays")
    void**         slot;      // Func / Call / Global / Rtti: receives the resolved address
};

extern const Touchpoint kTouchpoints[];
extern const size_t     kTouchpointCount;

// Map symbols the adapter calls, filled by resolveTouchpoints (UI thread, before any install; read-only afterwards).
struct Syms {
    // pattern
    void* cubaseNew = nullptr;
    void* getPatternCount = nullptr;
    void* getPatternByNr = nullptr;
    void* getActivePattern = nullptr;
    void* getAutoLaneBoundStepLane = nullptr;
    void* getLaneCount = nullptr;
    void* getLaneNrOfSteps = nullptr;
    void* getStepLane = nullptr;
    void* getStep = nullptr;
    void* stepLaneGetStep = nullptr;
    void* stepIsActive = nullptr;
    void* stepResToPPQ = nullptr;
    void* patternCopyCtor = nullptr;
    void* patternDefaultCtor = nullptr;
    void* patternDtor = nullptr;
    void* stepLaneResize = nullptr;
    void* autoCCLaneResize = nullptr;
    void* velIntToDouble = nullptr;
    void* resizeLaneRepairTies = nullptr;
    void* patternCmdBaseCtor = nullptr;
    void* vtReplacePatCmd0 = nullptr;
    void* vtReplacePatCmd16 = nullptr;
    void* vtAppendPatCmd0 = nullptr;
    void* vtAppendPatCmd16 = nullptr;
    void* switchPatternCmdCtor = nullptr;
    void* selCopyAssign = nullptr;
    void* fstringCtor = nullptr;
    void* fstringDtor = nullptr;
    void* eventGetTrack = nullptr;
    void* gactionAddCommand = nullptr;

    // event_resize
    void* msizeDoUndo = nullptr;
    void* dlistIterNext = nullptr;
    void* sizeEventManipulate = nullptr;
    void* sizeManipDtor = nullptr;
    void* gactionCtor = nullptr;
    void* gactionUndo = nullptr;          // "EditStep::undo" in the map: GAction::undo
    void* trackViewDocContext = nullptr;
    void* sizingGetString = nullptr;
    void* fstringAssign = nullptr;
    void* eventDrawEvent = nullptr;
    void* uviewInvalidRect = nullptr;
    void* uviewGetBounds = nullptr;
    void* vtSizingFeedback = nullptr;     // RTTI vtables
    void* vtSizeEventManipulator = nullptr;
    void* vtTrackViewList = nullptr;

    // paint
    void* penCtor = nullptr;              // GTK::Pen::ctor
    void* portFrameRect = nullptr;        // GTK::PortDevice::frameRect

    // pattern_editor
    void* getValueByTag = nullptr;
    void* selClear = nullptr;
    void* tieViewCtor = nullptr;
    void* tieViewIsTied = nullptr;
    void* tieViewIsInterior = nullptr;
    void* tieViewGetStart = nullptr;
    void* tieViewGetEnd = nullptr;
    void* emitStep = nullptr;
    void* getStepInfoForPlayback = nullptr;
    void* getStepUnswungPos = nullptr;
    void* getAutoActualPos = nullptr;
    void* getAutoUnswungPos = nullptr;
    void* getCCActualPos = nullptr;
    void* getCCUnswungPos = nullptr;
    void* autoCCLaneGetStep = nullptr;
    void* stepsInitColors = nullptr;
    void* stepsGetStepRect = nullptr;
    void* stepsDrawTieDividers = nullptr;
    void* stepsDrawProbability = nullptr;
    void* stepsDrawOffset = nullptr;
    void* stepsDrawRepeats = nullptr;
    void* stepsDrawPlayhead = nullptr;
    void* stepsDrawMidiStepInput = nullptr;
    void* propDrawLabelString = nullptr;
    void* propGetStepRectSimple = nullptr;
    void* propGetStepRectTied = nullptr;
    void* uiVisibleLaneCount = nullptr;
    void* uiRowToLane = nullptr;
    void* uiIsLaneMutedOrDim = nullptr;
    void* uiGetActiveStepProp = nullptr;
    void* uiGetActiveProp = nullptr;
    void* uiGetSelectedLane = nullptr;
    void* geomGetLaneMetrics = nullptr;
    void* geomGetLaneYBounds = nullptr;
    void* geomIsStepAtPlayhead = nullptr;
    void* geomIsDrawableStepHead = nullptr;
    void* geomIsWrapTieRight = nullptr;
    void* geomIsWrapTieLeft = nullptr;
    void* geomDrawWrapRightTri = nullptr;
    void* geomDrawWrapLeftTri = nullptr;
    void* getLaneStepResolution = nullptr;
    void* isTripletResolution = nullptr;
    void* findActiveLaneAtStep = nullptr;
    void* playheadGetGlobalStep = nullptr;
    void* playheadGetLaneStep = nullptr;
    void* urectIntersects = nullptr;
    void* urectIsEmpty = nullptr;
    void* urectInsetUniform = nullptr;
    void* urectInsetEdges = nullptr;
    void* ddMakeBrush = nullptr;
    void* ddMakePen = nullptr;
    void* ddFillRect = nullptr;
    void* ddStrokeRect = nullptr;
    void* ddMoveTo = nullptr;
    void* ddLineTo = nullptr;
    void* ddSetFont = nullptr;
    void* ddMeasureText = nullptr;
    void* ddDrawText = nullptr;
    void* ddDestroyFont = nullptr;
    void* ddMakeColor = nullptr;
    void* ubrushCtorColor = nullptr;
    void* ubrushCtorTheme = nullptr;
    void* ubrushDtor = nullptr;
    void* ubrushVftable = nullptr;
    void* upenCtor = nullptr;
    void* upenDtor = nullptr;
    void* upenDestroySimple = nullptr;
    void* ufontCtor = nullptr;
    void* fobjCopyBase = nullptr;
    void* ucolorDtor = nullptr;
    void* gFontManager = nullptr;
};

extern Syms g_syms;

// Checks the core's trust in the symbol map (cubays.internals symbolsTrusted) and resolves every row: map symbols and
// hook / patch targets through resolve, RTTI names through vtable, and the vtable slots checked at start against the map
// symbol they must hold. Logs every miss; false = install nothing. UI thread, in CubaysModMain, before any install.
bool resolveTouchpoints(const CuHost* host);

// The Hook row of `symbol`; hookSymbol through it. Returns the host's code (0 = hooked; the caller logs a failure); a
// symbol without a Hook row is refused and logged (-1000). UI thread, at install.
int hookRow(const CuHost* host, const char* symbol, void* detour, void** original);

// The Patch rows (table order) whose `patched` is set (static: true) or null (the step cap: false).
size_t patchRows(bool staticRows, const Touchpoint** out, size_t cap);

} // namespace currentern::cubase
