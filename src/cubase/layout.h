#pragma once

// Every field offset, object size, vtable slot and constant of Cubase's that the adapter uses, as named constants: the
// adapter code uses these names and each one is a row of the touchpoint table (touchpoints.cpp), which says where it was
// read and how it was checked. Cubase Pro 16.0.10.208. Names follow the core map: `off::Class::field` is "Class.field",
// `vslot::Class::name` is "Class.vslot.name", `val::Class::name` a constant of that class's code. Internal to src/cubase.

#include <cstddef>
#include <cstdint>

#include "pattern_data.h"

namespace currentern::cubase {

namespace off {

// --- pattern (PT) -------------------------------------------------------------------------------------------------------

namespace Pattern {
constexpr size_t size       = 0x1D8;
constexpr size_t mode       = 0x00;   // int32: 0 step (drum) pattern, else velocity pattern
constexpr size_t stepLanes  = 0x08;   // std::vector<StepLane>: begin, end at +0x10
constexpr size_t autoLanes  = 0x20;   // std::vector<AutoLane>: begin, end at +0x28
constexpr size_t ccLanes    = 0x38;   // std::vector<CCLane>: begin, end at +0x40
constexpr size_t direction  = 0x68;   // int32: 0 forward, 1 backward, 2 alternating
constexpr size_t swing      = 0x70;   // double
constexpr size_t nrOfSteps  = 0x90;   // int32
constexpr size_t resolution = 0x94;   // int32
} // namespace Pattern

namespace StepLane {
constexpr size_t size       = 0x60;
constexpr size_t steps      = 0x00;   // std::vector<Step>: begin, end at +0x08
constexpr size_t swing      = 0x20;   // double
constexpr size_t resolution = 0x30;   // int32
constexpr size_t direction  = 0x34;   // int32
} // namespace StepLane

namespace AutoCCLane {
constexpr size_t size    = 0x20;      // AutoLane and CCLane
constexpr size_t entries = 0x00;      // std::vector of LaneEntry: begin, end at +0x08
} // namespace AutoCCLane

namespace StdVector {
constexpr size_t begin = 0x00;
constexpr size_t end   = 0x08;
} // namespace StdVector

namespace MPatternEvent {
constexpr size_t node      = 0x38;    // the owner node MSwitchPatternCommand takes (what vslot 75 returns)
constexpr size_t length    = 0x50;    // double, PPQ
constexpr size_t patternNr = 0x60;    // int32: index into the track's PatternEditorModel
} // namespace MPatternEvent

namespace MMidiTrackEvent {
constexpr size_t patternSequencer = 0x1E0;  // PatternEditorModelSequencer* (the live document side; +0x1F8 is the audio snapshot)
} // namespace MMidiTrackEvent

namespace PatternEditorModelSequencer {
constexpr size_t model = 0x10;        // PatternEditorModel*
} // namespace PatternEditorModelSequencer

namespace PatternEditorModel {
constexpr size_t melodicMode   = 0x04;   // int32: 1 = melodic (several lanes can hold the step)
constexpr size_t activePattern = 0x70;   // int32: index of the active pattern
constexpr size_t selection     = 0x110;  // StepSelection (std::map head + size)
} // namespace PatternEditorModel

namespace StdMap {
constexpr size_t head = 0x00;
constexpr size_t count = 0x08;
} // namespace StdMap

namespace PatternCommand {
constexpr size_t vtable    = 0x00;
constexpr size_t gcommand  = 0x10;    // GCommand / IActionTarget subobject (second vtable)
constexpr size_t pattern   = 0x58;    // Pattern (copy)
} // namespace PatternCommand

namespace ReplaceExistingPatternCommand {
constexpr size_t size          = 0x430;
constexpr size_t selectionDo   = 0x230;  // StepSelection snapshot applied on do / redo
constexpr size_t patternUndo   = 0x240;  // Pattern (default-constructed; filled on do)
constexpr size_t selectionUndo = 0x418;  // StepSelection snapshot applied on undo
constexpr size_t patternNr     = 0x428;  // int32
constexpr size_t editKind      = 0x42C;  // int32
} // namespace ReplaceExistingPatternCommand

namespace AppendExistingPatternCommand {
constexpr size_t size        = 0x238;
constexpr size_t activeIndex = 0x230;    // int32: the active pattern index before the append
} // namespace AppendExistingPatternCommand

namespace MSwitchPatternCommand {
constexpr size_t size = 0x40;
} // namespace MSwitchPatternCommand

namespace FString {
constexpr size_t stackBuffer = 0x20;  // the buffer the mod gives a stack FString (default ctor / dtor): padded, at least
                                      // the core map's FString.size (0x18)
constexpr size_t sizeSmall   = 0x18;  // the FString a property's value text is written into
} // namespace FString

namespace EventIterator {
constexpr size_t cursor = 0x10;       // subobject whose vslot 4 says "at the end"
} // namespace EventIterator

// --- event_resize (ER) --------------------------------------------------------------------------------------------------

namespace PSizeEventManipulator {
constexpr size_t controller  = 0x18;   // the track view list the drag was started from
constexpr size_t flags       = 0xA8;   // uint32: bit 0 start edge, bit 2 end edge
constexpr size_t entries     = 0x180;  // std::vector of entries: begin, end at +0x188
constexpr size_t liveEntries = 0x1A0;  // int32: entries the drag keeps up to date while it runs
} // namespace PSizeEventManipulator

namespace SizeEntry {
constexpr size_t event = 0x08;         // the MEvent being sized
} // namespace SizeEntry

namespace TrackViewList {
constexpr size_t docContextArg = 0x138;  // what TrackViewList::getDocContext takes
} // namespace TrackViewList

namespace MRoot {
constexpr size_t impl = 0x180;         // the core map's MRoot.impl (0x178 on 16.0.5)
} // namespace MRoot

namespace MRootImpl {
constexpr size_t undoManager = 0xC0;   // the core map's MRootImpl.undoManager (IUndoManager*)
} // namespace MRootImpl

namespace GAction {
constexpr size_t size    = 0xC0;       // the core map's GAction.size
constexpr size_t targets = 0x18;       // the core map's GAction.targets: TArray<IPtr<IActionTarget>>
} // namespace GAction

namespace MCommand {
constexpr size_t actionTarget = 0x10;  // the IActionTarget subobject an action holds
} // namespace MCommand

namespace MSizeCommand {
constexpr size_t flags     = 0x20;     // uint16: bit 1 start changed, bit 2 length changed
constexpr size_t oldLength = 0x30;     // double: the length before do()
constexpr size_t event     = 0x50;     // MEvent*
} // namespace MSizeCommand

namespace MMacroCommand {
constexpr size_t list     = 0x30;      // CmDLinkedList
constexpr size_t listHead = 0x48;      // the core map's MMacroCommand.listHead: the first node
} // namespace MMacroCommand

namespace CmDLinkedListIter {
constexpr size_t list = 0x08;          // iterator {vtable, list, current} that CmDLinkedList::iterNext walks
constexpr size_t cur  = 0x10;
} // namespace CmDLinkedListIter

namespace PSizingStringFeedback {
constexpr size_t event = 0x10;         // the MEvent being sized
} // namespace PSizingStringFeedback

// --- paint (PA) ---------------------------------------------------------------------------------------------------------

namespace PortDevice {
constexpr size_t physical = 0x30;      // GTK::PortDevice: the PhysicalDevice (pointer)
constexpr size_t draw     = 0x88;      // GTK::PortDevice: the drawing subobject frameRect / fillRect take
} // namespace PortDevice

namespace VirtualBase {
constexpr size_t vbtable = 0x08;       // the vbtable pointer of a subobject with a virtual base
constexpr size_t disp    = 0x08;       // the vbtable's virtual base displacement (int32)
} // namespace VirtualBase

namespace GtkPen {
constexpr size_t size  = 0x40;         // what GTK::Pen::ctor fills (the highlight)
constexpr size_t sizeSmall = 0x30;     // DrawDevice::makePen's pen (property view)
constexpr size_t width = 0x08;         // int32
constexpr size_t handle = 0x10;        // what UPen::destroySimple takes
} // namespace GtkPen

namespace GtkBrush {
constexpr size_t size     = 0x18;      // DrawDevice::makeBrush's brush
constexpr size_t dataSize = 10;        // the bytes a UBrush copy takes over from the original's GTK brush
} // namespace GtkBrush

namespace Rgba16 {
constexpr size_t alpha = 0x06;         // uint16 alpha of a 16-bit-per-channel colour
} // namespace Rgba16

namespace UColor {
constexpr size_t stackBuffer = 0x20;   // the buffer the mod gives a colour object a provider fills (UColorObj): padded, at
                                       // least the core map's UColor.size (0x18)
constexpr size_t gtk         = 0x10;   // the core map's UColor.gtk: its Rgba16
} // namespace UColor

namespace UBrush {
constexpr size_t size = 0x28;
constexpr size_t gtk  = 0x10;          // the GTK brush setBrush takes
} // namespace UBrush

namespace UPen {
constexpr size_t size = 0xB0;
constexpr size_t gtk  = 0x10;          // the GTK pen setPen takes
} // namespace UPen

namespace UFont {
constexpr size_t size  = 0x60;
constexpr size_t gtk   = 0x10;         // the GTK font setFont / measureText / destroyFont take
constexpr size_t color = 0x1C;         // uint64 colour
} // namespace UFont

namespace DrawWrapper {
constexpr size_t device = 0x08;        // subobject with a vbtable whose virtual base is the IDrawDevice
} // namespace DrawWrapper

// --- pattern_editor (PE) ------------------------------------------------------------------------------------------------

namespace PatternEditorController {
constexpr size_t model          = 0x40;  // PatternEditorModel*
constexpr size_t valueContainer = 0x78;  // UValueContainer
} // namespace PatternEditorController

namespace PatternEditorLaneController {
constexpr size_t model          = 0x30;  // PatternEditorModel*
constexpr size_t laneIndex      = 0x48;  // int32
constexpr size_t valueContainer = 0x58;  // UValueContainer
} // namespace PatternEditorLaneController

namespace TieView {
constexpr size_t size = 0x10;          // {Pattern*, lane}: TieView::ctor
} // namespace TieView

namespace PropertyRef {
constexpr size_t prop = 0x08;          // what PatternEditorUIModel::getActiveProp / getActiveStepProp return: +0x08 the property
} // namespace PropertyRef

namespace StepProperty {
constexpr size_t bipolar = 0x1C;       // uint8: draw a centre line (Step Offset)
} // namespace StepProperty

namespace StepsViewRenderer {           // the renderer object StepsViewRenderer::draw gets
constexpr size_t view          = 0x00;  // StepsView*
constexpr size_t uiModel       = 0x08;  // PatternEditorUIModel*
constexpr size_t geom          = 0x10;  // what drawWrapRightTri / drawWrapLeftTri take
constexpr size_t drawWrapper   = 0x40;  // DrawWrapper*
constexpr size_t drawDevice    = 0x98;  // the DrawDevice fillRect / strokeRect / setFont / drawText take
constexpr size_t clipRect      = 0xA8;  // const int32[4]*
constexpr size_t pattern       = 0xB0;  // Pattern*
constexpr size_t beatColorOdd  = 0xC8;  // Rgba16 of the step background, beat parity 1
constexpr size_t beatColorEven = 0xE0;  // ... parity 0
constexpr size_t selectColor   = 0xF8;  // Rgba16 of the selection frame
constexpr size_t laneIndex     = 0x190; // int32 (written for the helpers)
constexpr size_t isTriplet     = 0x194; // uint8
constexpr size_t playheadStep  = 0x198; // int32
constexpr size_t midiInStep    = 0x19C; // int32
constexpr size_t laneNrOfSteps = 0x1A0; // int32
} // namespace StepsViewRenderer

namespace StepsView {
constexpr size_t showLabels      = 0x48;  // uint8
constexpr size_t hideOffsets     = 0x49;  // uint8
constexpr size_t model           = 0x50;  // PatternEditorModel*
constexpr size_t midiInput       = 0x60;  // MIDI step input provider (vslot 0 active, 1 step of a lane)
constexpr size_t playheadSteps   = 0x78;  // std::vector<int32>: begin, end at +0x80
constexpr size_t playheadVisible = 0xA0;  // uint8
constexpr size_t playheadRunning = 0xA1;  // uint8
constexpr size_t laneColors      = 0xA8;  // lane colour provider (vslot 2)
constexpr size_t previewModel    = 0xB0;  // PatternEditorModel* of a preview, else null
} // namespace StepsView

namespace PropertyViewRenderer {        // the renderer object PropertyViewRenderer::draw gets
constexpr size_t view          = 0x00;  // PropertyView*
constexpr size_t geom          = 0x08;  // what drawWrapRightTri / drawWrapLeftTri take
constexpr size_t drawWrapper   = 0x38;  // DrawWrapper*
constexpr size_t drawDevice    = 0x90;
constexpr size_t property      = 0xA0;  // the active property (written)
constexpr size_t pattern       = 0xA8;  // Pattern*
constexpr size_t selectedLane  = 0xB0;  // int32 (written)
constexpr size_t laneIndex     = 0xB4;  // int32 (written)
constexpr size_t totalSteps    = 0xB8;  // int32 (written)
constexpr size_t laneSpecific  = 0xBC;  // uint8 (written)
constexpr size_t stepProperty  = 0xBD;  // uint8 (written)
constexpr size_t playheadStep  = 0xC0;  // int32 (written)
constexpr size_t stepIndex     = 0xC4;  // int32 (written)
constexpr size_t stepActive    = 0xC8;  // uint8 (written)
constexpr size_t beatParity    = 0xC9;  // uint8 (written)
constexpr size_t stepRect      = 0xCC;  // int32[4] (written; drawLabelString reads it)
} // namespace PropertyViewRenderer

namespace PropertyView {
constexpr size_t model           = 0x38;  // PatternEditorModel*
constexpr size_t uiModel         = 0x40;  // PatternEditorUIModel*
constexpr size_t playhead        = 0x58;  // PlayheadState
constexpr size_t playheadVisible = 0x80;  // uint8
constexpr size_t playheadRunning = 0x81;  // uint8
constexpr size_t colors          = 0x98;  // colour provider (vslot 3)
constexpr size_t beatColorOdd    = 0xB0;  // colour object, beat parity 1
constexpr size_t beatColorEven   = 0xC8;  // ... parity 0
constexpr size_t playheadActive  = 0xD0;  // colour object of the playhead frame on an active step
constexpr size_t playheadOdd     = 0xE8;  // ... on an inactive step, beat parity 1
constexpr size_t centerLine      = 0xF8;  // Rgba16 of the centre line (also ... parity 0 is +0x100)
constexpr size_t playheadEven    = 0x100;
} // namespace PropertyView

} // namespace off

// What PatternPlayback::stepLoop gets (0x68 bytes); its fields are rows "PlaybackLoopCtx.<field>".
struct alignas(8) PlaybackLoopCtx {
    double   sliceStartPPQ;    // +0x00
    double   sliceEndPPQ;      // +0x08
    double   eventLenPPQ;      // +0x10
    void*    eventCreator;     // +0x18
    int32_t  kind;             // +0x20 (0=StepLane, 1=AutoLane, 2=CCLane)
    int32_t  laneIdx;          // +0x24
    int32_t  boundStepLaneIdx; // +0x28
    int32_t  pad2c;            // +0x2C
    void*    stepLane;         // +0x30
    void*    autoLane;         // +0x38
    void*    ccLane;           // +0x40
    double   stepDurPPQ;       // +0x48
    int32_t  laneNrOfSteps;    // +0x50
    int32_t  pad54;            // +0x54
    double   laneLoopLenPPQ;   // +0x58
    int32_t  pitchOrCC;        // +0x60
    int32_t  playDirection;    // +0x64 (0=Fwd, 1=Bwd, 2=Alt)
};
static_assert(sizeof(PlaybackLoopCtx) == 0x68, "PlaybackLoopCtx size must be 0x68");

namespace vslot {

namespace FObject {
constexpr int release  = 2;            // the core map's FObject.vslot.release
constexpr int isTypeOf = 7;            // the core map's FObject.vslot.isTypeOf (SDK cubays::native::kVslotIsTypeOf)
} // namespace FObject

namespace TArray {
constexpr int count = 2;               // the core map's TArray.vslot.count
constexpr int at    = 10;              // the core map's TArray.vslot.at
} // namespace TArray

namespace IActionTarget {
constexpr int perform = 3;             // GCommand::perform / MCommand::perform (bool, int32 flags)
} // namespace IActionTarget

namespace MSizeCommand {
constexpr int doUndo = 25;             // shared by the MSizeCommand family (the command is recognised by this slot)
} // namespace MSizeCommand

namespace IUndoManager {
constexpr int addDoneAction = 4;       // the core map's IUndoManager.vslot.addDoneAction
} // namespace IUndoManager

namespace PSizeEventManipulator {
constexpr int dtor       = 4;          // deleting destructor
constexpr int manipulate = 25;         // the drag loop
constexpr int newSize    = 32;         // fills the 4 ints sent as "NewSize"
constexpr int oldSize    = 33;         // ... "OldSize"
} // namespace PSizeEventManipulator

namespace PSizingStringFeedback {
constexpr int getString = 2;
} // namespace PSizingStringFeedback

namespace UView {
constexpr int invalidRect = 33;
} // namespace UView

namespace PhysicalDevice {
constexpr int setPen   = 16;           // also IDrawDevice::setPen (0x80)
constexpr int setBrush = 19;           // IDrawDevice::setBrush (0x98)
} // namespace PhysicalDevice

namespace MMidiTrackEvent {
constexpr int events = 70;             // (0x230) the track's event list
} // namespace MMidiTrackEvent

namespace EventList {
constexpr int iterator = 29;           // (0xE8) new iterator (int32 start)
} // namespace EventList

namespace EventIterator {
constexpr int release = 2;             // (0x10)
constexpr int next    = 25;            // (200) the next event
} // namespace EventIterator

namespace EventCursor {
constexpr int atEnd = 4;               // (0x20) on the iterator's +0x10 subobject
} // namespace EventCursor

namespace BindingIntValue {
constexpr int setMax = 32;             // the core map's BindingValue.vslot.setMax
} // namespace BindingIntValue

namespace MidiStepInput {
constexpr int active   = 0;            // uint8 ()
constexpr int laneStep = 1;            // int32 (lane)
} // namespace MidiStepInput

namespace LaneColors {
constexpr int laneColor = 2;           // (colour object*, lane) -> colour object*
} // namespace LaneColors

namespace PropertyColors {
constexpr int laneColor = 3;           // (colour object*, lane, laneSpecific)
} // namespace PropertyColors

namespace StepProperty {
constexpr int laneSpecific = 1;        // uint8 ()
constexpr int boundLane    = 2;        // int32 ()
constexpr int valueText    = 3;        // (FString*, Pattern*, row, step)
constexpr int totalSteps   = 8;        // int32 (Pattern*, lane)
constexpr int resolution   = 9;        // int32 (Pattern*, lane)
constexpr int isActive     = 11;       // uint8 (Pattern*, lane, step)
constexpr int normValue    = 12;       // double (Pattern*, lane, step)
constexpr int isAutoOrCC   = 13;       // uint8 ()
} // namespace StepProperty

namespace FString {
constexpr int text16 = 3;              // const char16_t* ()
} // namespace FString

namespace FontManager {
constexpr int font = 29;               // (0xE8) font resource (int32 id)
} // namespace FontManager

namespace EventCreator {
constexpr int emitAuto = 2;            // (0x10) (uint8 state, double pos, double value)
constexpr int emitCC   = 3;            // (0x18) (uint8 state, double pos, int32 cc, double value)
} // namespace EventCreator

} // namespace vslot

namespace val {

namespace PatternEditorController {
constexpr int32_t nrOfStepsTag = 5;    // UValueContainer tag of the step count box
} // namespace PatternEditorController

namespace PatternEditorLaneController {
constexpr int32_t nrOfStepsTag = 3;
} // namespace PatternEditorLaneController

namespace ReplaceExistingPatternCommand {
constexpr int32_t editKindKeepSelection  = 7;
constexpr int32_t editKindClearSelection = 8;
} // namespace ReplaceExistingPatternCommand

namespace StepsViewRenderer {
constexpr int32_t  selectThemeBrush = 0;       // UBrush::ctorTheme index of a selected active step's fill
constexpr uint16_t selectAlpha      = 0xB332;  // its alpha (Rgba16)
constexpr int32_t  labelThemeBrush  = 1;       // UBrush::ctorTheme index of the value label strip
constexpr uint16_t labelAlpha       = 0x3333;  // its alpha (Rgba16)
constexpr int32_t  labelFont        = 5;       // FontManager font id of the value label
constexpr int32_t  labelTextColor   = 3;       // DrawDevice::makeColor index of the value label text
} // namespace StepsViewRenderer

namespace Pattern {
constexpr uint8_t defaultVelocity = 100;  // what velIntToDouble turns into a velocity pattern's default step value
} // namespace Pattern

} // namespace val

} // namespace currentern::cubase
