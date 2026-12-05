# Writing Cubays mods

A mod is a folder in `%APPDATA%\Cubays\mods\<id>\`. The folder name must equal `id` in
`mod.json`. A release is a zip with that one top folder (same rule as Patchbay), installable
from Settings > Mods ("Install .zip"; the Lower Zone **Mods** tab has the same button) or by unpacking it into `mods\`.

```
my-mod/
  mod.json
  README.md
  my-mod.dll          optional native part
  skin/*.xml          optional skin templates
```

## mod.json

```json
{
  "id": "my-mod",
  "name": "My Mod",
  "version": "1.0.0",
  "author": "you",
  "description": {
    "en": "One line in English (source language)",
    "zh": "可选的中文翻译"
  },
  "cubase": ["16.0.5"],
  "dll": "my-mod.dll",
  "skin": ["skin/my-mod.xml"],
  "settings": [
    {
      "key": "maxPatternSteps",
      "type": "int",
      "label": { "en": "Maximum pattern steps", "zh": "最大 Pattern 步数" },
      "hint": "Upper limit for pattern steps (128 to 16384).",
      "min": 128,
      "max": 16384,
      "default": 2048
    },
    {
      "key": "followEventLength",
      "type": "bool",
      "label": { "en": "Pattern follows event length", "zh": "Pattern 跟随事件长度" },
      "default": true
    }
  ]
}
```

| key | meaning |
|---|---|
| `description` | one line: a plain string (English) or `{ "en": "...", "zh": "..." }`; a missing `zh` shows `en`. Settings > Mods shows the text for Cubase's UI language. |
| `cubase` | Cubase versions the mod was tested on. `16.0.5` matches Cubase 16.0.5 (file version `16.0.5.<build>`) and nothing else; `16.0.5.174` pins one build. Empty = any. A mismatch keeps the mod off and Settings > Mods says why. |
| `dll` | native part. The loader runs a **shadow copy** of it (`%LOCALAPPDATA%\Cubays\shadow`), with the mod folder on the DLL search path for its own dependencies. Use `H->modDir` to find your files, never the DLL's own path. |
| `skin` | XML files merged into Cubase's live skin before mods start. Use unique template names (prefix with your id); existing templates are not replaced. |
| `hotReload` | default `true`. `false` = file changes are picked up only at the next Cubase start; Cubase shows a "Restart needed" notice when they change. |
| `keepHooksOnExit` | default `false`. `true` = keep this mod's inline hooks enabled after `CubaysModExit` during Cubase shutdown (opt-in only for layer-3 mods whose detours must keep protecting modified Cubase data structures until OS process exit; detours must stay log-free and avoid retired host services after `CubaysModExit`). At exit the core may rewrite a kept hook's registered `original` variable, so a kept detour must always call down through that same variable, never a copy. |
| `settings` | options the user can change in Settings > Mods (see *Settings page*). Optional. |
| `commands` | key commands for Cubase's Key Commands dialog (see *Key commands*). Optional. |
| `zones` | optional array of supported zones (`"lower"`, `"right"`, `"left"`, `"channel"`, e.g. `["lower", "right"]`). Lets Settings > Mods display the **Location** selector even while the mod is disabled. Runtime calls to `zoneTabRegisterIn` also declare supported zones. |
| `defaultZone` | optional `"lower"` (default), `"right"`, `"left"` or `"channel"`: initial zone when a multi-zone mod has no saved user choice in `mods.json`. |

The id `cubays` is reserved. Enable/disable state and per-mod zone placement live in
`%APPDATA%\Cubays\mods.json` (`{"disabled": ["id"], "zones": {"id": "right"}}`), written by
Settings > Mods (and the Lower Zone Mods tab). Toggling a mod or switching its Location there applies live without
restarting Cubase.

## Settings page

A mod declares its options in `mod.json`; they appear, in this order, inside the mod's expanded row in
Settings > Mods, drawn with Cubase's own controls:

```json
"settings": [
  { "key": "mode", "type": "choice", "label": { "en": "Mode", "zh": "模式" },
    "hint": { "en": "Shown as a tooltip", "zh": "显示为提示" }, "default": "a",
    "options": [ { "value": "a", "label": { "en": "A", "zh": "甲" } },
                 { "value": "b", "label": { "en": "B", "zh": "乙" } } ] },
  { "key": "ghost", "type": "bool", "label": { "en": "Ghost preview", "zh": "虚影" }, "default": true },
  { "key": "threshold", "type": "int", "label": { "en": "Threshold (px)", "zh": "阈值（像素）" },
    "default": 4, "min": 0, "max": 16 },
  { "key": "startCommand", "type": "text", "label": { "en": "Start command", "zh": "启动命令" },
    "default": "claude", "maxLength": 260 }
]
```

| `type` | control | stored text (`settingGet`) |
|---|---|---|
| `bool` | switch | `"true"` / `"false"` |
| `choice` | radio buttons, one per entry of `options` | the chosen option's `value` |
| `int` | number box, `min`..`max` | the integer, e.g. `"4"` |
| `text` | text field (Cubase's `text-entry`), showing what `settingGet` returns (the default while nothing is stored) | the text, e.g. `"claude"` |

`label` (and the optional `hint`, shown as the tooltip) take `en` and `zh`; a missing `zh` shows the
English text. An `int` may also carry `units` (same form, at most 64 bytes), the suffix of its number
box (`"ms"`, `{"en": "steps", "zh": "步"}`). `default` is what the page shows while nothing is stored (a
choice falls back to its first option; an `int` defaults to `min`, clamped to `min`..`max`). Stored text is
read leniently: whitespace is ignored and case does not matter (`" True "`, `"TEMPLATE"`), an `int` is its
leading digits (`"4px"` is 4) clamped to `min`..`max`; text that matches nothing shows the default. Read
your values the same way; the page itself always writes the exact forms in the table. The core never
interprets keys: values go to the mod's `settings\<id>.json`, the same file and keys `settingGet` /
`settingSet` use. An entry with an unknown `type`, no `key`, a `choice` without usable `options`, an `int`
without `min`/`max` or with `min > max` is skipped and logged; the others still show (at most 64 entries
per mod; texts are cut to 256 bytes, hints to 2048).

A `text` setting is one line of free text, at most `maxLength` bytes of UTF-8 (optional, 1..1024, default
256). The page stores what the user types without control characters (below U+0020, U+007F, U+0080..U+009F,
and the line / paragraph separators U+2028 / U+2029) and surrounding blanks, cut to `maxLength`; text equal to
the declared `default` is stored as `""`, so the setting follows a later change of the default (`settingSet`
stores the same way). The field commits on Enter or when it loses focus, and Esc drops the edit; after a commit
it shows what `settingGet` returns (a cleared field shows the default again, cleaned text replaces what was
typed), so it is never left empty. `settingGet` returns what the mod should use:
the stored text, else the declared `default` (`""` when none) when nothing is stored, the stored text is empty,
or it is bad (control characters, broken UTF-8, longer than `maxLength`, e.g. after a hand edit; logged once).
So clearing the field means "use the default", and a `text` key never reads `-1`. A `default` or `maxLength`
that cannot be used is replaced (cleaned default / 256) and logged; the entry still shows. A core older than
0.4.0 does not know `text`: it skips the entry (logged as an unknown type) and `settingGet` returns the raw
stored text or `-1`, so pass your own default then.

A change on the page is written at once (the file is replaced in one step; one that cannot be read as a
JSON object is left untouched, never overwritten). `settingGet` reads the file on every call, so read the
value when you use it (per operation, not once in `CubaysModMain`) and the change takes effect without a
Cubase restart or a reload. Do not cache it across operations; keep a copy only for the duration of one
(hot paths such as mouse-move handlers read once per gesture). A mod that cannot poll can subscribe
instead:

```cpp
int32_t steps = H->settingGetInt(H, "maxPatternSteps", 2048);   // fallback only if undeclared and unsaved
int follow    = H->settingGetBool(H, "followEventLength", 1);

static void onSettingChanged(void* user, const char* key)       // Cubase's UI thread
{
    if (!strcmp(key, "maxPatternSteps")) { int32_t v = H->settingGetInt(H, key, 2048); /* react */ }
}
int tok = H->settingSubscribe(H, onSettingChanged, nullptr);    // check CU_HOST_HAS_FN first
```

- `settingGetInt` / `settingGetBool` return the stored value (an `int` clamped to `min`..`max`), else the
  declared `default`, else `fallback` for a key that is not declared.
- `settingSetInt` / `settingSetBool` store the value (clamped for a declared `int`), return 0 or -1, and
  bring an open Settings > Mods page up to date. A plain `settingSet` of a declared key is normalized the same way
  (a `text` value is cleaned as the page cleans it).
- `settingGet` of a declared `text` key returns the value to use (see above), never `-1`; of any other key the
  stored text, or `-1` when nothing is stored.
- `settingSubscribe` is called, on Cubase's UI thread, when the user changes a declared setting on the page
  (not for the mod's own `settingSet*`; for a `text` setting, only when the value `settingGet` returns changes). Returns a token (0 = failed); `settingUnsubscribe(token)` removes
  it, and it is removed when the mod unloads.

## Hot reload

The loader watches `mods\` about once a second and reacts to `mod.json`, the DLL and the skin files
named in `mod.json` (other files in the folder are ignored):

- new folder: the mod loads; removed folder: it unloads; changed files: it reloads once the files
  have stopped changing for ~0.7 s (so a build that writes in bursts reloads once).
- unload order: event subscriptions are dropped, `CubaysModExit` runs, open top-bar popups,
  embedded plug-in GUIs, and any remaining `CuChildView` / `CuFloatWindow` handles owned by the
  mod are closed and destroyed, open parameter edits are closed, every canvas of your tabs gets
  `destroyed` and then shows a placeholder (followed by a second child-view / floating-window
  cleanup pass), work you queued with `postToUi` that has not run yet is discarded, then the DLL
  is freed.
- load: `CubaysModMain` runs again. Registering the same tab id re-attaches the open views (they
  get `created` + `resized`). Template-mode tabs (`templateName`) must be reopened after a reload.
- `CubaysModExit` must stop everything that would run your code later: worker threads, Win32
  timers, hooks you placed in other DLLs, windows you created.
- a library that may still call you after `CubaysModExit` (WebView2's completion handlers and
  late releases, for example) needs your DLL to stay mapped: pin it (`GetModuleHandleExW` with
  `GET_MODULE_HANDLE_EX_FLAG_PIN`) before the first such call. The loader's `FreeLibrary` then
  leaves it mapped, and as each reload loads a fresh shadow copy, every reload adds one more copy
  in memory until Cubase restarts.
- mods that installed hooks or code patches (layer 3) reload only at the next Cubase start; Settings > Mods says so.
- when files change (or the folder goes) for a mod that cannot reload (`"hotReload": false`, hooks or code patches), a small
  **Restart needed** popup appears in the project window's lower right, once per mod and session, and the
  mod's row in Settings > Mods says the same. It takes no focus and blocks nothing. A mod that reloads
  shows nothing.
- nothing is unloaded while one of your callbacks is on the stack (for example while a dialog you
  opened is showing); the reload waits.

## Native entry points

```cpp
#include <cubays/cubays.h>

static const CuHost* H;

