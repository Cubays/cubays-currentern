# Cubays API index

Find the function for a task, then follow the link to the section of [MODS.md](MODS.md) that explains it. One row per
task; the function names are the members of `CuHost` (`sdk/include/cubays/cubays.h`), called as `H->name(...)`. Rows
of a service name the table (`cubays.internals`) and its function; the SDK header `internals.hpp` has plain functions.

- Functions added after API 1.0 can be `NULL`: test them with `CU_HOST_HAS_FN(H, name)` before calling (see
  [Native entry points](MODS.md#native-entry-points)).
- Calls that act on behalf of the mod take the mod's own `CuHost*` as their first argument (`self`).
- Call from Cubase's UI thread unless the row or its section says otherwise (`log` and `postToUi` work from any thread).
- The categories are the ones of MODS.md. For setup (mod.json, settings page, updates, hot reload) see [mod.json](MODS.md#modjson).

Keeping this file true: when a function is added to `CuHost`, add its row here and its text to MODS.md in the same change.

## Basics

| I want to ... | Function(s) | Details |
|---|---|---|
| write a line to the log | `log` | [Host table, logging and work queue](MODS.md#host-table-logging-and-work-queue) |
| run code on Cubase's UI thread from another thread | `postToUi` | [Host table, logging and work queue](MODS.md#host-table-logging-and-work-queue), [Callback and event delivery](MODS.md#callback-and-event-delivery) |
| read or write a mod setting | `settingGet`, `settingSet`, `settingGetInt`, `settingSetInt`, `settingGetBool`, `settingSetBool` | [Settings page](MODS.md#settings-page) |
| react when the user changes a setting | `settingSubscribe`, `settingUnsubscribe` | [Settings page](MODS.md#settings-page) |
| learn that the selected track, the inserts, the project or the track list changed | `subscribe`, `unsubscribe` | [Events](MODS.md#events) |
| get Cubase's own text for an English UI string, in the language Cubase shows | `cubaseTranslate` | [Cubase localization](MODS.md#cubase-localization) |
| know whether Cubase shows Chinese or English | `uiLanguage` | [Skin](MODS.md#skin-layer-1-experimental) |
| find out the Cubase version, my mod id and folder, and whether a newer function exists | `hostVersion`, `modId`, `modDir`, `apiVersion`, `CU_HOST_HAS_FN` | [Host table, logging and work queue](MODS.md#host-table-logging-and-work-queue), [Native entry points](MODS.md#native-entry-points) |

## UI placement

| I want to ... | Function(s) | Details |
|---|---|---|
| add a tab to the Lower Zone | `zoneTabRegister`, `zoneTabUnregister` | [Zone tabs](MODS.md#zone-tabs-lower-right-and-left-zone-with-a-canvas) |
| add a tab to the Right Zone, the Left Zone or the Channel column, or to several zones | `zoneTabRegisterIn`, `zoneTabUnregisterIn` | [Zone tabs](MODS.md#zone-tabs-lower-right-and-left-zone-with-a-canvas) |
| know which zone shows a canvas | `canvasZone` | [Zone tabs](MODS.md#zone-tabs-lower-right-and-left-zone-with-a-canvas) |
| add a section to the track Inspector | `inspectorSectionRegister`, `inspectorSectionUnregister` | [Track Inspector sections](MODS.md#track-inspector-sections-check-cu_host_has_fn) |
| change the height of my Inspector section | `inspectorSectionSetHeight` | [Track Inspector sections](MODS.md#track-inspector-sections-check-cu_host_has_fn) |
| know which track an Inspector section shows | `canvasInspectorTrack` | [Track Inspector sections](MODS.md#track-inspector-sections-check-cu_host_has_fn) |
| show a plug-in's own GUI inside my canvas | `embedOpen`, `embedClose` | [Embedded plug-in GUIs and Lower Zone height](MODS.md#embedded-plug-in-guis-and-lower-zone-height) |
| place, clip, scroll, show or hide an embedded GUI | `embedSetBounds`, `embedSetVisible` | [Embedded plug-in GUIs and Lower Zone height](MODS.md#embedded-plug-in-guis-and-lower-zone-height) |
| read an embedded GUI's size and state, check a size, resize it | `embedGetInfo`, `embedCheckSize`, `embedResize` | [Embedded plug-in GUIs and Lower Zone height](MODS.md#embedded-plug-in-guis-and-lower-zone-height) |
| know whether an insert's GUI is embedded somewhere | `insertEmbedded` | [Embedded plug-in GUIs and Lower Zone height](MODS.md#embedded-plug-in-guis-and-lower-zone-height) |
| make the Lower Zone taller for a fixed-size embedded GUI | `zoneHeightRequest`, `zoneHeightUpdate`, `zoneHeightRelease`, `zoneHeightInfo` | [Embedded plug-in GUIs and Lower Zone height](MODS.md#embedded-plug-in-guis-and-lower-zone-height) |
| make the Lower Zone fit a GUI that can shrink (needed and lowest height) | `zoneHeightRequestFlex`, `zoneHeightUpdateFlex` | [Embedded plug-in GUIs and Lower Zone height](MODS.md#embedded-plug-in-guis-and-lower-zone-height) |
| know when my canvas becomes visible or hidden | `canvasVisible`, `canvasSetVisibilityCallback` | [Embedded plug-in GUIs and Lower Zone height](MODS.md#embedded-plug-in-guis-and-lower-zone-height) |
| mirror the plug-in window's top bar (R / W, A/B, side-chain, MIDI lamp, state and its change event) | `insertTopbarState`, `setInsertReadEnabled`, `setInsertWriteEnabled`, `setInsertAB`, `insertCopyAB`, `setInsertSidechainActive`, `insertOpenSidechainSetup` | [Plug-in window top-bar controls](MODS.md#plug-in-window-top-bar-controls) |
| show or step the preset, open the preset browser or the preset menu | `insertPresetName`, `insertStepPreset`, `insertOpenPresetBrowser`, `insertOpenPresetMenu` | [Plug-in window top-bar controls](MODS.md#plug-in-window-top-bar-controls) |
| open Cubase's Plug-in Functions menu | `insertOpenFunctionsMenu` | [Plug-in window top-bar controls](MODS.md#plug-in-window-top-bar-controls) |
| open Cubase's Modulation Connections or VST Quick Controls popup | `insertToggleModulations`, `insertToggleQuickControls` | [Plug-in window top-bar controls](MODS.md#plug-in-window-top-bar-controls) |
| lock Focus Quick Controls to an insert, read what it is locked to, open the lock menu | `setInsertQcFocusLock`, `insertQcFocusLockedName`, `insertOpenQcFocusLockMenu` | [Plug-in window top-bar controls](MODS.md#plug-in-window-top-bar-controls) |
| place Cubase's Modulation Connections drawer in my canvas | `insertModDrawerSet`, `insertModDrawerClose`, `insertModDrawerOpen` | [Plug-in window top-bar controls](MODS.md#plug-in-window-top-bar-controls) |
| host a native Win32 child window or WebView2 in a canvas | `childViewCreate`, `childViewSetBounds`, `childViewSetVisible`, `childViewFocus` | [Managed child-window host](MODS.md#managed-child-window-host-cuchildview) |
| move a child view between a canvas and a floating window, or end it | `childViewAttachCanvas`, `childViewAttachFloat`, `childViewDestroy` | [Managed child-window host](MODS.md#managed-child-window-host-cuchildview) |
| open a floating window that Cubase owns | `floatWindowCreate`, `floatWindowShow`, `floatWindowSetTitle`, `floatWindowHwnd`, `floatWindowDestroy` | [Cubase-owned floating window](MODS.md#cubase-owned-floating-window-cufloatwindow) |
| keep a floating window above Cubase's windows, or let it go behind | `floatWindowSetAlwaysOnTop` | [Cubase-owned floating window](MODS.md#cubase-owned-floating-window-cufloatwindow) |
| open an editor window with a canvas of my own, and find its window or canvas | `floatWindowCreate`, `floatWindowCanvas`, `canvasFloatWindow` | [Editor windows and window canvases](MODS.md#editor-windows-cu_floatwin_editor-and-window-canvases) |
| tell which project a canvas belongs to when several are open | `canvasInActiveProject` | [Editor windows and window canvases](MODS.md#editor-windows-cu_floatwin_editor-and-window-canvases) |

## Drawing

| I want to ... | Function(s) | Details |
|---|---|---|
| keep my own state per canvas | `canvasSetData`, `canvasData`, `canvasUser` | [Canvas state and input](MODS.md#canvas-state-and-input) |
| get the canvas size | `canvasBounds` | [Canvas state and input](MODS.md#canvas-state-and-input) |
| repaint the canvas | `canvasInvalidate` | [Canvas state and input](MODS.md#canvas-state-and-input) |
| take the mouse for a drag, or give it back | `canvasCaptureMouse` | [Canvas state and input](MODS.md#canvas-state-and-input) |
| give the canvas the keyboard focus | `canvasFocus` | [Canvas state and input](MODS.md#canvas-state-and-input) |
| change the mouse cursor | `canvasSetCursor` | [Canvas state and input](MODS.md#canvas-state-and-input) |
| let a text field I draw take typing without Cubase key commands firing | `canvasTextInput` | [Canvas state and input](MODS.md#canvas-state-and-input) |
| get a colour that follows Cubase's scheme, or any colour of Cubase's skin | `styleColor`, `skinColor` | [Style: colours, fonts and icons](MODS.md#style-colours-fonts-and-icons) |
| get an icon glyph of Cubase's icon font | `iconGlyph` | [Style: colours, fonts and icons](MODS.md#style-colours-fonts-and-icons) |
| draw a filled or outlined rectangle | `drawFillRect`, `drawStrokeRect` | [Draw calls](MODS.md#draw-calls) |
| draw a line, an arc, a circle | `drawLine`, `drawArc`, `drawCircle` | [Draw calls](MODS.md#draw-calls) |
| draw text, or text turned to read upward | `drawText`, `drawTextRotated` | [Draw calls](MODS.md#draw-calls) |
| draw an icon | `drawIcon` | [Draw calls](MODS.md#draw-calls) |
| measure how wide a text is | `measureText` | [Draw calls](MODS.md#draw-calls) |
| clip drawing to a rectangle | `pushClip`, `popClip` | [Draw calls](MODS.md#draw-calls) |
| show a hover tooltip | `canvasSetTooltip` | [Canvas callbacks and tooltips](MODS.md#canvas-callbacks-and-tooltips) |

## Skin

| I want to ... | Function(s) | Details |
|---|---|---|
| merge skin XML, or ask whether a template exists | `skinAddXml`, `skinHasTemplate` | [Skin fragments, conditions and controllers](MODS.md#skin-fragments-conditions-and-controllers) |
| define a global skin condition | `skinDefineCondition` | [Skin fragments, conditions and controllers](MODS.md#skin-fragments-conditions-and-controllers) |
| make a controller for a template, release it, get my pointer back | `controllerCreate`, `controllerRelease`, `controllerUser` | [Skin fragments, conditions and controllers](MODS.md#skin-fragments-conditions-and-controllers) |
| bind an on/off switch of a template | `valueAdd`, `valueGetBool`, `valueSetBool` | [Skin fragments, conditions and controllers](MODS.md#skin-fragments-conditions-and-controllers), [Skin](MODS.md#skin-layer-1-experimental) |
| bind a number box or slider | `valueAddInt`, `valueGetInt`, `valueSetInt` | [Skin](MODS.md#skin-layer-1-experimental) |
| bind a text field | `valueAddText`, `valueGetText`, `valueSetText` | [Skin](MODS.md#skin-layer-1-experimental), [Extending skin templates and named views](MODS.md#extending-cubase-skin-templates-and-named-views-cubays-0160) |
| build a view from a template | `skinCreateView` | [Skin fragments, conditions and controllers](MODS.md#skin-fragments-conditions-and-controllers) |
| put non-ASCII text into skin XML | `skinText` | [Skin](MODS.md#skin-layer-1-experimental) |
| add elements to one of Cubase's own skin templates | `skinTemplateExtend`, `skinTemplateRemove` | [Extending skin templates and named views](MODS.md#extending-cubase-skin-templates-and-named-views-cubays-0160) |
| fill a named view of a template with my own view | `skinViewRegister`, `skinViewUnregister` | [Extending skin templates and named views](MODS.md#extending-cubase-skin-templates-and-named-views-cubays-0160) |
| refresh Cubase's Project Colors Setup page after changing the colour set | `colorSetPageRefresh` | [Extending skin templates and named views](MODS.md#extending-cubase-skin-templates-and-named-views-cubays-0160) |

## Tracks and plug-ins

| I want to ... | Function(s) | Details |
|---|---|---|
| get the selected track and its name | `activeTrack`, `trackName` | [Model](MODS.md#model) |
| list every track, read its type and colour, keep one watched while hidden | `trackList`, `trackInfo`, `trackWatch` | [Every track](MODS.md#every-track-cubays-070) |
| walk a track's insert slots, get an insert's slot and name, tell insert from modulator | `insertCount`, `insertAt`, `insertSlotIndex`, `insertName`, `insertKind` | [Model](MODS.md#model), [Track modulators](MODS.md#track-modulators-cubays-0100) |
| read or switch an insert's bypass and power | `insertBypassed`, `setInsertBypassed`, `insertActive`, `setInsertActive` | [Model](MODS.md#model) |
| let the user pick a plug-in for a slot (Cubase's selector) | `insertOpenSelector` | [Model](MODS.md#model) |
| open, close or check the plug-in's own window | `openInsertEditor`, `insertEditorShown`, `showInsertEditor` | [Model](MODS.md#model) |
| get the plug-in's VST3 controller | `insertEditController` | [Model](MODS.md#model) |
| list a plug-in's parameters and read a value or its text | `paramCount`, `paramInfo`, `paramGet`, `paramToString` | [Model](MODS.md#model) |
| change a parameter like a knob (automation, undo) | `paramBeginEdit`, `paramPerformEdit`, `paramEndEdit` | [Model](MODS.md#model) |
| touch a parameter without changing it (feeds the learns) | `paramTouch` | [Track modulators](MODS.md#track-modulators-cubays-0100) |
| read the value the user set under a modulation | `paramRootValue` | [Modulation connections](MODS.md#modulation-connections-cubays-0100) |
| read, assign, clear or reset a plug-in's 8 Quick Controls | `insertQcRead`, `insertQcAssign`, `insertQcClear`, `insertQcGetDefaults`, `insertQcRemoveAll` | [Plug-in Quick Controls](MODS.md#plug-in-quick-controls-insertqc) |
| learn the next control the user touches in a plug-in GUI | `insertQcLearn`, `insertQcLearnPoll` | [Plug-in Quick Controls](MODS.md#plug-in-quick-controls-insertqc) |
| read, assign, clear or edit a track's 8 Quick Controls, or start Cubase's learn | `trackQcRead`, `trackQcAssign`, `trackQcClear`, `trackQcEdit`, `trackQcLearn` | [Track Quick Controls](MODS.md#track-quick-controls-cubays-080) |
| read or write the Quick Controls header buttons of a track | `trackQcHeader` | [Track Quick Controls](MODS.md#track-quick-controls-cubays-080) |
| list a track's modulators, add, remove, move or bypass them | `modulatorCount`, `modulatorAt`, `modulatorOpenSelector`, `modulatorRemove`, `modulatorMove`, `modulatorsBypassAll`, `modulatorsRemoveAll` | [Track modulators](MODS.md#track-modulators-cubays-0100) |
| open Cubase's Modulators window for a track | `modulatorsOpenWindow` | [Track modulators](MODS.md#track-modulators-cubays-0100) |
| start Cubase's modulation learn from a modulator | `modulatorLearn` | [Track modulators](MODS.md#track-modulators-cubays-0100) |
| list, make, change, remove or move modulation connections | `modulationList`, `modulationConnect`, `modulationSet`, `modulationRemove`, `modulationRetarget` | [Modulation connections](MODS.md#modulation-connections-cubays-0100) |
| read a modulator's outputs | `modulatorOutputs` | [Modulation connections](MODS.md#modulation-connections-cubays-0100) |
| host Cubase's Modulators panel of a track in my canvas | `trackModPanel` | [Track Modulators panel](MODS.md#track-modulators-panel-cubays-0140) |
| discover instruments/inserts, read/write VST3 state, check editor-open, and observe restart/preset-load events (Cubays 1.2.0, experimental) | `cubays.exp.plugins`: `exists`, `describe`, `list`, `editorOpen`, `deviceIdOfInsert`, `paramTagBase`, `inSynthSetFx`, `readState`, `writeState`, `pickAutomatableParam`, `subscribeEvents`, `unsubscribeEvents` | [`cubays.exp.plugins` v1](MODS.md#cubaysexpplugins-v1-cubaysservice_pluginsh-experimental) |
| observe/gate MixConsole History parameter edits, commit idle, undo/redo/free, and build carrier entries (Cubays 1.2.0, experimental) | `cubays.exp.mixer_history`: `subscribe`, `unsubscribe`, `hostClockSec`, `trackerState`, `readGateValueNormalized`, `changeInfo`, `resetMergeWindow`, `listPendingKeys`, `listStagedKeys`, `probeKey`, `erasePendingKey`, `eraseStagedKey`, `flushStaged`, `pushValueCarrier`, `retitleChange` | [`cubays.exp.mixer_history` v1](MODS.md#cubaysexpmixer_history-v1-cubaysservice_mixer_historyh-experimental) |

## Project

| I want to ... | Function(s) | Details |
|---|---|---|
| get the folder of the active project | `projectDir` | [Active project directory](MODS.md#active-project-directory-projectdir) |
| keep small JSON data per project | `projectDataGet`, `projectDataSet`, `projectDataDelete` | [Per-project data](MODS.md#per-project-data-check-cu_host_has_fn) |
| put my own step on Cubase's Edit History (undo / redo) | `undoPush` | [Project Edit History](MODS.md#project-edit-history-check-cu_host_has_fn) |
| group Cubase commands and my steps into one History row | `undoGroupBegin`, `undoGroupEnd`, `undoGroupAbort` | [Project Edit History](MODS.md#project-edit-history-check-cu_host_has_fn) |
| know whether an undo or redo is running | `undoInProgress` | [Project Edit History](MODS.md#project-edit-history-check-cu_host_has_fn) |

## Editing

Colour editing has experimental services, listed under [Internals](#internals): [`cubays.exp.color`](MODS.md#cubaysexpcolor-v1-cubaysservice_colorh) and [`cubays.exp.color_popup`](MODS.md#cubaysexpcolor_popup-v1-cubaysservice_color_popuph). No API yet: events and selection are planned as core categories and today exist only inside single mods. Until then, use [Internals](#internals).

## Commands

| I want to ... | Function(s) | Details |
|---|---|---|
| run my code when the user presses a key command I declared | `commandSetHandler` | [Key commands](MODS.md#key-commands) |

## Internals

| I want to ... | Function(s) | Details |
|---|---|---|
| get the address of a mapped Cubase symbol | `resolve` | [Internals](MODS.md#internals-layer-3) |
| get a class's virtual-function table by its RTTI name | `vtable` | [Internals](MODS.md#internals-layer-3) |
| find code by a unique byte pattern | `findPattern` | [Internals](MODS.md#internals-layer-3) |
| hook a function by address or by symbol name | `hook`, `hookSymbol` | [Internals](MODS.md#internals-layer-3) |
| change a few bytes of Cubase's code, with verification, and undo it | `patchCode`, `patchSymbol`, `unpatchCode`, `repatchCodeBatch` | [Verified code patching](MODS.md#verified-code-patching-check-cu_host_has_fn) |
| get a core service table (`cubays.<category>`, Cubays 1.0.0) and guard its functions | `service`, `cuGetInternalsApi`, `CU_SVC_HAS_FN` | [Services (service tables)](MODS.md#services-service-tables) |
| know whether Cubase's offsets and vtable slots from the symbol map may be used, and why not | `cubays.internals`: `symbolsTrusted`, `trustNote` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| check that an address is code of Cubase itself | `cubays.internals`: `isCodeAddr` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| check how many entries of a Cubase vtable are Cubase code, or get a virtual function of an object after checking its slot | `cubays.internals`: `vtableSlotCount`, `vtableSlot` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| copy memory without crashing when it is unreadable | `cubays.internals`: `safeCopy` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| call a virtual function by slot, test a class, read memory or a `Steinberg::FString` without crashing (SDK header, no core function) | `cubays/internals.hpp`: `vcall`, `isTypeOf`, `isExactClass`, `isReadable`, `isExecutable`, `safeRead`, `safeVtable`, `checkVtableSlot`, `requireVtableSlot`, `readFString`, `fstringUtf8` | [Header-only helpers](MODS.md#header-only-helpers-cubaysinternalshpp) |
| use Cubase internals the core does not offer yet: the format, the folder and what is forbidden (rules, no function) | `src/cubase/` adapter and touchpoint table | [Rules for a mod's own internals](MODS.md#rules-for-a-mods-own-internals) |
| start a new mod: split, probe, moving touchpoints into core and service graduation (rules, no function) | `src/cubase/`, `cubays.exp.*` | [Starting a new mod](MODS.md#starting-a-new-mod) |
| (not for mods) the loader's own UI module hook | `loaderApi` | [Internals](MODS.md#internals-layer-3) |
| read/append/replace/delete project palette slots, read/set track colours, run standalone track live preview, or embed Cubase's native HSV picker (experimental) | `cubays.exp.color`: `paletteInfo`, `paletteGet`, `paletteFind`, `paletteAppend`, `paletteReplace`, `paletteDelete`, `trackColorGet`, `tracksColorSet`, `trackPreviewBegin`, `previewSet`, `previewFlush`, `previewEnd`, `pickerCreate`, `pickerCreateView`, `pickerFromSite`, `pickerRead`, `pickerWrite`, `pickerRelease` | [`cubays.exp.color` v1](MODS.md#cubaysexpcolor-v1-cubaysservice_colorh) |
| attach to Cubase colour popups (Colorize, track, event, Add Track), watch swatch/Default changes, hit-test cells, or run popup-scoped live preview and atomic slot delete (experimental) | `cubays.exp.color_popup`: `attach`, `detach`, `info`, `readTargetColor`, `selectColorAt`, `paletteGet`, `paletteFind`, `paletteAppend`, `applySlot`, `deleteSlot`, `raiseMaxOnOpen`, `watch`, `unwatch`, `hitTest`, `previewPreflight`, `previewBegin`, `previewSet`, `previewFlush`, `previewEnd`, `previewCheck` | [`cubays.exp.color_popup` v1](MODS.md#cubaysexpcolor_popup-v1-cubaysservice_color_popuph) |
| enable/disable a bound skin controller value, get a skin view's Win32 HWND, or safely close a popup/panel window (experimental) | `cubays.exp.skin`: `valueSetActive`, `valueIsActive`, `viewWindowHwnd`, `viewCloseWindow` | [`cubays.exp.skin` v1](MODS.md#cubaysexpskin-v1-cubaysservice_skinh) |
