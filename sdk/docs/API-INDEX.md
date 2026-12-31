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
| put a button on the settings page (Cubays 1.3.0) | `"type": "button"` in `mod.json`; a click runs `settingSubscribe` | [Buttons and live choices](MODS.md#buttons-and-live-choices) |
| show activity on a mod tab in the Cubays strip | `cubays.exp.tab_light` v1, set | [Tab lights](MODS.md#tab-lights) |
| offer a choice whose options are only known while the mod runs (Cubays 1.3.0, experimental) | `cubays.exp.settings`: `setOptions`, with `"liveOptions"` in `mod.json` | [Buttons and live choices](MODS.md#buttons-and-live-choices) |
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
| open a window with its own taskbar button that stays through a project change | `floatWindowCreate` with `CU_FLOATWIN_TASKBAR` | [Taskbar windows](MODS.md#taskbar-windows-cu_floatwin_taskbar) |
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
| load a picture (PNG, animated PNG, GIF, WebP, JPEG), learn which part of it is visible, and draw it, still or as a loop (Cubays 1.3.0, experimental) | `cubays.exp.image`: `load`, `info`, `frameMs`, `draw`, `release` | [`cubays.exp.image` v1](MODS.md#cubaysexpimage-v1-cubaysservice_imageh-experimental) |
| stand such a picture behind the events of the Project window and the notes of the Key Editor (Cubays 1.3.0, experimental) | `cubays.exp.backdrop`: `show`, `update`, `remove` | [`cubays.exp.backdrop` v1](MODS.md#cubaysexpbackdrop-v1-cubaysservice_backdroph-experimental) |
| put a thin frame around events and around tracks in the Project window, without changing their colours (Cubays 1.3.0, experimental) | `cubays.exp.marks`: `events`, `tracks`, `colors`, `onTrack` | [`cubays.exp.marks` v1](MODS.md#cubaysexpmarks-v1-cubaysservice_marksh-experimental) |
| open small controls over one of Cubase's views that never take the keyboard, and take only a few keys while they are open (Cubays 1.3.0, experimental) | `cubays.exp.popup`: `open`, `place`, `close`, `space` | [`cubays.exp.popup` v1](MODS.md#cubaysexppopup-v1-cubaysservice_popuph-experimental) |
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
| enable/disable a bound skin controller value, get a skin view's Win32 HWND, or safely close a popup/panel window (experimental) | `cubays.exp.skin`: `valueSetActive`, `valueIsActive`, `viewWindowHwnd`, `viewCloseWindow` | [`cubays.exp.skin` v1](MODS.md#cubaysexpskin-v1-cubaysservice_skinh) |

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
| find the instrument of a track and back, and a plug-in's name (Cubays 1.3.0, experimental) | `cubays.exp.plugins`: `instrumentOfTrack`, `trackOfDevice`, `deviceName` | [`cubays.exp.plugins` v1](MODS.md#cubaysexpplugins-v1-cubaysservice_pluginsh-experimental) |
| read the parameters of an instrument or insert: list, value, text, modulated or not, automation Read / Write (Cubays 1.3.0, experimental) | `cubays.exp.plugins`: `paramCount`, `paramInfo`, `paramGeneration`, `paramGet`, `paramHostValue`, `paramToText`, `paramFromText`, `paramModulated`, `automationState` | [`cubays.exp.plugins` v1](MODS.md#cubaysexpplugins-v1-cubaysservice_pluginsh-experimental) |
| change a parameter of an instrument, the channel EQ, the Pre section or a strip module (Cubays 1.3.0, experimental) | `cubays.exp.plugins`: `paramBeginEdit`, `paramPerformEdit`, `paramEndEdit` | [`cubays.exp.plugins` v1](MODS.md#cubaysexpplugins-v1-cubaysservice_pluginsh-experimental) |
| set an EQ band or a low-cut in Hz and dB: the parameter behind Cubase's own name, and its unit (Cubays 1.3.0, experimental) | `cubays.exp.plugins`: `paramByName`, `paramToPlain`, `paramFromPlain`; the device from `cubays.exp.chain` `slot` | [`cubays.exp.plugins` v1](MODS.md#cubaysexpplugins-v1-cubaysservice_pluginsh-experimental) |
| tell whether anything in a plug-in changed, also in its own window, and which preset it has (Cubays 1.3.0, experimental) | `cubays.exp.plugins`: `statePrint` | [`cubays.exp.plugins` v1](MODS.md#cubaysexpplugins-v1-cubaysservice_pluginsh-experimental) |
| read and set volume, pan, mute and solo of a track's mixer channel or an output, as numbers and as Cubase shows them (Cubays 1.3.0, experimental) | `cubays.exp.mixer`: `channelOfTrack`, `trackOfChannel`, `outputs`, `channelName`, `info`, `get`, `set`, `toText`, `fromText`, `toNormalized`, `fromNormalized` | [`cubays.exp.mixer` v1](MODS.md#cubaysexpmixer-v1-cubaysservice_mixerh-experimental) |
| tell beforehand whether a volume, pan, mute or solo can hold, and which linked channels move along (Cubays 1.3.0, experimental) | `cubays.exp.mixer`: `automation`, `soloState`, `linked` | [`cubays.exp.mixer` v1](MODS.md#cubaysexpmixer-v1-cubaysservice_mixerh-experimental) |
| read the level meters of a channel, and learn where in the song channels went over 0 dB (Cubays 1.3.0, experimental) | `cubays.exp.meters`: `read`, `watch`, `result`, `watched`, `channel`, `stop` | [`cubays.exp.meters` v1](MODS.md#cubaysexpmeters-v1-cubaysservice_metersh-experimental) |
| find an installed plug-in, see what is in a slot and what is lost with it, load, replace, remove or put back an insert or instrument (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `find`, `plugin`, `slotCount`, `slot`, `ready`, `load`, `remove` | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| read and set the sends and the output of a channel, with the destinations Cubase offers (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `sendCount`, `send`, `setSend`, `output`, `setOutput`, `destinations` | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| see the channel strip of a channel, find the modules that fit a place, bypass an insert, a module, the EQ or the Pre section (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `strip`, `stripModules`, `bypass`, `setBypass`; `slot`, `load`, `remove` with a `CU_CHAIN_STRIP_*` number | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| see and switch the side-chain of a plug-in, and what goes into it (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `sideChain`, `sideChainSources`, `setSideChain`; the send itself with `setSend` | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| see the modulators of a track, find what kinds there are, add, replace, remove, bypass or put back one (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `modulatorSlots`; `find` with `CU_CHAIN_MODULATOR`; `slot`, `load`, `remove`, `setBypass`, `setSideChain` with a `CU_CHAIN_MODULATOR_SLOT` number; its own values with `cubays.exp.plugins` | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| let a modulator move a plug-in parameter, the volume, the pan or a send level: list, connect with a depth, change, cut; read the setting of a value that is moved (Cubays 1.3.0, experimental) | `cubays.exp.modulation`: `outputCount`, `list`, `connect`, `set`, `cut`, `rootValue` | [`cubays.exp.modulation` v1](MODS.md#cubaysexpmodulation-v1-cubaysservice_modulationh-experimental) |
| see and set what the Quick Controls of any track or plug-in point to, by device id (Cubays 1.3.0, experimental) | `cubays.exp.quick_controls`: `list`, `point` | [`cubays.exp.quick_controls` v1](MODS.md#cubaysexpquick_controls-v1-cubaysservice_quick_controlsh-experimental) |
| hear which parameter of a plug-in the user moves by hand (Cubays 1.3.0, experimental) | `cubays.exp.quick_controls`: `learnStart`, `learnPoll`, `learnStop` | [`cubays.exp.quick_controls` v1](MODS.md#cubaysexpquick_controls-v1-cubaysservice_quick_controlsh-experimental) |
| see whether my insert, send or output change became a MixConsole History entry and is still the newest (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `mixHistory` | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| change the order of the inserts of a channel without loading anything anew (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `moveSlot`, `orderSlots` | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| read and set the MIDI output and channel of a MIDI or instrument track (Cubays 1.3.0, experimental) | `cubays.exp.chain`: `midiOut`, `midiPorts`, `setMidiOut` | [`cubays.exp.chain` v1](MODS.md#cubaysexpchain-v1-cubaysservice_chainh-experimental) |
| observe/gate MixConsole History parameter edits, commit idle, undo/redo/free, and build carrier entries (Cubays 1.2.0, experimental) | `cubays.exp.mixer_history`: `subscribe`, `unsubscribe`, `hostClockSec`, `trackerState`, `readGateValueNormalized`, `changeInfo`, `resetMergeWindow`, `listPendingKeys`, `listStagedKeys`, `probeKey`, `erasePendingKey`, `eraseStagedKey`, `flushStaged`, `pushValueCarrier`, `retitleChange` | [`cubays.exp.mixer_history` v1](MODS.md#cubaysexpmixer_history-v1-cubaysservice_mixer_historyh-experimental) |
| keep my own mixer change and the user's next move on the same value in two MixConsole History rows (Cubays 1.3.0, experimental) | `cubays.exp.mixer_history`: `keepApart` | [`cubays.exp.mixer_history` v1](MODS.md#cubaysexpmixer_history-v1-cubaysservice_mixer_historyh-experimental) |
| see what changed in the mixer since a moment: which value of which channel, from what to what (Cubays 1.3.0, experimental) | `cubays.exp.history`: `point`, `rows`, `mixChanges` | [`cubays.exp.history` v1](MODS.md#cubaysexphistory-v1-cubaysservice_historyh-experimental) |

## Project

| I want to ... | Function(s) | Details |
|---|---|---|
| get the folder of the active project | `projectDir` | [Active project directory](MODS.md#active-project-directory-projectdir) |
| get the path of the active project's file, or tell whether the project I read from is still the active one (Cubays 1.3.0, experimental) | `cubays.exp.project`: `activeFile`, `activation` | [`cubays.exp.project` v1](MODS.md#cubaysexpproject-v1-cubaysservice_projecth-experimental) |
| tell the open projects apart, also one that was never saved (Cubays 1.3.0, experimental) | `cubays.exp.project`: `key` | [`cubays.exp.project` v1](MODS.md#cubaysexpproject-v1-cubaysservice_projecth-experimental) |
| show the name of the active project, also of one that was never saved (Cubays 1.3.0, experimental) | `cubays.exp.project`: `name` | [`cubays.exp.project` v1](MODS.md#cubaysexpproject-v1-cubaysservice_projecth-experimental) |
| check before an edit that a preview still belongs to the active, unsaved-since project file (Cubays 1.3.0, experimental) | `cubays.exp.project`: `snapshot`, `matches` | [`cubays.exp.project` v1](MODS.md#cubaysexpproject-v1-cubaysservice_projecth-experimental) |
| keep small JSON data per project | `projectDataGet`, `projectDataSet`, `projectDataDelete` | [Per-project data](MODS.md#per-project-data-check-cu_host_has_fn) |
| put my own step on Cubase's Edit History (undo / redo) | `undoPush` | [Project Edit History](MODS.md#project-edit-history-check-cu_host_has_fn) |
| group Cubase commands and my steps into one History row | `undoGroupBegin`, `undoGroupEnd`, `undoGroupAbort` | [Project Edit History](MODS.md#project-edit-history-check-cu_host_has_fn) |
| know whether an undo or redo is running | `undoInProgress` | [Project Edit History](MODS.md#project-edit-history-check-cu_host_has_fn) |

## Editing

Tracks, MIDI parts and notes, audio events, the selection, and colours have experimental services. For the rest, use [Internals](#internals).

| I want to ... | Function(s) | Details |
|---|---|---|
| turn bar and beat, quarter notes and seconds into each other, with the time signature and tempo there; length of the project, playing, recording (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `projectInfo`, `posAtPpq`, `posAtBar`, `posAtSeconds` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| list every track with its folder and the number Cubase shows, hidden ones and those in closed folders too; which tracks an instrument stack plays (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `trackListAll` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| read many tracks, channels or plug-ins of a large project quickly (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `readTogether` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| read the MIDI parts of a track, the notes of a part, and which of them are selected (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `partList`, `partInfo`, `noteList`, `selectedParts` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| create, rename, move (also into a folder), colour and delete tracks, folders, FX, group and VCA tracks among them, create, copy, move, resize, rename, mute and delete MIDI parts, write, change and delete notes, all as one Edit History row or not at all (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `canEdit`, `begin`, `trackCreate`, `trackRename`, `trackMove`, `trackPlace`, `trackColor`, `trackDelete`, `partCreate`, `partCopy`, `partChange`, `partDelete`, `partKeep`, `partRestore`, `partLetGo`, `notesAdd`, `notesChange`, `notesDelete`, `commit`, `abort`, `lastError` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| read, write, replace in a bar range and delete the CC, pitch bend, aftertouch and program changes of a MIDI part (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `controllerList`, `controllersAdd`, `controllersReplace`, `controllersDelete` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| read, make, name, switch and delete the Track Versions of a track (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `versionList`, `versionCreate`, `versionSwitch`, `versionRename`, `versionDelete` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| find out whether a part or a track holds work of the user I would delete with it, how many shared copies a part has, and whether it is still as I left it (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `partContent`, `trackContent`, `partPrint`, `trackPrint` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| play, stop, locate, set the locators and the cycle, read where the project cursor is (Cubays 1.3.0, experimental) | `cubays.exp.song`: `transport`, `play`, `stop`, `locate`, `setLocators`, `setCycle` | [`cubays.exp.song` v1](MODS.md#cubaysexpsong-v1-cubaysservice_songh-experimental) |
| read or set the tempo and the time signature of the song (Cubays 1.3.0, experimental) | `cubays.exp.song`: `tempo`, `setTempo`, `setSignature` | [`cubays.exp.song` v1](MODS.md#cubaysexpsong-v1-cubaysservice_songh-experimental) |
| put an audio file onto a track, a new one or one that is there (Cubays 1.3.0, experimental) | `cubays.exp.song`: `importAudio` | [`cubays.exp.song` v1](MODS.md#cubaysexpsong-v1-cubaysservice_songh-experimental) |
| render bars, the mix or chosen tracks to a WAV file (Cubays 1.3.0, experimental) | `cubays.exp.song`: `render` | [`cubays.exp.song` v1](MODS.md#cubaysexpsong-v1-cubaysservice_songh-experimental) |
| export several channels at once, one WAV file for each, with a tail and with or without their effects (Cubays 1.3.0, experimental) | `cubays.exp.mixdown`: `start`, `why`, `state`, `cancel` | [`cubays.exp.mixdown` v1](MODS.md#cubaysexpmixdown-v1-cubaysservice_mixdownh-experimental) |
| take my own finished edit back while it is the newest one (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `rowState`, `rowUndo` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| see what is selected, select tracks, MIDI parts or notes for the user, and put his own selection back (Cubays 1.3.0, experimental) | `cubays.exp.view`: `selectedTracks`, `selectedParts`, `selectedNotes`, `keepSelection`, `putSelectionBack`, `selectTracks`, `selectTracksAsClicked`, `selectParts`, `selectNotes` | [`cubays.exp.view` v1](MODS.md#cubaysexpview-v1-cubaysservice_viewh-experimental) |
| find out which bars and tracks the user points at with the Range Selection tool, and which parts his Key Editor edits (Cubays 1.3.0, experimental) | `cubays.exp.view`: `selectedRange`, `editorRange`, `editorParts` | [`cubays.exp.view` v1](MODS.md#cubaysexpview-v1-cubaysservice_viewh-experimental) |
| show the user a track, a stretch of time or a part in its editor (Cubays 1.3.0, experimental) | `cubays.exp.view`: `visibleRange`, `showTrack`, `showRange`, `scrollTo`, `showEditor` | [`cubays.exp.view` v1](MODS.md#cubaysexpview-v1-cubaysservice_viewh-experimental) |
| read the Edit History of the project, or take several of my own edits back in one go, also with what the user did after them (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `rowList`, `rowsUndo`, `rowsUndoAll` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| read audio events: place, volume, fades, pitch, stretch, which are selected, the file and tempo of their clip; whether automation follows events (Cubays 1.3.0, experimental) | `cubays.exp.audio`: `eventList`, `eventInfo`, `selectedList`, `clipInfo`, `automationFollows` | [`cubays.exp.audio` v1](MODS.md#cubaysexpaudio-v1-cubaysservice_audioh-experimental) |
| cut, move, copy, trim, delete, bring back, fade, crossfade, transpose, stretch, mute and name audio events, in one Edit History row with tracks, notes and automation (Cubays 1.3.0, experimental) | `cubays.exp.audio`: `eventCut`, `eventsMove`, `eventCopy`, `eventToTrack`, `eventsDelete`, `eventChange`, `eventsCrossfade`, `eventStretch`, `eventKeep`, `eventRestore`, `eventLetGo` | [`cubays.exp.audio` v1](MODS.md#cubaysexpaudio-v1-cubaysservice_audioh-experimental) |
| read a Sampler Track: which file it plays, its length, pitch, start and end, loop, filter, and the volume envelope in seconds (Cubays 1.3.0, experimental) | `cubays.exp.sampler`: `soundInfo`, `controlInfo`, `controlChoice`, `envelopeInfo` | [`cubays.exp.sampler` v1](MODS.md#cubaysexpsampler-v1-cubaysservice_samplerh-experimental) |
| make a Sampler Track from a file, put another sound in, set its simple controls and its envelope, in one Edit History row with the track and its notes (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `trackCreate`; `cubays.exp.sampler`: `soundLoad`, `controlsSet`, `envelopeSet` | [`cubays.exp.sampler` v1](MODS.md#cubaysexpsampler-v1-cubaysservice_samplerh-experimental) |
| keep all that is set on a Sampler Track and put it back later (Cubays 1.3.0, experimental) | `cubays.exp.sampler`: `stateGet`, `stateSet` | [`cubays.exp.sampler` v1](MODS.md#cubaysexpsampler-v1-cubaysservice_samplerh-experimental) |
| read automation: the curves of a track, their points, the value at a position, Read and Write (Cubays 1.3.0, experimental) | `cubays.exp.automation`: `laneInfo`, `laneList`, `pointList`, `valueAt`, `normOfDb`, `dbOfNorm` | [`cubays.exp.automation` v1](MODS.md#cubaysexpautomation-v1-cubaysservice_automationh-experimental) |
| write automation of volume, pan, mute, sends and plug-in parameters into a range, in one Edit History row with tracks and notes; switch Read and Write (Cubays 1.3.0, experimental) | `cubays.exp.automation`: `pointsReplace`, `setSwitches` | [`cubays.exp.automation` v1](MODS.md#cubaysexpautomation-v1-cubaysservice_automationh-experimental) |
| read or write Note Expression: a swell, bend or vibrato on one note, its release part; find out which expressions an instrument has (Cubays 1.3.0, experimental) | `cubays.exp.expression`: `expressionList`, `noteInfo`, `curveList`, `curveGet`, `curveSet`, `curvesDelete`, `releaseSet` | [`cubays.exp.expression` v1](MODS.md#cubaysexpexpression-v1-cubaysservice_expressionh-experimental) |
| find out which articulations a track has, set staccato, legato and the like on notes or over bars (Cubays 1.3.0, experimental) | `cubays.exp.expression`: `articulationList`, `noteArticulations`, `articulationSet`, `articulationClear`, `directionList`, `directionSet`, `directionClear` | [`cubays.exp.expression` v1](MODS.md#cubaysexpexpression-v1-cubaysservice_expressionh-experimental) |
| list the expression maps of the project, load a map file, give a track a map, read its slots and key switches (Cubays 1.3.0, experimental) | `cubays.exp.expression`: `mapList`, `mapOfTrack`, `slotList`, `mapLoad`, `mapSet` | [`cubays.exp.expression` v1](MODS.md#cubaysexpexpression-v1-cubaysservice_expressionh-experimental) |
| see the pattern events of a track, and read the patterns of the Pattern Editor: lanes, steps with velocity, probability, repeats and ties, swing, direction (Cubays 1.3.0, experimental) | `cubays.exp.pattern`: `eventList`, `trackInfo`, `patternInfo`, `laneList`, `stepList`, `curveList` | [`cubays.exp.pattern` v1](MODS.md#cubaysexppattern-v1-cubaysservice_patternh-experimental) |
| find out why a track does not sound as its notes say, or play the same notes higher, softer or shorter on one track: the MIDI Modifiers, also those of the layers of an instrument stack (Cubays 1.3.0, experimental) | `cubays.exp.modifiers`: `get`, `set` | [`cubays.exp.modifiers` v1](MODS.md#cubaysexpmodifiers-v1-cubaysservice_modifiersh-experimental) |
| have one MIDI part play on several tracks, so that a note corrected in one is corrected in all (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `partCopyShared` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental) |
| see what changed in the project since a moment, and which part, track or note a row of the Edit History was about (Cubays 1.3.0, experimental) | `cubays.exp.history`: `point`, `rows`, `editItems`, `description` | [`cubays.exp.history` v1](MODS.md#cubaysexphistory-v1-cubaysservice_historyh-experimental) |
| read or write tempo changes, ramps and time signatures anywhere in the song, in one Edit History row with tracks and notes (Cubays 1.3.0, experimental) | `cubays.exp.global`: `tempoInfo`, `tempoList`, `tempoReplace`, `setTempoTrack`, `signatureList`, `signatureSet`, `signatureRemove` | [`cubays.exp.global` v1](MODS.md#cubaysexpglobal-v1-cubaysservice_globalh-experimental) |
| read or write the chords of the Chord track, find out which tracks follow it (Cubays 1.3.0, experimental) | `cubays.exp.global`: `chordInfo`, `chordList`, `chordsReplace`, `chordParse`, `follows` | [`cubays.exp.global` v1](MODS.md#cubaysexpglobal-v1-cubaysservice_globalh-experimental) |
| read, add, change and delete markers and cycle markers, their names, the selected one (Cubays 1.3.0, experimental) | `cubays.exp.global`: `markerList`, `markerAdd`, `markerChange`, `markerDelete` | [`cubays.exp.global` v1](MODS.md#cubaysexpglobal-v1-cubaysservice_globalh-experimental) |
| read and write the sections of the Arranger track, read its chains, find "the second chorus", switch the arranger mode (Cubays 1.3.0, experimental) | `cubays.exp.global`: `sectionList`, `sectionAdd`, `sectionChange`, `sectionDelete`, `chainList`, `chainSteps`, `arrangerMode`, `setArrangerMode` | [`cubays.exp.global` v1](MODS.md#cubaysexpglobal-v1-cubaysservice_globalh-experimental) |
| put empty bars into the song, take bars out, copy bars to another place, over all tracks or some, with automation, tempo, time signatures, markers, chords and sections (Cubays 1.3.0, experimental) | `cubays.exp.time`: `timeInsert`, `timeRemove`, `timeCopy` | [`cubays.exp.time` v1](MODS.md#cubaysexptime-v1-cubaysservice_timeh-experimental) |
| let an audio clip follow the tempo or not (Musical Mode, Follow Tempo), set its tempo, time signature or length in bars, list the events that show it (Cubays 1.3.0, experimental) | `cubays.exp.audio`: `clipInfo`, `clipEvents`, `clipChange` | [`cubays.exp.audio` v1](MODS.md#cubaysexpaudio-v1-cubaysservice_audioh-experimental) |
| read and draw the volume curve inside an audio event, read and set the shape of its fades (Cubays 1.3.0, experimental) | `cubays.exp.audio`: `volumeCurve`, `volumeCurveSet`, `fadeShape`, `fadeShapeSet` | [`cubays.exp.audio` v1](MODS.md#cubaysexpaudio-v1-cubaysservice_audioh-experimental) |
| process the sound of an audio event for good but undoable: reverse, normalize, gain, fades, envelope, phase, silence, DC, resample, time stretch, pitch shift (Direct Offline Processing); read an event's list, take one out (Cubays 1.3.0, experimental) | `cubays.exp.audio`: `processList`, `processShape`, `processAlgorithm`, `processRun`, `processDrop`, `processState` | [`cubays.exp.audio` v1](MODS.md#cubaysexpaudio-v1-cubaysservice_audioh-experimental) |
| cut a MIDI part or an audio event in two, glue several to one, repeat one n times, as shared copies or not (Cubays 1.3.0, experimental) | `cubays.exp.arrange`: `partCut`, `partsGlue`, `partRepeat`; `cubays.exp.audio`: `eventCut`, `eventsGlue`, `eventRepeat` | [`cubays.exp.arrange` v1](MODS.md#cubaysexparrange-v1-cubaysservice_arrangeh-experimental), [`cubays.exp.audio` v1](MODS.md#cubaysexpaudio-v1-cubaysservice_audioh-experimental) |
| read/append/replace/delete project palette slots, read/set track colours, run standalone track live preview, or embed Cubase's native HSV picker (experimental) | `cubays.exp.color`: `paletteInfo`, `paletteGet`, `paletteFind`, `paletteAppend`, `paletteReplace`, `paletteDelete`, `trackColorGet`, `tracksColorSet`, `trackPreviewBegin`, `previewSet`, `previewFlush`, `previewEnd`, `pickerCreate`, `pickerCreateView`, `pickerFromSite`, `pickerRead`, `pickerWrite`, `pickerRelease` | [`cubays.exp.color` v1](MODS.md#cubaysexpcolor-v1-cubaysservice_colorh) |
| attach to Cubase colour popups (Colorize, track, event, Add Track), watch swatch/Default changes, hit-test cells, or run popup-scoped live preview and atomic slot delete (experimental) | `cubays.exp.color_popup`: `attach`, `detach`, `info`, `readTargetColor`, `selectColorAt`, `paletteGet`, `paletteFind`, `paletteAppend`, `applySlot`, `deleteSlot`, `raiseMaxOnOpen`, `watch`, `unwatch`, `hitTest`, `previewPreflight`, `previewBegin`, `previewSet`, `previewFlush`, `previewEnd`, `previewCheck` | [`cubays.exp.color_popup` v1](MODS.md#cubaysexpcolor_popup-v1-cubaysservice_color_popuph) |

## Commands

| I want to ... | Function(s) | Details |
|---|---|---|
| run my code when the user presses a key command I declared | `commandSetHandler` | [Key commands](MODS.md#key-commands) |
| list Cubase's own commands and the user's macros with their keys, ask whether Cubase would take one now and which window it goes to, and run one (Cubays 1.3.0, experimental) | `cubays.exp.commands`: `list`, `macroSteps`, `canRun`, `run`, `runState`, `runRows`, `frontWindow` | [`cubays.exp.commands` v1](MODS.md#cubaysexpcommands-v1-cubaysservice_commandsh-experimental) |

## Services

Each service row is listed under the category it serves; services are layer 2. Rows of `cubays.internals` are under
[Internals](#internals).

| I want to ... | Function(s) | Details |
|---|---|---|
| get a core service table (`cubays.<category>`, Cubays 1.0.0) and guard its functions | `service`, `cuGet<Category>Api` (such as `cuGetColorApi`), `CU_SVC_HAS_FN` | [Services (service tables)](MODS.md#services-service-tables) |

## Internals

| I want to ... | Function(s) | Details |
|---|---|---|
| get the address of a mapped Cubase symbol | `resolve` | [Internals](MODS.md#internals-layer-3) |
| get a class's virtual-function table by its RTTI name | `vtable` | [Internals](MODS.md#internals-layer-3) |
| find code by a unique byte pattern | `findPattern` | [Internals](MODS.md#internals-layer-3) |
| hook a function by address or by symbol name | `hook`, `hookSymbol` | [Internals](MODS.md#internals-layer-3) |
| make the hooks my `CubaysModMain` installed active before it goes on (Cubays 1.3.0) | `cubays.internals`: `enableHooks` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| change a few bytes of Cubase's code, with verification, and undo it | `patchCode`, `patchSymbol`, `unpatchCode`, `repatchCodeBatch` | [Verified code patching](MODS.md#verified-code-patching-check-cu_host_has_fn) |
| know whether Cubase's offsets and vtable slots from the symbol map may be used, and why not | `cubays.internals`: `symbolsTrusted`, `trustNote` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| check that an address is code of Cubase itself | `cubays.internals`: `isCodeAddr` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| check how many entries of a Cubase vtable are Cubase code, or get a virtual function of an object after checking its slot | `cubays.internals`: `vtableSlotCount`, `vtableSlot` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| copy memory without crashing when it is unreadable | `cubays.internals`: `safeCopy` | [`cubays.internals` v1](MODS.md#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread) |
| call a virtual function by slot, test a class, read memory or a `Steinberg::FString` without crashing (SDK header, no core function) | `cubays/internals.hpp`: `vcall`, `isTypeOf`, `isExactClass`, `isReadable`, `isExecutable`, `safeRead`, `safeVtable`, `checkVtableSlot`, `requireVtableSlot`, `readFString`, `fstringUtf8` | [Header-only helpers](MODS.md#header-only-helpers-cubaysinternalshpp) |
| use Cubase internals the core does not offer yet: the format, the folder and what is forbidden (rules, no function) | `src/cubase/` adapter and touchpoint table | [Rules for a mod's own internals](MODS.md#rules-for-a-mods-own-internals) |
| start a new mod: split, probe, moving touchpoints into core and service graduation (rules, no function) | `src/cubase/`, `cubays.exp.*` | [Starting a new mod](MODS.md#starting-a-new-mod) |
| (not for mods) the loader's own UI module hook | `loaderApi` | [Internals](MODS.md#internals-layer-3) |