extern "C" CU_EXPORT int CubaysModMain(const CuHost* host)
{
    if (!host || host->apiVersion < 1 || !CU_HOST_HAS_FN(host, log)) return 1;
    // Check optional post-1.0 functions with CU_HOST_HAS_FN(host, <field>) instead of
    // comparing host->structSize < sizeof(CuHost) (CuHost reserves trailing zeroed slots
    // so older loaders accept newer headers).
    H = host;
    H->log(H, CU_LOG_INFO, "hello from %s on Cubase %s", H->modId, H->hostVersion);
    return 0;   // non-zero = failed; shown in Settings > Mods
}

extern "C" CU_EXPORT void CubaysModExit(void) {}
```

`host->apiVersion` is `CUBAYS_API_VERSION` (3): the CuHost layout generation. Fields that fill a slot inside the
table's size do not change it; they sit past the 1.0 ones and are found with `CU_HOST_HAS_FN`, which reads
`host->structSize`. The number is bumped when the table's layout changes so that an older mod would call the wrong
function, and when the table grows past its size: 2 is the merged layout (the zone, child-view, floating-window and
Quick Controls functions from byte 976 on, size 1232; the a-combo and zones-core builds that put other functions there
are generation 1), 3 adds the track Inspector section functions from byte 1232 on and 32 reserved slots after them
(Cubays 0.6.0, size 1520): later 0.6.x functions take those slots, so they are NULL on an older 0.6.x core
(`CU_HOST_HAS_FN`) and the generation stays 3 until they are used up.

Every C++ mod built with this header exports `CubaysModApi` (the number it was built against, nothing to write in
the mod). The loader reads it before `CubaysModMain`: a number above the loader's is refused (Settings > Mods shows
why). The rule for every generation G below the loader's (none exported = 1): the mod gets a host table with
`apiVersion` G whose `structSize` is what generation G and the loader's agree on (`CU_HOST_COMMON_SIZE_GEN(G)`: 976 for
generation 1, the merged layout's start; 1232 for generation 2) and every byte from there on zeroed, so a function pointer that is not
valid for it reads as NULL even for a mod that tests the pointer itself instead of `CU_HOST_HAS_FN`. It falls back
or declines. `CU_HOST_HAS` / `CU_HOST_HAS_FN` also compare `apiVersion` with the generation that introduced the field
(`CU_HOST_FIELD_GEN`), so a new mod on an older loader finds a newer function missing. A change that moves or
reuses a slot, or grows the table, bumps `CUBAYS_API_VERSION` and, in the same commit, extends `CU_HOST_COMMON_SIZE_GEN` and
`CU_HOST_FIELD_GEN` in `cubays.h` with a row for the new generation (`makeHostTable` applies them, nothing there changes).

Build with MSVC x64, `/MD`, release STL (`_ITERATOR_DEBUG_LEVEL=0`), and `NOMINMAX` if you include
`<windows.h>`. `CubaysModMain` runs on the UI thread right after Cubase started its services: the skin
is loaded, no project window exists yet.

Functions that act on behalf of the mod (`log`, `settingGet/Set`, `zoneTabRegister`, `hook`,
`hookSymbol`) take the mod's own `CuHost*` as their first argument; that is how the loader knows which
mod is calling (settings file, log tag, tab owner).

## Layer 2 — services

### Zone tabs (Lower, Right and Left Zone) with a canvas

```cpp
static void paint(void*, CuCanvas c)
{
    CuRect b = H->canvasBounds(c);
    int z = CU_HOST_HAS_FN(H, canvasZone) ? H->canvasZone(c) : CU_ZONE_LOWER;
    H->drawFillRect(c, { 8, 8, b.w - 16, 40 }, H->styleColor(CU_COL_PANEL), 4);
    H->drawIcon(c, { 12, 8, 24, 40 }, H->iconGlyph("pluginIcon"), H->styleColor(CU_COL_ACCENT), 14);
    H->drawText(c, { 40, 8, b.w - 56, 40 }, z == CU_ZONE_RIGHT ? "Right" : "Lower",
                CU_FONT_LABEL, H->styleColor(CU_COL_TEXT), CU_ALIGN_LEFT);
}
static CuCanvasClass cls{ nullptr, paint };   // other callbacks optional

CuZoneTabDesc d{};
d.id = "MyModTabID";
d.title = L"My Tab";
// Lower / Left Zone ignore d.icon (like Cubase's own); Right Zone uses d.icon (defaults to "pluginIcon" if NULL).
d.icon = "pluginIcon";
d.priority = 1070;
d.canvas = &cls;
if (CU_HOST_HAS_FN(H, zoneTabRegisterIn))
    H->zoneTabRegisterIn(H, CU_ZONE_LOWER | CU_ZONE_RIGHT, &d);
else
    H->zoneTabRegister(H, &d);
```

- **Multi-zone registration (`CuZone`):** `CU_ZONE_LOWER` (`1u << 0`), `CU_ZONE_RIGHT` (`1u << 1`), `CU_ZONE_LEFT` (`1u << 2`, the Left Zone's Inspector column, beside Inspector / Visibility) and `CU_ZONE_CHANNEL` (`1u << 3`, the Left Zone's narrow Channel column left of the Inspector; Cubays 0.6.0+, an older core puts a tab asked only for these into the Lower Zone). Pass a bitmask to `zoneTabRegisterIn(H, zones, &desc)` (guard with `CU_HOST_HAS_FN(H, zoneTabRegisterIn)`). A mod may call `zoneTabRegisterIn` once with `CU_ZONE_LOWER | CU_ZONE_RIGHT`, or call it separately per zone with different descriptors (e.g. a narrow Right Zone layout vs. a wide Lower Zone layout). `zoneTabUnregisterIn(id, zones)` removes the specified zone bits and drops the tab once none remain. Old `zoneTabRegister` / `zoneTabUnregister` continue to work unchanged (Lower Zone only).
- **Channel column availability:** Cubase's public zone registry does not take the Channel column; the core opens it with a hook that exists only for Cubase builds in its symbol map. On any other build `CU_ZONE_CHANNEL` is left out of a registration, and `zoneTabRegisterIn` returns `-6` and registers nothing when it was the only zone asked for. Always give a Channel-column tab another zone too, or handle `-6`. A tab id that a track Inspector section has (or `inspectoraudio`) returns `-7`: see *Track Inspector sections*.
- **On-demand host tabs:** When no mod is placed in the Right Zone, the Left Zone or the Channel column, that place stays completely stock (no Cubays tab). As soon as any mod is assigned there, Cubays registers a `"Cubays"` host tab there (Right Zone: icon `"pluginIcon"`; all three: priority `1500`, after Cubase's own tabs - in the Left Zone that is right of the sync selector `=`, the only place Cubase gives a registered tab there besides left of Inspector) and removes it again when empty.
- **Per-mod Location choice:** Any mod supporting more than one zone automatically gets a **Location** selector under its row in **Settings > Mods**, listing only the zones it declared (`Lower Zone` / `Right Zone` / `Left Zone` / `Channel`, in that order; the Channel column only where this Cubase build has it). Single-zone mods show no selector. Switching Location moves the mod's tab live and persists in `%APPDATA%\Cubays\mods.json`. A Cubays before 0.6.0 does not know `Left Zone` / `Channel`: it shows such a mod in a zone it has, and drops `left` / `channel` from `mods.json` (and `leftZone` / `channelZone` from `tabs.json`) when it saves them.
- **Right Zone sizing:** Right Zone's usable canvas width in Cubase 16 starts at ~225 DIPs (icon-only tab bar up to ~320 DIPs, full text from ~330 DIPs; typical expanded width ~385 DIPs). Design Right Zone layouts to stay usable at 225 DIPs and adapt cleanly via `canvasBounds(c)` and `canvasZone(c)`.
- **Left Zone sizing:** the Inspector column is 178-395 DIPs wide (Cubase's default 183) and the Channel column 80-160 DIPs; both are full height (about 590 DIPs of canvas below the strip on a 1080-line screen at 125 %). Lay out at 178 / 80 DIPs. Cubase's Left Zone tab strips have no icon-only mode: at narrow widths it shortens the labels, its own and the `Cubays` tab's (e.g. `Cu...`), until the user widens the column.
- **Left Zone focus and keys:** both Left Zone columns are `no-default-focus` zones: clicking them never moves Cubase's white zone frame there (same for Cubase's own Inspector). Keys reach a canvas's `key` callback, and returning 1 keeps them from Cubase's key commands, while Cubase hands them to the tab's view (its own window has the focus). Every zone, as in Cubase's own panels: a click in a panel does not stop keys bound to Cubase key commands from reaching Cubase (Space starts the transport); only a text field being edited takes them. Once the canvas's own window has the Win32 focus (after a click in it), Cubase runs a bound key's command before the canvas sees the press. A mod that needs typing uses a native text field (a `"text"` setting on Settings > Mods, Cubase's own field) or a native child view with an `Edit` control (`CuChildView`, or a floating window: see *Keys* under the floating window), not raw keys on the canvas.

Every project window that shows the tab gets its own canvas from the same class. Keep per-window
state with `canvasSetData(c, ptr)` in `created` and free it in `destroyed`.

A canvas tab appears in that zone's **Cubays** host tab, as one entry of its sub-tab strip, so a
dozen mods never crowd Cubase's own tab bar. The user orders, hides and pops tabs out there
(drag a tab, or right-click the strip for Set up Tabs / 设置标签); a popped-out tab becomes a
real Cubase zone tab. The mod's code is the same either way. Template tabs (`templateName`) are
always real Cubase tabs. The canvas is a child surface hosted like a plugin view. Draw with the style API so mods look like Cubase:

- `styleColor(role)`: palette roles. **Colours follow Settings > Appearance**: the core reads
  Cubase's live scene colour, mode and contrast and computes each role the way Cubase computes its
  own surfaces, then repaints every canvas when the user changes the scheme. So read roles in
  `paint` every time; never cache a colour across paints. Accent, bypass, warning, modulation and
  knob value come from Cubase's skin (`sequencer.active`, `sequencer.bypass`, ...). When the scene
  cannot be read, the values measured in Cubase 16's default dark theme are used (listed below).
  Users can override any role in `%APPDATA%\Cubays\style.json` (it wins over the live value):
  `{ "colors": { "panel": "#1B1C1D" }, "fontScale": 1.1 }`

  | Role (`CU_COL_`) | style.json | Use | Default |
  |---|---|---|---|
  | `BACKGROUND` | `background` | zone, page, cells inside a card | 38,40,41 |
  | `PANEL` | `panel` | card fill | 27,28,29 |
  | `PANEL_HEADER` | `panelHeader` | name banner fill (only) | 19,20,20 |
  | `PANEL_BORDER` | `panelBorder` | card frame, 2 px | 25,26,27 |
  | `ROW_HOVER` | `rowHover` | hover on the zone, flat button | 48,50,51 |
  | `FIELD` | `field` | sunken field / popup body on the zone | 29,30,31 |
  | `TEXT` | `text` | field, banner and menu text | 210 |
  | `TEXT_DIM` | `textDim` | dimmed glyph, secondary text, disabled menu item | 125,126,127 |
  | `TEXT_DISABLED` | `textDisabled` | disabled readout, placeholder | 101,103,103 |
  | `ACCENT` | `accent` | value fills and states (`sequencer.active`), never decoration | skin |
  | `BYPASS` / `WARNING` | `bypass` / `warning` | bypass on / write-lock, unbound (skin) | skin |
  | `KNOB_TRACK` | `knobTrack` | knob value-track arc | 61,62,63 |
  | `KNOB_VALUE` | `knobValue` | parameter value arc (= accent) | skin |
  | `MODULATION` | `modulation` | modulator ring (skin) | skin |
  | `SCROLLBAR` | `scrollbar` | overlay scrollbar thumb at opacity 1 (fade to 0.3 when idle) | 244 |
  | `BUTTON` | `button` | raised fill on a card | 61,62,63 |
  | `BUTTON_BORDER` | `buttonBorder` | control outline on a card | 83,84,85 |
  | `DIVIDER` | `divider` | toolbar divider, control outline on the zone, popup frame | 92,93,94 |
  | `BUTTON_ZONE` | `buttonZone` | raised fill on the zone (toolbar) | 70,72,73 |
  | `FIELD_DEEP` | `fieldDeep` | sunken popup / value box on a card | 20,21,22 |
  | `BANNER_EDGE` | `bannerEdge` | 1 px edge of the name banner | 16,17,17 |
  | `SELECTION` | `selection` | selected row / item / tab fill (Cubase selects in grey) | 103,104,105 |
  | `SELECTION_BORDER` | `selectionBorder` | outline of a selection block | 125,126,127 |
  | `POPUP_BORDER` | `popupBorder` | palette popup border, section header | 59,61,62 |
  | `GLYPH` | `glyph` | icon glyphs on a raised button | 216,216,217 |
  | `SCROLLBAR_TRACK` | `scrollbarTrack` | overlay scrollbar track at opacity 1 (fades like the thumb) | 92,93,94 |
  | `SCROLLBAR_THUMB_HI` | `scrollbarThumbHi` | project-style / popup list scrollbar thumb | 244 |
  | `KNOB_PLATE` | `knobPlate` | knob backing plate | 23,24,25 |
  | `KNOB_FACE` | `knobFace` | knob face inside the ring (not scene-bound) | 55,72,73 |

  Roles from `BUTTON` on were added later: an older core returns `0xFFFF00FF` for them, so fall
  back to another role then (`c == 0xFFFF00FF ? H->styleColor(CU_COL_FIELD) : c`).

  Controls are overlays on whatever is behind them, as in Cubase: a raised button is the surface
  + 15 % white, its outline + 25 %, a sunken popup + 25 % black, text + 80 % white. For a surface
  no role covers, derive it with `cuOverlay(surface, CU_WHITE, .15f)` (`cubays.h`, 8-bit alpha like
  Cubase). In light mode the scene swaps white and black; the roles do that for you, a literal
  `CU_WHITE` does not.
- `skinColor("name", fallback)`: any `<color name=...>` in Cubase's skin.
- fonts: the skin's own faces (`label`, `smalllabel`, `data`, `largelabel`, in the variant Cubase
  picks for its own UI language: Chinese, Japanese, Korean or other; the Windows UI language counts
  only while no language was set in Cubase), `CU_FONT_BANNER` (Segoe UI
  13 bold, name banners; an older core draws it as `CU_FONT_LABEL`) and the
  **Steinberg Icons** font Cubase uses for every toolbar glyph. `iconGlyph("onOffIcon")` resolves
  the same names the skin uses (`bypassIcon`, `searchIcon`, `openEditorIcon`, `insertsIcon`, ...;
  1 100+ names from Cubase's `icons.xml`).

Callbacks: `paint`, `resized`, `mouse` (MOVE carries the held buttons; `CU_MOUSE_CAPTURE_LOST`
means a drag was interrupted), `key` (Windows VK codes + UTF-32 text; return 1 to consume: the
core does not hand that key on as a Cubase key command. Keys bound to Cubase key commands still go to
Cubase as in Cubase's own panels, so `key` is not for typing text: see *Left Zone focus and keys* above),
`focus`, `timer` (~30 Hz while the tab is shown), `created`,
`detached`, `destroyed`.

**Callback & event-delivery contract:**
- **Deferred (never re-entrant):** `CU_EVENT_PROJECT_CHANGED`, `CU_EVENT_ACTIVE_TRACK_CHANGED`,
  `CU_EVENT_INSERTS_CHANGED`, `CU_EVENT_INSERT_TOPBAR_CHANGED`, and `postToUi` tasks never run
  synchronously inside a host call (`activeTrack`, `paramGet`, `setInsertActive`, `embedOpen`,
  `insertTopbarState`, ...) or while any mod callback (`paint`, `mouse`, `key`, `timer`, `onEvent`,
  `onEmbed`, `onVisibility`, ...) is on the stack. Pending model changes coalesce and fire on the UI
  thread immediately after the outermost mod callback unwinds.
- **Model calls** follow the two-class contract in *Model* below; `cubays-preview` does too.
- **Synchronous (lifecycle-critical):** `CuEmbedEventFn` (`CU_EMBED_CLOSED_*`, `CU_EMBED_RESIZED`),
  `CuCanvasVisibilityFn`, `CuCanvasClass.resized` / `detached` / `destroyed`, and `CU_EVENT_SHUTDOWN`
  run synchronously so mods release handles and views before Cubase destroys or persists native
  objects. When calling APIs that can trigger synchronous teardown (`embedOpen`, `embedClose`,
  `embedSetBounds`, `zoneHeightRelease`, modal menus), snapshot your view/embed containers and
  re-check view liveness afterward.

- **Canvas tooltips & Cubase localization (check `CU_HOST_HAS_FN`):**
  - `canvasSetTooltip(c, utf8, anchorDip)`: sets or clears (`NULL` / `""`) the hover tooltip for
    canvas `c`. When `anchorDip` is non-NULL, the tooltip anchors to that control rect in canvas
    DIPs; otherwise it positions near the cursor. The core owns the Cubase-styled popup window,
    hover delay, rapid-switch reshow, DPI scaling, work-area clamping, and automatic dismissal on
    mouse leave / click / wheel / key / canvas hide / unload.
  - `cubaseTranslate(englishKey, buf, cap)`: looks up an English UI string in Cubase's live
    `Translator` across all Cubase UI languages (returns UTF-8 length; returns `englishKey`
    unchanged when Cubase has no translation or is in English). Use this for Cubase's own button
    labels/tooltips (e.g. `"Activate Effect"`, `"Bypass Effect"`, `"Read Automation"`) and fall
    back to English source + Cubays i18n when Cubase does not define the string.

### Track Inspector sections (check `CU_HOST_HAS_FN`)

A collapsible section of your own in the track Inspector (Left Zone, Inspector tab), after Cubase's
sections, with Cubase's own header (title, arrow, right-click menu). The body is a canvas, drawn and
handled exactly like a zone tab canvas (same `CuCanvasClass`, style API, key handling as in Cubase's panels, fault isolation).

```cpp
static CuCanvasClass cls{ nullptr, paint, resized, mouse, key };

CuInspectorSectionDesc d{};
d.structSize = sizeof d;
d.id = "mymod.section";            // [A-Za-z0-9._-], 1-64 chars
d.title = L"My Section";
d.canvas = &cls;
d.height = 96;                     // body height in DIPs (<= 0: 64; 8-2000)
d.trackTypes = CU_TRACK_AUDIO | CU_TRACK_INSTRUMENT;   // 0 = every track
if (CU_HOST_HAS_FN(H, inspectorSectionRegister))
    H->inspectorSectionRegister(H, &d);
```

- **When:** register and unregister any time, also while the section is shown and expanded.
  Registering the same id again (the mod reloaded, or new title / types / height) updates it in
  place; a mod's sections go away when it is disabled or removed. Return codes: 0 ok, -1 bad desc,
  -2 id taken by another mod, -3 unavailable on this Cubase build, -4 Cubase refused it, -5 a zone
  tab has the id.
- **Ids:** section ids and zone tab ids are one namespace (both live under `project:leftzone:<id>`
  in Cubase's zone registry), whichever zone the tab is in: a section cannot take a registered tab's
  id (-5), a tab cannot take a section's (`zoneTabRegisterIn` -7), and `inspectoraudio` (Cubase's
  section list) is neither. Prefix ids with the mod id.
- **Track types:** `trackTypes` is a `CuTrackType` mask; the section is hidden for the others
  (Cubase's own item condition). A change applies when Cubase next builds the Inspector (track
  selection). A folder track's Inspector has no section list, so `CU_TRACK_FOLDER` never shows one.
- **The track:** `canvasInspectorTrack(c, &t)` fills the track the canvas shows: `type` (one
  `CuTrackType` bit), `name`, and `track` (the track's `CuTrack` while it is `activeTrack()`; NULL for
  MIDI and folder tracks). Cubase builds a new body (a new canvas: `created` / `destroyed`) on every
  Inspector rebuild: track selection, Inspector tab switch, Left Zone close / reopen. The body is
  made only while the section is expanded. Keep state in the mod, not in the canvas.
- **Height:** yours. `inspectorSectionSetHeight(H, id, dip)` takes effect later: once no height
  changed for 250 ms, no mouse button is down, no native edit control has the keyboard focus (Cubase's
  Notepad and inline edits; text a canvas edits itself does not count), no menu, dialog or drag is
  open over the project window and no mod code is running, each
  Inspector showing the section is built again, once for all sections waiting. That rebuild makes
  every section of that Inspector anew (Cubase's and other mods'), as a track switch does, so your
  canvas is replaced. Call it on a drag's release or a real layout change, not from a timer or on
  every mouse move. Width follows the Inspector column (about 157 DIPs in the default column,
  which the user can widen).
- **State:** "Set up Sections" lists the section (hide / show, reorder). Cubase keeps its order,
  hidden and expanded state under `id` in `UserPreferences.xml` (`TrackInspectorSections`) and
  restores them after a restart, so keep the id stable.

### Key commands

A mod declares commands in `mod.json`; they show in Cubase's own Key Commands page (Settings > Key Commands) under
the category **Cubays** as `<mod name> - <label>`, in Cubase's UI language. The user binds any key there; the binding
is Cubase's own and is saved in its `Key Commands.xml`.

```json
"commands": [ { "id": "togglePitchLock", "label": { "en": "Toggle pitch lock", "zh": "开关音高锁定" } } ]
```

- `id`: ASCII `[A-Za-z0-9._-]`, at most 64 characters (the mod id must be too). Cubase knows the command as
  `<mod id>.<id>`, so **never rename an id or the mod id**: the user's binding is lost. `label` may change freely
  (a plain string counts as English). When two mods would give the same name (`a.b` + `c`, `a` + `b.c`), the first
  one keeps it and the other's command is refused (log line).
- The core registers every installed mod's commands at Cubase start, before Cubase loads its key bindings, whether
  the mod is enabled or not, so a binding loads normally and is never dropped because the mod was off. A command
  declared later (new mod, new id after a reload) is registered at once. Cubase cannot remove a command: one whose
  mod or id went stays listed until the next Cubase start without it.
- The core keeps a copy of the bindings in `%APPDATA%\Cubays\keycommands.json`. When a start without Cubays made
  Cubase drop one, it is put back at the next start (or when its mod comes back while Cubase runs), but only when the
  key is still free and the file does not list the command (a command listed without a key was cleared by the user;
  Reset / Clear All are respected).
- No default keys, no menu items, no knowledge of which editor has focus (v1).

```c
static void onToggle(void* user, const char* commandId) { /* ... */ }
if (CU_HOST_HAS_FN(H, commandSetHandler)) H->commandSetHandler(H, "togglePitchLock", onToggle, NULL);
```

- `commandSetHandler(self, commandId, fn, user)` attaches `fn` (NULL clears). Returns 1 when `commandId` is
  declared in your `mod.json`, 0 otherwise. UI thread only; call it from `CubaysModMain`.
- `fn` runs on the UI thread, inside Cubase's key handling, **once per key press**: the core drops auto-repeat. A
  call that does not come from a key (a macro, a remote) always runs, except while a key is held: then only the first
  such call since that key went down runs (Cubase may run a command from a posted action, one per auto-repeat).
  Keep it short: no modal UI or nested message
  loop inside (use `postToUi`). Your mod is not unloaded while `fn` runs.
- Mod unloaded or unloading (disabling unloads it): the key is swallowed silently (no "not handled" prompt from
  Cubase). A disabled mod that cannot unload before the restart (hooks) still runs and still gets its keys. The core
  drops your callbacks before `CubaysModExit`; after a hot reload, set them again in `CubaysModMain`.

### Model

```cpp
CuTrack t = H->activeTrack();                  // first selected audio-type track
for (int i = 0; i < H->insertCount(t); ++i) {
    CuInsert ins = H->insertAt(t, i);          // NULL = empty slot
    if (!ins) continue;
    int n = H->paramCount(ins);
    CuParamInfo pi; H->paramInfo(ins, 0, &pi);
    double v = H->paramGet(ins, pi.id);
    H->paramBeginEdit(ins, pi.id);
    H->paramPerformEdit(ins, pi.id, 0.5);       // automation write + undo + plugin GUI follow
    H->paramEndEdit(ins, pi.id);
}
H->subscribe(H, [](void*, CuEvent ev) { /* re-query */ }, nullptr);
```

To add or replace a plug-in, open Cubase's own plug-in selector for a slot position (empty slots
included) from a mouse handler; the user picks, Cubase loads it, and `CU_EVENT_INSERTS_CHANGED`
follows. The pointer is NULL on an older core and on Cubase builds where the selector is not
mapped, so test it (and hide your add buttons when it is NULL):

```cpp
if (H->insertOpenSelector) H->insertOpenSelector(t, slot);   // slot = 0-based position
```

`CuTrack` and `CuInsert` are **opaque handles**: never cast one or treat it as an address. A `CuTrack`
names one **track** (not its channel): the same handle across Disable / Enable Track, hiding, moving
into a folder and undo of a delete, until the project closes; it is never reused for another track.
A `CuInsert` names one plug-in instance for as long as Cubase keeps it: it survives track switches,
slot moves and a plug-in being unloaded while it stays in its slot, and ends when the insert is
removed or replaced, its track is disabled or deleted, or the project switches or closes. An insert
Cubase brings back (Enable Track, undo) is a new object with a new handle; the old one stays ended.
Re-query after `CU_EVENT_ACTIVE_TRACK_CHANGED`, `CU_EVENT_INSERTS_CHANGED`, `CU_EVENT_TRACKS_CHANGED`
or `CU_EVENT_PROJECT_CHANGED`. Model calls fall into two classes:

- **Snapshot reads** (`activeTrack`, `trackName`, `insertCount`, `insertAt`, `insertSlotIndex`,
  `insertName`, `insertActive`, `insertBypassed`, and `trackList` / `trackInfo`) return what the last
  `CU_EVENT_*` you received announced. They agree with each other inside a callback, so a removed or
  swapped insert is never both present and absent, and nothing shows up ahead of its event. After the
  event, a gone handle reads `-1`, `""` or `0`. `trackName` follows a rename at once. After a call that
  changes Cubase (`setInsertActive`, `setInsertBypassed`, `insertOpenSelector`, layer-3 calls) wait
  for the deferred event instead of re-reading in the same callback.
- **Live-validated operations** (`param*`, `openInsertEditor`, `insertEditorShown`,
  `showInsertEditor`, `insertEditController`, `setInsertActive`, `setInsertBypassed`,
  `insertOpenSelector`, `embedOpen`, and every `insertTopbar*` / top-bar setter, preset, menu, panel
  and Focus QC call) check Cubase itself (project, selected or watched track, slot) and do nothing, returning
  `0`, `0.0`, `""`, `-1` or `NULL`, once the target is gone, even before its event arrives. An
  unloaded plug-in has no controller: `paramCount` is `0` and `insertEditController` `NULL` until it
  is loaded again; `CU_EVENT_INSERTS_CHANGED` fires for both.

#### Every track (Cubays 0.7.0)

`trackList`, `trackInfo` and `trackWatch` work on any track, not only the selected one. They are
`NULL` on 0.6.0: guard each with `CU_HOST_HAS_FN`. UI thread (the core tells which mod calls from
its callback or from the code that made the call, so they take no `self`).

```cpp
CuTrack tracks[256];
int n = H->trackList(tracks, 256);              // project order; may return more than 256
for (int i = 0; i < n && i < 256; ++i) {
    CuTrackInfo ti = { sizeof ti };
    if (!H->trackInfo(tracks[i], &ti)) continue;   // gone since
    if (ti.type & (CU_TRACK_AUDIO | CU_TRACK_INSTRUMENT)) H->trackWatch(tracks[i], 1);
}
// later, for a watched track: trackName / insertCount / insertAt / setInsertBypassed / embedOpen ...
```

- **trackList** returns the tracks the project window lists, in project order (folder children follow
  their folder). Hidden tracks and children of a collapsed folder are not listed.
- **trackInfo** fills `flags` (`CU_TRACK_ENABLED`: has a channel; `CU_TRACK_HAS_INSERTS`,
  `CU_TRACK_SELECTED`, `CU_TRACK_LISTED`, `CU_TRACK_HAS_COLOR`), `colorArgb` and `type` (one
  `CuTrackType` bit; input / output tracks are `CU_TRACK_OTHER`). It returns 0 for a deleted track and
  for one that is **neither listed nor watched**: a mod that keeps showing a track while it is hidden
  or in a collapsed folder must watch it.
- **trackWatch(t, 1)** (counted per mod; `trackWatch(t, 0)` undoes one) keeps the track's snapshot
  and listeners: snapshot reads and live operations work on it as on the active track, also while it
  is hidden or in a collapsed folder. Only a listed track can be watched; -1 = refused. A watched
  track that is not listed reports its last known name and colour (Cubase's track is not read while
  it is off the list). Ending a watch (or unloading the mod) ends the top-bar popups, plug-in selector
  and Quick Control learn of that track's inserts, as losing the selected track does; an embed of one of
  them stays until its insert ends or you close it. Watches end on
  mod unload and project change. A watched track deleted, then restored by undo inside a collapsed
  folder, reads as gone until the folder is expanded; then it is back with the same `CuTrack`.
- **CU_EVENT_TRACKS_CHANGED** goes only to mods that have called one of the three: a listed or watched
  track was renamed, recoloured, disabled, enabled, deleted or restored, or the list changed (added,
  moved, hidden, folder collapsed / expanded). `CU_EVENT_INSERTS_CHANGED` and
  `CU_EVENT_INSERT_TOPBAR_CHANGED` also fire for watched tracks (no track argument: re-read every track
  you show). A disabled or deleted track's `CuInsert`s are dead; after Enable / undo it has new ones.

#### Track Quick Controls (Cubays 0.8.0)

Every track with a mixer channel has 8 Quick Controls of its own: the Inspector's "Quick Controls"
section (not the plug-in's, which `insertQc*` read). The `trackQc*` functions work on the active track and
on watched tracks; they are `NULL` on 0.7.0 and older and where Cubase's track QC node is not reachable,
so guard each with `CU_HOST_HAS_FN`. UI thread; no `self` (the caller is found as for `trackList`).

```cpp
CuTrackQcSlot s[CU_QC_SLOTS];
s[0].structSize = sizeof(CuTrackQcSlot);
int flags = 0;
int n = H->trackQcRead(t, s, CU_QC_SLOTS, &flags);     // -1: not live, or no mixer channel (MIDI, folder)
for (int i = 0; i < n; ++i)
    if (s[i].assigned) draw(s[i].name, s[i].value, s[i].normalized, s[i].target);   // empty: Cubase's "+"
H->trackQcAssign(t, 2, ins, paramId);                 // an insert of t only
H->trackQcEdit(t, 2, CU_QC_EDIT_BEGIN, 0);
H->trackQcEdit(t, 2, CU_QC_EDIT_PERFORM, 0.7);        // 0..1, as often as needed
H->trackQcEdit(t, 2, CU_QC_EDIT_END, 0);
H->trackQcLearn(t, 4, 1);                             // Cubase's own learn, slot 5 selected
H->trackQcClear(t, CU_TRACK_QC_ALL);                  // no confirmation: ask first, as Cubase does
```

- **trackQcRead** reads Cubase again on every call. A slot may drive any parameter of the track: one of
  its inserts' (`insert` and `paramId` set, `target` is the insert's name), the instrument's or the
  channel's own (volume, pan, a send: `insert` is `NULL`, `target` names it: the plug-in, the track, or
  Cubase's name for the part, such as "Panner"). `normalized` is the value as 0..1, `value` the text the
  Inspector shows; `learning` marks the slot Cubase's learn assigns.
- **trackQcEdit** is the Inspector knob's gesture: Read / Write automation and history behave as for
  that knob (automation is written while the transport runs). `PERFORM` outside a gesture is refused.
  The core ends a gesture still open when the mod unloads, the project changes or Cubays shuts down.
- **trackQcLearn** switches Cubase's own learn on with a slot selected (call it again for another
  slot) or off. The next parameter the user touches anywhere (Cubase's window, a Cubays embed,
  MixConsole) goes into the selected slot, and learn stays on, as in the Inspector. So does a
  `trackQcEdit` gesture or `paramBeginEdit` on another parameter while learn is on: keep your own
  edits out of a learn. Learn a mod switched on ends when it unloads or stops watching the track, the
  track is no longer the active or a watched one, the track is switched off or deleted, or the project
  changes; Esc or the Inspector's Learn button end it too (`CU_TRACK_QC_FLAG_LEARNING` reads 0).
- **CU_EVENT_TRACK_QC_CHANGED** goes to mods that have called a `trackQc` function: a slot of the active
  or a watched track was assigned or cleared (by anyone: the Inspector, learn, MIDI Remote, a mod), or
  learn went on, off or to another slot. Values are not part of it: read them while you show them.
- Cubase keeps no undo for assignments (the same code as the plug-in's Quick Controls).

Pair every `paramBeginEdit` with `paramEndEdit` (and end drags on `CU_MOUSE_CAPTURE_LOST` and
`detached`). The loader tracks each mod's open edits: `paramEndEdit` reaches the plug-in as long as
it lives and still has the controller the gesture began on, also after a track switch; mod unload,
project switch and shutdown close gestures still open.
`insertEditController()` returns the plugin's `Steinberg::Vst::IEditController*` if you need more of
the VST3 API (units, MIDI mapping, ...).

### Embedded plug-in GUIs and Lower Zone height

A Lower Zone canvas mod can embed an insert's own plug-in GUI directly inside its canvas without
touching VST3/VST2 interfaces, Cubase internals or hooks. The core owns the child HWNDs, VST3
`IPlugFrame` / DPI scaling, single-editor conflict prevention and synchronous teardown.

All pointers below were added after API 1.0: guard each one with `CU_HOST_HAS_FN(host, fn)`
before calling (`embedOpen`..`embedResize` are `NULL` if embedding hooks are unavailable on a
build or Cubase's listeners cannot be detached again there; `zoneHeightRequest`..`zoneHeightInfo`
are `NULL` if Lower Zone height hooks are unavailable). That way a mod built against a newer
`cubays.h` still runs on an older core. The embed sizing v2 block (`insertEmbedded`,
`zoneHeightRequestFlex`, `zoneHeightUpdateFlex`) is guarded the same way.

```cpp
static void onCanvasVis(void* user, CuCanvas c, int visible)
{
    if (visible) {
        // Canvas became visible on screen (initial show, sub-tab return, or Lower Zone tab return):
        // safe to re-embed here without polling in timer().
    }
}

static void onEmbed(void* user, CuEmbed e, CuEmbedEvent ev, const CuEmbedInfo* info)
{
    if (ev == CU_EMBED_RESIZED) {
        // Plug-in changed its own size (info->width x info->height in DIPs): unless it is the echo of
        // a size you set yourself, that is the user's size (its grip, "Advanced", a zoom menu).
        // Update card geometry, zoneHeightUpdateFlex(), and invalidate.
    } else {
        // CU_EMBED_CLOSED_*: core already detached `e` synchronously.
        // For CU_EMBED_CLOSED_CANVAS_HIDDEN, canvasVisible(c) is already 0.
        // Drop `e` from mod state, call zoneHeightRelease() if any, and invalidate.
    }
}

// In CuCanvasClass.created():
if (H->canvasSetVisibilityCallback)
    H->canvasSetVisibilityCallback(canvas, onCanvasVis, ctx);

CuEmbedDesc d{};
d.viewport = { cardX, bodyY, bodyW, bodyH };   // visible clip rect in canvas DIPs
d.visible = 1;
d.onEvent = onEmbed;
d.user = ctx;

CuEmbedInfo info{};
CuEmbed e = H->embedOpen(H, canvas, ins, &d, &info);
if (e) {
    // Show the GUI at its own size (never enlarge it). Ask for the zone height that fits it; a GUI that
    // can shrink says how low it can go (see "Lower Zone height requests" below).
    int tok = H->zoneHeightRequestFlex(H, canvas, needCanvasHeightDip, floorCanvasHeightDip);
    // keep `tok` until the embed closes, then call H->zoneHeightRelease(tok)
    H->embedSetBounds(e, visibleViewportDip, scrollX, scrollY);
}
```

Note: leaving the Cubays Lower Zone tab (e.g. to MixConsole) destroys the mod's canvas, and returning creates a
new one (`created` runs again). State that must survive a Lower Zone tab switch, such as which plug-ins were
embedded, belongs in module-level state keyed by `CuTrack`, cleared on `CU_EVENT_PROJECT_CHANGED` / `CU_EVENT_SHUTDOWN`.

- **Supported plug-ins & track scope:** `embedOpen` supports **VST3** inserts only in this build (VST2
  inserts wrapped by `VSTPlugManager.dll` are currently refused and return `NULL`). As with all other
  `CuInsert` functions, `insert` must belong to the active track (`activeTrack()`) or a track your
  mod watches (`trackWatch`).
- **Coordinates:** Every size, viewport and scroll offset is in **canvas DIPs** (matching
  `canvasBounds` and the drawing API). The core converts between DIPs and the plug-in's physical
  pixel coordinates and notifies DPI-aware plug-ins via `IPlugViewContentScaleSupport`.
- **Single-editor conflict & Cubase's floating window:** Before embedding, `embedOpen` checks
  whether Cubase's own plug-in window is open (visible or hidden), closes it synchronously without
  flashing, and reports `info.cubaseWindowWasOpen = 1`. If embedding subsequently fails, Cubase's
  floating window is automatically reopened (if the insert is still live). When the mod closes the
  embed explicitly, `embedClose(e, reopenCubaseWindow)` detaches the GUI first and, if
  `reopenCubaseWindow != 0` and the insert is still live, reopens Cubase's floating window.
  `insertEditorShown` / `showInsertEditor` also handle hidden windows safely.
- **Clipping & scrolling:** `embedSetBounds(e, viewport, scrollX, scrollY)` clips the plug-in to
  `viewport` and shifts its unstretched content by `(-scrollX, -scrollY)` DIPs — supporting both
  horizontal card-row scrolling and inner scrollbars when a fixed-size GUI exceeds Cubase's maximum
  Lower Zone height. Passing an empty `viewport` (`w <= 0` or `h <= 0`) or `embedSetVisible(e, 0)`
  hides the child window without detaching the plug-in.
- **Resizing:** Check `info.canResize` (or `embedGetInfo`). For resizable GUIs, query allowed sizes
  with `embedCheckSize(e, &w, &h)` and apply with `embedResize(e, w, h, &actualW, &actualH)`.
  `embedResize` refuses non-resizable GUIs (`-1`); never stretch them. It sends the plug-in only a
  size its `checkSizeConstraint` accepted, and logs (INFO) the plug-in's answers, or (WARN) the
  rejection, so a failed negotiation is never silent; it returns `-1` on failure and the call may be
  repeated (Insert Rack retries with a back-off). Plug-ins that resize
  themselves (e.g. via an internal corner grip even when `canResize == 0`, or across a DPI change)
  deliver synchronous `CU_EMBED_RESIZED` callbacks with the new DIP dimensions. Some plug-ins (JUCE
  editors seen) size themselves to the room between their window and the bottom edge of the monitor, so
  a layout that needs more is cut off by the plug-in itself (not by the core or the card). The core logs
  such a resize (the window ends at the bottom edge of the monitor's work area) and, once the zone has made
  room, asks the plug-in for the extra height: `checkSizeConstraint` first, and only a taller size it accepts
  goes to `onSize` (at most three tries while the push lands or the button is down). The mod gets a
  `CU_EMBED_RESIZED` with `info->hostInitiated = 1` (read it only when `CU_HOST_HAS_FN(host, insertEmbedded)`):
  not the user's size.
- **Is an insert embedded:** `insertEmbedded(i)` returns `1` while any embed (of any mod) is open for
  `i`, `0` otherwise (and `0` off the UI thread). It reads the core's own table, so it is valid while
  the insert is leaving; use it, for example, to decide whether Cubase's floating window is the way to
  show an insert's GUI.
- **Plug-in teardown waits for the plug-in's own code (core guarantee):** a `CU_EMBED_CLOSED_*` event, or
  your own `embedClose`, ends the handle at once and for good: no event follows it and nothing of the mod
  reaches the view any more. You may call `embedClose` from any callback, `CU_EMBED_RESIZED` included (that
  call runs inside the plug-in): when the plug-in's code is on the stack (its dialog, message box or popup
  menu, or a call into the plug-in) the core keeps the view hidden in a window of its own and does the
  plug-in's teardown (`removed` / `release`, destroying its windows) when that code has returned, however long
  the dialog stays open. The core also waits while the window the plug-in sits in is disabled (a dialog over
  it, whoever opened it). When it cannot read the whole stack (rare) only that test and an open popup menu
  count, so a plug-in's dialog without an owner is missed there. Your canvas or window may be destroyed and
  your mod unloaded or faulted at any time: plug-in views that must outlive them are the core's. A canvas that goes hidden (`CANVAS_HIDDEN`, a state,
  not a command) while its plug-in's code is on the stack leaves the embed as it is, no event: when the code
  has returned the embed is closed with `CANVAS_HIDDEN` if the canvas is still hidden, and kept if it is
  visible again. `embedOpen` returns `NULL` (WARN in the log) while the core still holds the previous view of
  that insert; `insertEmbedded(i)` is `1` then. The core announces `CU_EVENT_INSERTS_CHANGED` when that view
  is gone: open it again then. Two cases do not wait: the plug-in instance itself ending (`INSERT_GONE`: the
  insert deleted or replaced, and a project switch or close, where Cubase destroys the old project's plug-ins
  first) and Cubase shutting down: the view is torn down at once, under the plug-in's code if it is on the
  stack (a WARN in the log), as Cubase does with its own plug-in window. While the core holds a view for the
  plug-in's code, Cubase may open its own window of that plug-in beside it (asked by the plug-in or the
  user): both exist until the code has returned (a WARN in the log).
- **Synchronous forced teardowns & canvas visibility:** When an embedded GUI must go away, the core
  detaches it synchronously *before* the plug-in or parent HWND dies and calls `onEvent`:
  - `CU_EMBED_CLOSED_INSERT_GONE`: the insert is leaving its slot or losing its controller (removed,
    replaced, track deleted, moved to another slot, unloaded), signalled before the change. Inside the
    callback the snapshot reads still list the insert, and from the callback until the change is
    announced (`CU_EVENT_INSERTS_CHANGED`, `CU_EVENT_ACTIVE_TRACK_CHANGED` or `CU_EVENT_PROJECT_CHANGED`)
    every live call on that insert (`embedOpen`, `insertEditController`, `param*` ...) does nothing,
    as it would on a plug-in that is already being removed; the one exception is `paramEndEdit` for a
    gesture you began, which still ends it. The core announces at its next refresh (about 30 ms) even
    if it saw no change (`CU_EVENT_INSERTS_CHANGED`), so the block never outlives that. A moved or unloaded `CuInsert`
    keeps its handle: after that event, `insertSlotIndex(insert) >= 0` and a non-NULL
    `insertEditController(insert)` mean it can be embedded again (Insert Rack does); `-1` only means
    it is no longer on the active track;
  - `CU_EMBED_CLOSED_CUBASE_EDITOR`: Cubase is opening its own floating window for that insert (from Inspector, MixConsole, or plug-in request);
  - `CU_EMBED_CLOSED_PROJECT_CHANGED`: active project switched or closed;
  - `CU_EMBED_CLOSED_CANVAS_HIDDEN`: host canvas hidden, sub-tab switched away, Lower Zone tab switched or Lower Zone closed (`canvasVisible(c)` is already `0` during this callback and while leaving the Lower Zone tab);
  - `CU_EMBED_CLOSED_REPLACED`: another `embedOpen` targeted the same insert;
  - `CU_EMBED_CLOSED_SHUTDOWN`: Cubays / Cubase shutting down.
  Register `canvasSetVisibilityCallback(c, fn, user)` (recommended in `CuCanvasClass.created()`) to
  receive synchronous `visible = 1` / `visible = 0` transitions outside `paint()` so the mod can
  re-embed cleanly when returning to its sub-tab or Lower Zone tab without `timer()` polling.
- **Lower Zone height requests:** The plug-in's size is the user's, and so is the zone's height: the
  core only lifts the zone when a GUI would otherwise be cut off, and takes exactly that back.
  `zoneHeightRequestFlex(H, canvas, need, floor)` (canvas visible on screen; hidden or leaving canvases
  return `0`) registers one request per embed, heights in canvas DIPs: `need` is the canvas height that
  shows the GUI at the size the user gave it without vertical scrolling, `floor` the lowest height it
  can live with (its minimum size when it can shrink continuously; equal to `need` for a GUI that
  cannot shrink, including step-scaled ones). Change them with `zoneHeightUpdateFlex(token, need, floor)`
  when the GUI's size changes (it does nothing when both are unchanged), and release the token with
  `zoneHeightRelease(token)`. The zone height is `max(user's height, every floor, every push)`, clamped
  to Cubase's range (at least 150 DIPs stay for the edit area above; see `zoneHeightInfo`). A *push* is
  made when a request is registered or its `need` changes and `need` does not already fit in what the
  zone has for other reasons (the user's height, the floors and pushes of the other requests); the
  push ends when the request is released, when its `need` drops (the zone follows it down, never below
  the user's height) and when the user drags the divider. A dragged height is the user's: the core
  never changes it, except up to the floors (a drag below a floor bounces back at the mouse release,
  the dragged value still counts as the user's). Only the divider makes a user height; when Cubase
  lowers the zone by itself (its maximum falls with the window) the user's height and the requests stay,
  and the zone is clamped. The user's height is restored before Cubase persists Lower Zone heights (tab
  switch, hide, close). A release made by the mod (`zoneHeightRelease`) takes effect on the next tick, so
  releasing old requests and making new ones in one go (a track switch) does not bounce the zone; when a
  canvas is hidden, the project changes or Cubase saves the heights, the zone is settled at once. When a
  push is taken back, the other requests are evaluated again: an embed that would now be cut keeps the
  zone at its `need` (the zone falls to that, not to the user's height). The mod, not the core, shrinks a shrinkable GUI
  (`embedResize`) while the zone cannot give it room and lets it return to the user's size when it can.
  `zoneHeightInfo.currentCanvasHeight` reflects a new target synchronously, whereas `canvasBounds`
  updates on the next UI message pump (`resized` callback). The older `zoneHeightRequest(H, canvas,
  minCanvasHeight)` / `zoneHeightUpdate` pair is kept for fixed-size content that wants `max(base,
  request)` and ends its effect at the first manual drag.
- **Mod unload:** On hot reload or unload, the core automatically detaches any remaining embedded
  GUIs and releases any remaining height requests owned by the mod before freeing its DLL (a view whose
  plug-in's code is on the stack is kept by the core until that code has returned, as above).

### Plug-in window top-bar controls

Embedded plug-in cards can mirror Cubase 16's own plug-in window top bar (`VSTFxHeader`) through
core services — covering automation R/W, A/B snapshots, side-chain, MIDI input lamp, presets, the
Functions dropdown, Modulation Connections, VST Quick Controls, and Focus Quick Controls lock &
indicator. Power and bypass continue to use `insertActive`/`setInsertActive` and
`insertBypassed`/`setInsertBypassed`.

Check `CU_HOST_HAS_FN(H, insertTopbarState)` (or `CU_HOST_HAS_FN(H, insertQcFocusLockedName)` —
checks `host->structSize` before reading the pointer so older 840-byte cores are never read past
their end; NULL when top-bar symbols are unmapped or Cubase's listeners cannot be detached again).
`cubays-preview` also provides scene-backed mocks for offline visual testing.

- **State & change notifications:** Call `H->insertTopbarState(ins, &st)` to read both capabilities
  (`hasAutomation`, `hasAB`, `hasSidechain`, `hasMidiInput`, `multiProgram`, `supportsModulation`,
  `hasQuickControls`) and live states (`readEnabled`, `writeEnabled`, `writeActive`, `abIsB`,
  `sidechainActive`, `midiSignal`, `hasModulationConnections`, `modulationsOpen`,
  `quickControlsOpen`, `qcFocusActive`, `qcFocusLock`). Whenever any of these fields or the preset
  name / locked-device name changes, subscribers receive `CU_EVENT_INSERT_TOPBAR_CHANGED` — existing
  `CuInsert` handles stay valid, so repaint and re-read top-bar state without rebuilding cards or
  detaching embedded GUIs.
- **Anchor convention:** Menu and popup calls take `(canvas, const CuPoint* anchor)` in canvas DIPs;
  the core converts `(canvas, *anchor)` into Cubase screen units via `UView::localToScreen`. Pass
  `NULL` for `canvas` or `anchor` to open at Cubase's current cursor position.
- **Automation & A/B & Side-Chain:** `setInsertReadEnabled`, `setInsertWriteEnabled` (mirror and
  drive the parent track's R/W; `writeActive` is 1 while actively writing automation),
  `setInsertAB(ins, isB)`, `insertCopyAB(ins)`, `setInsertSidechainActive(ins, on)`, and
  `insertOpenSidechainSetup(ins, canvas, anchor)` (opens Cubase's `SideChainDialog` at the cursor).
- **Presets:** `insertPresetName(ins, buf, cap)`, `insertStepPreset(ins, delta)` (`-1` prev / `+1`
  next), `insertOpenPresetBrowser(ins, canvas, anchor)` (MediaBay Load Preset popup or multi-program
  menu/browser), and `insertOpenPresetMenu(ins, canvas, anchor)` (Cubase's `VstFileMenu`).
- **Functions dropdown:** `insertOpenFunctionsMenu(ins, canvas, anchor)` opens Cubase's Plug-in
  Functions menu directly against the insert without requiring Cubase's floating window (window-only
  entries like Switch to Generic Editor / Create Screenshot safely no-op when the floating window is
  closed).
- **Modulation Connections & VST Quick Controls:** `insertToggleModulations(H, ins, canvas, anchor)`
  and `insertToggleQuickControls(H, ins, canvas, anchor)` open Cubase's native panels inside an
  auto-closing Cubase popup anchored at `(canvas, anchor)` (or toggle the floating window's drawer if
  it is open). Clicking again closes the popup; the core also closes open popups automatically on
  insert removal, track/project change, mod unload, or shutdown.
- **Focus Quick Controls lock & indicator:** `qcFocusActive` drives the `#2596BE` focus indicator
  and `qcFocusLock` reports `CU_QC_FOCUS_UNLOCKED` (0), `CU_QC_FOCUS_LOCKED_HERE` (1), or
  `CU_QC_FOCUS_LOCKED_OTHER` (2). `setInsertQcFocusLock(ins, 1)` locks MIDI Remote Focus Quick
  Controls directly to `ins` (works without a floating window); `setInsertQcFocusLock(ins, 0)`
  unlocks. When locked to another device, `insertQcFocusLockedName(ins, buf, cap)` returns its name
  and `insertOpenQcFocusLockMenu(ins, canvas, anchor)` opens Cubase's 3-item lock menu. Note: while
  unlocked, Cubase's Focus Quick Controls follows the active top-level plug-in window or selected
  track, so an embedded card only holds focus when locked (or when its floating window is active).

### Managed native child views, floating windows, and project directory

Mods that embed native Win32 child controls or WebView2 (e.g. a terminal or browser pane) can
delegate HWND lifetime, parking across zone/tab teardown, DPI/resize sync, focus routing, and
Cubase-owned floating windows to the core. Always guard every function pointer with
`CU_HOST_HAS_FN(H, <fn>)`.

#### Managed child-window host (`CuChildView`)

```cpp
CuChildViewDesc d{};
d.structSize = sizeof(d);
d.onHostChanged = [](void* u, CuChildView v, void* hostHwnd, int parked, int wPx, int hPx, float scale) {
    // Reparent your native child HWND or call WebView2 controller->put_ParentWindow((HWND)hostHwnd).
    // When !parked && wPx > 0 && hPx > 0, size your child to (0, 0, wPx, hPx) physical pixels.
};
d.onVisibilityChanged = [](void* u, CuChildView v, int visible) {
    // Sync child visibility (e.g. WebView2 controller->put_IsVisible(visible != 0)).
};
d.onFocusRequested = [](void* u, CuChildView v) {
    // Move keyboard focus into your child (e.g. WebView2 MoveFocus(PROGRAMMATIC) or SetFocus).
};
d.user = ctx;

CuChildView view = H->childViewCreate(H, canvas, &d);   // canvas may be NULL (starts parked)
H->childViewSetBounds(view, { 0, 26, w, h - 26 });      // DIPs; defaults to full canvas/float
```

- **Automatic parking & initial layout:** Whenever the hosting canvas detaches or destroys
  (zone tab switch, zone close, zone relocation between Lower Zone and Right Zone, or hot-reload
  unbind), the core fires `onHostChanged(..., parkHwnd, /*parked=*/1, ...)` *before*
  `DestroyWindow` so WebView2 / child sessions stay alive on a per-view private parking HWND.
  When a new canvas is created, call `H->childViewAttachCanvas(view, newCanvas)` (safe even inside
  `CuCanvasClass.created()` before the canvas HWND exists) to re-attach seamlessly; initial
  `onHostChanged` delivery waits until Cubase completes initial zone layout/DPI setup so the child
  attaches once at its settled size.
- **Visibility & focus:** Switching sub-tabs hides the host HWND and fires
  `onVisibilityChanged(0)` without parking or reparenting; returning shows it and fires
  `onVisibilityChanged(1)` + `onFocusRequested`. Call `childViewSetVisible(v, on)` to hide/show
  explicitly and `childViewFocus(v)` to request focus programmatically.
- **Cleanup:** Destroy `CuChildView` handles in `CubaysModExit` (before destroying your native
  child `HWND` or letting `CuCanvasClass.destroyed` run); any remaining views and their per-view
  parking HWNDs (along with any parked native child HWNDs) are destroyed automatically on mod
  unload before `FreeLibrary`.
- **Faults:** a crash in a `CuChildViewDesc` or `CuFloatWindowDesc` callback stops only your mod,
  like one in any other callback; its child views and floating windows are destroyed with the rest
  of its state and it is not called again until it is reloaded.
  The rule: after your mod faults, no Win32 operation the core drives on its child views and
  floating windows (show, hide, reparent, focus, destroy) sends a message into a window or dialog
  procedure inside your DLL; windows whose procedure belongs to anyone else (core, Cubase, system,
  WebView2, plug-ins) keep it. Before each such operation the core looks at every window it may
  touch for your mod: dock hosts (also one being swapped out), park slots and floating windows with
  all their descendants, and same-thread top-level windows owned by those floating windows.
  - A window procedure in your DLL goes back to its class's procedure (a core window or system
    control you subclassed with `SetWindowLongPtr`), or to `DefWindowProc` when the class is yours.
  - A dialog (`CreateDialog*`) whose dialog procedure, window procedure or class procedure is in
    your DLL gets its dialog procedure cleared.
  Not covered:
  - procedures outside your DLL that call back into it: framework / thunk DLLs (ATL thunks, Qt,
    wx), your own helper DLLs, comctl32 `SetWindowSubclass` chains, anyone else's subclass set on
    top of yours;
  - restoring the class procedure also drops any subclass installed under yours;
  - `TIMERPROC` timers and thread hooks you set; windows outside your child views / floating
    windows;
  - messages Cubase sends or pumps itself (its crash dialog for a mod with hooks or patches or a
    fault in Cubase code, its own message loop) before the core's next operation on your windows,
    when the fault was settled off the UI thread or by that dialog;
  - at Cubase shutdown, windows you created under the park root or owned by it after the fault.

#### Cubase-owned floating window (`CuFloatWindow`)

```cpp
CuFloatWindowDesc fd{};
fd.structSize = sizeof(fd);
fd.title = "Terminal";
fd.w = 800; fd.h = 500;
fd.minW = 320; fd.minH = 200;
fd.onClose = [](void* u, CuFloatWindow w) -> int {
    // Dock child view back into the zone canvas and return 1 to hide (keep alive for next pop-out).
    // Return 0 to destroy the floating window instead.
    return 1;
};
fd.onDestroyed = [](void* u, CuFloatWindow w) {
    // Optional: fired if Cubase closes the owning project window externally; clear your handle.
};
fd.user = ctx;

CuFloatWindow win = H->floatWindowCreate(H, canvas, &fd);   // starts hidden; owned by Cubase
H->childViewAttachFloat(view, win);                         // fills float client area by default
H->floatWindowShow(win, 1);
```

- Owned by Cubase's root window (`ownerCanvas` or active Cubase main window), so it stays above
  Cubase without `WS_EX_TOPMOST` and minimizes/restores with Cubase.
- Applies DWM dark title bar (`DWMWA_USE_IMMERSIVE_DARK_MODE`) matching Cubase's live dark/light
  theme and fills its background with `CU_COL_PANEL`.
- `floatWindowSetTitle(win, utf8)` updates the caption; `floatWindowHwnd(win)` returns the `HWND`
  (or `NULL` once destroyed); `floatWindowDestroy(win)` parks any attached `CuChildView` before
  destroying the window. Destroy floating windows in `CubaysModExit`; handles are monotonic and
  never reused after destruction.
- Keys: while focus is in a floating window (or a child view in it) Cubase does not handle key
  presses, so neither Cubays key commands nor Cubase shortcuts fire there; they go to the focused
  window only (Cubase routes keys only from its own windows and their children). An editor window
  (below) forwards the keys its canvas does not consume to the project window.

#### Editor windows (`CU_FLOATWIN_EDITOR`) and window canvases

An editor window is a floating window that behaves like Cubase's own editor windows (MixConsole,
Key Editor): no owner, a taskbar button, stays visible when Cubase is minimised, can sit behind the
project window, dark caption and Cubase's icon. With `desc.canvas` its client area is one canvas of
your own `CuCanvasClass` (the *window canvas*), so everything that works in a zone canvas works
there: paint, input, timer, visibility (`canvasSetVisibilityCallback`), tooltip, focus, `embedOpen`.

```cpp
static const CuCanvasClass cls = { /* paint, mouse, key, visibility, ... as for a zone canvas */ };

CuFloatWindowDesc fd{};
fd.structSize = sizeof(fd);                 // the three fields below are behind structSize
fd.title   = "Insert Rack";
fd.w = 760; fd.h = 420;                     // first-run client size (DIPs)
fd.flags   = CU_FLOATWIN_EDITOR;
fd.canvas  = &cls;                          // copied; `created` runs inside floatWindowCreate
fd.rectKey = "rack";                        // remembered under "<mod id>/rack"
fd.onDestroyed = [](void* u, CuFloatWindow) { /* the core closed it: forget the handle */ };
fd.user = ctx;

CuFloatWindow win = H->floatWindowCreate(H, nullptr, &fd);   // starts hidden
H->floatWindowShow(win, 1);
CuCanvas c = H->floatWindowCanvas(win);                      // the window canvas
```

Guard both new calls with `CU_HOST_HAS_FN(H, floatWindowCanvas)` / `canvasFloatWindow`.

- **Telling the kinds apart.** `canvasFloatWindow(canvas)` returns the window of a window canvas
  and `NULL` for a zone canvas, a canvas inside one, or a popup; it works from `created` on
  (`floatWindowCanvas(win)` is not known to the mod yet there). `canvasZone(canvas)` is `0` for a
  window canvas, and the zone-height functions report "not in a zone" as for any canvas without
  one. The owned kind (flags `0`) is unchanged and stays the default.
- **Which project a canvas is in.** With several projects open there is one Lower Zone canvas per project.
  `canvasInActiveProject(canvas)` (guard with `CU_HOST_HAS_FN`) returns `1` when the canvas belongs to the
  project window of the active project (for a window canvas: the project window its window belongs to), `0` for
  another project's, `-1` when that cannot be told. The core takes the project window that was Cubase's active
  window when the active project last changed (`CU_EVENT_PROJECT_CHANGED`; a project window counts before its
  zone canvas exists); without one it answers from the windows it finds at each call and keeps nothing. A click
  on another project window does not change it, Cubase's own activation does. Right after a project is opened,
  until its window is shown, the answer can still name the previous project. Insert Rack uses it to give the
  cards and embeds to the active project's Lower Zone view, also while that view's tab is not the shown one.
- **Lifecycle.** The core closes an editor window when its project window closes, when the active
  project changes and when Cubase shuts down, and tells the mod: the canvas visibility callback gets
  `0` (if it was visible), then `detached` and `destroyed`, then `onDestroyed` fires and the handle is dead.
  Embeds open in it get `CU_EMBED_CLOSED_PROJECT_CHANGED` (`CU_EMBED_CLOSED_SHUTDOWN` at shutdown), as in the
  Lower Zone, before that; at a project switch or close Cubase destroys the old project's plug-ins first, so
  their embeds get `CU_EMBED_CLOSED_INSERT_GONE` before the window closes. Open it again for the new project. Every kind survives destruction without
  `WM_CLOSE` (`onClose` is only for the user's close button); a `WM_CLOSE` that arrives while the core is
  tearing the window down is ignored. A window still open when its mod is unloaded (`CubaysModExit` did not close
  it) is destroyed by the core afterwards the way a zone canvas is: the canvas gets `destroyed` only, no
  visibility `0`, no `detached`, no `onDestroyed` (the same for a mod that faulted: its windows are destroyed
  silently). The window is disabled while Cubase shows a modal prompt and enabled again after (only a disable
  the core made is undone). The other direction is kept too: a dialog a plug-in in the window opens is owned
  by the window and disables it, and the core disables the Project window of its project with it (as the
  Lower Zone's dialogs do, they are owned by the Project window); both are enabled again when the dialog ends.
  A close waits only for a dialog the window owns, both kinds of window (editor and owned) alike: a close the
  core makes for a reason (project window closed, active project changed) while such a dialog is open closes
  the window, with that reason, when the dialog ends (embeds are closed as the guarantee above says; a
  `WM_CLOSE` meanwhile is ignored). `floatWindowDestroy` (or an `onClose` that returns `0`), and the mod being
  unloaded or faulted, in that state destroy the canvas at once (`detached` / `destroyed` inside the call, its
  embeds closed) and make the window **gone for the mod at once** (the handle is dead, no further callback,
  no `onDestroyed`); only the frame waits for the dialog. At shutdown the window closes at once.
  A window left disabled with its dialog hidden (minimised) is not "stale": the 400 ms recovery that
  enables a window whose dialog is gone does not run while the window is minimised or hidden.
- **Visibility.** A minimised window counts as hidden: the canvas visibility callback gets `0`, embeds in
  it close with `CU_EMBED_CLOSED_CANVAS_HIDDEN` and the mod is told again when it is shown and
  restored; while the plug-in's code is on the stack (its dialog) its embed stays (see *Plug-in teardown waits
  for the plug-in's own code*), the window and the Project window stay disabled, and a restore keeps the embed. `floatWindowShow(w, 1)` activates the window only when the foreground belongs to
  Cubase (it never steals the foreground from another application).
- **Size and position.** With `rectKey` the window rect is restored by `floatWindowCreate`, saved
  300 ms after a move or size (and at the end of a drag, and on destruction), kept in
  `%APPDATA%\Cubays\window-rects.json` as `"<mod id>/<key>"` (a file that is not valid JSON is kept as
  `window-rects.json.bad` and a new one started; a file another process holds is not written over; keys other Cubase
  processes wrote are kept). A rect whose visible frame is not wholly on the desktop (the layout changed) is moved into the work area of the
  monitor it was found on and cut to it; a window that spans two monitors, or is snapped to an edge (DWM's
  invisible border is not counted), stays as it is, and the size is cut only when it fits no desktop at all;
  a window saved maximised is shown maximised again, without taking the focus from another application; a saved DPI different from the
  monitor's rescales the size; a move to a monitor with
  another DPI rescales the window and the embedded plug-in view (`resized`). Without `rectKey`
  the window opens centred on its project window.
- **Key commands.** A key that reaches the window or its canvas and is not consumed goes to Cubase
  as a key command: the canvas `key` callback runs first (text editing), and when it returns `0`
  the core posts the original
  `WM_KEYDOWN` / `WM_KEYUP` / `WM_SYSKEYDOWN` / `WM_SYSKEYUP` to the project window (Space, Ctrl+Z,
  Alt+letter, user key commands). `WM_CHAR` is never forwarded, so a canvas that edits text must return `1`
  from the `key` callback of every key press that types (a vkey press, not only the character): otherwise the
  letter goes to Cubase as a key command and also arrives as text. A key whose press the callback consumed is
  not forwarded on release or auto-repeat either. Not forwarded: Alt+F4 (closes the window), Alt+Space (the
  window's system menu), a lone Alt and a bare F10 (no Alt, Ctrl or Shift; they only start the menu mode of a window). If the real keyboard loses
  modifiers, create `window-key-send.txt` in `%APPDATA%\Cubays\` (any content) and restart
  Cubase: the keys are sent with `SendMessage` instead of `PostMessage`.
- **Embeds.** `embedOpen` in a window canvas behaves as in the Lower Zone (the same close reasons);
  whether a plug-in's code is on the stack is judged per plug-in, parking and measuring use the window's monitor, and Cubase
  popups anchored from the canvas (top-bar menus, preset browser, QC strip, Modulations drawer)
  open at the right place.
- **Project window.** The window belongs to the project window of `ownerCanvas`; with `NULL` it is
  the project window that hosts a zone canvas, preferring the active one, and when no zone canvas exists
  (a zone hidden) the Cubase window with the longest menu bar. `floatWindowCreate` returns `NULL` when
  there is no project window; the core never attaches an editor window to MixConsole or another editor.

#### Active project directory (`projectDir`)

```cpp
char dir[1024]{};
int len = CU_HOST_HAS_FN(H, projectDir) ? H->projectDir(dir, sizeof(dir)) : 0;
```

Copies the folder containing the active Cubase project (UTF-8, no trailing backslash unless drive
root like `C:\`) into `buf` and returns the full UTF-8 byte length, or `0` when no saved project
path is available. Works in both Lower Zone and Right Zone (and in `cubays-preview` via scene
`"projectDir"`).

### Per-project data (check `CU_HOST_HAS_FN`)

Since Cubays 0.9.0 a mod can keep small JSON values per project: open tabs, a layout, a list of
favourites. The core finds the active project, keeps its identity, writes the files and copies the
data when the project is copied. Nothing is written into the `.cpr`.

```cpp
// Save: one JSON value per key.
if (CU_HOST_HAS_FN(H, projectDataSet)) {
    int rc = H->projectDataSet(H, CU_PROJECT_LOCAL, "tabs", "{\"open\":[\"C:\\\\work\"],\"active\":0}");
    if (rc == CU_PD_NO_PROJECT) { /* no project, or not saved yet: keep it in memory, try again later */ }
}

// Load, e.g. on CU_EVENT_PROJECT_CHANGED and CU_EVENT_PROJECT_FILE_CHANGED.
char buf[4096];
int n = CU_HOST_HAS_FN(H, projectDataGet) ? H->projectDataGet(H, CU_PROJECT_LOCAL, "tabs", buf, sizeof buf)
                                          : CU_PD_UNAVAILABLE;
if (n >= (int)sizeof buf) { /* too big for buf: buf is "", call again with a buffer of n + 1 bytes */ }
else if (n >= 0) { /* buf holds the JSON text */ }
else if (n == CU_PD_NOT_FOUND) { /* first use in this project: defaults */ }

if (CU_HOST_HAS_FN(H, projectDataDelete))
    H->projectDataDelete(H, CU_PROJECT_SHARED, "notes");   // 0, or CU_PD_NOT_FOUND
```

- **Places.** `CU_PROJECT_LOCAL` (use this by default) stays on this computer, in
  `%APPDATA%\Cubays\projects\<project id>\<mod id>.json`. `CU_PROJECT_SHARED` goes into
  `<project folder>\Cubays\<mod id>.json` and travels with the project folder to another computer.
  Choose shared only for data that makes sense there (no local paths). The core leaves every shared file
  alone that it is not asked to change, so the shared data of a mod the other person does not have
  stays as it is. Each mod has its own keys: a key name never reaches another mod.
- **Keys and values.** Key: 1 to `CU_PD_KEY_MAX` (64) bytes of `[A-Za-z0-9._-]`. Value: one valid JSON
  value (object, array, string, number, `true` / `false` / `null`), UTF-8, at most `CU_PD_VALUE_MAX`
  (64 KiB), at most 64 levels deep. All keys of one mod in one place for one project together: at most
  `CU_PD_SET_MAX` (1 MiB). Keep big or growing data in your own files.
- **Writes.** Each `projectDataSet` / `projectDataDelete` writes the file at once and atomically (the
  old file or the new one, never half). While Cubase writes a project file the call returns
  `CU_PD_BUSY`: try again later (`postToUi`). UI thread only (`CU_PD_THREAD` from any other thread).
- **Which project.** The active project, the one `CU_EVENT_PROJECT_CHANGED` last announced. Re-read
  your keys on that event. With no project open, or a project that has never been saved (also a new
  project made from a template), reads and writes return `CU_PD_NO_PROJECT`; nothing is written.
- **The same project in another file.** `CU_EVENT_PROJECT_FILE_CHANGED` (only to mods that have called
  `projectDataGet` / `Set` / `Delete`) says the active project is now another file while it stayed
  active: its first save (from then on writes work: keep unsaved state in memory and write it on this
  event), Save As, Save New Version, or a save Cubase redirected to `<name>-01.cpr` (unstable mode
  after a crash). The data now belongs to that file: read your keys again. The project id is made on
  the first write.
- **Identity.** `<project folder>\Cubays\project-id.json` maps each project file name in that folder
  to its id (one folder can hold several projects, e.g. Save New Version). The data stays with the
  project when its `.cpr` is renamed in Explorer or its folder is moved. A new project file gets its
  own copy of the data, independent from then on: Save As, Save New Version and Back up Project (copied
  when Cubase writes the file), and a copied project folder (copied when the copy is first opened).
  After a copy, a shared value written in one project does not change the other. Save as Template
  copies nothing: a project template gets no `Cubays` folder, and a project made from a template
  starts without data.
- **Same folder, another path.** The core compares project paths as text. The same folder reached
  through another path (a mapped drive and its UNC path, a redirected Documents folder) counts as a
  copied folder: the project gets a new id with a copy of its data, and the old record stays. Nothing
  is lost; open a project through one path to avoid it.
- **Clearing.** Settings > Mods shows "Clear for This Project" (the open project has data) and "Clear
  for All Projects" (the clear would remove something) for a mod; both ask first in Cubase's own
  question box, with Cancel as the first button. Only the Clear button clears: Enter, Esc and closing
  the box change nothing. The question names the project.
  "All projects" means every project with a local record on this computer, and the shared data in
  those projects' folders. The core never deletes old records by itself. When a clear fails (Cubase is
  saving, a file is in use) Cubase's box says so. After a clear the mod gets
  `CU_EVENT_PROJECT_DATA_CLEARED` (only that mod): drop what you loaded from the cleared data.
- **Mod ids.** Any id the installer accepts works, upper case included; the file names use the id in
  lower case.
- **Return codes** (`CuProjectDataResult`): `CU_PD_OK` 0 (get: the length, `>= 0`), `CU_PD_NOT_FOUND`
  -1, `CU_PD_NO_PROJECT` -2, `CU_PD_BAD_ARG` -3 (bad place, key or JSON), `CU_PD_TOO_LARGE` -4,
  `CU_PD_BUSY` -5, `CU_PD_IO` -6 (a file could not be read or written; logged), `CU_PD_THREAD` -7,
  `CU_PD_UNAVAILABLE` -8 (this Cubase build: the core cannot read the project's file name).

## Layer 1 — skin XML (experimental)

Files in `"skin"` are merged into Cubase's skin through Cubase's own `UIWizard::addXml`, so
templates are drawn by Cubase's widgets. They are merged again automatically when Cubase swaps its
skin description (skin switch / reload). `skinCreateView(template, controller)` instantiates one;
a `CuController` (Cubase `UValueContainer`) exposes on/off values by name (`valueAdd`,
`valueGetBool/SetBool`; add them in `CuControllerClass.created`, which runs before the template is
built) and answers `<variant condition="...">` (`checkCondition`). A Lower Zone tab can use a
template instead of a canvas (`CuZoneTabDesc.templateName` + `.controller`). Every template and the
global condition `cubays` are available once mods start.

Added after API 1.0 (guard each one with `CU_HOST_HAS_FN(host, fn)` before using it):
- `valueAddText` / `valueGetText`: text values (Cubase `Binding::StringValue`) for `text-search` and
  `text-entry`; every keystroke of a `text-search focus="always-update"` reaches `onValue`.
- `valueAddInt` / `valueGetInt` / `valueSetInt` (check `CU_HOST_HAS_FN`): integer range values
  (Cubase `Binding::IntDefValue`) for `value-box`, `wheel-box` and `strip-value-slider`. Clamps to
  `[minVal, maxVal]`, initializes to `defVal`, and Ctrl-click resets to `defVal`.
- `skinText(utf8)`: Cubase keeps skin attribute text 8 bits per character, so non-ASCII `title=` /
  `tip=` text must be written as the ASCII key this returns; Cubase's translator shows the real text.
  NULL when the translator hook is unavailable: write ASCII text then.
- `uiLanguage()`: `"zh"` or `"en"`, the language Cubase shows (always `"en"` without `skinText`).
- `loaderApi`: loader-internal, NULL for mods (the built-in settings UI module uses it).

## Layer 3 — internals

```cpp
void* fn = H->resolve("UIWizard::instance");            // from the loader's symbol map
void* vt = H->vtable(".?AVAPluginSlot@Steinberg@@", 0);  // MSVC RTTI
void* p  = H->findPattern("48 8B ?? ?? ?? ?? ?? C3");    // unique match in .text
H->hookSymbol(H, "UIWizard::addXml", &myDetour, (void**)&origAddXml);
```

Hooks are chained: two mods may hook the same function; each `original` calls the next one.
Symbol names are stable across Cubase builds; the loader maps them to addresses through
`maps\<version>.json` (built in for 16.0.5). A map for a new Cubase build is produced with the Cubays core's own tools.

### Verified code patching (check `CU_HOST_HAS_FN`)

When a mod only needs to change a few bytes of Cubase's executable code (for example raising a
32-bit immediate inside an instruction) without a full detour:

```cpp
uint32_t expected = 128, replacement = 2048;
int h = H->patchSymbol(H, "Pattern::maxStepsImm", 0, &expected, &replacement, sizeof(expected));
if (h > 0) {
    /* later, optional explicit revert: */
    H->unpatchCode(H, h);
}
```

- `patchSymbol(self, symbol, offset, expected, replacement, size)` resolves `symbol` through the
  per-build symbol map (`maps\<version>.json`, covered by offset protection / safe mode) and adds
  `offset` bytes; `patchCode(self, target, expected, replacement, size)` accepts a raw executable
  code address (1..64 bytes).
- `repatchCodeBatch(self, items, count)` updates 1..64 active patches owned by `self` in a single
  thread freeze (`CuRepatchItem { handle, replacement }`). Every handle and current site byte is
  verified before any byte is written; any write fault rolls back already-written items inside the
  same freeze. Original pre-patch bytes remain recorded so `unpatchCode` and exit cleanup still
  restore the stock bytes.
- Before writing, the core checks that the target range is committed executable code, does not
  overlap any installed hook (`CU_PATCH_ERR_HOOKED`) or active patch (`CU_PATCH_ERR_OVERLAP`), and
  matches `expected` byte-for-byte (`CU_PATCH_ERR_MISMATCH`).
- Other threads in the process are suspended and checked (no thread `RIP` inside `[target-15, target+size)`
  and, for multi-byte patches, no return address on any thread stack inside `(target, target+size)`)
  while per-page `VirtualProtect` + write + `FlushInstructionCache` run.
- Any mod that successfully patches code is marked restart-only (like mods that hook). Every active
  patch is reverted back to its original bytes automatically when the mod unloads or Cubase exits.
  Installing an inline hook over an already-patched range is also refused.
- At Cubase exit, `CubaysCoreStop` runs before Cubase finishes tearing down its audio engine threads
  and remaining subsystems. The core reverts all byte patches, disables core hooks and every mod
  hook that did not opt in, and leaves MinHook trampolines allocated until OS process exit (preventing
  in-flight threads from jumping into freed memory). A mod whose detours must keep protecting modified
  Cubase data structures until final process teardown can opt in by setting `"keepHooksOnExit": true`
  in `mod.json`; its hooks remain enabled after `CubaysModExit`, and its detours must avoid logging or
  calling retired host services once `CubaysModExit` has run. Only hooks are kept: the mod's code patches
  (`patchCode` / `patchSymbol`) are still reverted at exit, so a detour that stays enabled must keep working
  against stock bytes. At exit the core may also rewrite a kept hook's registered `original` variable (to skip non-kept hooks below it on the same function), so a kept detour must always call down through that same variable, never a copy of its value. After shutdown the core refuses every new hook install and every new `patchCode` / `patchSymbol` (`CU_PATCH_ERR_FAILED`).

## Rules of the road

- UI thread only. From worker threads use `H->postToUi(H, fn, ctx)`; queued work is dropped if
  the mod is unloaded before it runs.
- Never block in callbacks; Cubase's UI and audio engine are one hop away.
- Don't free memory Cubase allocated and vice versa, except via the API.
- Prefer layer 2. Layer 3 mods must list exact `cubase` versions.

## Licensing

The SDK (`sdk/include/cubays/cubays.h`) is MIT. A mod that talks to Cubays only through it is your own work and can have any license, closed source included (the GPL of the rest of Cubays does not reach it; see `LICENSE-EXCEPTION`). Copying code from the Cubays core into a mod is different: that part stays GPL. Mods must not circumvent or weaken Cubase's licensing; such mods are not supported or accepted.
