# Writing Cubays mods

New to mods? Start with the [getting-started guide](https://github.com/Cubays/cubays-mod-template/blob/main/GETTING-STARTED.md) in the mod template: from the template to a mod loaded in Cubase, then the practices for every mod and for Cubase internals, a checklist before publishing and what to do when a mod does not load.

A mod is a folder in `%APPDATA%\Cubays\mods\<id>\`. The folder name must equal `id` in
`mod.json`. A release is a zip with that one top folder (same rule as Patchbay), installable
from **Settings > Mods** ("Install .zip"; the **Mods** tab in the Lower Zone shows the same page) or by unpacking it into `mods\`.

> **Security note:** Native mods are unsigned Windows DLLs that execute inside the Cubase process with
> the user's full permissions (filesystem, registry, network, in-process hooks). Only install mods
> from authors you trust. "Install .zip" asks you to confirm before it writes anything: the question names
> the mod (with the version and author from its `mod.json`) and says to install mods only from sources you
> trust; Cancel is the default and installs nothing. Updates installed by the update check, and mod folders
> you unpack into `mods\` yourself, are not asked.

```
my-mod/
  mod.json
  README.md
  CHANGELOG.md        what changed per version (Settings > Mods shows it)
  CHANGELOG.zh-CN.md  the same in Chinese, optional
  my-mod.dll          optional native part
  skin/*.xml          optional skin templates
  docs/index.html     optional intro page, with its media/ beside it
```

A mod may bundle an intro page at `docs/index.html` (English first; pictures and clips in `docs/media/`, nothing else needed
from the web). If the installed folder has it, the mod's row on Settings > Mods and on the Mods tab offers **Introduction**,
which opens that file in the default web browser, offline and always the page of the installed version. The staging step
(`cubays_add_mod`) copies `docs/` into the staged mod, so `dist`, the release zip and updates carry it.

## mod.json

```json
{
  "id": "my-mod",
  "name": "My Mod",
  "version": "1.0.0",
  "repo": "your-account/my-mod",
  "minCubays": "1.2.0",
  "author": "you",
  "description": {
    "en": "One line in English (source language)",
    "zh": "可选的中文翻译"
  },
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
| `id` | the mod's id: the name of its folder in `mods\`, the tag of its log lines and the prefix of its command ids. At most 64 characters of letters, digits, `-`, `_` and `.`; starts with a letter or digit, does not end with `.`; the part before the first `.` is no Windows device name (`con`, `nul`, `com1`, ...); never `cubays` or `cubays.<anything>`, in any case. Install .zip and updates refuse an id outside these rules, and the loader skips a folder whose id is `cubays` or `cubays.<anything>`. It never changes once published (see *Key commands*). |
| `name` | display name: a plain string (English) or `{ "en": "...", "zh": "..." }`; a missing `zh` falls back to `en` (and an empty name falls back to `id`). Settings > Mods, Lower Zone placeholders and notices show the name for Cubase's UI language. |
| `description` | one line: a plain string (English) or `{ "en": "...", "zh": "..." }`; a missing `zh` shows `en`. Settings > Mods shows the text for Cubase's UI language. |
| `repo` | optional `"owner/name"` of the GitHub repository whose releases carry this mod (see *Updates and the changelog*). Without it the update check skips the mod. |
| `minCubays` | optional: the oldest Cubays the mod runs on (`"1.2.0"`). Installing a zip (or an update) that needs a newer core is refused with a message that names both versions; the same check runs for updates found by the update check. A mod folder copied into `mods\` by hand is not checked, so a mod still checks every function it calls with `CU_HOST_HAS_FN` before it registers anything. A pre-release of Cubays (`1.3.0-pre.1`) ranks below its release: a mod to try on it says `"1.3.0-pre.1"`, not `"1.3.0"`. Empty = any. |
| `cubase` | Cubase builds the mod's own internals were verified on: only a mod with a touchpoint table (see [Rules for a mod's own internals](#rules-for-a-mods-own-internals)) lists them. `16.0.10` matches Cubase 16.0.10 (file version `16.0.10.<build>`) and nothing else; `16.0.10.208` pins one build. A mod that reaches Cubase only through core services leaves it empty and sets `minCubays`: the core runs no mod on a Cubase build without a verified map, and a core update that adds the map runs the mod unchanged. Empty = any. A mismatch keeps the mod off and Settings > Mods says why. |
| `dll` | native part. The loader runs a **shadow copy** of it (`%LOCALAPPDATA%\Cubays\shadow`), with the mod folder on the DLL search path for its own dependencies. Use `H->modDir` to find your files, never the DLL's own path. |
| `skin` | XML files merged into Cubase's live skin before mods start. Use unique template names (prefix with your id); existing templates are not replaced. |
| `hotReload` | default `true`. `false` = file changes are picked up only at the next Cubase start; Cubase shows a "Restart needed" notice when they change. |
| `keepHooksOnExit` | default `false`. `true` = keep this mod's inline hooks enabled after `CubaysModExit` during Cubase shutdown (opt-in only for layer-3 mods whose detours must keep protecting modified Cubase data structures until OS process exit; detours must stay log-free and avoid retired host services after `CubaysModExit`). At exit the core may rewrite a kept hook's registered `original` variable, so a kept detour must always call down through that same variable, never a copy. |
| `settings` | options the user can change in Settings > Mods (see *Settings page*). Optional. |
| `commands` | key commands for Cubase's Key Commands dialog (see *Key commands*). Optional. |
| `zones` | optional array of supported zones (`"lower"`, `"right"`, `"left"`, `"channel"`, e.g. `["lower", "right"]`). Lets Settings > Mods display the **Location** selector even while the mod is disabled. Runtime calls to `zoneTabRegisterIn` also declare supported zones. |
| `defaultZone` | optional `"lower"` (default), `"right"`, `"left"` or `"channel"`: initial zone when a multi-zone mod has no saved user choice in `mods.json`. |

The ids `cubays` and `cubays.<anything>` are reserved (see the `id` row). Enable/disable state and per-mod zone placement live in
`%APPDATA%\Cubays\mods.json` (`{"disabled": ["id"], "zones": {"id": "right"}}`), written by
**Settings > Mods** (and the Lower Zone Mods tab). Toggling a mod or switching its Location there applies live without
restarting Cubase.

**Version numbers.**
- Cubays' own (official) mods number by their own changes, not after Cubays: a fix raises the patch number, a new feature the
  minor. `minCubays` alone says which Cubays a mod needs.
- Third-party mods must declare `minCubays`, and `cubase` as well when they have their own Cubase internals. A mod that
  reaches Cubase only through core services numbers its versions freely. A mod with its own Cubase internals stays below
  1.0.0 until it is [merge-ready](#merge-ready-internals): a convention the author follows, the core checks nothing.

**Names and languages (recommended).**
- Keep the mod's name in English in every language: in `name`, its zone tab title and its window titles. A translated name
  is still allowed. Cubays' own mods always use the English name.
- Write the mod's text in English first; every other language is a translation of the English text.
- Offer the mod's other text (labels, tooltips, messages, settings, `description`) in the languages Cubase offers that
  Cubays can show (today `en` and `zh`: `mod.json` text takes these two, and `uiLanguage()` answers `"zh"` or `"en"`).
  Use Cubase's own wording for Cubase's terms (see [Cubase localization](#cubase-localization)).

**Mods tab.** Cubays' own **Mods** tab is a Lower Zone tab of its own (beside MixConsole) showing the same page as
Settings > Mods, with its own search. **Settings > Mods > Cubays > Mods tab** puts it in the Lower Zone (default) or
hides it; Settings > Mods is always there. The choice is stored in `%APPDATA%\Cubays\cubays.json`
(`{"modsTab": "lower" | "hidden"}`) and applies at once.

**Uninstall.** Each mod's expanded row has **Uninstall…**. It asks first (Cancel is the default), then, when the mod
has per-project data, whether to delete that too (cleared for every project before the mod unloads, so it still gets
`CU_EVENT_PROJECT_DATA_CLEARED`), then, when `settings\<id>.json` exists, whether to delete the mod's settings (kept,
a reinstall starts with them), then, when Cubays keeps key command bindings for it, whether to delete those (kept, a reinstall
gets them back). Each question has its own answer; settings and key commands go only once the mod's files really go, so an
uninstall switched off again before the restart loses neither. A mod without hooks or code patches is unloaded and its folder is removed at once,
together with an update staged in `mods\.staging\<id>`. A mod with hooks or patches keeps running until Cubase
restarts: it goes on `"disabled"` and `"uninstall"` in `mods.json`, the Restart needed popup says so, and its folder
is removed at the next start, before anything loads. A folder with a file in use is handled the same way. Switching
such a mod on again before the restart keeps it. Key commands a removed mod declared stay in Cubase until it
restarts, with the key they have: Cubase cannot take a key off a command that is registered, so a mod installed again
before the restart finds a deleted binding still there (it is dropped at the next start). A mod folder deleted by
hand asks nothing: its settings and kept key commands stay, as after a Keep.

## Updates and the changelog

**Update check.** **Settings > Mods > Check for updates** asks GitHub whether Cubays and every mod with a `repo` has a newer
release; Cubays also does this in the background about 20 seconds after Cubase starts (**Settings > Mods > Cubays >
Automatic updates**, never in safe mode). The answer shows on the page and, for the automatic check, for about five
seconds at the lower right. A mod with an update shows **Install Update** in its row. A mod that is uninstalled and
waiting for the restart is offered nothing.

**Update settings** (Settings > Mods > Cubays, stored in `cubays.json`). *Automatic updates*: **Off**, **Notify only**
(the default) or **Install**. Install covers mods only: a new mod version is downloaded in the background, checked like
**Install Update**, and put into `mods\.staging\<id>`, so it goes in at the next Cubase start, before any mod loads, and is
never swapped in during the session. While it downloads and unpacks, a popup at the lower right says *Installing update for
<mod>...* with the progress and a **Cancel** button; Cancel stops the download or the unpacking and leaves the installed
version untouched. Cubays itself needs administrator rights and a restart, so it is only ever notified. Each mod's row has its
own **Auto update** switch (on by default): the mode decides whether anything installs by itself, and a mod whose switch is
off is only notified. Installing an older version of a mod by hand turns its switch off.
*Install which updates*: **Latest** (the default) or **Fixes only**, which installs only a patch release inside the
installed major.minor (1.2.0 to 1.2.1) and only notifies about a newer minor or major. *Check*: **Every start**,
**Daily** (the default) or **Weekly**; there is no time of day. Manual **Check for updates** and **Install Update** work
the same in every mode.

**Choose version.** Each mod's row (and the **Cubays** section) can list the repository's releases (no prereleases, the
newest 15): **Choose version...** loads them, each shows **Install v1.2.0** or, for an older one, **Downgrade to v1.0.0**,
which asks first and warns that settings saved by the newer version may not be understood. A version whose `mod.json`
`minCubays` (read from the file at the release's tag, at the repository root) is above the running Cubays, or that has no
package or `.sha256`, shows dim and cannot be installed. The download, the `.sha256` check and the install are the same as
for an update.

**Download mirrors.** *Download mirrors* (Settings > Mods > Cubays; one URL prefix per line, spaces in the one-line field;
`https://` only; empty by default, Cubays ships none) changes a download address to `<prefix><original GitHub address>`; the
prefixes are tried in order, then GitHub directly, and a download that does not match its `.sha256` counts as a failed try.
Release data, the changelog and the `.sha256` are fetched from GitHub first, and from a mirror only when GitHub gives no answer
or a server error. A mirror is trusted for what it serves when GitHub itself is unreachable, the `.sha256` included; release
data it served is used for that check only and never kept, and an asset address is accepted only on GitHub's own hosts.

A release of a mod is a GitHub release whose tag is its version (`v1.2.0` or `1.2.0`) with two assets: the zip
`<id>-<version>.zip` (the same zip "Install .zip" takes) and `<id>-<version>.zip.sha256` (`sha256sum` format:
`<digest>  <zip name>`). The download is checked against the `.sha256` before anything is installed; a release without it
cannot be installed from the page. The zip goes through the normal install path: the mod must be the one that asked, it
must run on this core (`minCubays`), a mod the user switched off stays off, and one that cannot reload applies at the next
Cubase restart. The [mod template](https://github.com/Cubays/cubays-mod-template)'s `build.ps1` writes the zip (with the
CHANGELOG files) and its `.sha256`. Cubays itself updates through its setup (`Cubays-Setup-<version>.exe` and `.sha256`): **Install Update**
downloads it, checks it and starts it, and the setup asks for Cubase to be closed; the page says "Setup started" until Cubase has been restarted (a cancelled setup is offered again by **Check for updates**).

**Changelog.** **Changelog** in a mod's row (and in the **Cubays** section for the core) shows what changed in each version,
newest first, in Cubase's language: `CHANGELOG.zh-CN.md` when Cubase is Chinese and the file is there, else `CHANGELOG.md`.
Both live in the mod folder and ship in the zip. The format is [Keep a Changelog](https://keepachangelog.com): a
`## <version> - <date>` heading per release, `### Added` / `### Changed` / `### Fixed` / `### Removed` groups, one line per
entry; `## Unreleased` is not shown. It shows the latest three installed versions (nothing newer than the installed one;
**Show all versions** adds the rest) and, while an update is available, the new versions on top, marked as not installed, taken from the CHANGELOG file the release's tag has in
its repository (the release text on GitHub when the repository has none).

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
    "default": "pwsh", "maxLength": 260 }
]
```

| `type` | control | stored text (`settingGet`) |
|---|---|---|
| `bool` | switch | `"true"` / `"false"` |
| `choice` | radio buttons, one per entry of `options` | the chosen option's `value` |
| `int` | number box, `min`..`max` | the integer, e.g. `"4"` |
| `button` (Cubays 1.3.0) | push button; [below](#buttons-and-live-choices) | none |
| `text` | text field (Cubase's `text-entry`), showing what `settingGet` returns (the default while nothing is stored) | the text, e.g. `"pwsh"` |

`label` (and the optional `hint`, shown as the tooltip) take `en` and `zh`; a missing `zh` shows the
English text. An `int` may also carry `units` (same form, at most 64 bytes), the suffix of its number
box (`"ms"`, `{"en": "steps", "zh": "步"}`). `default` is what the page shows while nothing is stored (a
choice falls back to its first option; an `int` defaults to `min`, clamped to `min`..`max`). Stored text is
read leniently: whitespace is ignored and case does not matter (`" True "`, `"TEMPLATE"`), an `int` is its
leading digits (`"4px"` is 4) clamped to `min`..`max`; text that matches nothing shows the default. Read
your values the same way; the page itself always writes the exact forms in the table. The core never
interprets keys: values go to the mod's `settings\<id>.json`, the same file and keys `settingGet` /
`settingSet` use. An entry with an unknown `type`, no `key`, a `choice` without usable `options` (or `"liveOptions"`, below), an `int`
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

#### Tab lights

For canvas tabs in a Cubays strip, include <cubays/service_tab_light.h> and call cuGetTabLightApi(host) on the UI thread.
If available, call api->set(host, tabId, CU_LIGHT_WORKING) at the start of a task and CU_LIGHT_IDLE at the end.
The host animates the working light. Set only on transitions. Each mod controls its own tabs. Unloading clears the light.
Native and hidden tabs have no strip indicator.

### Buttons and live choices

New in Cubays 1.3.0 (`minCubays` `1.3.0-pre.3`); an older core skips both entries (logged) and shows the others.

```json
{ "key": "add", "type": "button", "label": { "en": "Add Sample…", "zh": "添加采样…" }, "hint": { "en": "Opens a file" } },
{ "key": "sample", "type": "choice", "liveOptions": true, "label": { "en": "Sample", "zh": "采样" },
  "empty": { "en": "No sample yet.", "zh": "还没有采样。" } }
```

- **`button`**: `label` is its caption, `hint` its tooltip; it stores nothing. A click runs the mod's `settingSubscribe` callback with
  the button's key. The callback may open a file dialog or a question box: until it returns, further clicks on this mod's buttons
  do nothing. Buttons declared one after the other share a row, three at most. They are on the page only while the mod is switched on.
- **`choice` with `"liveOptions": true`**: radio buttons like any choice, but the mod supplies the options while it runs, for a list of
  files or devices. Hand over the whole list in `CubaysModMain` and whenever it changes; an open page follows:

```cpp
#include <cubays/service_settings.h>             // cubays.exp.settings v1, experimental; UI thread only

const CuSettingsApi* st = cuGetSettingsApi(H);   // NULL on an older core
CuSettingOption o[] = { { "kick.wav", "Kick" }, { "snare.wav", "Snare" } };   // value, label: copied by the call
if (st) st->setOptions(H, "sample", o, 2);
```

  A value is compared exactly (at most 512 bytes, none twice), a label is shown as it is in every language and cut to 256 bytes; keep it
  short, it has one line. At most 256 options (`CU_SETTINGS_MAX_OPTIONS`); a page stays handy up to about 30, so declare a long list
  last. The chosen value is read, set and subscribed to like that of any choice. There is no `default`: while nothing is stored, or the
  stored value is not among the options any more, the page shows the first one, so take the first one too. With no options the page
  shows the `empty` text. The list stays on the page while the mod is switched off or reloads, until Cubase quits.
- **Restore Defaults** leaves both alone.

**Restore Defaults** (Cubays 1.2.0). A mod row that shows settings ends with a **Restore Defaults…** button, and so does Cubays'
own section (Mods tab, automatic updates, install target, check frequency, download mirrors; a mod's own Auto update switch is on
its row and stays). It asks first, naming the mod (Cancel is the default), then takes every setting the mod declares in `mod.json`
out of `settings\<id>.json`, so each reads as its declared default again and follows a later change of the default (the way a
`text` setting equal to its default is stored as `""`). What it leaves alone: keys the mod keeps on its own under names it did not
declare (window sizes, dividers, last choices), its key commands and its project data. A missing settings file has nothing to
restore, and a file that cannot be read as a JSON object is never overwritten (the page says it could not restore).

A mod sees it like a change on the page: `settingSubscribe` runs on Cubase's UI thread once for each setting whose value changed, and
`settingGetInt` / `settingGetBool` / `settingGet` of a `text` setting return the default from then on, so a mod that follows
`settingSubscribe` takes the defaults without a restart. A plain `settingGet` of any other declared key returns `-1` once its key is gone,
as for a setting nobody changed: pass your own default for `-1`, or use the typed getters. The button shows only while something differs
from its default (a stored value equal to the default counts as the default); otherwise a line says everything is at its default.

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

Who undoes what, at unload and after a failed start (see *Native entry points*):

| The core drops | `CubaysModExit` (and the mod's own failure path) undoes |
|---|---|
| event and setting subscriptions, key command handlers, service registrations, pictures loaded with `cubays.exp.image` and those shown with `cubays.exp.backdrop`, frames of `cubays.exp.marks`, the watch of `cubays.exp.meters`, popups of `cubays.exp.popup`, tab and Inspector section views (they show a placeholder until the same id is registered again), top-bar popups, embedded GUIs and child views it hosts for the mod, `postToUi` work that has not run, the mod's code patches | worker threads, Win32 timers, windows and other resources the mod created itself, hooks it placed in other DLLs, Cubase objects it changed through a touchpoint, and its own state |

Work queued with `postToUi` that is dropped is never called, so a context allocated for it must be freed by the mod's
teardown too, not only by the task.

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

`host->apiVersion` is `CUBAYS_API_VERSION` (4): the CuHost layout generation. Fields that fill a slot inside the
table's size do not change it; they sit past the 1.0 ones and are found with `CU_HOST_HAS_FN`, which reads
`host->structSize`. The number is bumped when the table's layout changes so that an older mod would call the wrong
function, and when the table grows past its size: 2 is the merged layout (the zone, child-view, floating-window and
Quick Controls functions from byte 976 on, size 1232; the a-combo and zones-core builds that put other functions there
are generation 1), 3 adds the track Inspector section functions from byte 1232 on and 32 reserved slots after them
(Cubays 0.6.0, size 1520): later 0.6.x functions take those slots, so they are NULL on an older 0.6.x core
(`CU_HOST_HAS_FN`) and the generation stays 3 until they are used up.
4 adds the skin-extension and Edit History functions from byte 1520 on and 32 reserved slots after them (Cubays 0.16.0,
size 1864).

Every C++ mod built with this header exports `CubaysModApi` (the number it was built against, nothing to write in
the mod). The loader reads it before `CubaysModMain`: a number above the loader's is refused (Settings > Mods shows
why). The rule for every generation G below the loader's (none exported = 1): the mod gets a host table with
`apiVersion` G whose `structSize` is what generation G and the loader's agree on (`CU_HOST_COMMON_SIZE_GEN(G)`: 976 for
generation 1, the merged layout's start; 1232 for generation 2, 1520 for generation 3) and every byte from there on zeroed, so a function pointer that is not
valid for it reads as NULL even for a mod that tests the pointer itself instead of `CU_HOST_HAS_FN`. It falls back
or declines. `CU_HOST_HAS` / `CU_HOST_HAS_FN` also compare `apiVersion` with the generation that introduced the field
(`CU_HOST_FIELD_GEN`), so a new mod on an older loader finds a newer function missing. A change that moves or
reuses a slot, or grows the table, bumps `CUBAYS_API_VERSION` and, in the same commit, extends `CU_HOST_COMMON_SIZE_GEN` and
`CU_HOST_FIELD_GEN` in `cubays.h` with a row for the new generation (`makeHostTable` applies them, nothing there changes).

**Start order and a failed start.** Check first what changes nothing: every post-1.0 function the mod calls
(`CU_HOST_HAS_FN`), the services it needs, and, for a mod with internals, the trust check and every touchpoint resolved.
Then register. Hooks and code patches go in last, after everything that can fail, and every detour starts with a live
gate (set when the start succeeded, cleared first in the teardown) so that it calls straight through while the mod is
inactive or stopping.

The hooks `CubaysModMain` installs on its own thread become active together, in one freeze of Cubase's threads (one freeze
costs 100 ms or more, whatever the number of hooks). `hook` / `hookSymbol` returns 0 with `original` ready to call, and the
Cubase function runs without the hook until the first of: the mod calls `subscribe`, `settingSubscribe`,
`commandSetHandler` or `postToUi`; it calls [`enableHooks`](#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread);
code is patched (`patchCode`, `patchSymbol`, `repatchCodeBatch`); the core or another mod or thread installs a hook;
`CubaysModMain` returns 0. Hooks installed after that, still in the start, wait again. A start that needs its hooks active
(it writes a value into Cubase that they must handle) calls `enableHooks` first and returns non-zero when it answers -1. On
a core before 1.3.0 each hook is active when `hook` returns. The variable `original` points to must live as long as the
hook: a global, not a local of `CubaysModMain`.

A non-zero return keeps the mod inactive: Settings > Mods shows that it did not start, the mod's own log line says why. A
start whose hooks could not be enabled has failed too, whatever it returns. Then:

- A mod that never called `hook` or `hookSymbol` and has no code patch left: the core drops what it registered, calls
  `CubaysModExit` and unloads the DLL. Code patches are reverted first; if one cannot be, the mod is treated as below.
- A mod that called `hook` or `hookSymbol` (even one that failed): an active hook cannot be removed, so the DLL stays mapped
  until Cubase exits and `CubaysModExit` is **not** called; the core drops what the mod registered and calls it no more. Its
  hooks that were not active yet are removed and their `original` set to `NULL`. The mod's failure path runs its own teardown
  before it returns, and the detours of its active hooks stay in place behind the closed gate.
- A zone tab or Inspector section registered by the failed start for the first time is removed; one that existed before
  keeps its place and shows a placeholder until a start registers the same id again. A mod does not unregister its tabs
  on a failure.

Build with MSVC x64, `/MD`, release STL (`_ITERATOR_DEBUG_LEVEL=0`), and `NOMINMAX` if you include
`<windows.h>`. `CubaysModMain` runs on the UI thread right after Cubase started its services: the skin
is loaded, no project window exists yet.

Functions that act on behalf of the mod (`log`, `settingGet/Set`, `zoneTabRegister`, `hook`,
`hookSymbol`) take the mod's own `CuHost*` as their first argument; that is how the loader knows which
mod is calling (settings file, log tag, tab owner).

## API by category

The host table (`CuHost`) is described below by what you want to do, not by when a function was added. To find the
function for a task, start with [API-INDEX.md](API-INDEX.md): one row per task, with the function names and the section
here that explains them.

| Category | What it covers |
|---|---|
| Basics | logging, the UI work queue, events, translation, the callback rules |
| UI placement | zone tabs, Inspector sections, embedded plug-in GUIs, plug-in top bar, child views, floating windows |
| Drawing | canvas state and input, style colours and fonts, draw calls, tooltips |
| Skin | skin XML templates, controllers and values, template extensions |
| Tracks and plug-ins | tracks, inserts, parameters, Quick Controls, modulators |
| Project | project folder, the active project file (service), per-project data, Edit History |
| Editing | tracks, parts, notes, audio events, selection, automation, colour (services) |
| Commands | key commands |
| Services | the service tables: how to get one and guard its functions; each service belongs to the category it serves |
| Internals | symbols, hooks, code patches, the `cubays.internals` checks, a mod's own internals |

The older layer names still appear in the text: layer 1 is skin XML (*Skin*), layer 2 is the services (every category
except *Skin* and *Internals*, the core services included), layer 3 is *Internals*. Prefer layer 2. A mod that uses
core services but no internals needs no adapter, no touchpoint table and no `cubase` list.

## Basics

### Host table, logging and work queue

`host` is the `CuHost*` that `CubaysModMain` receives. Keep it: every call that acts on behalf of the mod takes it back as
`self`. Its first fields describe the load: `apiVersion` (the layout generation, see *Native entry points*),
`structSize`, `hostVersion` (Cubase's file version, e.g. `16.0.10.208`), `modId` and `modDir` (the mod folder, UTF-16;
see the `dll` row of *mod.json*).

- `log(self, level, fmt, ...)` writes one printf-style line to the Cubays log, tagged with the mod id. Levels:
  `CU_LOG_DEBUG`, `CU_LOG_INFO`, `CU_LOG_WARN`, `CU_LOG_ERROR` (any other value is logged as INFO). Any thread.
  DEBUG lines are written only when the log level is `debug`: the environment variable `CUBAYS_LOG_LEVEL=debug` set
  before Cubase starts, or `"logLevel": "debug"` in `style.json` (see *Loader configuration*); the variable wins.
- `postToUi(self, fn, ctx)` runs `fn(ctx)` later on Cubase's UI thread. Any thread. It never runs inside the call (see
  *Callback and event delivery*), and work that has not run when the mod unloads is dropped.
- `settingGet`, `settingSet`, `settingGetInt`, `settingSetInt`, `settingGetBool`, `settingSetBool`, `settingSubscribe` and
  `settingUnsubscribe` are described in *Settings page*.
- `subscribe` and `unsubscribe` are described in *Events* below.
- `cubaseTranslate` is described in *Cubase localization* below.

### Events

`subscribe(self, fn, user)` registers `fn(user, event)` and returns a token (`> 0`), or `0` when `fn` is `NULL`. The event
is a `CuEvent`; it says only that something changed, so read again what you show (the model sections say which calls).
`unsubscribe(token)` removes that subscription and does nothing for a token that is not registered. All of a mod's
subscriptions are also dropped when it unloads (the first step of the unload order, see *Hot reload*). Events arrive on the UI thread, deferred (see
*Callback and event delivery*).

| Event | Meaning | Sent to | Details |
|---|---|---|---|
| `CU_EVENT_ACTIVE_TRACK_CHANGED` | the selection moved to another track | every subscriber | *Model* |
| `CU_EVENT_INSERTS_CHANGED` | an insert or modulator slot was added, removed, swapped or moved; a plug-in was renamed, loaded or unloaded; bypass or active changed | every subscriber | *Model* |
| `CU_EVENT_PROJECT_CHANGED` | the active project switched or closed | every subscriber | *Model*, *Per-project data* |
| `CU_EVENT_SHUTDOWN` | Cubase is shutting down | every subscriber | *Callback and event delivery* |
| `CU_EVENT_INSERT_TOPBAR_CHANGED` | an insert's top-bar state changed | every subscriber (the core watches the top bar only while a mod uses a top-bar function) | *Plug-in window top-bar controls* |
| `CU_EVENT_TRACKS_CHANGED` | a listed or watched track changed, or the track list did | mods that called `trackList`, `trackInfo` or `trackWatch` | *Every track* |
| `CU_EVENT_TRACK_QC_CHANGED` | a track Quick Control was assigned or cleared, or its learn changed | mods that called a `trackQc` function | *Track Quick Controls* |
| `CU_EVENT_PROJECT_DATA_CLEARED` | the user cleared this mod's per-project data | that mod only | *Per-project data* |
| `CU_EVENT_MODULATIONS_CHANGED` | a modulation connection was made, removed or changed | mods that called a modulation function | *Modulation connections* |
| `CU_EVENT_PROJECT_FILE_CHANGED` | the active project is now another file (first save, Save As, ...) | mods that called `projectDataGet` / `Set` / `Delete` | *Per-project data* |
| `CU_EVENT_MOD_PANEL_CLOSED` | Cubase closed a Modulators panel this mod opened | that mod only | *Track Modulators panel* |
| `CU_EVENT_PARAMS_CHANGED` | a plug-in's parameter list may have changed | mods that called `paramInfo(insert, CU_PARAM_GENERATION, NULL)` | *Model* |

### Callback and event delivery

**Callback & event-delivery contract:**
- **Deferred (never re-entrant):** `CU_EVENT_PROJECT_CHANGED`, `CU_EVENT_ACTIVE_TRACK_CHANGED`,
  `CU_EVENT_INSERTS_CHANGED`, `CU_EVENT_INSERT_TOPBAR_CHANGED`, `CU_EVENT_PARAMS_CHANGED`, and
  `postToUi` tasks never run
  synchronously inside a host call (`activeTrack`, `paramGet`, `setInsertActive`, `embedOpen`,
  `insertTopbarState`, ...) or while any mod callback (`paint`, `mouse`, `key`, `timer`, `onEvent`,
  `onEmbed`, `onVisibility`, ...) is on the stack. Pending model changes coalesce and fire on the UI
  thread immediately after the outermost mod callback unwinds.
- **Model calls** follow the two-class contract in *Model* below.
- **Synchronous (lifecycle-critical):** `CuEmbedEventFn` (`CU_EMBED_CLOSED_*`, `CU_EMBED_RESIZED`),
  `CuCanvasVisibilityFn`, `CuCanvasClass.resized` / `detached` / `destroyed`, and `CU_EVENT_SHUTDOWN`
  run synchronously so mods release handles and views before Cubase destroys or persists native
  objects. When calling APIs that can trigger synchronous teardown (`embedOpen`, `embedClose`,
  `embedSetBounds`, `zoneHeightRelease`, modal menus), snapshot your view/embed containers and
  re-check view liveness afterward.

### Cubase localization

- **Cubase localization (check `CU_HOST_HAS_FN`):**
  - `cubaseTranslate(englishKey, buf, cap)`: looks up an English UI string in Cubase's live
    `Translator` across all Cubase UI languages (returns UTF-8 length; returns `englishKey`
    unchanged when Cubase has no translation or is in English). Use this for Cubase's own button
    labels/tooltips (e.g. `"Activate Effect"`, `"Bypass Effect"`, `"Read Automation"`) and fall
    back to English source + Cubays i18n when Cubase does not define the string.

## UI placement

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
- **Left Zone focus and keys:** both Left Zone columns are `no-default-focus` zones: clicking them never moves Cubase's white zone frame there (same for Cubase's own Inspector). Keys reach a canvas's `key` callback, and returning 1 keeps them from Cubase's key commands, while Cubase hands them to the tab's view (its own window has the focus). Every zone, as in Cubase's own panels: a click in a panel does not stop keys bound to Cubase key commands from reaching Cubase (Space starts the transport); only a text field being edited takes them. Once the canvas's own window has the Win32 focus (after a click in it), Cubase runs a bound key's command before the canvas sees the press. A mod that draws its own text field turns on the core's text input while the field shows its caret (`canvasTextInput`, Cubays 1.0.0: see *Text input* in *Canvas state and input*); otherwise it uses a native text field (a `"text"` setting on Settings > Mods, Cubase's own field) or a native child view with an `Edit` control (`CuChildView`, or a floating window: see *Keys* under the floating window).

Every project window that shows the tab gets its own canvas from the same class. Keep per-window
state with `canvasSetData(c, ptr)` in `created` and free it in `destroyed`.

A canvas tab appears in that zone's **Cubays** host tab, as one entry of its sub-tab strip, so a
dozen mods never crowd Cubase's own tab bar. The user orders, hides and pops tabs out there
(drag a tab, or right-click the strip for Set up Tabs / 设置标签); a popped-out tab becomes a
real Cubase zone tab. The mod's code is the same either way. Template tabs (`templateName`) are
always real Cubase tabs. The canvas is a child surface hosted like a plugin view.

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
- **Unregister:** `inspectorSectionUnregister(self, id)` removes the section with that id of this mod (an id that is
  unknown or another mod's is ignored). Open Inspectors drop it at once.
- **Ids:** section ids and zone tab ids are one namespace (both live under `project:leftzone:<id>`
  in Cubase's zone registry), whichever zone the tab is in: a section cannot take a registered tab's
  id (-5), a tab cannot take a section's (`zoneTabRegisterIn` -7), and `inspectoraudio` (Cubase's
  section list) is neither. Start ids with the mod id or name, and never change one once published: Cubase keeps a
  tab's and a section's place under it.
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
- **Modulation Connections drawer:** `insertModDrawerSet(self, ins, canvas, &rect, &clip)` hosts Cubase's own Modulation
  Connections view (the drawer under a plug-in window's top bar) in a child window of `canvas`. It fills `rect` and is
  visible only inside `clip` (both canvas DIPs); an empty clip hides it and leaves it open. The first call opens it, later
  calls move or resize it: call it again whenever the card moves, scrolls or is clipped. Cubase draws the content, the
  mod only places it. It returns `1` = open and `-1` = nothing is open: not on the UI thread, `ins` not live, `rect`
  smaller than 1 DIP, the insert does not support modulation (`supportsModulation` in `insertTopbarState`), or another
  mod has the drawer open. `insertModDrawerClose(self, ins)` closes this mod's drawer. `insertModDrawerOpen(self, ins)` is
  `1` while the drawer of `ins` is open for the calling mod, else `0`: the core closes it when the insert goes away, the
  track or project changes, the canvas is hidden, or the mod unloads or faults, so ask again instead of keeping a flag.
  The three pointers are `NULL` where this Cubase build cannot host the drawer.

### Managed native child views and floating windows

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
- **Destroying:** `childViewDestroy(view)` (UI thread only: elsewhere it logs an error and does nothing) ends the view
  now: its dock host window and its private parking window are destroyed, and so is any native child `HWND` still parked
  there, so reparent or destroy your own `HWND` first if you need it. A handle already destroyed is ignored. After it,
  `childViewSetBounds` and the other child-view calls on that handle do nothing.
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
  (or `NULL` once destroyed); `floatWindowSetAlwaysOnTop(win, on)` (guard with `CU_HOST_HAS_FN`)
  toggles whether the window stays above Cubase's windows (owned, no taskbar button, no
  `WS_EX_TOPMOST`) or acts as an ordinary unowned window with a taskbar button that can go behind
  the project window; `floatWindowDestroy(win)` parks any attached `CuChildView` before
  destroying the window. Destroy floating windows in `CubaysModExit`; handles are monotonic and
  never reused after destruction.
- Keys: while focus is in a floating window (or a child view in it) Cubase does not handle key
  presses, so neither Cubays key commands nor Cubase shortcuts fire there; they go to the focused
  window only (Cubase routes keys only from its own windows and their children). An editor window
  and a taskbar window (below) forward the keys their canvas does not consume to the project window.

#### Taskbar windows (`CU_FLOATWIN_TASKBAR`)

A window for the whole Cubase session, such as a browser: `fd.flags = CU_FLOATWIN_TASKBAR` (from 1.3.0; an older core
ignores the flag and makes the owned window above).

- It has its own button, title and thumbnail in the taskbar group of Cubase, also while it is minimised. The icon is
  Cubase's; `WM_SETICON` to `floatWindowHwnd(win)` sets another.
- It stays above the project window of the active project, as the owned window does. It opens with only the Hub open and
  stays as it is, canvas and child views included, when projects are opened, closed or switched. `onDestroyed` comes only
  when Cubase shuts down.
- While the project window is minimised, or without a project, it has no owner and stays on the screen (Windows hides what
  a minimised window owns, and the taskbar button with it). So `GetWindow(hwnd, GW_OWNER)` may be `NULL` and changes.
- Keys the canvas does not consume go to Cubase as described for editor windows, without a project to the Hub. A child
  view with its own keyboard input (a web view) sends the key messages it does not use to `floatWindowHwnd(win)`; they
  take the same way.
- `canvas` and `rectKey` work as for editor windows. Cubase's prompts do not disable the window.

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
  another project's, `-1` when that cannot be told. The core asks Cubase for the window of its active project at
  each call; while no project is active (for a moment at a switch) it answers from the project windows on the
  screen. A click on another project window does not change it, Cubase's own activation does. Right after a
  project is opened, until its window exists, the answer is `-1`. Insert Rack uses it to give the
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
  `WM_CLOSE` meanwhile is ignored). With no dialog or menu of its own open it closes at once, also while Cubase's
  progress window has it disabled (a project switch). `floatWindowDestroy` (or an `onClose` that returns `0`), and the mod being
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
  the project window of Cubase's active project. `floatWindowCreate` returns `NULL` when there is no project
  window, also while a project that is being opened has none yet; the core never attaches an editor window to MixConsole or another editor.

## Drawing

A canvas (`CuCanvas`) is the drawing surface of a zone tab, a track Inspector section, a floating window or a popup. Your
`CuCanvasClass` callbacks receive it, and one class can back several live canvases (one per project window). Everything
below is in canvas DIPs (device-independent pixels); colours are `0xAARRGGBB`.

To look at a canvas without Cubase, build `cubays-preview` from the [Cubays repository](https://github.com/Cubays/cubays/blob/main/tools/preview/README.md): it draws your mod's canvas from a scene file, as PNG files or in a live window.

### Canvas state and input

- `canvasBounds(c)` returns the canvas size as a `CuRect` with `x` and `y` of 0 (a `NULL` canvas gives an empty rect).
  Lay out from it in `paint` and `resized`.
- `canvasUser(c)` returns the `user` pointer of the `CuCanvasClass` that made the canvas.
- `canvasSetData(c, ptr)` and `canvasData(c)` keep one pointer of your own per canvas (per-window state): set it in
  `created`, free it in `destroyed`. The core never reads it.
- `canvasInvalidate(c)` asks for a repaint. `paint` runs later, not inside the call, and several requests give one
  repaint.
- `canvasCaptureMouse(c, on)`: `on` non-zero sends all mouse input to the canvas until you release it with `on` = 0 (use it
  for drags). When something else takes the capture away (a popup, Alt-Tab) you get `CU_MOUSE_CAPTURE_LOST`; releasing it
  yourself does not send that event.
- `canvasFocus(c)` gives the canvas's window the keyboard focus. Keys then reach the `key` callback (see *Left Zone focus
  and keys* in *Zone tabs*).
- `canvasSetCursor(c, cursor)` picks the mouse cursor shown over the canvas itself (not over an embedded plug-in GUI):
  `0` arrow, `1` hand, `2` text I-beam, `3` resize north-south, `4` resize west-east, `5` resize north-west to south-east;
  any other value is the arrow. It stays set until you change it, so set it from `mouse` on every move.
- `canvasVisible`, `canvasSetVisibilityCallback`, `canvasZone`, `canvasFloatWindow` and `canvasInActiveProject` are
  described in *Embedded plug-in GUIs and Lower Zone height*, *Zone tabs* and *Editor windows*.
- **Text input (Cubays 1.0.0, check `CU_HOST_HAS_FN(H, canvasTextInput)`):**
  `canvasTextInput(c, on, caretDip)` lets a text field the mod draws on a docked canvas (zone tab, track Inspector
  section) take typing that Cubase would otherwise run as key commands (`e` opening Channel Settings, Space starting
  playback). Call it with `on = 1` when the field gets its caret (a click in it) and again whenever the caret moves,
  with `caretDip` the caret's rect in canvas DIPs (x at the caret, y / h the line; `NULL` keeps the last one); call it
  with `on = 0` when the field is left by the mod's own rules (Enter, Esc, Tab, a click elsewhere in the canvas).
  Returns 1 while input is on for `c`.
  - **Keys and text** keep arriving through the class's `key` callback (`vkey` presses, then `ch` text, surrogate pairs
    joined; IME results arrive as committed `ch` text once, never the composition). While input is on, no key goes on
    to Cubase, as in Cubase's own text fields (track rename): a key the field does not use (Ctrl+S, F-keys, an unused
    arrow) does nothing until input ends, whatever `key` returns; Alt+letter never reaches `key` and opens no menu.
  - **The core ends input itself** on a click anywhere else in Cubase's window (also on views that never take the
    focus), when another window takes the focus, when Cubase is deactivated or a modal dialog or a menu opens, when the
    canvas is hidden or detached (tab, zone or project switch), before the mod is unloaded or reloaded, and at shutdown; it then
    calls the class's `focus(c, 0)` (not for the mod's own `on = 0`), so clear the field's caret there. Clicks in the
    canvas itself are the mod's: input stays on until the mod ends it. When input ends, the keyboard focus goes back
    to the canvas (the mod's own end) or to Cubase's window, never taking the foreground from another app; every
    Cubase shortcut works again at once.
  - **Not needed / refused:** a window canvas or popup already gets every key (returns 0); a hidden canvas, a Cubase
    window that is not the active one, or a call off the UI thread return 0 and nothing changes. On an older core
    (`CU_HOST_HAS_FN` false) keep the old behaviour: keys bound in Cubase reach Cubase.
  - The core does it with a hidden window of class `Edit` (Cubase's key pre-dispatch leaves focused `Edit` windows
    alone) that it owns and ends on every exit path; the mod sets no Windows hook, subclass or exception handler.

### Draw calls

Draw only inside `paint`, with the canvas that callback received: outside it every draw call does nothing. The canvas is
cleared to `CU_COL_BACKGROUND` before `paint` runs.

| Call | What it draws |
|---|---|
| `drawFillRect(c, r, col, radius)` | a filled rectangle; `radius` > 0 rounds the corners |
| `drawStrokeRect(c, r, col, radius, width)` | an outline `width` DIPs wide, drawn inside `r` (inset by half the width) |
| `drawLine(c, a, b, col, width)` | a line from point `a` to point `b` |
| `drawArc(c, center, radius, startDeg, sweepDeg, col, width)` | an arc with round ends; 0 degrees is 12 o'clock and a positive sweep runs clockwise; a sweep of 359.9 degrees or more is a full circle, one under 0.01 degrees draws nothing |
| `drawCircle(c, center, radius, col, filled, width)` | `filled` non-zero: a disc (`width` is ignored); otherwise a ring `width` wide |
| `drawText(c, r, utf8, font, col, align)` | one line of UTF-8 text, centred vertically in `r`, never wrapped, clipped to `r` with an ellipsis; `align` is `CU_ALIGN_LEFT`, `CU_ALIGN_CENTER` or `CU_ALIGN_RIGHT`; `font` is a `CuFontRole` |
| `drawTextRotated(c, r, utf8, font, col)` | the same, left aligned, turned a quarter turn counter-clockwise: it starts at the bottom edge of `r` and reads upward |
| `drawIcon(c, r, glyph, col, size)` | one glyph of the Steinberg Icons font (`glyph` from `iconGlyph`; 0 draws nothing) at `size` DIPs (`<= 0`: the default icon size), centred in `r` |
| a picture from a file | not a `CuHost` function: the service [`cubays.exp.image`](#cubaysexpimage-v1-cubaysservice_imageh-experimental) |
| `measureText(c, utf8, font)` | the width in DIPs the text needs on one line, trailing blanks included (0 when the font is not available): size and align controls with it before `drawText` |
| `pushClip(c, r)` and `popClip(c)` | limit drawing to the rectangle `r` until the matching `popClip`; clips nest; a `popClip` without a `pushClip` does nothing, and clips still open when `paint` returns are popped for you |

### Style: colours, fonts and icons

Draw with the style API so mods look like Cubase:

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

### Canvas callbacks and tooltips

Callbacks: `paint`, `resized`, `mouse` (MOVE carries the held buttons; `CU_MOUSE_CAPTURE_LOST`
means a drag was interrupted), `key` (Windows VK codes + UTF-32 text; return 1 to consume: the
core does not hand that key on as a Cubase key command. Keys bound to Cubase key commands still go to
Cubase as in Cubase's own panels, so for typing text turn on *Text input* in *Canvas state and input*: see also *Left Zone focus and keys* in *Zone tabs*),
`focus`, `timer` (~30 Hz as long as the canvas exists, hidden or not), `created`,
`detached`, `destroyed`.

- **Canvas tooltips (check `CU_HOST_HAS_FN`):**
  - `canvasSetTooltip(c, utf8, anchorDip)`: sets or clears (`NULL` / `""`) the hover tooltip for
    canvas `c`. When `anchorDip` is non-NULL, the tooltip anchors to that control rect in canvas
    DIPs; otherwise it positions near the cursor. The core owns the Cubase-styled popup window,
    hover delay, rapid-switch reshow, DPI scaling, work-area clamping, and automatic dismissal on
    mouse leave / click / wheel / key / canvas hide / unload.

## Skin (layer 1, experimental)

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

### Skin fragments, conditions and controllers

- `skinAddXml(utf8Xml)` merges an XML fragment into Cubase's live skin at run time (the same merge as the `"skin"` files
  of `mod.json`). It returns `0` when every `<template>` the fragment declares is in the skin afterwards and `-1` when one
  is missing or the skin is not reachable: Cubase skips a fragment it cannot parse without any error, so the core judges by
  the templates. Use unique template names (prefix with your id); existing templates are not replaced.
- `skinHasTemplate(name)` is `1` when the skin has a template of that name, else `0`.
- `skinDefineCondition(name)` defines a global skin condition by name, the way the core defines `cubays`. It has no result.
- `skinCreateView(templateName, controller)` builds a view from a template with the controller its `name=` bindings use
  (`NULL` when the template or the skin is not available). Use it for a template tab's content or from a named view
  factory (*Extending Cubase skin templates and named views*).
- `controllerCreate(self, &cls)` makes a skin controller: a Cubase value container that the template's `name=` bindings and
  `<variant condition>` find. `cls->created` runs before the call returns (add the values there); `cls->onValue(tag)` runs
  when the user changes a value; `cls->checkCondition(name)` answers `<variant condition>` (`-1` = unknown); `cls->destroyed`
  runs once, when Cubase destroys the controller or the mod unloads (after an unload, controllers still inside Cubase views
  stay alive but stop calling the mod). It returns `NULL` when `cls` is `NULL` or Cubase's container is not available
  (logged).
- `controllerRelease(c)` gives up the mod's hold on the controller; the core's wrapper is deleted when Cubase destroys the
  underlying object, which runs `destroyed`.
- `controllerUser(c)` returns the `user` pointer of the `CuControllerClass` (`NULL` for a `NULL` controller).
- On/off values: `valueAdd(c, tag, name)` adds a value that on/off widgets (`onoff-switch`, `check-box`, an
  `exclusive-group` of 2) bind to with `name=`; it returns `0`, `-1` for a `NULL` controller or name, and `-2` when Cubase
  refuses it. `valueGetBool(c, tag)` returns `1` or `0` (`0` for a tag that was not added). `valueSetBool(c, tag, on)` sets
  it (`on` non-zero = on) and does nothing for a tag that was not added.
- The other value types (`valueAddText` / `valueGetText` / `valueSetText`, `valueAddInt` / `valueGetInt` / `valueSetInt`)
  are described above and in *Extending Cubase skin templates and named views*.

### Extending Cubase skin templates and named views (Cubays 0.16.0)

Guard each function below with `CU_HOST_HAS_FN(host, fn)` (CuHost generation 4). All are UI thread only.

```cpp
CuSkinExtension ext{};
ext.structSize   = sizeof(ext);
ext.templateName = "ColorSelectorPopupPanel";
ext.anchor       = "<container>";
ext.where        = CU_SKIN_WRAP_ROW;
ext.xml          = "<view name=\"mymod.PickerSlot\" size=\"0,0,253,516\"/>";

int vh = H->skinViewRegister(H, "mymod.PickerSlot", onCreatePickerSlot, ctx);
int eh = H->skinTemplateExtend(H, &ext);   // > 0 handle; removed automatically on mod unload
```

- **`skinTemplateExtend(self, &ext)` / `skinTemplateRemove(self, handle)`:** extends a built-in Cubase skin `<template>` without duplicating or patching `skin.srf`. The core extracts the original `<template name="...">` from `skin.srf`, applies every active extension for that template in mod load order (then registration order), renames the composed copy to `cubays.<Template>.<n>`, merges it via `UIWizard::addXml`, and redirects `UIDescription::findTemplate` to the copy.
  - Anchor placement (`CuSkinWhere`): `ext.anchor` is the exact start of the anchored opening tag inside the template body (e.g. `"<variant condition=\"hasDefault\">"` or `"<container>"`). `CU_SKIN_BEFORE` / `CU_SKIN_AFTER` inserts `ext.xml` before or after the anchored element; `CU_SKIN_FIRST_CHILD` / `CU_SKIN_LAST_CHILD` inserts it inside that element (a self-closing anchor is refused); `CU_SKIN_WRAP_ROW` wraps the anchored element in `<container><flow-layout preset="row"/>...</container>` with `ext.xml` placed after it. Multiple mods may extend the same template; a later mod's anchor may sit inside an element wrapped by an earlier `CU_SKIN_WRAP_ROW`.
  - `ext.xml` must be an ASCII XML fragment (encode non-ASCII `title=` / `tip=` text with `skinText`).
  - Return codes: `> 0` handle; `< 0`: `-1` bad argument / unknown mod / unsupported `where` / wrong thread, `-2` template not found in `skin.srf`, `-3` anchor not found (or self-closing for `FIRST_CHILD`/`LAST_CHILD`, or missing matching end tag), `-4` merge failed (or fragment / composed result not well-formed), `-5` unavailable on this Cubase build.
  - Fail-closed and lifecycle: a failed registration does not alter the live template; skin reloads (`setDescription`) re-merge every active extension automatically; mod unload, reload, or fault removes the mod's extensions and rebuilds affected templates (reverting to Cubase's stock template when none remain).
- **`skinViewRegister(self, name, fn, user)` / `skinViewUnregister(self, handle)`:** registers a named view factory that Cubase invokes when instantiating `<view name="<name>" .../>` inside a skin template.
  - `name` must start with `<modid>.` (printable ASCII without `< > " ' & / \`, at most 256 bytes). Returns a `> 0` handle, or `< 0`: `-1` bad argument, missing `<modid>.` prefix, or name already actively registered; `-5` unavailable on this Cubase build or factory slot limit reached. Pass the handle to `skinViewUnregister(self, handle)`.
  - `fn(user, const CuSkinViewSite* site)` receives `site->name` (the registered name) and `site->controller` (Cubase's borrowed `IController*` the template is built against, valid for the call). Return a new Cubase `CuView` on each call (for example from `skinCreateView`), or `NULL` to decline (such as when `site->controller` is not the target controller). Cubase owns the returned view and destroys it with the enclosing template; never return the same view twice or return a view that is already embedded elsewhere. Returning `NULL` — as well as a fault, unregister, or mod unload — omits the `<view>` node altogether (no view inserted into the parent container, no `size=` preferred frame applied, and no flow-layout gap reserved), so a declined controller keeps Cubase's stock layout and window size (including under `CU_SKIN_WRAP_ROW`, where the single-child row wrapper has zero margins and zero gap). Only the declined `<view>` element itself is omitted: if sibling markup (such as a divider or extra controls) should disappear with the view, place it inside the view's own template rather than beside `<view>` in the extension fragment. (On a build where `UIWizard::createViewFromNode` is unavailable, declined views fall back to the core's `0x0` `cubays.EmptyView`.)
  - **Explicit `size=` rule:** every `<view>` tag in an extension fragment that instantiates a registered named view **must** carry an explicit non-empty `size="x,y,w,h"` attribute (e.g. `size="0,0,253,516"`). Cubase's named-view path gives a view without `size=` a `0,0,0,0` frame.
- **`valueSetText(c, tag, utf8)`:** sets the UTF-8 string of a `Binding::StringValue` added with `valueAddText`, updating bound `text-entry` / `text-search` widgets.
- **`colorSetPageRefresh(self)`:** refreshes Cubase's Settings Project Colors Setup page (`ColorSetPreferenceController`) after a mod modifies the project's `UColorSet`, rebuilding its slot parameters and live list if the page is open (no-op otherwise).

## Tracks and plug-ins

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

The calls the example uses, and the ones around them:

- `activeTrack()` returns the first selected audio-type track, or `NULL`. `trackName(t, buf, cap)` copies its name (UTF-8;
  `""` for a track that is gone).
- `insertCount(t)` counts the track's insert slots, empty ones included. `insertAt(t, slot)` returns the insert in a
  0-based slot, `NULL` for an empty one. `insertSlotIndex(ins)` is the slot of an insert (`-1` when it is gone or not on
  the active track). `insertName(ins, buf, cap)` copies its name.
- `insertBypassed(ins)` and `insertActive(ins)` read the slot's bypass and power switches (`1` / `0`);
  `setInsertBypassed(ins, on)` and `setInsertActive(ins, on)` change them.
- `openInsertEditor(ins)` opens Cubase's own plug-in window. `insertEditorShown(ins)` is `1` while that window is open (the
  state of the slot's "e" button) and `showInsertEditor(ins, show)` opens (`1`) or closes (`0`) it.
- `insertEditController(ins)` returns the plug-in's `Steinberg::Vst::IEditController*` (borrowed, never release it), or
  `NULL` for a plug-in that is not VST3 or not loaded.
- `paramCount(ins)` is the number of parameters (`0` for a gone or unloaded insert). `paramInfo(ins, index, &info)` fills a
  `CuParamInfo` (`id`, `title`, `shortTitle`, `units`, `stepCount`, `defaultNormalized`, `flags`) and returns `0`, or `-1`
  for a gone insert or a bad index. `paramGet(ins, id)` returns the normalized value (0..1; `0.0` for a gone insert).
- `paramBeginEdit`, `paramPerformEdit(ins, id, normalized)` and `paramEndEdit` make one gesture. They go through Cubase's
  component handler, so automation write, undo history and the plug-in's own GUI follow as they do for a knob in the plug-in.
  `normalized` is clamped to 0..1. Pair every `paramBeginEdit` with `paramEndEdit` (see below).

`paramToString(ins, id, normalized, buf, cap)` formats a normalized value (0..1) as the plug-in's own display text for
that parameter (VST3 `getParamStringByValue`), for example for a value you are about to set. It copies UTF-8 into `buf`
(never cutting a character in half) and returns the number of bytes copied (with `buf` `NULL` or `cap` 0, the length of the
text). It copies `""` and returns 0 when the insert is gone, has no controller or the plug-in cannot format the value.

To add or replace a plug-in, open Cubase's own plug-in selector for a slot position (empty slots
included) from a mouse handler; the user picks, Cubase loads it, and `CU_EVENT_INSERTS_CHANGED`
follows. The pointer is NULL on an older core and on Cubase builds where the selector is not
mapped, so test it (and hide your add buttons when it is NULL):

```cpp
if (H->insertOpenSelector) H->insertOpenSelector(t, slot);   // slot = 0-based position
```

`CuTrack` and `CuInsert` are **opaque handles**: never cast one or treat it as an address. A `CuTrack`
names one **track** (not its channel): the same handle across Disable / Enable Track, hiding, moving
into a folder and undo of a delete, while its project stays active; it is never reused for another track.
It ends when another project becomes active or the project closes: a project you switch back to has new handles.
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
- **Parameter list changes (`CU_EVENT_PARAMS_CHANGED`, Cubays 0.18.0):** deferred and **opt-in**.
  Fired when a live insert on the active or a watched track calls VST3
  `IComponentHandler::restartComponent` with `kReloadComponent`, `kParamTitlesChanged`, or
  `kParamIDMappingChanged` (non-live or unwatched effects are dropped; bursts are coalesced over
  a ~100 ms window so a spamming plug-in cannot flood mods). Sent only to mods that have called
  `paramInfo(insert, CU_PARAM_GENERATION, NULL)`, which returns a positive monotonic per-insert
  generation (or `-1` if the insert is not live or on cores older than `0.18.0`). Save that
  generation when you load an insert's parameters; on `CU_EVENT_PARAMS_CHANGED`, compare it again
  and re-query `paramCount` / `paramInfo` only for the inserts whose generation advanced.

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
  their folder). Hidden tracks and children of a collapsed folder are not listed: for those, the folders
  and the numbers see `trackListAll` of `cubays.exp.arrange` (1.3.0). Up to 1.2.x an open
  automation lane counted as a track of its own.
- **trackInfo** fills `flags` (`CU_TRACK_ENABLED`: has a channel; `CU_TRACK_HAS_INSERTS`,
  `CU_TRACK_SELECTED`, `CU_TRACK_LISTED`, `CU_TRACK_HAS_COLOR`), `colorArgb` and `type` (one
  `CuTrackType` bit; input / output tracks are `CU_TRACK_OTHER`). It returns 0 for a deleted track and
  for one that is **neither listed nor watched**: a mod that keeps showing a track while it is hidden
  or in a collapsed folder must watch it.
- **trackWatch(t, 1)** (counted per mod; `trackWatch(t, 0)` undoes one) keeps the track's snapshot
  and listeners: snapshot reads and live operations work on it as on the active track, also while it
  is hidden or in a collapsed folder. Only a listed track can be watched, and one
  that `trackListAll` gives and that has a channel with inserts: a hidden MIDI, folder or marker track
  cannot, and one of these that you watch reads as gone while it is off the list. -1 = refused. A watched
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

#### Plug-in Quick Controls (`insertQc*`)

Every plug-in has 8 Quick Control slots of its own: the data Cubase's Quick Controls strip, Focus Quick Controls and MIDI
Remote use, so an assignment made here shows there and the other way round. The functions work on an insert of the active
or a watched track. They are `NULL` where Cubase's Quick Controls node is not reachable, so guard each with
`CU_HOST_HAS_FN`. UI thread only (`-1` elsewhere). Each call reads Cubase again; nothing is cached. Cubase keeps no undo
for these changes and the project does not become modified. The track's own Quick Controls follow this section.

```cpp
CuQcSlot s[CU_QC_SLOTS];
s[0].structSize = sizeof(CuQcSlot);
int flags = 0;
int n = H->insertQcRead(ins, s, CU_QC_SLOTS, &flags);   // CU_QC_SLOTS, or -1: the insert is gone or has no Quick Controls
for (int i = 0; i < n; ++i)
    if (s[i].assigned) draw(s[i].name, s[i].value);      // empty slot: Cubase's "+"
H->insertQcAssign(ins, 2, paramId);                       // slot 3 drives this parameter of the insert
H->insertQcLearn(H, ins, 1);                              // Cubays-side learn: the next control the user touches
uint32_t id;
if (H->insertQcLearnPoll(H, ins, &id) == 1) H->insertQcAssign(ins, 2, id);   // poll, e.g. from a timer
```

- **insertQcRead** writes up to `cap` slots into `out` and returns their number (`CU_QC_SLOTS`), or `-1` when the insert is
  gone or has no Quick Controls. Set `out[0].structSize = sizeof(CuQcSlot)` first: it is the stride and what the core may
  write. A slot has `assigned`, `paramKnown` (the destination is a parameter of this insert and `paramId` is its VST3 ID;
  a destination that belongs to something else keeps its `name`, `assigned` = 1, `paramKnown` = 0), `style` (1 toggle,
  2 continuous, 3 discrete, 0 unknown), `name` and `value` (as Cubase's strip shows them). `flags` (optional) gets
  `CU_QC_FLAG_HAS_DEFAULTS` when "Get Default QCs from Plug-in" works for this plug-in.
- **insertQcAssign(ins, slot, paramId)** assigns the insert's own parameter to `slot` (0..7). A ParamID the plug-in does not
  have is refused. `0` = done, `-1` = refused or failed.
- **insertQcClear(ins, slot)** empties `slot`. `0` / `-1`.
- **insertQcGetDefaults(ins)** is "Get Default QCs from Plug-in": all 8 slots take the plug-in's defaults, with no
  confirmation (Cubase asks none). `0` = done, `1` = this plug-in has none, `-1` = failed.
- **insertQcRemoveAll(ins)** is "Remove All QC Assignments": empties all 8 slots with **no confirmation**. Cubase's own
  button asks "Do you really want to remove all Quick Control assignments?", so ask first. `0` / `-1`.
- **insertQcLearn(self, ins, on)** is a learn on the Cubays side (never Cubase's own `QCLearn`, which reopens Cubase's
  plug-in window and so closes an embed). `on` = 1 gives every parameter of the insert a listener, and a touch of a control
  in the plug-in's own GUI (embedded or not) queues its ParamID for `insertQcLearnPoll`; `on` = 0 ends it. The session also
  ends when the insert goes or changes, the track or project changes, and when the mod unloads. Gestures the same mod makes
  itself through `paramBeginEdit` are not touches. One gesture is one touch: after a touch is queued, "editing started" of
  other parameters is ignored while the gesture is young (500 ms after the touch, kept open by changes of the touched
  parameter, at most 3 s), and the touched parameter reporting again counts as the same gesture for 20 s: a control that
  drives several parameters, a preset load, a randomise and a control that reports at the press and again at the release
  all give one touch, the first. The session belongs to the calling mod: another mod's learn on the same insert is
  separate. `0` / `-1`.
- **insertQcLearnPoll(self, ins, &paramId)** takes the oldest queued touch: `1` = `*paramId` filled, `0` = none queued,
  `-1` = no learn session (never started, or it ended: read your state again).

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
  Switching it on ends a running modulation learn (`modulatorLearn`): one touch would feed both.
- **CU_EVENT_TRACK_QC_CHANGED** goes to mods that have called a `trackQc` function: a slot of the active
  or a watched track was assigned or cleared (by anyone: the Inspector, learn, MIDI Remote, a mod), or
  learn went on, off or to another slot. Values are not part of it: read them while you show them.
- Cubase keeps no undo for assignments (the same code as the plug-in's Quick Controls).
- **trackQcHeader** (Cubays 0.11.0; `NULL` on 0.10.0 and older) reads and writes the values behind the
  Inspector's Quick Controls header buttons, from Cubase on every call, with a fixed list of names:

```cpp
int32_t v = 0;
H->trackQcHeader(t, "QCReadAll", 0, &v);              // Read all: 1 = read automation on for the track's QC devices
v = 1;
H->trackQcHeader(t, "QCWriteAll", 1, &v);             // Write all on: Read all goes on with it (off leaves it on)
H->trackQcHeader(t, "supportSetDefaultFactoryQC", 0, &v);   // 1 on an instrument track, 0 on an audio track
v = 1;
H->trackQcHeader(t, "resetToDefault", 1, &v);         // Get Default QCs from Plug-in: no dialog, no undo
```

  `QCReadAll`, `QCWriteAll` and `QCActive` (the header's power button: one global value, not per track) read
  and write 0 / 1; `resetToDefault` is write-only (1) and refused while `supportSetDefaultFactoryQC` is not 1;
  `active` (a slot is assigned) and `supportSetDefaultFactoryQC` are read-only. Read all / Write all act on the
  devices that own the slots' parameters (a plug-in's own window follows on an audio track, not on an instrument
  track). Any other name, the wrong direction or a value not allowed returns -1 and is logged. None of these marks
  the project modified. Cubase's own Inspector buttons change them without an event: read them while you show them.

#### Track modulators (Cubays 0.10.0)

A track's modulators (Cubase's Modulators tab in the Lower Zone: LFO, Envelope Follower, ...) sit in
slots like its inserts, and a modulator is a `CuInsert`: `insertName`, `insertActive` / `insertBypassed`
and their setters, `insertEditController`, `param*` and `embedOpen` take it unchanged (the other insert
calls are untried on modulators). A track Quick Control can drive a modulator's parameter: then
`CuTrackQcSlot.insert` is that modulator. The functions work on the active track and on watched tracks; they are `NULL` on 0.9.0 and
older and where Cubase's modulator slots are not reachable, so guard each with `CU_HOST_HAS_FN`.
UI thread.

```cpp
int n = H->modulatorCount(t);                 // 0: this track has no modulators (MIDI, VCA, folder, disabled)
for (int i = 0; i < n; ++i) {
    CuInsert m = H->modulatorAt(t, i);       // NULL: empty slot
    if (m) drawCard(m);                      // insertName(m), insertBypassed(m), embedOpen(..., m, ...)
}
H->modulatorOpenSelector(t, firstEmpty);      // Cubase's selector with the modulator list: add or replace
H->modulatorMove(m, 0);                       // to modulator slot 1
H->modulatorRemove(m);
H->modulatorsOpenWindow(t);                   // Cubase's own Modulators window, pinned to t
H->modulatorLearn(m, 1);                      // the card's "+": the next parameter touched gets connected
bool learning = H->modulatorLearn(m, -1) == 1; // poll while you show the "+" lit
H->paramTouch(i, paramId);                    // a touch from your own UI, for any learn
```

- **modulatorCount** counts slots, empty ones included. Cubase gives every track that can have
  modulators a fixed number of slots, so a track with none yet still has slots: 0 means the track
  cannot have modulators. When no slot is empty, there is nothing to add to.
- **insertKind** tells a modulator (`CU_INSERT_KIND_MODULATOR`) from an insert. For a modulator
  `insertSlotIndex` is its modulator slot; `insertCount`, `insertAt` and `insertOpenSelector` are for
  inserts only.
- Adding, replacing, removing and moving a modulator (by anyone) is `CU_EVENT_INSERTS_CHANGED`, with
  the same handle rules as inserts: a handle stays while the plug-in instance stays.
- **modulatorRemove**, **modulatorMove** and **modulatorsRemoveAll** do what Cubase's own card menu
  does, a moment later (when no mod code runs, as Cubase does it): 0 means accepted, and the change
  arrives with `CU_EVENT_INSERTS_CHANGED`. -1: not a live modulator, a bad slot, or Cubase refuses it.
  `modulatorsRemoveAll` asks nothing: ask first, as Cubase does.
- **modulatorsBypassAll** bypasses or un-bypasses every modulator of the track.
- **modulatorsOpenWindow** opens Cubase's Modulators window pinned to the track (a watched track only
  while it is listed: not while hidden or inside a collapsed folder, -1 then) (connections, learn and
  everything else Cubase shows there); for a track that already has one, that window comes to front.
  Cubase owns it: it stays when the mod unloads, closes with the project, and if the track is deleted
  it shows the selected track, as Cubase's own window does.
- **modulatorLearn** is the "+" on Cubase's card: on = 1 switches Cubase's modulation learn on from
  the modulator's output, and the next parameter the user touches (Cubase's window, a Cubays embed,
  MixConsole, `paramTouch`) that Cubase accepts is connected with Cubase's defaults. Cubase runs one
  learn at a time, so this replaces a running one; a learn already running from this modulator
  becomes yours. Learn ends with the first connection made (a touch Cubase refuses keeps it on), with
  on = 0, when the modulator
  is no longer live (removed, replaced, its track neither active nor watched), when the mod unloads
  or the project changes. Esc and Cubase's own "+" do what they do in Cubase; there is no timeout.
  Switching it on ends Cubase's track Quick Controls learn on the active and watched tracks, and
  `trackQcLearn` on ends it: one touch would feed both. A Quick Controls learn left on in the
  Inspector of a track that is neither active nor watched still takes the same touch. on = -1 reads 1
  while Cubase's learn runs from this modulator, whoever started it (a cheap read: poll it). There is
  no event yet.
- **paramTouch** touches a parameter of an insert or modulator (beginEdit + endEdit, the value
  stays), as the user grabbing it. Cubase's learns take it, and so do mods' Cubays-side learns, your
  own included. With automation in Write it may write a point, as a click on the knob does. -1 while
  a `paramBeginEdit` gesture is open on that parameter.

#### Modulation connections (Cubays 0.10.0)

A connection links one output of a modulator to one parameter of a plug-in on the same track, with a
depth, a polarity and its own on switch: what Cubase's Modulators window lists under each card.
These functions read and change them for the active track and watched tracks, on the UI thread;
they are `NULL` where Cubase's connection calls are not reachable (guard each with `CU_HOST_HAS_FN`).

```cpp
CuModConnection c[16];
c[0].structSize = sizeof(CuModConnection);
int n = H->modulationList(lfo, c, 16);         // the LFO's connections (all its outputs)
int k = H->modulationList(filter, c, 16);      // or: which parameters of this insert are modulated
c[0].depth = 0.5;
H->modulationSet(&c[0], CU_MOD_SET_DEPTH);     // 50 %
H->modulationConnect(lfo, 0, filter, cutoffId, 0);   // CU_MOD_OK or why Cubase refuses
uint32_t out[4];
if (H->modulatorOutputs(lfo, out, 4) > 0) meter = H->paramGet(lfo, out[0]);   // the card meter's value
```

- **modulationList** fills up to `cap` connections and returns how many there are; with `out` NULL
  and `cap` 0 it only counts. A target without a `CuInsert` (an instrument, ...) has `target` NULL
  and `targetKey` set: hand the struct back unchanged to change or remove it. In the list of an
  insert, `modulator` is NULL when Cubays has no handle for it: such an entry is for reading only. Read the list again
  after `CU_EVENT_MODULATIONS_CHANGED`; it is sent for a connection made, removed or changed by
  anyone (Cubase's window, learn, a mod), to mods that have called one of these functions.
- For writes by device id on any track, the volume, the pan or a send as a target, and a connection made with its depth in one step, use [`cubays.exp.modulation`](#cubaysexpmodulation-v1-cubaysservice_modulationh-experimental).
- **modulationConnect** connects as Cubase's learn does, with Cubase's default depth and polarity;
  `checkOnly` asks first. Cubase refuses a connection that exists already (`CU_MOD_EXISTS`), a parameter on
  another track (`CU_MOD_OTHER_TRACK`), one that cannot be modulated (`CU_MOD_NOT_MODULATABLE`) and a
  device it flags as not modulatable by a modulator (`CU_MOD_TARGET_IS_MODULATOR`); another
  modulator's parameter is accepted.
- **modulationSet** changes depth (-1..1, Cubase's -100..100 %), polarity and on; **modulationRemove**
  removes; **modulationRetarget** moves a connection to another parameter with its settings (it is
  made anew there, then the old one goes). Depth, polarity and on are settings of the connection, not
  parameters. Changes are MixConsole History entries (consecutive ones merge into one), as with
  Cubase's own connection controls; Edit > Undo and Edit History stay unchanged.
- **paramRootValue**: a modulated parameter has two values. `paramGet` reads the modulated one (what
  the plug-in uses now); `paramRootValue` reads the one the user set, around which it moves.

Pair every `paramBeginEdit` with `paramEndEdit` (and end drags on `CU_MOUSE_CAPTURE_LOST` and
`detached`). The loader tracks each mod's open edits: `paramEndEdit` reaches the plug-in as long as
it lives and still has the controller the gesture began on, also after a track switch; mod unload,
project switch and shutdown close gestures still open.
`insertEditController()` returns the plugin's `Steinberg::Vst::IEditController*` if you need more of
the VST3 API (units, MIDI mapping, ...).

#### Track Modulators panel (Cubays 0.14.0)

`trackModPanel` hosts Cubase's own Modulators panel of a track (the Lower Zone's Modulators tab:
toolbar, cards with their plug-in GUIs, Add Modulator, menus, rename, drag reorder, connections,
learn, open in window) in a mod canvas, pinned to that track whatever is selected. Everything inside
is Cubase's; the mod only places it. `NULL` on 0.13.0 and older and where Cubase's panel cannot be
hosted on this build: guard it with `CU_HOST_HAS_FN`.

```cpp
CuRect r = { x, y, w, 350 }, clip = visibleRect;       // canvas DIPs
int s = H->trackModPanel(H, rowId, t, canvas, &r, &clip, 0);   // 1 shown, -1 nothing shown
H->trackModPanel(H, rowId, NULL, canvas, NULL, NULL, 0);       // close it (0)
// CU_EVENT_MOD_PANEL_CLOSED: Cubase closed one of yours: lay out again
```

- **id** is the mod's name for the panel (a row, say): one panel per id and mod. Call again with the
  same id on every layout to move or clip it; another track or canvas under that id closes the old
  panel first. Two ids may show the same track (two panels).
- **clip** cuts the panel to what the canvas shows (scrolled rows); an empty clip hides it. The
  panel scrolls its own cards sideways (wheel included); scroll your rows vertically around it.
- **Height**: Cubase's Lower Zone gives the panel 350; the toolbar and one card whole take about 335.
- **-1**: the track is gone, neither active nor watched, hidden or in a collapsed folder (unless
  active), disabled, cannot have modulators (MIDI,
  folder, ...), or the panel could not be made (a panel open under that id is closed). Try again
  after the track or the track list changes, not on every layout.
- **CU_EVENT_MOD_PANEL_CLOSED** (sent only to the mod that opened it): Cubase closed a panel itself:
  its track was deleted or disabled, the panel's own pin or track picker moved it, the project closed
  or the active project changed, or its canvas was hidden. The core closes a mod's panels when it
  unloads. A layout that comes before the event (pin or track picker) opens the panel on your track
  again; once Cubays stops, every call returns -1.
- The panel's open-in-window button opens Cubase's Modulators window for the track (or brings an open
  one to front), and Cubase's Modulators key commands act as in the Lower Zone; Cubase's windows and
  the panel follow each other.

## Project

### Active project directory (`projectDir`)

```cpp
char dir[1024]{};
int len = CU_HOST_HAS_FN(H, projectDir) ? H->projectDir(dir, sizeof(dir)) : 0;
```

Copies the folder containing the active Cubase project (UTF-8, no trailing backslash unless drive
root like `C:\`) into `buf` and returns the full UTF-8 byte length, or `0` when no saved project
path is available. Works in both Lower Zone and Right Zone. A folder can hold several projects: for the project file
itself use [`cubays.exp.project`](#cubaysexpproject-v1-cubaysservice_projecth-experimental) (Cubays 1.3.0).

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
- **Which project.** The project active in Cubase at the call. At a switch that is already the new one shortly before
  `CU_EVENT_PROJECT_CHANGED` arrives. Re-read your keys on that event. With no project open, or a project that has never
  been saved (also a new project made from a template), reads and writes return `CU_PD_NO_PROJECT`; nothing is written.
- **The same project in another file.** `CU_EVENT_PROJECT_FILE_CHANGED` (only to mods that have called
  `projectDataGet` / `Set` / `Delete`) says the active project is now another file while it stayed
  active: its first save (from then on writes work: keep unsaved state in memory and write it on this
  event), Save As, Save New Version, or a save Cubase redirected to `<name>-01.cpr` (unstable mode
  after a crash). The data now belongs to that file: read your keys again. The project id is made on
  the first write. Cubase names the new file a moment before it writes it: until then your calls still use the old
  file's data (a new project: `CU_PD_NO_PROJECT`), and what you set there is in the new file's copy too.
- **Identity.** `<project folder>\Cubays\project-id.json` maps each project file name in that folder
  to its id (one folder can hold several projects, e.g. Save New Version). The data belongs to the file: after a Save As of
  another open project over it, the first project reads the other one's data. The data stays with the
  project when its `.cpr` is renamed in Explorer or its folder is moved: the core sees it when the file is
  opened next. It takes a file without an id for a renamed one when exactly one other file in that list is
  gone and not open in Cubase. A new project saved beside a deleted one starts without data. **Limit:** if it
  is closed before any data was written for it, it looks like the deleted one renamed when it is opened next,
  and gets that one's data. A new project file gets its
  own copy of the data, independent from then on: Save As, Save New Version and Back up Project (copied
  when Cubase writes the file), and a copied project folder (copied when the copy is first opened).
  After a copy, a shared value written in one project does not change the other. Save as Template
  copies nothing: a project template gets no `Cubays` folder, and a project made from a template
  starts without data. Save As, Save New Version and Back up Project of an open project that is not the active one, from its
  own window, copy that project's data. They copy none when the core cannot tell which data is that project's: it was never
  active since it was opened, or another project was saved over its file.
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

### Project Edit History (check `CU_HOST_HAS_FN`)

Since Cubays 0.16.0 a mod can put its own steps on the active project's Edit History: Ctrl+Z /
Ctrl+Shift+Z, Edit > Undo / Redo and Edit > History undo and redo them like Cubase's own, and a group
joins Cubase commands committed inside it and the mod's steps into one History row. The five
functions are NULL when the core could not check Cubase's Edit History on this build.

```cpp
struct SlotDelete { int32_t index; uint32_t argb; };      // flat: the core keeps a copy

static int undoDelete(void* d, size_t n)
{
    auto* p = static_cast<SlotDelete*>(d);
    if (n == sizeof *p) insertSlot(p->index, p->argb); // re-resolve and bounds-check inside
    return 0;                                          // also when the palette is gone: never retried
}
static int redoDelete(void* d, size_t n)
{
    auto* p = static_cast<SlotDelete*>(d);
    if (n == sizeof *p) removeSlot(p->index);
    return 0;
}

bool deleteSlot(const CuHost* H, int index)
{
    if (!CU_HOST_HAS_FN(H, undoGroupBegin) || H->undoGroupBegin(H) != CU_UNDO_OK) return false;
    if (!remapTracksWithCubaseCommand(index)) {        // a Cubase command: lands in the open group
        H->undoGroupAbort(H, 1);                       // undoes what the group holds, adds no row
        return false;
    }
    SlotDelete p{ index, slotColour(index) };
    removeSlot(index);                                 // the edit first, then its record
    if (H->undoPush(H, nullptr, &p, sizeof p, undoDelete, redoDelete, nullptr) != CU_UNDO_OK) {
        insertSlot(p.index, p.argb);                   // not taken: revert it yourself
        H->undoGroupAbort(H, 1);
        return false;
    }
    return H->undoGroupEnd(H, "Delete Palette Color") == CU_UNDO_OK;   // one row: remap + delete
}
```

- **`undoPush(self, name, data, size, undoFn, redoFn, freeFn)`** records an edit the mod has already
  made (redoFn is not called now). `name` (UTF-8, required outside a group) is the History title;
  inside an open group it is ignored and the outermost `undoGroupEnd` titles the row. The payload:
  `data` + `size > 0` is copied by the core (freed by the core after `freeFn`, which must not free it);
  `data` + `size == 0` is your own pointer kept as it is (`freeFn` required, it owns the memory);
  `NULL` + 0 is a callback without data. On any non-OK result the core took nothing and never calls
  `freeFn`. On `CU_UNDO_OK` the payload is the entry's: never touch it again. A committed step marks
  the project modified (undoing back to the saved state clears it); with Maximum Undo 0, Cubase
  drops the step without marking the project modified (same as Cubase's own commands), `freeFn` has
  already run when the call returns, and the call still returns `CU_UNDO_OK`. Limits: `CU_UNDO_DATA_MAX` (4 MB) per copy,
  `CU_UNDO_MOD_TOTAL_MAX` (32 MB) of copies alive per mod, History-held ones included.
- **Callbacks.** `undoFn` on Ctrl+Z, `redoFn` on Ctrl+Shift+Z, on the UI thread, guarded like every mod
  call. Return 0 on success. Non-zero means "failed": Cubase undoes the other steps of the row back,
  keeps the row where it is (no dialog) and calls you again on the next Ctrl+Z. If what the entry
  changes is gone for good, return 0. Steps of a row run in reverse order on undo, in order on redo.
- **`freeFn`** runs at most once per accepted entry, on the UI thread: when Cubase lets the step go
  (Redo stack dropped, Maximum Undo trim, project close or quit; with Edit > History open possibly
  later, when the window lets go), or when your mod is unloaded or reloaded (after `CubaysModExit`,
  before the DLL is freed). Never for a mod that faulted, and never for entries still alive when
  Cubase quits after the mods stopped.
- **Groups.** `undoGroupBegin` opens a group (nestable); everything recorded until the matching
  `undoGroupEnd(name)` is one row. While a group is open, Ctrl+Z is disabled. An inner end drops its
  name. An empty group adds nothing. A non-empty outermost end without a valid name is still committed,
  under your mod's name, and returns `CU_UNDO_BAD_ARG`. `undoGroupAbort(rollback)` closes the level
  without a row: with `rollback` 1 the core undoes what the group holds (Cubase commands and your
  steps); if one fails, or Cubase is still in a change of the MixConsole, the group is committed under
  your mod's name and the call returns `CU_UNDO_FAILED`. With `rollback` 0 you have reverted your own changes already: allowed only when
  the group holds only your own steps, else it is committed under your mod's name (`CU_UNDO_FAILED`).
  An abort inside another open group (yours or Cubase's) only closes its level and returns
  `CU_UNDO_FAILED`. End and abort always close your level once one is open.
- **A group left open** when the mod call that opened it returns (or faults), when the next UI turn
  finds the opening code gone, on unload, on project change or at quit is committed under your mod's
  name and logged as an error.
- **`undoInProgress()`** is 1 while a mod's undo / redo callback runs or Cubase undoes / redoes, else 0.
  It cannot tell afterwards that a polled `CU_EVENT_*` came from a Ctrl+Z.
- **Inside the callbacks and while a group is open:**
  1. No pushes from `undoFn` / `redoFn`: `undo*` calls answer `CU_UNDO_REENTRANT`, and a Cubase
     command committed there (a colour change, `MCommandPreparer::commit`, a recording `setInt`) is
     discarded by the core with an error in the log.
  2. No modal UI or message loops inside `undoFn` / `redoFn` / `freeFn` or while a group is open.
  3. UI thread only (`CU_UNDO_THREAD` from any other).
  4. Begin and end (or abort) a group in the same mod call; never across timers, `postToUi`, drags or
     message-loop turns.
  5. Look the target up again in each callback and check bounds: never trust a cached Cubase pointer
     or assume an index still holds what it did (the user may have changed it, e.g. in Settings).
  6. Return 0 when the state is gone for good: non-zero rolls the row back and retries on every Ctrl+Z.
  7. `freeFn` touches only `(data, size)`: no `undo*` call, no Cubase project API, no `free(data)` for
     a core copy, nothing your `CubaysModExit` already tore down.
  8. Never push in reaction to a change event caused by Ctrl+Z / Ctrl+Shift+Z: the events are polled
     after Cubase's undo pass, and a push then drops Cubase's Redo stack.
- **Return codes** (`CuUndoResult`): `CU_UNDO_OK` 0, `CU_UNDO_NO_PROJECT` -1, `CU_UNDO_BAD_ARG` -2,
  `CU_UNDO_THREAD` -3, `CU_UNDO_REENTRANT` -4 (inside a callback or `freeFn`, during an undo / redo, or
  while your mod unloads), `CU_UNDO_TOO_LARGE` -5, `CU_UNDO_NO_GROUP` -6, `CU_UNDO_UNAVAILABLE` -7,
  `CU_UNDO_FAILED` -8.

## Editing

Tracks, MIDI parts and notes have an experimental service, [`cubays.exp.arrange`](#cubaysexparrange-v1-cubaysservice_arrangeh-experimental)
(Cubays 1.3.0), audio events have [`cubays.exp.audio`](#cubaysexpaudio-v1-cubaysservice_audioh-experimental), automation curves have [`cubays.exp.automation`](#cubaysexpautomation-v1-cubaysservice_automationh-experimental), and tempo, time signatures, markers, chords and arranger sections have [`cubays.exp.global`](#cubaysexpglobal-v1-cubaysservice_globalh-experimental). Whole bars are put in, taken out and copied by [`cubays.exp.time`](#cubaysexptime-v1-cubaysservice_timeh-experimental). Colour editing has two: [`cubays.exp.color`](#cubaysexpcolor-v1-cubaysservice_colorh) (project
colour set, track colours, the HSV picker) and [`cubays.exp.color_popup`](#cubaysexpcolor_popup-v1-cubaysservice_color_popuph)
(Cubase's colour popups). What the owner has selected, and what he sees, is [`cubays.exp.view`](#cubaysexpview-v1-cubaysservice_viewh-experimental)
(Cubays 1.3.0). For the rest, go through *Internals* (layer 3).

## Commands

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
- The core registers the commands of every mod that is **switched on and made for this Cubase build**, at Cubase start,
  before Cubase loads its key bindings, so a binding loads normally. A mod that is switched off, refused (its `cubase`
  list does not name the running build) or uninstalled has no command in the Key Commands page from the next Cubase
  start on. A command declared later (new mod, new id after a reload, a mod switched on) is registered at once. Cubase
  cannot remove a command: one whose mod was switched off, refused or uninstalled while Cubase runs stays listed until
  the next Cubase start.
- The core keeps each mod's bindings in `%APPDATA%\Cubays\keycommands.json`, one entry per command. While the mod is off
  they stay as they were when it was switched off: nothing the Key Commands page shows or Cubase saves meanwhile changes
  them. When the mod is on again (at the next start, or live) they come back, each only while its key is still free and
  the file Cubase loaded does not list the command (a command listed without a key was cleared by the user; Reset /
  Clear All are respected). A mod switched off while Cubase runs leaves its commands in the dialog until the restart, and
  the file Cubase saves then lists them without a key: the core marks those commands "held" in `keycommands.json`, so
  their kept keys are put back whenever the mod is on again, in this session or in any later one (the mark is cleared once
  they are back, or the notice below was given). A key that was given to another command meanwhile is not restored: the
  user gets a notice (it stays until its cross is pressed) naming the mod, the command and the key as the Key Commands
  dialog writes it. Uninstalling a mod keeps its bindings unless the user chose to delete them (the question above); a
  deleted binding is not brought back by a reinstall after the next Cubase start, not even from Cubase's own file (Cubase
  cannot take a key off a command it already knows: until that start a reinstall finds it still on the command). If
  `keycommands.json` cannot be read when the user chooses Delete, the choice waits in `mods.json` (`"filesGone"`) and is
  applied at the next start that can read it. A mod refused for a newer host API (its `CubaysModApi` export, read from the
  DLL file when its manifest is read) registers no command, at Cubase's start as on a live load, like one refused for its
  Cubase build. The same copy puts back a binding that a start without Cubays dropped. Known limit: a key the user adds
  in the dialog to a command while its mod is off, followed by switching the mod on in the same session, leaves the
  command with both keys (the kept one and the new one).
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

## Services (service tables)

New Cubase functions for mods come as core services (Cubays 1.0.0): named function tables, one per category, each with
its own version and its own header in `cubays/`. One `CuHost` slot serves every category, and a category grows without
touching `CuHost`. Check `CU_HOST_HAS_FN(H, service)` before using it; on an older core the typed getter returns `NULL`.

```cpp
#include <cubays/service_color.h>

const CuColorApi* color = cuGetColorApi(H);         // in CubaysModMain; NULL without the service
if (CU_SVC_HAS_FN(CuColorApi, color, trackColorGet)) {
    CuColorTrackInfo ci{};
    ci.structSize = sizeof ci;
    if (color->trackColorGet(track, &ci) == CU_COLOR_OK) { /* ci.mode, ci.slot, ci.resolvedArgb */ }
}
```

Each service belongs to the category it serves (*Editing* for the arrange, view, song, mixdown, history, commands and colour services, *Project* for `cubays.exp.project`,
*Skin* for `cubays.exp.skin`, *Drawing* for `cubays.exp.image`, `cubays.exp.backdrop`, `cubays.exp.marks` and `cubays.exp.popup`, *Mod setup* for `cubays.exp.settings`) and is layer 2; `cubays.internals`, the checks for a mod's own internals, is described under [Internals](#internals-layer-3).

- `service(self, name, abiVersion)` returns the table of the service `name` for exactly that ABI version, or `NULL`:
  `self` is not your live table, you are not on the UI thread, Cubays is shutting down (from the start of Cubase's
  exit, also during `CubaysModExit`), the name or that version is unknown, or the service is not available on this
  Cubase build (symbols missing, symbol map not trusted, a failed check). A service starts on its first request and is
  tried once per session: when it is not available, every later request answers `NULL` too (logged once per mod).
  Use the typed getter of the service's header (`cuGet<Category>Api`) instead of calling `service` yourself.
- A table lives until Cubase exits and never changes once returned: keep the pointer, also across your own
  `CubaysModExit`. Every table starts with the same 16 bytes (`abiVersion`, `structSize`, `flags`, `reserved`), then
  only function pointers. Guard every call with `CU_SVC_HAS_FN(Type, table, function)`: a function a newer header has
  but the running core lacks lies past `structSize`, one not available on this Cubase build is `NULL`.
- Versions: within one `abiVersion` functions are only ever appended (never reordered, removed or retyped). A breaking
  change is a new `abiVersion`, served beside the old one, so a built mod keeps working.
- Struct sizes: a struct you pass to a service or get back from one starts with `structSize`: set it to `sizeof` of the
  struct you were built with. The core reads or writes only the part inside both that size and its own struct, so a
  struct can grow at its end in a later 1.x release without breaking a built mod (a field your struct lacks reads as
  zero). In a struct the core fills, a field the running core does not know keeps what you put there (start from
  `{0}`), and `structSize` is not changed. A size below the first version's, and 0, is refused (`readState` skips such a
  `metaOut` and still reads the state). A struct the core passes to a callback carries its
  `structSize` too: check it before you read a field added after 1.2.0 (there is none yet). Plain values of fixed layout
  (`CuPluginListEntry`, `CuMixerValueKey`) have none. The service headers pin the size and every field offset of each
  struct with `CU_SERVICE_LAYOUT_CHECK`.
- Names: `cubays.<category>` (stable) and `cubays.exp.<category>` (experimental, may change before it graduates) are
  the core's; a fork of the core that adds its own uses `<vendor>.<category>`. Names are `[a-z0-9._-]`, at most 64.
- Experimental services: within one `abiVersion` functions are still only appended, and a breaking change is a new
  `abiVersion`; unlike stable `cubays.*`, the core may stop serving an old `abiVersion` of `cubays.exp.*`, so an old
  mod gets `NULL` and stays inactive instead of crashing.
- Threads: request on the UI thread. A service's functions are UI thread only unless its header marks them "any thread".
- A mod that uses services but installs no hooks itself still hot-reloads: whatever it registered with a service is
  dropped by the core before its DLL is unloaded.

### `cubays.exp.plugins` v1 (`cubays/service_plugins.h`, experimental)

New in Cubays 1.2.0 (`NULL` on a 1.0.0 core). UI-thread-only (except `inSynthSetFx`, any thread). Requires a trusted symbol map and all plug-in symbols/vtables/hooks; returns `NULL` on any miss. Use `cuGetPluginsApi(H)`.

| Function | Answers |
|---|---|
| `exists(id)` | 1 if `id` resolves to a live Cubase device node |
| `describe(id, out)` | fills `kind` (track instrument, F11 rack instrument regardless of output state, insert, or none), `editorOpen` (`"ActionFlags"` bit 2), `rackOutputActive`, and `classId` |
| `list(filterFlags, out, cap)` | count-or-fill enumeration matching `CU_PLIST_TRACK_INSTRUMENTS`, `CU_PLIST_RACK_INSTRUMENTS` (bound), `CU_PLIST_UNBOUND_RACK` (unbound, standalone or OR'd), and `CU_PLIST_OPEN_INSERTS` |
| `editorOpen(id)` | 1 if `"ActionFlags"` bit 2 is set (windowized plug-in window; distinct from `insertEditorShown`) |
| `deviceIdOfInsert(ins)` | maps a live `CuInsert` handle to its `CuDeviceId` |
| `paramTagBase()` | Cubase's VST3 parameter tag base (`0x1069` on 16.0.5 and 16.0.10.208) |
| `inSynthSetFx()` | 1 iff the calling thread is inside `ASynthSlot::setFx` (any thread) |
| `readState(id, maxBytes, onState, user, metaOut)` | reads component + controller state + preset name synchronously into `onState` |
| `writeState(id, state, onRestoredParam, paramUser, msOut)` | restores component + controller state + preset name, resyncs Cubase, and reports restored params |
| `pickAutomatableParam(id, fromEnd, out)` | finds the first or last automatable, non-readonly VST3 parameter (`tag`, `normalized`, `titleUtf8`: 512 bytes, holds any VST3 parameter title) |
| `subscribeEvents(self, cbs, user)` / `unsubscribeEvents(self, token)` | UI-thread `onRestartComponent`, `onLoadPresetBegin`, `onLoadPresetEnd` notifications |

Since Cubays 1.3.0 (guard each with `CU_SVC_HAS_FN`): the instrument of a track, and the name and parameters of a plug-in by its `CuDeviceId`.

| Function | Answers |
|---|---|
| `instrumentOfTrack(track)` | the instrument an instrument, sampler or drum track holds, or the F11 rack instrument whose output the track shows; 0 = none (a MIDI track routed to a rack instrument too: its routing is not read). A replaced instrument has another id |
| `trackOfDevice(id)` | the track a plug-in sits on, `NULL` = none or no handle yet |
| `deviceName(id, buf, cap)` | the plug-in's name; the class id is in `describe` |
| `paramCount(id)`, `paramInfo(id, index, out)` | the VST3 parameters: ParamID, step count, flags, unit id, default, title, short title, unit |
| `paramGeneration(id)` | a number that changes when the list or a kept ParamID may be out of date (new titles or ParamIDs, a reload, another plug-in instance behind the same id after an undone delete), not when a value changes |
| `paramGet(id, paramId, out)` | the value, asked from the plug-in |
| `paramHostValue(id, paramId, out)` | the value as Cubase holds it (single precision) |
| `statePrint(id, maxBytes, out)` | one number for the whole state, also after a choice in the plug-in's own window, and the preset's name: `CU_PPRESET_PLUGIN` from the state itself (Vital, Serum 2), `CU_PPRESET_CUBASE` what Cubase loaded last (may be stale). It costs what saving the plug-in costs: one per UI tick, not while Cubase plays, and one whose `readMs` is 10 or more only after a sign of a change or every 30 s; over `maxBytes` it answers `CU_PSTATE_TOO_BIG` and the sizes. `CU_PPRINT_UNSTABLE` in `flags`: two reads in the same call differ (REVerence), a difference says nothing about this plug-in; the flag itself is not yet tried in a running Cubase |
| `paramToText(id, paramId, value, buf, cap)` | the plug-in's text for a value; whether it holds the unit is up to the plug-in |
| `paramFromText(id, paramId, text, out)` | the plug-in's own conversion of a text. An OK proves little: plug-ins accept words and wrong units, and many refuse switches and lists. Turn the value back into text and look at it |
| `paramModulated(id, paramId, rootOut)` | 1 = driven by a modulator (`rootOut`: the value the user set; `paramGet` gives the modulated one), 0 = not |
| `automationState(id, out)` | the Read and Write switches, and whether automation is being written right now |
| `paramBeginEdit(self, id, paramId)`, `paramPerformEdit(self, id, paramId, value)`, `paramEndEdit(self, id, paramId)` | changes a parameter of a track or rack instrument, a strip module, the EQ or the Pre section in one gesture, as the plug-in's own window does. Inserts are refused: use the `CuHost` calls of the same names |
| `paramByName(id, name, out)` | the ParamID behind one of Cubase's own names of the EQ (`"band1:gain"` ..) and the Pre section (`"lowCutFreq"` ..) |
| `paramToPlain(id, paramId, value, out)`, `paramFromPlain(id, paramId, plain, out)` | the plug-in's own conversion between 0..1 and its unit: Hz, dB, the step of a list |

- Results below 0 are a `CuPluginParamStatus`. `CU_PPARAM_GONE`: the id names no live plug-in any more, which is what a stale id always answers. `CU_PPARAM_UNKNOWN`: cannot tell; never read it as "off".
- **Check that an edit held.** With Read on and an automation curve on the parameter, Cubase is back on the curve as soon as the edit ends, while the plug-in keeps the new value until playback discards it. `paramGet` looks right then; after `paramEndEdit` compare it with `paramHostValue` (tolerance about 1e-4).
- Cubase by itself keeps no MixConsole History entry for a parameter of an instrument.
- **EQ, Pre section, channel strip.** They are plug-ins to these functions: `cubays.exp.chain` `slot` gives their `CuDeviceId`, `describe` the kinds `CU_PDEV_CHANNEL_EQ`, `CU_PDEV_CHANNEL_PRE` and `CU_PDEV_CHANNEL_STRIP`. An edit changes this channel only, also with linked channels, and becomes a MixConsole History entry, except whether the low-cut and the high-cut are on and what Cubase does not automate (the invert switches of the EQ): keep the old value of those. When the first band of an EQ goes on, its sound can follow about half a second later; `render` of `cubays.exp.song` waits for it.

```cpp
const CuPluginsApi* pl = cuGetPluginsApi(H);
if (pl && CU_SVC_HAS_FN(CuPluginsApi, pl, paramHostValue)) {
    CuDeviceId inst = pl->instrumentOfTrack(track);
    if (inst && pl->paramBeginEdit(H, inst, paramId) == CU_PPARAM_OK) {
        pl->paramPerformEdit(H, inst, paramId, 0.5);
        pl->paramEndEdit(H, inst, paramId);
    }
}
```

```cpp
// 3 dB less at 250 Hz: band 2 of the EQ. ch: a channel of cubays.exp.mixer, cc: cuGetChainApi(H).
CuChainSlot eq{ sizeof eq };
if (pl && CU_SVC_HAS_FN(CuPluginsApi, pl, paramFromPlain) && cc->slot(ch, CU_CHAIN_STRIP_EQ, &eq) == CU_CHAIN_OK) {
    auto set = [&](const char* name, double plain) {
        uint32_t p = 0;
        double v = 0;
        if (pl->paramByName(eq.device, name, &p) == CU_PPARAM_OK && pl->paramFromPlain(eq.device, p, plain, &v) == CU_PPARAM_OK &&
            pl->paramBeginEdit(H, eq.device, p) == CU_PPARAM_OK) {
            pl->paramPerformEdit(H, eq.device, p, v);
            pl->paramEndEdit(H, eq.device, p);
        }
    };
    set("band2:freq", 250);
    set("band2:gain", -3);
    set("band2:on", 1);
}
```

### `cubays.exp.arrange` v1 (`cubays/service_arrange.h`, experimental)

New in Cubays 1.3.0 (`minCubays` `1.3.0-pre.1`). Reads and edits the arrangement of the active project: musical positions, tracks, MIDI parts, notes, controllers. UI-thread-only. Requires a trusted symbol map and every Cubase function it uses, checked one by one; returns `NULL` on any miss. Use `cuGetArrangeApi(H)`; the header has a complete example.

| Function | Answers |
|---|---|
| `projectInfo(out)` | the project's id (never given twice), number of its first bar, length; playing, recording, fixed tempo |
| `posAtPpq(ppq, out)`, `posAtBar(bar, beat, out)`, `posAtSeconds(seconds, out)` | one position as bar and beat, quarter notes and seconds, with the time signature, the tempo and the bar's length there; correct across tempo and signature changes |
| `trackListAll(out, cap)` | every track of the project in its order, hidden ones and those in a closed folder too: name, type, colour, the folder it lies in, the number Cubase shows in front of it, whether a folder is closed or an instrument stack, which tracks a stack plays, and which are in the upper part of a divided Track List |
| `readTogether(fn, ctx)` | calls `fn` at once; inside it the core reads the list of all tracks once instead of at every call, so reading many tracks takes a fraction of the time. A call that changes something, or a message that reaches a window of the thread, ends this by itself |
| `partList(track, out, cap)`, `partInfo(part, out)` | the MIDI parts of a track, or an instrument stack's own ones, by their start; name, start, end, number of notes, locked, muted, selected |
| `noteList(part, out, cap)` | the notes by their start: pitch, velocity, channel, start, length, muted, selected |
| `controllerList(part, range, out, cap)` | CC, pitch bend, aftertouch, poly pressure and program changes of a part by their position: kind, number, channel, value (pitch bend with its 14 bits), muted, selected. `range` picks a kind, a number, a channel and a stretch of time, `NULL` = all |
| `selectedParts(out, cap)` | the MIDI parts selected in the project window, of all tracks |
| `canEdit(self, projectId)`, `begin(self, projectId)` | whether an edit can start now, and starts it. `projectId` 0 = the active project |
| `trackCreate(self, spec, out)`, `trackRename(self, track, name)`, `trackDelete(self, track)` | MIDI, instrument (without a plug-in), audio, group and FX tracks (mono, stereo, 5.1; an FX track without an effect), VCA and folder tracks, above or below another track or in a folder; without a place at the end, a group, FX or VCA track in the folder Cubase keeps for its kind |
| `trackMove(self, track, before)`, `trackPlace(self, track, place)`, `trackColor(self, track, slot)` | the track directly above another one of the same folder, or at the end; the track above or below any other one, into a folder or out of it, a folder with all that is in it, the output as with a drag; a colour of the project's palette, -1 for the default one |
| `versionList(track, out, cap)` | the Track Versions of a track: name, and which one is active. An instrument stack answers for itself, not for the MIDI track with its parts, so the versions of its parts cannot be reached. All other calls see the parts of the active one only |
| `versionCreate(self, track, copy, indexOut)`, `versionSwitch(self, track, index)`, `versionRename(self, track, index, name)`, `versionDelete(self, track, index)` | a new version, as a copy of the active one or empty, active from then on; another one active; another name for any of them, once there are two; removes one that is not active |
| `partCreate(self, track, spec, out)`, `partDelete(self, part)` | a MIDI part |
| `partKeep(self, part, out)`, `partRestore(self, kept, track, out)`, `partLetGo(self, kept)` | keeps a copy of a part you are about to delete, outside the project, and writes it again later, when `rowUndo` cannot do it any more; ends with the project switch |
| `partChange(self, part, change)` | another start (its content moves along), end, name, mute, in one call |
| `partCopy(self, part, track, startPpq, out)` | a copy with content of its own: notes, controllers, name and all other settings of the part; also onto another track with MIDI parts |
| `partCopyShared(self, part, track, startPpq, out)` | the same as a shared copy: a change of the notes or controllers in one shows in all, also on another track; name, mute, colour and part parameters stay each its own |
| `partCut(self, part, ppq, before, after)`, `partsGlue(self, parts, count, out)` | cuts a part in two, notes across the cut as the preference "Split MIDI Events" says; makes one part out of several of one track |
| `partRepeat(self, part, times, every, shared, idsOut)` | copies behind each other on the same track, as shared copies or with content of their own |
| `notesAdd(self, part, notes, count, idsOut)`, `notesChange(self, part, notes, count, fields)`, `notesDelete(self, part, ids, count)` | up to 20000 notes in one call |
| `controllersAdd(self, part, events, count, idsOut)`, `controllersReplace(self, part, range, events, count, idsOut)`, `controllersDelete(self, part, ids, count)` | up to 20000 controllers in one call. `controllersReplace` takes away what the part has in the range, then writes; with no events it only takes away |
| `commit(self, title, rowOut)`, `abort(self)`, `lastError(self, out)` | ends the edit as one Edit History row, or takes all of it back; the first refusal with its call, its item and a text |
| `rowState(self, row)`, `rowUndo(self, row)` | whether your row is the newest one, and undoes it if it is |
| `rowList(self, out, cap)` | the Edit History of the project, the newest row first: title, time, done or undone, and which rows are yours (also those of `undoPush` and of `cubays.exp.song`) |
| `rowsUndo(self, row)` | back to before a row of yours in one go, whatever it and those above it hold, as a click in the Edit History window. Only while all of them are yours; else nothing is undone |
| `rowsUndoAll(self, row, undoneOut)` | the same through rows of others: `row` is yours, all above it goes along, also what the user did. Ask the user first. When a dialog opens on the way it stops between two rows with `CU_ARR_BUSY`, and `undoneOut` says how many were undone |
| `partPrint(part, out)`, `trackPrint(track, out)` | one number for all Cubase would save of the part, or of everything that lies on the track in its active version, audio events too: the same number later means that nobody changed it |
| `partContent(part, out)` | `otherContent`: whether the part holds anything `partInfo` and `noteList` do not show; `hiddenContent`: the same, but what `controllerList` shows does not count; `controllerCount`, `expressionNotes` (notes with Note Expression; articulations do not count); `sharedPlaces`: how many parts share its content |
| `trackContent(track, out)` | `otherContent`: whether there is anything on the track besides MIDI parts, volume, pan, mute and solo that was not there right after `trackCreate`, or `importAudio` of `cubays.exp.song`. Only for tracks made with one of them under the present `projectId` (-1 for any other, also for yours once the project was opened again or another one was active), and not in the first second |

- **All or nothing.** The first refused call takes the whole edit back, the calls after it answer `CU_ARR_ROLLED_BACK`, and `commit` answers the first refusal. So write the calls one after the other and look at `commit` only. A refused edit leaves no row and no Redo entry, and what the user could redo before is still there. The one exception: when another project becomes active during the edit, what it did until then stays in the old project; `CuArrError.nothingLeft` is 0 then.
- **One mod call.** Begin and commit in the same task or callback. An edit left open is committed under your mod's name when the call returns, and logged as an error.
- **When it is refused.** `CU_ARR_BUSY` while a dialog, a menu, a drop-down list or another popup is open, the mouse holds something (a drag in a popup of `cubays.exp.popup` does not count), or an Edit History group is open; `CU_ARR_RECORDING` while Cubase records audio or MIDI. It works while Cubase plays. Start edits with `postToUi`, not from inside a mouse event.
- **The user edits too.** Give `begin` the `projectId` you planned the edit with, and read what you want to change again before you change it: ids stay valid across undo and redo, what they name may have been changed.
- **Tracks the user does not see.** Hidden, or in a closed folder: every call takes them like the others, and nothing comes into sight by it.
- **An instrument stack** (Cubase 16) is a folder with MIDI parts of its own, which it plays with the first eight instrument tracks directly in it. In every call for parts its handle stands for the MIDI track Cubase keeps for them; the tracks in it have their own parts besides. A track in it without an instrument is not played by the stack; load one with [`cubays.exp.chain`](#cubaysexpchain-v1-cubaysservice_chainh-experimental).
- **What Cubase does not delete, this does not delete.** `trackDelete` answers `CU_ARR_WRONG_KIND` for an instrument stack, the group channel of a folder track and for fixed tracks. Drum and other tracks are refused too, and a folder that has tracks in it: move them out first, or delete them.
- **Look before you take something back.** The user may have drawn controllers into a part you made, or added automation, a send or an EQ to your track, and shared copies of your part empty with it. Ask `partContent` and `trackContent` for each object right before you delete it, and also before `rowUndo` of a row that made it: sends, EQ and other mixer settings leave no row, so yours is still the newest one. Answers of -1 mean "could not be told": take them as a yes. They err towards yes: a part the user dragged, or an input chosen again as it was, counts too. `whatUtf8` names the first thing found, for a log.
- **Controllers.** A value holds until the next event of the same kind, number and channel, so the one before a range reaches into it, and the last one you write reaches on after it: end with the value that should go on. An event can also move to the next one: `CU_ARR_CTL_RAMP` in a straight line, `CU_ARR_CTL_CURVED` along a curve, so a swell is two events; without these flags it is a step, also in a lane Cubase shows as ramps. A ramp ends at the next event whichever that is: one that starts before your range ends at the first event you write, so put one at each border when the way outside has to stay. Write steps for switches, bank numbers and (N)RPN. A pitch bend goes from -8192 to 8191, 0 is the middle. Cubase keeps values finer than MIDI: `CU_ARR_CTL_EXACT` marks those, and an event you read can be written back as it was. In a `CuArrControllerRange`, 0 is a real number and a real channel: set `number` and `channel` to -1 for "every one".
- **`otherContent` or `hiddenContent`.** `otherContent` still says 1 for a part with controllers, for mods that do not read them. If yours does, compare what `controllerList` gives with what you wrote and ask `hiddenContent` for the rest. Check `CU_SVC_HAS_FN(CuArrangeApi, api, controllerList)` first: an older core does not fill it.
- **A change of the mixer just before.** Cubase writes a change of a strip, an insert or an instrument into the MixConsole History a moment later, and crashes when the track is gone by then. `trackDelete`, `rowUndo`, `rowsUndo` and `rowsUndoAll` let it do that first; if it cannot yet, they answer `CU_ARR_BUSY`: try again in a later UI turn.
- **A name being typed.** `trackDelete`, `rowUndo`, `rowsUndo` and `rowsUndoAll` answer `CU_ARR_BUSY` while a text field of Cubase is open: a track name is written when the field closes, in a row of its own, also when the track is gone by then. Try again later.
- **Deleting is not asked about.** Cubase asks the user before it deletes a track with data, `trackDelete` does not: ask yourself. Sends and outputs that went to a deleted FX or group track are empty then, an Undo gives them back. Delete a group before the tracks routed to it, or the Undo leaves them on the default output.
- Known limit: Edit History groups you open yourself inside an edit (`undoGroupBegin`) are closed by `commit` and `abort` up to 16 deep, deeper ones when the mod call returns.
- Automation curves are written into the same edit by [`cubays.exp.automation`](#cubaysexpautomation-v1-cubaysservice_automationh-experimental), tempo, time signatures, markers, chords and arranger sections by [`cubays.exp.global`](#cubaysexpglobal-v1-cubaysservice_globalh-experimental).
- Audio events are edited in the same edit by [`cubays.exp.audio`](#cubaysexpaudio-v1-cubaysservice_audioh-experimental), the sound of a Sampler Track by [`cubays.exp.sampler`](#cubaysexpsampler-v1-cubaysservice_samplerh-experimental).
- **Bars and seconds.** A MIDI part does not go between a track in bars and one in seconds (linear time base): `partCopy`, `partCopyShared` and `partRestore` answer `CU_ARR_WRONG_KIND`. Make a new one there with `partCreate` and `notesAdd`.
- **One line on several tracks.** `partCopyShared` onto each of them, and a transpose per track with [`cubays.exp.modifiers`](#cubaysexpmodifiers-v1-cubaysservice_modifiersh-experimental). Cubase's Edit > Functions > Convert to Real Copy makes one of them independent again; from a mod, `partCopy` to the same place and `partDelete` of the old one. With a shared part on another track Cubase refuses to switch a track between bars and seconds.
- Whole bars, with all tracks and what holds for the song, are put in, taken out and copied in the same edit by [`cubays.exp.time`](#cubaysexptime-v1-cubaysservice_timeh-experimental).
- Note Expression, expression maps and articulations are read and written by [`cubays.exp.expression`](#cubaysexpexpression-v1-cubaysservice_expressionh-experimental).
- `partList` leaves pattern events out; [`cubays.exp.pattern`](#cubaysexppattern-v1-cubaysservice_patternh-experimental) reads them.
- Not in it yet: SysEx.

### `cubays.exp.audio` v1 (`cubays/service_audio.h`, experimental)

New in Cubays 1.3.0. Reads and edits the audio events of the active project. UI-thread-only. Requires a trusted symbol map, `cubays.exp.arrange` and every Cubase function, field and vtable it uses; returns `NULL` on any miss. Use `cuGetAudioApi(H)`; the header has a complete example that moves everything of a track from a bar on. An event is a window on a clip: nothing here changes a file, and only `clipChange` changes a clip.

| Function | Answers |
|---|---|
| `eventList(track, part, out, cap)` | the audio events and audio parts of a track, or the events in a part: place in quarter notes and seconds, how far the edges can be drawn out, volume, fades, crossfades, pitch, stretch, name, muted, selected, locked |
| `eventInfo(event, out)` | one of them |
| `selectedList(out, cap)` | what is selected in the project window, on every track |
| `clipInfo(event, out)` | the clip it shows: file, length, sample rate, the tempo, time signature and length in bars Cubase has for it, Musical Mode, how many events show it |
| `clipEvents(event, out, cap)` | the events that show the same clip, on every track and in audio parts |
| `automationFollows()` | whether "Automation follows Events" is on in Cubase |
| `eventCut(self, event, ppq, before, after)` | cuts it in two |
| `eventsMove(self, events, count, byPpq)` | moves them on their tracks, all by the same distance; at a place with another tempo an event keeps its seconds, a clip in Musical Mode and an audio part on a track with musical time base their bars |
| `eventCopy(self, event, track, startPpq, out)`, `eventToTrack(..)` | a copy with all its settings; to another track |
| `eventsDelete(self, events, count)` | |
| `eventChange(self, event, change)` | trims it, sets volume, fades, pitch, mute and name. Volume and pitch also by a difference (`CU_AUDIO_PITCH_BY`: -1 = a semitone lower, a fine tune stays), fades in seconds or quarter notes |
| `eventsCrossfade(self, first, second, on)` | over the overlap of the two |
| `eventStretch(self, event, how, value)` | longer or shorter with the same pitch: by a factor, to one, or to a length in quarter notes |
| `eventKeep(self, event, out)`, `eventRestore(self, kept, track, out)`, `eventLetGo(self, kept)` | keeps a copy of an event or an audio part you are about to delete or cut, outside the project, and writes it again later, when `rowUndo` cannot do it any more; ends with the project switch |
| `eventsGlue(self, events, count, out)` | two halves of a cut become one event again, all else one audio part |
| `eventRepeat(self, event, times, every, shared, idsOut)` | copies behind each other on the same track; `shared` counts for an audio part |
| `clipChange(self, event, change)` | the clip itself, as Sample Editor > Definition: Musical Mode on or off (Cubase 16 calls it Follow Tempo), tempo, time signature, length in bars |
| `volumeCurve(event, out, cap)`, `volumeCurveSet(self, event, points, count)` | the volume curve drawn in the event: points with a position in the project, a volume and how it goes on to the next one (straight, a step, curved); written as a whole, 0 points take it away |
| `fadeShape(event, which, kind, out, cap)`, `fadeShapeSet(self, event, which, kind, points, count)` | the shape of a fade in or out as points from 0 to 1 and the way through them: lines, a spline, a damped spline. Its length is `eventChange`'s |
| `processList(event, out, cap)`, `processShape(event, index, kind, out, cap)`, `processAlgorithm(index, name, cap)` | what Direct Offline Processing has done to the event: each process with its settings, the points of a fade or an envelope, the algorithms of Time Stretch and Pitch Shift by name |
| `processRun(self, events, eventCount, processes, processCount, title)`, `processDrop(self, which, count, title)`, `processState(self, rowOut)` | uses Cubase's own processes on events, takes some out of their lists; neither is part of an edit |

- **Part of an edit.** Everything `cubays.exp.arrange` says about an edit holds here: `begin`, then calls of all these services in any order, then `commit` for one Edit History row; one refusal takes all of it back. Refused besides that: `CU_AUDIO_IN_PART`, `CU_AUDIO_MUSICAL_MODE`, `CU_AUDIO_NO_OVERLAP`, `CU_AUDIO_IN_CROSSFADE`, `CU_AUDIO_NO_TEMPO`, `CU_AUDIO_SLICED`.
- **`clipChange` counts for every event of the clip**, wherever it is; `clipEvents` lists them. Switched on, an event becomes as many bars long as its sound has at the tempo of the clip and loses its own stretch; switched off, it plays the same piece as fast as the file. Starts and fades stay.
- **Direct Offline Processing runs beside you.** Cubase computes on a thread of its own and makes the Edit History row itself when it has ended: call `processState` until it answers something else than `CU_AUDIO_WORKING`, and make no edit before. An event whose clip others show too gets a clip of its own first; compare `CuAudioClip.uses` before to tell the user.
- **Lengths are times.** An event is as many seconds long wherever it lies; `endPpq` follows from the tempo there.
- **To a tempo:** `eventStretch(H, event, CU_AUDIO_STRETCH_TO, clip.bpm / bpm)`. Look at `clip.bpm` first: for many files it is 0 or a guess.
- **Automation stays** where it is when events move. `automationFollows` tells what the user has chosen in Cubase; move the points with `cubays.exp.automation`.
- Not in it yet: changing the events inside of audio parts, event colours, warping.

### `cubays.exp.sampler` v1 (`cubays/service_sampler.h`, experimental)

New in Cubays 1.3.0. Reads and sets the sound of a Sampler Track and the simple part of its Sampler Control. UI-thread-only. Requires a trusted symbol map and `cubays.exp.arrange`; returns `NULL` on any miss. Use `cuGetSamplerApi(H)`; the header has a complete example that makes a track, loads a sound and sets it up in one edit. `trackCreate` and `trackDelete` of `cubays.exp.arrange` make and delete the track (`CU_TRACK_SAMPLER`).

| Function | What it does |
|---|---|
| `soundInfo(track, out)` | the file, whether it is missing, its frames, sample rate, seconds and channels |
| `controlInfo(track, control, out)` | one control: value, unit, limits, and the text Cubase shows |
| `controlChoice(track, control, value, buf, cap)` | the name of one entry of a list (loop mode, filter type ..) |
| `envelopeInfo(track, out)` | the volume envelope as attack, decay, sustain and release in seconds |
| `soundLoad(self, track, file)` | another sound; everything on it starts anew |
| `controlsSet(self, track, sets, count)` | up to `CU_SAMPLER_SETS_MAX` controls at once |
| `envelopeSet(self, track, envelope)` | the volume envelope |
| `stateGet(track, buf, cap)`, `stateSet(self, track, data, size)` | everything that is heard of it as bytes, and back again |
| `settleMs(track)` | how long to wait between a setter here and a parameter of the plug-in |

- **The four setters** belong between `begin` and `commit` of `cubays.exp.arrange` and answer `CuArrStatus` values. `CU_SAMPLER_FILE_REFUSED`: the file is not there, or not WAV or AIFF; the sound that was there stays. `CU_SAMPLER_NOT_TAKEN`: Cubase has paused its audio, as it does for a moment after a track was made or deleted, and now and then it seems to go on only when the UI thread is free. The old sound is back; end the edit and call again half a second later. `CU_SAMPLER_NOT_HERE`: the Sampler Track of this Cubase has not got the control.
- **Undo.** Cubase itself has no Edit History for the Sampler Control. These edits have: Undo of `soundLoad` brings back the old sound with all that was set on it, Undo of the other two only what they changed. A knob the user turned in between is not in the Edit History, so Undo of an older `soundLoad` takes it back too.
- **Order.** `soundLoad` first, then the controls: a new sound puts all of them back.
- **A state** from `stateGet` is opaque and good until Cubase ends. It names the sound by the path of its file and does not hold it. `stateSet` takes it on any Sampler Track; what is not one, or is from another version of the plug-in, is `CU_SAMPLER_OTHER_STATE` and changes nothing.
- **Files stay where they are.** Nothing is copied into the project folder and Cubase asks nothing; the Pool lists the file under its plug-ins.
- **Start, end and loop** are percent of the file, as in Cubase: `seconds = percent / 100 * CuSamplerSound.seconds`.
- **The filter is off** on a new sound: set `CU_SAMPLER_FILTER_ON` together with the cutoff.
- **The envelope.** Cubase keeps it as points; `CU_SAMPLER_ENVELOPE_DRAWN` says that it has a shape of its own, which `envelopeSet` replaces.
- **While it plays.** Each of the four setters cuts off the notes of this track that sound at this moment, and writes no automation. For a knob that is to move while the song plays, use the parameters of `cubays.exp.plugins`.
- **`cubays.exp.plugins` for the rest.** The Sampler Track's plug-in has over 200 parameters; `instrumentOfTrack` gives its id. Between a parameter written there and a setter of this service on the same track, either way round, let `settleMs(track)` pass: the later one can take the earlier one back.
- Not in it: slices, AudioWarp, modulation, the envelopes of filter and pitch.

### `cubays.exp.expression` v1 (`cubays/service_expression.h`, experimental)

New in Cubays 1.3.0. How a note is played: Note Expression, expression maps and articulations of the active project. UI-thread-only. Requires a trusted symbol map, `cubays.exp.arrange` and every Cubase function, field and vtable it uses; returns `NULL` on any miss. Use `cuGetExpressionApi(H)`; the header has a complete example.

| Function | Answers |
|---|---|
| `expressionList(track, out, cap)` | what the instrument of the track offers: number, name, unit, default, steps, bipolar, one-shot |
| `noteInfo(part, note, out)` | how many curves the note has, its length and its release part |
| `curveList(part, note, out, cap)`, `curveGet(part, note, key, out, cap)` | which expressions have a curve; the points of one |
| `curveSet(self, part, note, key, points, count)` | writes the curve of one expression, in place of the one there is; no points: takes it away |
| `curvesDelete(self, part, note)`, `releaseSet(self, part, note, releasePpq)` | takes every curve away; sets the length of the release part |
| `mapList(out, cap)`, `mapOfTrack(track, out)` | the expression maps of the project; the one a track uses |
| `articulationList(map, out, cap)`, `slotList(map, out, cap)` | what a map offers; what it sends for it: key switches, channel, transpose, velocity |
| `mapLoad(self, path, out)`, `mapSet(self, track, map)` | reads a `.expressionmap` file into the project; gives a track a map or takes it off |
| `noteArticulations(part, note, out, cap)`, `articulationSet(self, part, notes, count, number)`, `articulationClear(..)` | the articulations of single notes |
| `directionList(part, out, cap)`, `directionSet(self, part, number, fromPpq, toPpq)`, `directionClear(..)` | the articulations that hold from a position on |

- **Part of an edit.** Everything `cubays.exp.arrange` says about an edit holds here: `begin`, then calls of all these services in any order, then `commit` for one Edit History row; one refusal takes all of it back. Refused besides that: `CU_EXPR_NO_MAP`, `CU_EXPR_OTHER_SORT`, `CU_EXPR_NOT_A_MAP`.
- **A curve belongs to its note.** Positions count from the start of the note in quarter notes, so moving or copying the note takes the curve along. It can reach on into the release part.
- **Cubase holds each value until the next point.** Mark a point with `CU_EXPR_POINT_RAMP` for a line to the next one: it is written as many points, 10 ms apart, and read back as these.
- **Attribute or direction.** `isDirection` of an articulation says which one it is. An attribute is set on notes (`articulationSet`) and is only for them. A direction holds for every note from its position on, so `directionSet` takes a range and sees to it that what held at its end before goes on there.
- **One of each group at a time.** Setting one replaces the one of its group; those of other groups stay.
- **Which one is it.** An articulation is named by its number in the map of the track. Read the list again when the user may have changed the map.
- Not in it yet: making and changing maps.

### `cubays.exp.pattern` v1 (`cubays/service_pattern.h`, experimental)

New in Cubays 1.3.0. The pattern events of a track and what is in the patterns they play (Pattern Editor). It only reads. UI-thread-only. Requires a trusted symbol map, `cubays.exp.arrange` and every Cubase function and field it uses; returns `NULL` on any miss. Use `cuGetPatternApi(H)`.

| Function | Answers |
|---|---|
| `eventList(track, out, cap)` | the pattern events in the order of their start: id, start, length, which pattern each plays, muted, selected |
| `trackInfo(track, out)` | drum or melodic, how many patterns the track has, the one the Pattern Editor shows |
| `patternInfo(track, pattern, out)` | name, steps, length of a step, swing, direction, how many lanes and curves |
| `laneList(track, pattern, out, cap)` | per lane: pitch, name of the sound, steps, length of a step, swing, offset, direction, muted, solo, silent, how many steps start a note |
| `stepList(track, pattern, lane, out, cap)` | the steps that start a note: number, length when tied, velocity and its variance, probability, repeats, gate, offset |
| `curveList(track, pattern, out, cap)` | the lanes for automation and MIDI controllers: name, the lane they are for, how many steps have a value of their own |

- **A track with patterns only has no parts.** `partList` of `cubays.exp.arrange` answers 0 for it. Ask `eventList` too before you take a track or a range for empty.
- **An event plays its pattern from the first step on**, again and again until the event ends. Several events may play the same pattern: read it once.
- **Every lane has a length of its own.** It starts again after its own `steps` of `stepPpq` each, also in the middle of the pattern.
- **Numbers count from 0**, patterns, lanes and steps; Cubase shows them from 1.
- Not in it yet: the values of the curves, writing.

### `cubays.exp.modifiers` v1 (`cubays/service_modifiers.h`, experimental)

New in Cubays 1.3.0. The MIDI Modifiers of a track (the section of that name in the Inspector): they change what is heard and leave the notes as they are. UI-thread-only. Requires a trusted symbol map, `cubays.exp.arrange`, `cubays.exp.mixer` and every Cubase function and field it uses; returns `NULL` on any miss. Use `cuGetModifiersApi(H)`; the header has a complete example.

| Function | Answers |
|---|---|
| `get(track, layer, out)` | whether the section is on, transpose, velocity shift, velocity and length compression in percent, the two randoms and the two ranges |
| `set(self, track, layer, want, flags, out)` | writes the values named in `want->fields`, none when one of them cannot be taken; `out` is what the track has after it. `CU_MODIFIERS_CHECK_ONLY` writes nothing |

- **What `noteList` gives is what is written, not what is heard.** With `on` and `changes`, reckon with it: pitch + transpose; (velocity + shift) times the percentage; length times the percentage; then the randoms, then the ranges.
- **Which tracks.** MIDI, instrument, sampler and drum tracks, with `layer` 0. A disabled instrument track has none. An instrument stack has a transpose, a key range and a velocity range for each layer: its handle with `layer` 1 to 8, the `layer` of `CuArrTrack`; one no track plays answers `CU_MODIFIERS_WRONG_KIND`. The key range looks at the note as it is written, before the transpose. The modifiers of a track in the stack act on its own parts only.
- **Values outside are refused** with `CU_MODIFIERS_OUT_OF_RANGE`; Cubase itself would take the nearest one. A percentage is taken to the nearest tenth. Of a random or a range that is off, `min` and `max` mean nothing.
- **No row in the Edit History**, as after a change by hand, and none for `cubays.exp.arrange` to undo. To take it back, `set` what `get` gave before. Cubase puts a part of the values of an instrument track into the MixConsole History, of a MIDI track none. Undo and Redo there bring back a target without its `min` and `max`: do not count on them.
- **Needs no edit** of `cubays.exp.arrange`, works while Cubase plays, and is saved with the project.
- Not in it: Hermode Tuning (Cubase opens a notice when it is switched on), the presets of the section, MIDI Inserts and MIDI Sends.

### `cubays.exp.automation` v1 (`cubays/service_automation.h`, experimental)

New in Cubays 1.3.0. Reads and writes the automation curves of the active project: volume, pan and mute of a track, the sends, the parameters of inserts and instruments. UI-thread-only. Requires a trusted symbol map, `cubays.exp.arrange`, `cubays.exp.mixer`, `cubays.exp.chain` and every Cubase function, field and vtable it uses; returns `NULL` on any miss. Use `cuGetAutomationApi(H)`; the header has a complete example. A `CuAutoTarget` names the value: the channel or the track with volume, pan, mute, send level or send switch, or the plug-in with a VST3 ParamID. By its track you also reach a track you have just made in the same edit.

| Function | Answers |
|---|---|
| `laneInfo(target, out)` | number of points, whether the value jumps or moves between them, Read, Write, lane muted, whether it can be written now and if not why, trim curve, Virgin Territory, the present value |
| `laneList(track, out, cap, others)` | the curves of a track that have points; `others`: how many there are that have no `CuAutoTarget` |
| `pointList(target, from, to, out, cap)` | the points of a range |
| `valueAt(target, ppq, out)` | the value the curve gives at a position, as Cubase calculates it |
| `normOfDb`, `dbOfNorm` | between decibels and the 0..1 of a volume or send level |
| `pointsReplace(self, target, from, to, points, count, after, out)` | writes your points into the range in place of what is there, inside an edit of `cubays.exp.arrange` |
| `setSwitches(self, target, read, write)` | Read and Write; needs no edit |

- **The range is all that changes.** Alone, two points on an empty curve would move the value in the whole project. So `pointsReplace` adds the points that keep the curve outside your range as it was: 1 tick (1/480 quarter note) before and after it, and in an empty curve one at the start of the project. `after` chooses what follows: `CU_AUTO_AFTER_KEEP` the old curve, `CU_AUTO_AFTER_HOLD` your last value up to the next point, `CU_AUTO_AFTER_NOTHING` nothing is added, also not before the range.
- **Values are 0..1**, volume and send level as the position of the fader: a line between two points is straight in fader position, not in decibels.
- **Read.** With Read off a curve does nothing. The switch belongs to the channel, send or plug-in, not to one curve, and is in no history: look at `laneInfo().readOn`, switch it on if you need it, and put it back yourself. Cubase couples the two: Write on switches Read on too, Read off switches Write off too.
- **Part of an edit.** Everything `cubays.exp.arrange` says about an edit holds here: `begin`, then `trackCreate`, `notesAdd`, `pointsReplace` in any order, then `commit` for one Edit History row; one refusal takes all of it back. Refused besides that: `CU_AUTO_CANNOT` (Cubase does not automate the value there), `CU_AUTO_WRITING` (Cubase is recording this curve now), `CU_ARR_LOCKED`.
- **Undo** brings the old points back exactly. When the row held the first points of a curve, Cubase puts the value back too, in one of the next UI turns. The empty lane stays, hidden and without effect; Cubase leaves the same. While Cubase records automation `rowUndo` answers `CU_ARR_FAILED`.
- **Your own curve and `trackContent`:** `cubays.exp.arrange` counts every curve with points as other content, also one you wrote. Compare `pointList` with what you wrote before you delete the track.
- **Put back without Undo:** keep `pointList` of the whole curve before you write, and write what lay between `CuAutoWritten.fromPpq` and `.toPpq` there again with `CU_AUTO_AFTER_NOTHING`.
- **Curved segments** can be written when `flags` has `CU_AUTO_CAN_CURVE`. Cubase keeps about 160 KB for every different shape until it quits: use few, rounded numbers.
- Not in it: MIDI controller lanes, trim curves, automation of MIDI parts.

### `cubays.exp.global` v1 (`cubays/service_global.h`, experimental)

New in Cubays 1.3.0. What holds for the whole song of the active project: tempo, time signatures, markers, chords and the arranger, read and written. UI-thread-only. Requires a trusted symbol map, `cubays.exp.arrange` and every Cubase function, field and vtable it uses; returns `NULL` on any miss. Use `cuGetGlobalApi(H)`; the header has a complete example. Positions are quarter notes, bars are counted as Cubase shows them.

| Function | Answers |
|---|---|
| `tempoInfo(out)`, `tempoList(from, to, out, cap)` | whether the Tempo track is on, the fixed tempo, the limits; the tempo points of a range, each a jump or the end of a ramp |
| `tempoReplace(self, from, to, points, count, after, out)` | writes your points into the range in place of what is there |
| `setTempoTrack(self, on, title)` | the Tempo track on or off: a part of your open edit (no title needed), without one an Edit History row of yours |
| `signatureList(out, cap)`, `signatureSet(self, bar, bars, num, den, out)`, `signatureRemove(self, bar)` | the time signatures; one from a bar on for some bars or up to the next one; takes one out |
| `markerList(out, cap)`, `markerAdd(self, marker, numberOut)`, `markerChange(self, which, to)`, `markerDelete(self, which)` | position markers and cycle markers of the Marker track, and which ones are selected. What the user sets by key while there is no Marker track is not among them |
| `chordInfo(out)`, `chordList(from, to, out, cap)`, `follows(track)` | whether there is a Chord track and how many tracks follow it; the chords; how a track follows them |
| `chordsReplace(self, from, to, chords, count, after, out)`, `chordParse(text, out)` | writes chords into the range; `"F#m7b5/A"` as a chord |
| `sectionList(out, cap)`, `sectionAdd(self, section, indexOut)`, `sectionChange(self, index, fields, to)`, `sectionDelete(self, index)` | the sections of the Arranger track, each with "the 2nd of 3 with this name" |
| `chainList(out, cap)`, `chainSteps(chain, out, cap)` | the arranger chains, and each pass a chain plays; read only |
| `arrangerMode()`, `setArrangerMode(self, on)` | whether the arranger plays its chain; the switch needs no edit and is in no history |

- **Part of an edit.** Everything `cubays.exp.arrange` says about an edit holds here: `begin`, then these calls and those of the other services in any order, then `commit` for one Edit History row; one refusal takes all of it back.
- **The range is all that changes.** `after` chooses what follows it: `CU_GLB_AFTER_KEEP` what was there before, from the end of the range on; `CU_GLB_AFTER_HOLD` your last tempo or chord up to the next one; `CU_GLB_AFTER_RAW` nothing is added. A ramp that crosses a border keeps its line outside; to meet it, a point can lie 1 tick (1/480 quarter note) beside a border.
- **Put back without Undo:** keep the list of the whole song before you write, and write it again over the whole song with `CU_GLB_AFTER_RAW`.
- **What moves with it.** On tracks with musical time base everything keeps its quarter note, on tracks with linear time base its second. An edit takes effect call by call: write the tempo first, with `setTempoTrack` where it is off, then the rest lies where you say, on linear tracks too. Later time signatures keep their bar numbers.
- **Following tracks.** A track that follows the chords gets other notes from Cubase when a chord changes, in the same row: `CuGlbWritten.tracksChanged` and `.tracks` name them. Tell the user.
- **A missing track** (Marker, Chord, Arranger) is made by the first write, in the same row; `trackMade` says so for chords.
- **"The second chorus"** can be the second section of that name from the left (`CuGlbSection.nth`) or the second time it is heard (`CuGlbChainStep.nth`): use the second while `arrangerMode` is 1, and say which one you took. All passes of one section are the same place in the project, an edit there changes each of them.
- Not in it: scale events, voicings, changing chains, how a track follows the chords, the Transpose and Signature of single parts.

### `cubays.exp.time` v1 (`cubays/service_time.h`, experimental)

New in Cubays 1.3.0. Works on a stretch of the song with everything that lies in it. UI-thread-only. Requires a trusted symbol map, `cubays.exp.arrange`, `cubays.exp.automation`, `cubays.exp.global` and every Cubase function, field and vtable it uses; returns `NULL` on any miss. Use `cuGetTimeApi(H)`; the header has a complete example and says exactly what moves.

| Function | Answers |
|---|---|
| `timeInsert(self, at, length, tracks, count)` | puts empty time in; what starts there or later moves back |
| `timeRemove(self, from, to, tracks, count)` | takes a stretch out with all that is in it; what is behind it moves up |
| `timeCopy(self, from, to, at, how, tracks, count)` | copies a stretch: `CU_TIME_INSERT` moves back what is at the new place, `CU_TIME_OVER` lays the copy on top of it |

- **Part of an edit**, as everything that writes: `begin` of `cubays.exp.arrange`, these calls with those of the other services in any order, `commit` for one Edit History row; one refusal takes all of it back.
- **All tracks or some.** `NULL`, 0 is the whole song: every track, hidden ones too, automation, tempo, time signatures, markers, chords, arranger sections. Named tracks move alone with their automation; a folder stands for all tracks in it.
- **Whole bars.** Every time signature stays with the music it stood at, and one can only stand at the start of a bar: take the positions from `posAtBar` and put in, take out or copy whole bars, else the call is refused when a signature would come inside a bar.
- **A copy of the whole song** brings its tempo and its time signatures; behind it both are as before.
- **Across a border** a part or an audio event is cut; a cycle marker or an arranger section gets longer or shorter. Pieces have new ids, all else keeps its id.
- **Locked.** With the whole song locked and frozen tracks stay where they are, their automation moves: say so, or name the tracks. A locked track you name, itself or by its folder, and a part an insert would have to move against its lock attributes are `CU_ARR_LOCKED`.
- Not in it: locators, the cursor, the chains of the arranger.

### `cubays.exp.mixer` v1 (`cubays/service_mixer.h`, experimental)

New in Cubays 1.3.0. UI-thread-only. Reads and sets volume, pan, mute and solo of a mixer channel of the active project. Requires a trusted symbol map and every Cubase function, field and vtable it uses; returns `NULL` on any miss. Use `cuGetMixerApi(H)`. Channels are `CuDeviceId`s, the same numbers as in `cubays.exp.mixer_history`. Do not store them: when the project is opened again, some channels get another number.

| Function | Answers |
|---|---|
| `channelOfTrack(track)` / `trackOfChannel(id)` | the channel of an audio, instrument, sampler, group, FX, VCA or MIDI track, or of an input or output, and back; 0 / `NULL` = none, or no handle yet |
| `outputs(out, cap)` | the output channels, count-or-fill |
| `channelName(id, buf, cap)` | the name the MixConsole shows |
| `info(id, out)` | audio or MIDI channel, which values it has, which of them leave a MixConsole History entry, output / VCA / Link Group / Q-Link, and which values take linked channels along |
| `get(id, which, out)` | one value: the number, its unit and range, Cubase's own 0..1, and Cubase's text |
| `set(self, id, want, out)` | writes one value or several, and says what they read afterwards |
| `toText`, `fromText` | the text of a value, and the value of what a person types; anything that is not a value is refused |
| `toNormalized`, `fromNormalized` | between the unit and Cubase's own 0..1 (the fader's position) |
| `automation(id, which, out)` | Read, Write, the points on that value's curve, and whether a write would stay |
| `soloState(id, out)` | whether anything is soloed, this one's own mute, whether it is muted only by a solo |
| `linked(id, which, out, cap)` | the channels a change of this value takes along right now |

- Units are the owner's: dB (`CU_MIX_SILENCE_DB` = -oo) and -100 (L) .. 100 (R) on audio channels; on a MIDI channel (`CU_MIX_KIND_MIDI`) volume is 0..127 and pan -63..63, with -1 and -64 for "Off". Look at `kind` or `unit` before you add decibels.
- Results are a `CuMixStatus`. Below 0: nothing was written, and `CuMixResult.refused` names the value (0 when it is none of them: `CU_MIX_BUSY` while Cubase has a dialog open, or while the user holds a linked control and you asked for `CU_MIX_ONLY_THIS`). `CU_MIX_NOT_HELD` (1): written, but a value reads something else now or could not be read back; `differs` says which, and the result has what it is.
- **Pan** is one number only on a channel whose panner has one handle: the Stereo Balance Panner, a mono channel into a stereo bus, a stereo channel into a mono bus. With the Stereo Combined or Dual Panner, a surround panner or none (a mono channel into a mono bus), `values` lacks `CU_MIX_PAN` and every call for it answers `CU_MIX_OTHER_PANNER`.
- **Ask before you write.** With Read on and points on the curve Cubase takes the value back, at once while stopped and within a moment while playing (then `set` still answers `CU_MIX_OK`). `automation` says so beforehand, for one channel: ask it for each of `linked` too. The service does not refuse it.
- **Mute and solo.** A solo mutes every other channel through the same switch the owner uses. `get` reads what the M button shows; `soloState().ownMute` is the owner's own mute, which returns when the solo ends. While something is soloed `set` refuses a mute (`CU_MIX_SOLO_ACTIVE`): it would be lost or change the solo. A VCA fader cannot be muted and soloed at once: the one ends the other.
- **Linked channels move along**, as with the owner's fader: Link Groups, Q-Link, VCA faders, and the channels routed into a group, FX or output channel you mute (a Cubase preference, on by default; the mute of "Stereo Out" takes nearly the whole project). `linkedValues` and `linked` say it beforehand. To put a change back, read every channel first and write each with `CU_MIX_ONLY_THIS`. A VCA fader and a mute that goes on to sources refuse that flag (`CU_MIX_LINKED`; `leadsValues` names these values beforehand): write those first, without it, and the others after them (after a VCA fader's volume in a later UI turn).
- **History.** Volume and pan of an audio channel make a MixConsole History entry about 0.3 s later. Changes of one value within 10 s are one entry, also with a move the user just made, and a value set back within that time leaves none; another entry in between ends it. Mute, solo and all values of a MIDI channel make no entry, so keep the old value if you offer an undo.

```cpp
const CuMixerApi* mx = cuGetMixerApi(H);
if (mx) {
    CuDeviceId ch = mx->channelOfTrack(track);
    CuMixAutomation au{ sizeof au };
    if (ch && mx->automation(ch, CU_MIX_PAN, &au) == CU_MIX_OK && au.holds) {
        CuMixEdit want{ sizeof want, CU_MIX_PAN | CU_MIX_MUTE };
        want.pan = -46;                                     // L46
        want.mute = 0;
        CuMixResult now{ sizeof now };
        int s = mx->set(H, ch, &want, &now);                // CU_MIX_OK, CU_MIX_NOT_HELD: now.pan ..., below 0: refused
    }
}
```

### `cubays.exp.view` v1 (`cubays/service_view.h`, experimental)

New in Cubays 1.3.0. UI-thread-only. Selects tracks, MIDI parts and notes of the active project for the owner, and brings a track, a stretch of time or the editor of a part in sight. Requires a trusted symbol map; returns `NULL` when nothing of it works on this Cubase build, and a single function can be `NULL`: ask `CU_SVC_HAS_FN`. Use `cuGetViewApi(H)`. Tracks are those of `trackList`, parts and notes those of [`cubays.exp.arrange`](#cubaysexparrange-v1-cubaysservice_arrangeh-experimental).

| Function | Answers |
|---|---|
| `selectedTracks(out, cap)` / `selectedParts(out, cap)` / `selectedNotes(part, out, cap)` | what is selected, count-or-fill |
| `keepSelection(self, kept)` / `putSelectionBack(self, kept)` | keeps the whole selection, also audio events / selects that again and nothing else |
| `selectTracks(self, tracks, count)` / `selectParts(self, parts, count)` / `selectNotes(self, part, notes, count)` | replaces what is selected; count 0: nothing is. `selectParts` also scrolls to the first part, and selects the tracks when "Track Selection Follows Event Selection" is on |
| `selectTracksAsClicked(self, tracks, count)` | as `selectTracks`, and the record enable follows as at a click; not while Cubase records |
| `visibleRange(out)` | the time the project window shows |
| `showTrack(self, track)` | scrolls to the track when it is not wholly in sight |
| `showRange(self, startPpq, endPpq)` | zooms to it; Cubase's "Undo Zoom" takes it back |
| `scrollTo(self, startPpq)` | scrolls along the time, `startPpq` at the left edge (near the project end Cubase stops at the scroll end); the zoom stays |
| `showEditor(self, part)` | selects the part and opens the Lower Zone with its editor |
| `selectedRange(out, tracks, cap, count)` | the range of the Range Selection tool in the project window and the tracks it covers, with a folder those inside it too; `CU_VIEW_NONE`: there is none |
| `editorRange(out, parts, cap, count)` | the same in the Key Editor (not the Drum, Score or List Editor), and the parts an edit in it changes, also when there is no range |
| `editorParts(view, parts, cap)` | the parts an edit changes in the Key Editor whose event display `view` is, for a mod that is in that editor already |

- Results are a `CuViewStatus`. Below 0: not done. `CU_VIEW_NOT_SEEN` (above 0): done, but the owner cannot see it now, because the project window is minimised or the track is hidden or in a closed folder.
- **The selection is the owner's.** Change it to show him something, not to work: every edit of the core's services takes handles and ids. Call `keepSelection` before and `putSelectionBack` after.
- **Nothing is armed** (except by `selectTracksAsClicked` while Cubase does not record). With "Enable Record on Selected Audio Track" or "... MIDI Track" on, Cubase arms the track that gets the selection and disarms the one that had it. Here both stay as they are, so what the owner records on does not change.
- Nothing here is in a history or changes the project, no window comes to the front, and the keyboard stays where it is. `CU_VIEW_TYPING`: it could not, so nothing was done. That is while a text field of Cubase is open in the project window, and for `showEditor` while the owner types in the Lower Zone, as in a terminal there: the editor would take its place. With a button of a mod in the Lower Zone it works.
- **What he points at now.** A range is told while it is on his screen: with a tool that selects objects it is gone, and with the Range Selection tool it is there again. It goes along to the tracks he selects; with none selected it is on no track and not told. No note is selected any more once their editor is closed; `editorRange` tells which parts are open. For "these bars", take the range first, then what is selected, then the locators of [`cubays.exp.song`](#cubaysexpsong-v1-cubaysservice_songh-experimental) while the cycle is on.
- `showEditor` answers `CU_VIEW_KEEPS` when the editor is open and "Editor Content Follows Event Selection" is off: the part is selected, and the editor shows what it showed. That is the owner's setting; say so instead of closing his editor.

```cpp
const CuViewApi* view = cuGetViewApi(H);
uint64_t his = 0;
if (CU_SVC_HAS_FN(CuViewApi, view, showEditor) && view->keepSelection(H, &his) == CU_VIEW_OK) {
    int s = view->showEditor(H, part);                                  // 0 or above: he sees the part you mean
    // ... when he is done with it:
    view->putSelectionBack(H, his);
}
```

### `cubays.exp.chain` v1 (`cubays/service_chain.h`, experimental)

New in Cubays 1.3.0. UI-thread-only. Finds plug-ins, loads and removes them in the insert slots, the instrument slot and the channel strip of a mixer channel, and reads and sets the channel's sends, output, bypasses and side-chains. Requires a trusted symbol map and every Cubase function, field and vtable it uses; returns `NULL` on any miss. Use `cuGetChainApi(H)`. Channels are the `CuDeviceId`s of `cubays.exp.mixer`, the plug-in in a slot is the `CuDeviceId` that `cubays.exp.plugins` takes. Do not store either for after the project was closed.

| Function | Answers |
|---|---|
| `ready()` | whether a plug-in can be loaded or removed and a destination chosen now, and if not, why |
| `find(text, kinds, out, cap)` / `plugin(identity, out)` | the installed effects and instruments whose name or maker has every word, best match first, count-or-fill / the one with this identity |
| `slotCount(id, hasInstrument)` / `slot(id, slot, out)` | how many inserts, and whether there is an instrument slot / what a slot holds: device, identity, name, on, bypassed, missing, deactivated, window open, and what is lost with it |
| `load(self, id, slot, want, out)` | loads a plug-in, also with a kept state and its switches: putting one back is one call |
| `remove(self, id, slot, device, flags, out)` | empties a slot |
| `sendCount(id)` / `send(id, number, out)` / `setSend(self, id, number, want, out)` | a send's destination, level, pre / post and switch |
| `output(id, out)` / `setOutput(self, id, want, flags, out)` | where the channel's output goes |
| `destinations(id, number, out, cap)` | what Cubase offers now for a send, or with number -1 for the output |
| `moveSlot(self, id, from, to, device, flags, out)` / `orderSlots(self, id, devices, count, flags, out)` | moves a plug-in to another insert slot of its channel / brings all of them into an order |
| `midiOut(track, out)` / `midiPorts(track, out, cap)` / `setMidiOut(self, track, port, channel, flags, now)` | where a MIDI or instrument track plays / what its output list offers / sets the output, the MIDI channel or both |
| `strip(id, slots, cap)` / `stripModules(slot, out, cap)` | the places of the channel strip in the order of the signal / the modules that fit a place |
| `bypass(id, slot, on)` / `setBypass(self, id, slot, device, on, flags, out)` | the bypass of an insert, a strip module, the EQ or the Pre section |
| `sideChain(id, slot, out, cap, on)` / `sideChainSources(id, slot, out, cap)` / `setSideChain(self, id, slot, device, on, flags, out)` | the side-chain inputs of a plug-in and its switch / the sends, outputs and direct routings that go into them / sets the switch |
| `modulatorSlots(id)` | how many modulator slots a channel has |
| `mixHistory(self, out)` | the newest entry of the MixConsole History each way, and whether one is on its way |

- Results are a `CuChainStatus`. Below 0: refused, nothing was changed. Above 0: something was changed, but not as asked; after `CU_CHAIN_LOAD_FAILED` the slot is empty and the old plug-in is gone, so put it back. `CU_CHAIN_CANNOT_TELL`: it was done, but the project or channel was closed meanwhile or could not be read. `CU_CHAIN_UNCHANGED`: Cubase did not do it, and the slot holds what it held. `CU_CHAIN_CHECK_ONLY` makes every check and writes nothing.
- **Say what is lost before you replace or remove.** `replaces` / `device` is the plug-in the owner agreed to lose; if the slot holds another one by then, the call refuses (`CU_CHAIN_SLOT_CHANGED`). `CU_CHAIN_SLOT_LOSES` are the flags of what a load with the kept state does not bring back: the settings of a plug-in that is missing on this computer, automation, further outputs of an instrument, sends into its side-chain and its side-chain switch, Quick Controls, modulators, and a Pin Connector or arrangement that is not the default. The comment on `load` in the header has the whole list, with the few things no flag says. Automation of a plug-in on an output channel is not found.
- **A name is not a plug-in.** Several can have the same name: show `find`'s candidates, keep the identity. The same instrument can be in the project twice: take the device from the slot, and take it again after every load, for it is a new one.
- **A deactivated plug-in or a disabled track is not touched.** `load` and `remove` answer `CU_CHAIN_DEACTIVATED`, also when it is not clear; `slot` says so with `CU_CHAIN_SLOT_DEACTIVATED`. The owner switches it on first, or ends Constrain Delay Compensation when that has the plug-in switched off. While a track is disabled Cubase may have no channel for it at all (`CU_CHAIN_GONE`).
- **Channel strip.** Its places have slot numbers by what they are for (`CU_CHAIN_STRIP_COMPRESSOR` ..), for `slot`, `load`, `remove` and the bypass; the owner can change their order, `strip` tells it. Only what `stripModules` lists fits a place, and it fits nowhere else (`CU_CHAIN_WRONG_KIND`): the strip's modules have identities of their own, also where an insert plug-in has the same name. The EQ (`CU_CHAIN_STRIP_EQ`) and the Pre section (`CU_CHAIN_PRE_SECTION`) are always there and cannot be loaded or removed. The values of all of them are read and set with `cubays.exp.plugins`.
- **Side-chain** from another channel: `setSideChain` on, then `setSend` of that channel with a destination of `sideChain`. Cubase does not offer the inputs before the switch is on, and switching it off leaves the sends pointing there. Taking the plug-in out empties them: keep the switch, `sideChainSources` and each `send` before.
- **Modulators** are in slots `CU_CHAIN_MODULATOR_SLOT + 0`, `1` .., for every function that takes an insert slot; `find` and `load` know them as the kind `CU_CHAIN_MODULATOR`. What they move is in [`cubays.exp.modulation`](#cubaysexpmodulation-v1-cubaysservice_modulationh-experimental): keep its `list` before `remove`, for a removal cuts every connection (`CU_CHAIN_SLOT_MODULATES`). Put a modulator back with `load`, its state and its connections: Cubase's own Undo of a removal asks the owner in a dialog and brings it back without them.
- **A load blocks Cubase** until the plug-in is there (11 s have been seen for the first one in a session). Say so before, and do not repeat the call.
- **Moving keeps the plug-in.** `moveSlot` and `orderSlots` do what dragging does: the same plug-in with the same `CuDeviceId` is in the other slot, and nothing of `CU_CHAIN_SLOT_LOSES` is lost. Its automation Read and Write stay on too, which dragging switches off. Never use `remove` and `load` for it. A move into a taken slot pushes the others on, so for a wanted order give `orderSlots` all of it: `devices[i]` is to be in slot `i`, 0 for an empty one. `crossedFader` says how many plug-ins came to the other side of the channel's fader. To take it back, call `orderSlots` with the order there was, never Cubase's Undo: it loads every insert of the channel anew, and the sends into their side-chains, their Quick Controls and Read and Write are gone then.
- **A MIDI output is in no history**, also when the owner sets it: keep what `midiOut` said and set that to put it back. A port is found again by its name; `id` only chooses between two of the same name, in this session. An instrument track plays its own instrument (`CU_MIDI_OUT_FIXED`), so only its channel can be set. Setting stops the notes that sound there.
- `moveSlot`, `orderSlots`, `midiOut`, `midiPorts` and `setMidiOut` can be `NULL` while the rest of the service is there: ask `CU_SVC_HAS_FN(CuChainApi, cc, moveSlot)`.
- **Destinations** are found again by kind and name; `bus` and `channel` only choose between two of the same name. A renamed group is `CU_CHAIN_NOT_ALLOWED`, two of one name without a number `CU_CHAIN_AMBIGUOUS`. A destination that would make a loop is not offered. Choosing one does not switch the send on.
- **Not now.** Every write, and `destinations`, answers `CU_CHAIN_BUSY` while a menu, a drop-down list or another popup is open, for it keeps what it was opened for. Writes also while Cubase loads a plug-in into any slot, undoes or redoes. Loading, removing and choosing a destination are also refused while Cubase records; playing is no reason.
- **History.** Inserts, sends and outputs make a MixConsole History entry about 0.3 s later; sends and outputs set in one UI turn are one entry. A slot change and a change of values are never one: a send set while a load is not noted yet gets no entry at all, and Undo leaves it. Between a slot change and a change of values, also one made with `cubays.exp.mixer`, wait until `mixHistory` has nothing pending. `history` speaks only of the call's own entry. Loading, replacing or removing an instrument makes none in any history, so Undo would take back an older step: put it back with `load`.
- **Your write and the owner's.** A write never goes into the entry of a change the owner made before it: until Cubase has noted that change (0.3 s) an insert, send or output write answers `CU_CHAIN_BUSY`, so ask again a little later. The other way round Cubase itself can put them together: a change of the owner before your entry is there, or within 10 s to the same values, goes into your entry. Compare `send`, `output` or `slot` with what you wrote before you offer to undo. A change you have just made with `cubays.exp.mixer` counts like one of the owner's.
- A plug-in that faults while it takes its state gives `CU_CHAIN_STATE_LOST`, as `writeState` does. Every other fault during a write is passed on, not turned into a status. Known issue: after a plug-in has crashed inside a load, every write answers `CU_CHAIN_BUSY` until Cubase is started again.

```cpp
const CuChainApi* cc = cuGetChainApi(H);
CuChainPlugin found[8];
if (cc && cc->find("compressor", CU_CHAIN_EFFECT, found, 8) > 0) {      // more than one: let the owner choose
    CuChainSlot old{ sizeof old };
    if (cc->slot(ch, 0, &old) == CU_CHAIN_OK && !(old.flags & CU_CHAIN_SLOT_LOSES)) {
        CuChainLoad want{ sizeof want };
        want.replaces = old.device;                                     // 0: the slot has to be empty
        strcpy_s(want.identity, found[0].identity);
        CuChainLoaded now{ sizeof now };
        int s = cc->load(H, ch, 0, &want, &now);                        // CU_CHAIN_OK: now.device is in the slot
    }
}
```

### `cubays.exp.modulation` v1 (`cubays/service_modulation.h`, experimental)

New in Cubays 1.3.0. UI-thread-only. What the modulators of a track move, and by how much. Requires a trusted symbol map, what `cubays.exp.chain` requires, and Cubase's modulators; returns `NULL` on any miss. Use `cuGetModulationApi(H)`. The modulators themselves are loaded, removed and bypassed with [`cubays.exp.chain`](#cubaysexpchain-v1-cubaysservice_chainh-experimental), and their own values are parameters for [`cubays.exp.plugins`](#cubaysexpplugins-v1-cubaysservice_pluginsh-experimental).

| Function | Answers |
|---|---|
| `outputCount(modulator)` | how many outputs it has: one for every kind Cubase 16 comes with |
| `list(modulator, out, cap)` | its connections: output, target, depth, polarity, on; count-or-fill |
| `connect(self, want, flags, out)` / `set(self, want, flags, out)` / `cut(self, which, flags, out)` | makes a connection with its settings / changes them / takes it away |
| `rootValue(target, out)` | the owner's own setting of a value that is moved now |

- **Targets**: a parameter of a plug-in (`CU_MODULATION_PARAMETER`), the volume, the pan or a send level of the channel, all on the track of the modulator (`CU_MODULATION_OTHER_TRACK`). One output moves one value once (`CU_MODULATION_EXISTS`: use `set`). Another value the owner has connected, such as the mute, is listed as `CU_MODULATION_OTHER`; hand that target back to change, cut or make the connection again.
- **Depth** is -1 to 1 of the whole range of the value, not of the way to its end: 0.25 moves a cutoff by a quarter of its knob. `CU_MOD_BIPOLAR` goes to both sides of the setting, `CU_MOD_UNIPOLAR` to one.
- **A value that is moved reads as it is this moment** in the other services, also in `cubays.exp.mixer`. `rootValue` gives the setting; writing the value as always changes the setting.
- **Two ways.** The modulation functions of the host table (`modulationList` ..) take handles of watched tracks and tell of changes, for a mod whose window follows the owner. This service takes device ids on any track and the values of the channel, and connects with the depth in one step: a new mod that writes takes this one. Both make the same calls into Cubase.
- **History.** One write is one entry in the MixConsole History, about 3 s later; what is refused meanwhile is as for `load` of `cubays.exp.chain`. To take a write back, write what there was.
- The drawn curve of a Shaper and the script of a ModScripter are no parameters: they are only in the plug-in's state.

```cpp
const CuModulationApi* mo = cuGetModulationApi(H);
CuModulation c{};
c.modulator = lfo;                                    // CuChainSlot.device of a modulator slot
c.target = { synth, CU_MODULATION_PARAMETER, cutoffId };
c.depth = 0.3;
c.on = 1;
if (mo && mo->connect(H, &c, 0, nullptr) == CU_CHAIN_OK) { /* the cutoff moves */ }
```

### `cubays.exp.quick_controls` v1 (`cubays/service_quick_controls.h`, experimental)

New in Cubays 1.3.0. UI-thread-only. The eight Quick Controls of a track and of a plug-in by device id, on any track and for instruments too, and which parameter of a plug-in the user moves by hand. Requires a trusted symbol map and what `cubays.exp.chain` requires; returns `NULL` on any miss. Use `cuGetQuickControlsApi(H)`.

| Function | Answers |
|---|---|
| `list(device, out, cap)` | of a channel those of its track, of a plug-in its own: what each points to, its name and its value as Cubase shows them; count-or-fill |
| `point(self, device, number, target, flags)` | lets number 0 .. 7 point to a value, with `target` `NULL` to nothing |
| `learnStart(self, plugin)` / `learnPoll(self, plugin, &paramId, &before)` / `learnStop(self, plugin)` | listens to the controls of a plug-in; the poll answers 1, the ParamID of a control the user has taken in its window, and its value when the learn began |

- **Targets** are those of [`cubays.exp.modulation`](#cubaysexpmodulation-v1-cubaysservice_modulationh-experimental). A Quick Control of a track points to any value of the same track, that of a plug-in only to a parameter of its own. Set the value through its target, with `cubays.exp.plugins`, `cubays.exp.mixer` or `cubays.exp.chain`.
- **No undo.** Cubase keeps none of what a Quick Control points to, and does not mark the project as changed. Note what `list` gave and point it there again.
- **The learn points nothing anywhere.** It has no part in Cubase's own learn. One gesture is one control: what a macro knob moves along is left out. It goes on until `learnStop`, or until the plug-in or the project is gone (`CU_QUICK_CONTROL_NO_LEARN`), also when the user selects another track.
- **Two ways.** `insertQc*` and `trackQc*` of the host table take handles of watched tracks and tell of changes, for a mod whose window follows the owner.

```cpp
const CuQuickControlsApi* q = cuGetQuickControlsApi(H);
if (q && q->learnStart(H, synth) == CU_CHAIN_OK) { /* "turn the control you mean", then from a timer: */ }

uint32_t id = 0;
double before = 0;
if (q->learnPoll(H, synth, &id, &before) == 1) q->learnStop(H, synth);     // it is parameter `id` of the synth
```

### `cubays.exp.meters` v1 (`cubays/service_meters.h`, experimental)

New in Cubays 1.3.0: the level meters of the mixer channels, and where in the song a channel went over 0 dB. UI thread only. Use `cuGetMetersApi(H)`: on an older core, or on a Cubase build without a trusted symbol map, it returns `NULL`. It only reports: no meter, no highest value and no clip lamp of the user is changed or reset, and nothing is stopped.

| Function | Does |
|---|---|
| `read(channel, out)` | what the meter of a channel shows now: the level of each side, the highest since the user's last reset, the clip lamp, and the meter position (input, post fader, post panner) |
| `watch(self, channels, count, seconds)` | begins to watch these channels: usually the main output, or those the user names. `NULL` and 0: all of the active project. Answers how many. An earlier watch of the mod is replaced |
| `result(self, out)` | whether the watch runs or why it ended, for how long, and how many channels went over 0 dB |
| `watched(self, overOnly, out, cap)` | the channels of the watch, or only those that went over |
| `channel(self, channel, out, overs, cap)` | the highest of each side since the watch began, and the stretches over 0 dB: from, to, the highest in it, how many overs |
| `stop(self)` | ends the watch; the results stay until the next one |

```cpp
#include <cubays/service_meters.h>
#include <cubays/service_mixer.h>

static CuDeviceId g_out;                             // the main output

static void beforePlaying()
{
    const CuMetersApi* m = cuGetMetersApi(H);
    const CuMixerApi* mixer = cuGetMixerApi(H);
    if (m && mixer && mixer->outputs(&g_out, 1) > 0) m->watch(H, &g_out, 1, 0);
}

static void whereItClips()                           // while it plays or later
{
    const CuMetersApi* m = cuGetMetersApi(H);
    CuMeterOver overs[CU_METERS_MAX_OVERS];
    const int n = m ? m->channel(H, g_out, nullptr, overs, CU_METERS_MAX_OVERS) : 0;
    for (int i = 0; i < n; ++i)
        H->log(H, CU_LOG_INFO, "over from %.2f to %.2f (quarter notes), up to %.1f dB", overs[i].fromPpq, overs[i].toPpq, overs[i].highest);
}
```

- **Channels** are the `CuDeviceId` of [`cubays.exp.mixer`](#cubaysexpmixer-v1-cubaysservice_mixerh-experimental). The main output ("Stereo Out") is the first of its `outputs`; when a project has several, the core does not tell which one is the Main Mix: watch them all. A track's channel comes from `channelOfTrack`. A MIDI channel and a VCA fader answer `CU_METERS_NO_LEVEL`.
- **The values are Cubase's own**, at the user's meter position and with the fall-off of the Preferences, for channels out of sight and with every MixConsole closed too. A level read now and then can miss a short peak; the highest value cannot, and a watch sees every value Cubase writes, about 60 a second. A muted channel, and what already went into a muted output, shows nothing after the fader. An export has channels of its own and moves no meter.
- **Stretches.** Overs with at most one second between them (`CU_METERS_GAP_SECONDS`) are one stretch. Of a channel the 64 stretches with the highest peaks are kept (`CU_METERS_MAX_OVERS`), in the order they happened; `CU_METERS_CUT` says that there were more and `stretches` how many. As with Cubase's lamp, exactly 0 dB is over on an output channel only.
- **How exact a place is.** Within 0.05 s of the place in the file with audio blocks of 480 samples, with latency in the channel too (measured); about 0.1 s at 2048 and 0.2 s at 4096. The end can be earlier: Cubase's meter falls slowly, and what is quieter than that is not seen. A sound that fades out ends in the list at most when the meter would still need its way down to 0 dB, 0.05 s for each dB at a fall-off of 20 dB a second, 0.11 s at 9. For the same reason one long over with a loud peak in it can count as two `overs`.
- **Jumps.** A stretch never goes across a start, a stop, the end of a cycle or a click in the ruler; `run` counts these pieces, so a cycle gives the same place once for each round. For a moment after a jump the meter still shows the sound before it: when the channel was over then, the first 0.08 s count to that stretch, and a short over exactly there has no place of its own.
- **When Cubase is not playing** (an instrument played by hand), `CU_METERS_NOT_PLAYING` is set and `from` and `to` are where the project cursor stands.
- **The end of a watch.** By `stop`, after its time (`CU_METERS_DEFAULT_SECONDS`, at most an hour), when another project becomes active (its results go too), and with the mod. A channel that is deleted keeps what was seen of it, and is watched again about a second after Undo has brought it back.
- **What it costs.** The hook goes in when the first mod asks for the service, about 0.1 s once; when Cubase is playing then, with the first watch, and that can be heard as a drop-out with very small audio buffers (all threads stand still for 1 to 2 ms). Ask for the service in `CubaysModMain`, before the mod puts in hooks of its own (those already waiting become active with it). Without a watch the hook costs one comparison for each channel and update, with one 1 to 2 microseconds; with 165 channels that is 1 to 2 % of the UI thread. `read`, and `watch` with a list, look each channel up by its id: up to 0.4 ms in a project of 200 tracks.
- When a call into Cubase fails, every function answers `CU_METERS_UNAVAILABLE` for the rest of the session, and the log says so.

### `cubays.exp.mixer_history` v1 (`cubays/service_mixer_history.h`, experimental)

New in Cubays 1.2.0 (`NULL` on a 1.0.0 core). UI-thread-only. Requires a trusted symbol map and all MixConsole History symbols/vtables/hooks; returns `NULL` on any miss. Use `cuGetMixerHistoryApi(H)`.

| Function | Answers |
|---|---|
| `subscribe(self, cbs, user)` / `unsubscribe(self, token)` | UI-thread `onGate` (`CU_MH_DENY > CU_MH_ALLOW > CU_MH_PASS`), `onChangeBound`, `onCommitIdlePre`, `onCommitIdlePost`, `onUndoRedo`, `onChangeFreed`, `onFormatName`; `CU_MH_FLAG_FIXUP_CHANNEL_BIND` makes the core repair how Cubase binds an entry to its device before `onChangeBound`: an entry that Cubase binds to a channel again (Delete Track, then Project Undo) keeps the device it was recorded for, and an entry of an F11 rack instrument, which Cubase leaves without a channel, gets the instrument's active output channel |
| `hostClockSec(outSec)` / `trackerState(out)` | reads Cubase's transport clock and active tracker `ProjectData` snapshot |
| `readGateValueNormalized(ctx, outNorm)` | lazily reads the gated parameter's normalized float inside `onGate` |
| `changeInfo(change, out)` | reads plain fields of a live opaque `CuMixerChangeId` (ABA-safe) |
| `resetMergeWindow()` | clears Cubase's merge window timestamp on the active project |
| `keepApart()` | right after a write of yours: the row of that write stays by itself, and a move of the user on the same value within the 10 seconds starts his own. A move within the 0.3 s before Cubase makes your row still joins it, and while the user holds a control your value waits and comes in one row with his |
| `listPendingKeys`, `listStagedKeys`, `probeKey`, `erasePendingKey`, `eraseStagedKey`, `flushStaged` | queue inspection and pruning helpers valid inside `onCommitIdlePre` (`probeKey` fills a `CuMixerKeyStatus`: set its `structSize` first). A pending key whose device is gone would keep Cubase from making any row; the core drops it as soon as another key is ready |
| `pushValueCarrier(devId, paramTag, paramValue, anchorTitleUtf8, suffixUtf8, titleOutUtf8, titleOutCap, diagOut)` | adds an entry to the MixConsole History that carries no value change: it names parameter `paramTag` of plug-in `devId` and stores `paramValue` as both its Undo and Redo value, so Undo / Redo of it changes nothing and exists to be noticed in `onUndoRedo`. The title is `<device> / <suffixUtf8>`: the device part is Cubase's own title for the entry with the parameter part cut off (`anchorTitleUtf8` is the parameter's title, to find where that part starts). Returns the entry's change id (the id the callbacks report; the History owns the entry, nothing to release) or 0, with `*diagOut` saying why (a `CuCarrierDiag`); the final title is copied to `titleOutUtf8` as UTF-8, cut at a code point boundary to `titleOutCap` bytes |
| `retitleChange(change, suffixUtf8)` | renames a live entry to `<device> / <suffixUtf8>` (the device part is what its title has before the first ` / `) |

`CuCarrierDiag` says why `pushValueCarrier` returned 0. `CU_CAR_OK`: it was not tried (not called on the UI thread, Cubays shutting down, `devId` 0 or `suffixUtf8` NULL). While building the entry: `CU_CAR_NO_SERVICE` and `CU_CAR_ALLOC_FAILED` (nothing was built), `CU_CAR_NO_CHANNEL` (the entry could not be bound to an output channel), `CU_CAR_FAULT_CONSTRUCT`. While adding it to the History: `CU_CAR_EMPTY_ACTION` (the entry held no change, or Cubase dropped it at once), `CU_CAR_NO_CHANNEL_AT_COMMIT` (the entry had lost its channel since building), `CU_CAR_FAULT_COMMIT`. After `CU_CAR_NO_CHANNEL`, `CU_CAR_FAULT_CONSTRUCT` and `CU_CAR_FAULT_COMMIT` Cubase objects may be left half built: do not call it again in this session. After the others no entry is left and a later call may succeed.

### `cubays.exp.project` v1 (`cubays/service_project.h`, experimental)

New in Cubays 1.3.0 (`NULL` on an older core). UI-thread-only, read-only. Requires a trusted symbol map and verified project
reads; returns `NULL` otherwise. Use `cuGetProjectApi(H)`.

| Function | Answers |
|---|---|
| `activation(out)` | the number of the current activation (> 0) |
| `key(out)` | the number of the active project (> 0), the same for as long as it stays open, also before its first save |
| `name(utf8, cap, required)` | the active project's name for display, UTF-8, as its window title shows it; `required` as in `activeFile` |
| `activeFile(utf8, cap, required)` | the full UTF-8 path of the active project's file (local drives); `required` gets the bytes needed with the NUL |
| `snapshot(self, out)` | remembers the active project's file for your mod; set `out->structSize` first |
| `matches(self, snap, file)` | `CU_PROJECT_OK` when your last snapshot still holds and `file` (absolute UTF-8 path on a local drive) is the active project's file |

```cpp
#include <cubays/service_project.h>

const CuProjectApi* p = cuGetProjectApi(H);
// Which file is active (no proof).
uint32_t need = 0;
if (CU_SVC_HAS_FN(CuProjectApi, p, activeFile) && p->activeFile(nullptr, 0, &need) == CU_PROJECT_SHORT) {
    std::string path(need, '\0');
    if (p->activeFile(path.data(), need, &need) == CU_PROJECT_OK) path.resize(need - 1);
}

// Something kept in memory per open project, such as the time spent in it.
uint64_t project = 0;
if (CU_SVC_HAS_FN(CuProjectApi, p, key) && p->key(&project) == CU_PROJECT_OK) { /* perProject[project] */ }

// A preview the user confirms later: keep `snap` and the path the user was shown with it.
CuProjectSnapshot snap = { sizeof snap };
const bool canCheck = CU_SVC_HAS_FN(CuProjectApi, p, snapshot) && CU_SVC_HAS_FN(CuProjectApi, p, matches);
if (canCheck && p->snapshot(H, &snap) == CU_PROJECT_OK) { /* make the preview */ }
// Right before the edit. CU_PROJECT_BUSY: ask again later. Anything else but OK: drop the preview.
if (canCheck && p->matches(H, &snap, shownPath) == CU_PROJECT_OK) { /* same project, same file, not saved since */ }
```

- **The activation number is not a key of a project.** It goes up every time a project becomes active: opened, switched
  to, reopened by File > Revert. A project that becomes active again has a new number, and the numbers start again with
  Cubase. Compare two for equal or not equal only ("is this still what I read from"), never store one with data, and do
  not count on steps of one. To tell projects apart use `key`; for data that belongs to a project use
  [per-project data](#per-project-data-check-cu_host_has_fn).
- **The key names an open project, not a file.** It stays the same when the project becomes active again and through its first
  save, Save As, Save New Version, Back up Project (also when the backup is the active project from then on) and a rename of the
  file outside Cubase, and no other project gets it while Cubase runs. It answers where `activeFile` says `CU_PROJECT_UNSAVED` or
  `CU_PROJECT_UNAVAILABLE`, and while Cubase saves. A project that is closed and opened again is a new one to Cubase and gets a new
  key. File > Revert does the same (Cubase opens the file again and closes the old project): handles and values read before it are
  void, and a mod that counts per file finds the project again by `activeFile`. When the file cannot be opened, the old project
  stays and keeps its key. Keys start again with Cubase: never store one. `CU_PROJECT_UNAVAILABLE`: Cubase would not tell the core
  when the project ends, so no number would be safe; the project is closing and has already left Cubase's list; project reads are
  off on this Cubase build; or Cubays is stopping. In the last two `activation` does not answer either. For "is this still the
  project I read from" compare keys right before the change; whether it was away in between is what `activation` tells.
- **The name is for display only.** A saved project has its file name without folder and extension; one that was never saved has
  the name Cubase gave it, such as "Untitled1" (in Cubase's language). Two open projects can have the same name: tell them apart
  by `key`. It changes with the first save, Save As and Save New Version without `CU_EVENT_PROJECT_CHANGED`, so ask when you show
  it. A project opened from a file that is not of Cubase's own type, such as an auto save (`.bak`), keeps the extension, as in the
  title. A file that is still being opened is not the active project yet and has only a bare "Untitled" in Cubase, so read the
  name again at every `CU_EVENT_PROJECT_CHANGED` and do not keep it. `CU_PROJECT_BUSY` while Cubase saves and in the rest of
  Back up Project, where Cubase can have the copy's name for a moment (a core that does not see Cubase's saves, because its hook is
  not in force, can give that name there). `CU_PROJECT_UNAVAILABLE` when the name cannot be read, has no UTF-8 form or is longer
  than 1023 characters, when project reads are off on this Cubase build, or when Cubays is stopping.
- **During a switch.** The service asks Cubase at the call, so it can be ahead of the event, but it answers `OK` only for
  the project that `CU_EVENT_PROJECT_CHANGED` announced last, or is about to: a callback that runs just before the event
  (`CU_EMBED_CLOSED_PROJECT_CHANGED`) can already get `OK` for the new project. One switch can send that event twice,
  first with no project active, then with the new one. The rule: read again at every `CU_EVENT_PROJECT_CHANGED`. `CU_PROJECT_NO_PROJECT` in it
  means that the old project is no longer active, not that Cubase is empty: drop what you have and wait for the next
  event. `CU_PROJECT_BUSY` means that the event is still to come (or Cubase is saving); until then `trackList` still has
  the old project. With `OK` the number and the project are already right in the event; the new project's track list can
  come later (`CU_EVENT_TRACKS_CHANGED`), and a path can still change without that event (first save, Save As). So ask for
  the path when you need it instead of keeping it.
- **`activeFile` proves nothing about the file.** It is the path Cubase has for the project. `CU_PROJECT_UNSAVED`: the
  project was never saved, or Cubase names a new file for it that it has not written yet (for a moment in a Save As). A file renamed or deleted outside Cubase after the core saw it still gives `OK` here, and
  `CU_PROJECT_FILE_GONE` from `snapshot` and `matches`, until another project becomes active; after a switch back the answer
  is `CU_PROJECT_UNAVAILABLE` until the next save. A file that was gone before the core first looked reads as never saved. A
  project opened from an auto save (`.bak`) has no project file: `CU_PROJECT_UNAVAILABLE`.
- **New projects.** Cubase can plan a file name that another project already has. A file that is there, or turns up there, without
  the core seeing this project write it (also for a moment while a new project is saved over a file) gives
  `CU_PROJECT_UNAVAILABLE` from `activeFile`, `snapshot` and `matches`. **Limit:** when a new project already had the name and
  the file was there as the core first saw it, it looks like one opened from that file, and all three can answer `OK`.
- **Two open projects, one file.** Cubase allows Save As of one open project over the file of another. The file is then the
  last writer's: the other project gets `CU_PROJECT_UNAVAILABLE` from all three until it is saved itself.
- **Local drives.** For a project on a network drive `activeFile`, `snapshot` and `matches` answer `CU_PROJECT_UNAVAILABLE`:
  asking such a drive could hold up Cubase. `activation`, `key` and `name` still work. A later version may answer there, so do
  not take `OK` for "local". A local folder link that leads to a network folder is not recognised: `activeFile` answers, and the
  core asks that folder for the file.
- **What ends a snapshot (`CU_PROJECT_STALE`):** a save of the project (Save, Save As, Save New Version, also a failed one), a
  project switch or Revert, a replaced or rewritten file, a change of the file's attributes, permissions or hard links, and
  any save the core cannot place. Not: an auto save (`.bak`), Back up Project with "Keep Current Project Active" on (off, the
  backup is the active project from then on), Save as Template and a save of another open project. While Cubase writes any of
  them the answer is `CU_PROJECT_BUSY`, and the snapshot stays.
- **`CU_PROJECT_UNAVAILABLE` from `snapshot` / `matches`:** no proof is possible. Also for a file system that gives no file
  IDs, a file in a cloud folder such as OneDrive (it can be a reparse point), a path through a junction, a substituted
  drive or a short name, a file with several hard links, and a core that does not see Cubase's saves (its hook is not in
  force; so also in `CubaysModMain` while Cubase starts).
  `activeFile` still answers there, with one exception: a project first saved while the core does not see saves gets
  `CU_PROJECT_UNAVAILABLE` until it is opened again.
- **Limits.** A snapshot is per mod and lives in memory for the session. A match holds for the moment of the call: check again
  after you yield. It says which file is active, not that you may write it. A switch away and back that the core never
  saw is not detected.

### `cubays.exp.song` v1 (`cubays/service_song.h`, experimental)

New in Cubays 1.3.0 (`minCubays` `1.3.0-pre.2`). The song as a whole: play and locate, tempo and time signature, an audio file onto a new track, a render to a file. UI-thread-only. Requires a trusted symbol map and every Cubase function it uses, checked one by one; returns `NULL` on any miss. Use `cuGetSongApi(H)`; the header has an example. Positions are quarter notes, as in `cubays.exp.arrange`, whose `posAt` functions turn bars and seconds into them and back.

| Function | Answers |
|---|---|
| `transport(out)` | playing, recording, cycle; the project cursor and both locators |
| `play(self)`, `stop(self)`, `locate(self, ppq)`, `setLocators(self, left, right)`, `setCycle(self, on)` | nothing of it is in the Edit History; refused while Cubase records |
| `tempo(out)` | tempo and time signature at the start, whether the Tempo track is off, how many tempo events and signatures the song has and where the second one is |
| `setTempo(self, bpm, title)`, `setSignature(self, num, den, title)` | one Edit History row, or a part of the one your `undoGroupBegin` has open. They change the one at the start of the song up to the next change, `nextTempoPpq` / `nextSignaturePpq` of `tempo`; later ones stay. Any other place: `cubays.exp.global`. When something they need is not found in this Cubase they answer `CU_SONG_FAILED`, the rest of the service works without it |
| `importAudio(self, what, done, ctx, jobOut)` | a WAV or AIFF file onto a new audio track, or onto the one named in `track`; `done` gets the track. One Edit History row "Import <file name>". The project uses the file where it is. `tempo` says whether the clip follows the tempo (Follow Tempo, once Musical Mode) or keeps its own length; 0: as with an import by hand, where a file with an ACID chunk follows, many one-shots too |
| `render(self, what, done, ctx, jobOut)` | a range of the whole mix or of chosen tracks to a new WAV file, at your path or in a folder of Cubays; `done` gets the file and what is in it |
| `working(jobOut)` | whether an import or a render runs, of any mod |

- `importAudio` and `render` only start the work; `done` is called once, later, on the UI thread. One at a time for all mods: `CU_SONG_BUSY` until then, for everything here that changes something. Neither can be part of an open `undoGroupBegin`.
- A render is Cubase's own and blocks it with its progress window. The user can cancel it there: `CU_SONG_NOT_RENDERED`. When Cubase could not write the file it is `CU_SONG_FAILED` with Cubase's text; only where Cubase's exporter is not known the first stands for both, since Cubase does not tell them apart there. Solo buttons, locators, cycle and the project cursor are put back, also after a cancel or a failure; only when another project became active meanwhile (`CU_SONG_PROJECT_CHANGED`, no file) do the solo buttons of the one that was left stay as the render had set them. Playing is not started again. When Cubase dropped the render in that switch, it takes no more requests: `render` answers `CU_SONG_NEEDS_RESTART` until Cubase is started again. Tell the user to save and restart before importing or exporting by hand, Cubase's own export can crash then. To prevent it, Cubase's windows take no clicks and shortcuts (typing in a text field, a mod or a plug-in goes on) from shortly before a request until its progress window is there, for two seconds at the longest.
- Any Solo in Cubase takes along every track whose mute automation is read, so a render of chosen tracks has those in it too: `otherTracks` and `others` of the result name them.
- The file is that of the first output, with 24 bit and the rate of the project. Where Cubase's exporter is not known it is stereo with 44100 Hz and 16 bit, whatever the project's rate is. `sampleRate`, `channels` and `bits` of the result are read from the file.
- To take an imported track back, use `trackDelete` of `cubays.exp.arrange`. The rendered file is yours to delete.

### `cubays.exp.mixdown` v1 (`cubays/service_mixdown.h`, experimental)

New in Cubays 1.3.0: Cubase's own *File > Export > Audio Mixdown* of several channels, without its window. One WAV file for each channel, all from the same start and of the same length. UI thread only. Use `cuGetMixdownApi(H)`: on an older core, or on a Cubase build whose export is not known, it returns `NULL`.

| Function | Does |
|---|---|
| `start(self, &want, done, ctx, &job)` | takes the order and answers at once; `done` comes when all files are there, or when it did not work |
| `why(self, buf, cap)` | why your last `start` was refused, with the name of the channel or file it is about |
| `state(self, job, &state)` | whether it has begun, and how far it is, 0 to 1 |
| `cancel(self, job)` | ends it; no file is left |

```cpp
#include <cubays/service_mixdown.h>

static void exported(void*, const CuMixdownResult* r)
{
    if (r->status != CU_MIXDOWN_OK) { H->log(H, CU_LOG_WARN, "export: %d %s", r->status, r->textUtf8); return; }
    for (int32_t i = 0; i < r->fileCount; ++i) H->log(H, CU_LOG_INFO, "%s, %lld samples", r->files[i].fileUtf8, r->files[i].frames);
}
static int exportStems(CuDeviceId drums, CuDeviceId bass)       // ids of cubays.exp.mixer
{
    const CuMixdownApi* mix = cuGetMixdownApi(H);
    if (!mix) return CU_MIXDOWN_FAILED;
    const CuMixdownChannel channels[2] = { { drums, NULL }, { bass, "Bass (dry)" } };
    CuMixdownWant want = { sizeof want };
    want.channels = channels;  want.channelCount = 2;
    want.startPpq = 0;  want.endPpq = 128;                      // 32 bars of 4/4
    want.bits = 24;  want.tailSeconds = 5;
    want.folderUtf8 = "D:\\Songs\\My song\\Mixdown";
    return mix->start(H, &want, exported, NULL, NULL);
}
```

- **What it costs.** Cubase is busy with the export: it takes no input, playing stops, its own progress window with a *Cancel* button is shown. Timers and `postToUi` go on now and then, up to 2.5 s apart. In a project of 118 tracks one bar takes about 1.3 s and eight bars 2 to 2.5 s, for one channel as for five. `CU_MIXDOWN_COMPLETE` and `CU_MIXDOWN_COMPLETE_MASTER` go through the song once for each channel: about 1 s more for each.
- **The second of quiet.** Some plug-ins let their sound ring out into the start of the file. Cubase sleeps for a second before and after each pass of an export against that. This service leaves the sleep out for its own exports and begins when nothing has played, rendered or exported for a second; mostly that is at once. `start` stops playing for it.
- **Mute and solo** count: a channel that is muted, silenced by the solo of another one, or that goes to a muted output gives a silent file. Nothing is muted or soloed by the service.
- **The end.** `tailSeconds` is added to the end for all files, so that they stay of one length, and the project plays on there: what comes after `endPpq` is heard in it. The tail may go past the end of the project.
- **Files.** They are made in a folder of their own inside yours and moved to their places when all are complete. A file that is there already is never replaced without `CU_MIXDOWN_REPLACE`; with it, all of them are tried before the export begins, and one that is write-protected or open in another program gives `CU_MIXDOWN_LOCKED`. Cubase does not hold the files of its clips: a stem that lies in the project is replaced under it. Only the last part of the folder's path is made when it is missing.
- **Channels without width.** Cubase waits forever, also from its own window, when it exports a channel that gives it no audio channels, for example one that goes to a group that has none itself. `start` answers `CU_MIXDOWN_NO_WIDTH` then, and `why` names the channel.
- **Messages.** What Cubase would say in a window with only an *OK* button during the export is in `textUtf8`. A question still comes up.
- **Nothing in the project changes**: no row in the Edit History, no solo or mute, not modified. The MixConsole History can get one row a session after `CU_MIXDOWN_COMPLETE`, when an output is not at 0 dB: Cubase sets that fader to 0 dB for the pass and back. The row says "from 0 dB to what it is", so Undo of it would set the output to 0 dB. The settings of Cubase's export window and its *Job Queue* stay as they are, and the files are not imported into the project.
- One at a time for all mods, together with `importAudio` and `render` of `cubays.exp.song`: the others answer busy.

### `cubays.exp.history` v1 (`cubays/service_history.h`, experimental)

New in Cubays 1.3.0. Reads what the rows of Cubase's two histories say, for a mod that has to tell what changed since it last looked: `CU_HIST_MIXER` is the MixConsole History, `CU_HIST_EDIT` the project's Edit History. UI thread only. Requires a trusted symbol map, `cubays.exp.arrange`, `cubays.exp.mixer`, `cubays.exp.plugins` and every checked Cubase function it uses; `NULL` on any miss. Use `cuGetHistoryApi(H)`. Not yet tried in a running Cubase: rows about audio events and controllers, the F11 rack, the Control Room, an equalizer or strip section switched on or off, a hardware controller, values driven by a modulator.

It changes nothing in the project: no call adds, changes or removes a row, sets a value, marks the project as changed, or keeps anything of Cubase after it returns. Cubase creates the MixConsole History of a project when it is first asked for, and the first call with `CU_HIST_MIXER` does the same where nothing asked before; it is empty then. It installs no hook.

| Function | Answers |
|---|---|
| `point(which, out)` | where the history stands now; keep the `CuHistPoint` for `rows` |
| `rows(which, since, out, cap)` | the rows, newest first: title and time as Cubase shows them, done or undone. With a point only what differs from it, each row flagged `CU_HIST_ROW_NEW`, `_CHANGED` (Cubase added to the row the point stands on), `_UNDONE` or `_REDONE`; `_BY_TIME` when that row is in the history no more and the clock had to decide |
| `mixChanges(row, out, cap)` | the values a MixConsole row moved: channel, its track, device, which value, old and new as text and as 0..1. A row Cubase merged gives its true last value. Linked faders, an equalizer point or a preset are one row with several values, each under its own name, although the title names only the last. `CU_HIST_MIX_OTHER` for a plug-in loaded, moved or removed and for presets: title and channel only |
| `editItems(row, out, cap)` | what an Edit History row was about: deleted, added, renamed (old and new name), moved (from which track to which), resized, changed; a track, part, audio event, note, controller, automation point or lane, with the part and track it is on. Notes and points that agree in the rest are one item with a count. 0: nothing the service can name |
| `description(which, row, buf, cap)` | Cubase's own text about the row, the *Details* column; 0: Cubase says nothing |

- **An old text can be empty.** Cubase itself sets a value for a moment to make its text; the service never does. Volume always has both texts; for others the old text comes from another row or from the plug-in, else only `oldNorm` says it.
- **An empty name.** In a row with several values a name is `""` when its channel or plug-in is gone: the title is about another value then, so nothing is guessed.
- **`CU_HIST_FAULT` is not "nothing changed".** The history could not be read; tell the user so instead of an empty list.
- **Your own writes.** A row appears about 0.3 s after the last move, so take the point when your row is there, not right after the write. Call `keepApart` of `cubays.exp.mixer_history` right after a write, or a move of the user on the same value within 10 seconds ends up in your row.
- **What no history has**: transport, mute and solo of a channel, the fader of a MIDI channel, an instrument that is loaded, values that follow automation, and what was undone and then overwritten by a new row. To learn of mute, solo and MIDI faders, keep their values from `cubays.exp.mixer` and compare; about 5 ms a value in a large project, so spread it over UI ticks.
- **Instruments.** A knob or preset in an instrument's own window makes no row by Cubase: compare `statePrint` of `cubays.exp.plugins`. With the mod VST History it makes one, which reads like any other (a preset: one row, a change for each parameter). Parameters of insert effects are always there.
- **Split, glue, track versions.** `editItems` answers 0; the title and `description` name the step, the parts and the track.
- **Cost.** Reading the changes takes 1 to 3 ms a row, about 30 ms for a preset with 33 parameters: ask with a point, not for all rows. `editItems` and `description` of an Edit History row cost the same however long the history is: all rows are read again only after it changed.

```cpp
const CuHistoryApi* hi = cuGetHistoryApi(H);
CuHistPoint then = { sizeof then };
if (hi && hi->point(CU_HIST_EDIT, &then) == CU_HIST_OK) {
    // ... later
    CuHistRow rows[32];
    rows[0].structSize = sizeof rows[0];
    int n = hi->rows(CU_HIST_EDIT, &then, rows, 32);     // newest first
    for (int i = 0; i < n && i < 32; ++i) {
        CuHistEditItem item[8];
        item[0].structSize = sizeof item[0];
        int m = hi->editItems(rows[i].row, item, 8);     // CU_HIST_EDIT_DELETED, CU_HIST_OBJ_PART, "Verse" on "Keys"
    }
}
```

### `cubays.exp.color` v1 (`cubays/service_color.h`)

Experimental UI-thread service (Cubays 1.2.0; requires a verified symbol map; `cuGetColorApi(host)` returns `NULL` otherwise):

- **Active-project palette:** `paletteInfo`, `paletteGet`, `paletteFind` (`CU_COLOR_FIND_ARGB` / `CU_COLOR_FIND_NAME`), `paletteAppend` (refuses with `CU_COLOR_SETTINGS_LOCKED` when Settings colour-set page is unreachable), `paletteReplace` (one Edit History step), `paletteDelete` (atomic project remap + slot removal in one outermost History group; refuses when an undo group is already open or Settings is unreachable).
- **Track colours (`CuTrack`):** `trackColorGet` (reads direct `'Colr'`, palette `'Farb'`, resolved colour, and track default via live track-walk validation), `tracksColorSet` (applies `CU_COLOR_MODE_DEFAULT` or bounds-checked `CU_COLOR_MODE_SLOT` in one History step; `CU_COLOR_MODE_DIRECT` returns `CU_COLOR_UNAVAILABLE` in v1).
- **Standalone live preview:** `trackPreviewBegin`, `previewSet`, `previewFlush`, `previewEnd` (non-undoable direct `'Colr'` preview restored losslessly on end, mod disconnect, or shutdown; rejects popup preview tokens with `CU_COLOR_BAD_ARG`).
- **Native HSV picker:** `pickerCreate`, `pickerCreateView`, `pickerFromSite`, `pickerRead`, `pickerWrite`, `pickerRelease` (core-owned window placeholder and deferred `ViewController` release).

### `cubays.exp.color_popup` v1 (`cubays/service_color_popup.h`)

Experimental UI-thread service (Cubays 1.2.0) for `ColorSelectorPopupPanel` extensions (Colorize, Track, Event, and Add Track popups; includes `<cubays/service_color.h>`):

- **Lifecycle & facts:** `attach`, `detach`, `info`, `readTargetColor`, `selectColorAt`, `paletteGet`, `paletteFind`, `paletteAppend`.
- **Actions & watchers:** `applySlot`, `deleteSlot` (enforces `settingsReachable`, `paletteMatchesActive`, and no open undo group; includes Add Track `-1` reset), `raiseMaxOnOpen`, `watch` / `unwatch` (events for colorIndex, Default and the popup going away; `info` tells which values `watch` follows), `hitTest`.
- **Popup-scoped live preview:** `previewPreflight`, `previewBegin`, `previewSet`, `previewFlush`, `previewEnd`, `previewCheck` (`CU_COLOR_PREVIEW_CHECK_ACTIVE_PROJECT`, `_POPUP_ROOT`, `_SELECTION`). All active previews, watchers, and handles are torn down deterministically on mod unload, fault disconnect, or shutdown.

### `cubays.exp.skin` v1 (`cubays/service_skin.h`)

Experimental UI-thread service (Cubays 1.2.0) for native skin controllers and windows:

- `valueSetActive` / `valueIsActive`: validates `CuController` against live core controllers and toggles `IValue::setActive` / `isActive` on `Value`, `IntValue`, `IntDefValue`, and `StringValue`.
- `viewWindowHwnd`: returns the Win32 `HWND` (`void*`) of a live attached `CuView`'s `UPanel` / `UPopupWindow` window, or `NULL` (any other window class, unrealized, or off the UI thread).
- `viewCloseWindow`: closes only exact `UPanel` or `UPopupWindow` windows (never Cubase's main project window).

### `cubays.exp.image` v1 (`cubays/service_image.h`, experimental)

New in Cubays 1.3.0: load a picture file and draw it into a canvas, still or frame by frame. UI thread only; needs no symbol map; uses nothing of Cubase. Use `cuGetImageApi(H)`: on an older core it returns `NULL`.

| Function | Does |
|---|---|
| `load(self, utf8Path, shownW, shownH, &image)` | starts loading the file (a full path) and returns at once; reading and decoding run on a worker thread, one picture after the other in the order asked for. `shownW`, `shownH`: how large it will be shown at most (see *Shown size*), or 0, 0 |
| `info(self, image, &info)` | loading, ready or failed; size in pixels, number of frames, how often to play them, the visible part; when failed an error code and one English sentence |
| `frameMs(self, image, frame)` | how long a frame stays, in milliseconds; 0 for a still picture; `CU_IMAGE_BAD_ARG` for a frame it does not have |
| `draw(self, canvas, image, frame, dst, opacity)` | inside `paint`: draws a frame stretched into `dst` (canvas DIPs), `opacity` 0 to 1; draws nothing while the picture is loading or when it failed. `CU_IMAGE_NOT_DRAWN`: the picture is fine, but the graphics card did not take it this time; draw it in the next paint again |
| `release(self, image)` | the picture is gone, a load still running is given up. What a canvas shows stays on the screen until it is painted again: invalidate it |

```cpp
#include <cubays/service_image.h>

static const CuImageApi* I;                      // I = cuGetImageApi(H) in CubaysModMain; may be NULL
static CuImage figure, wave;                     // 0 = none; the core releases them when the mod goes

static void start(void)
{
    if (!I) return;
    I->load(H, "D:\\Pictures\\figure.png", 0, 0, &figure);   // a still picture
    I->load(H, "D:\\Pictures\\wave.png", 0, 400, &wave);     // an animated PNG, played as a loop, never shown higher than 400 pixels
}

// The frame that is due at `ms` (any steadily growing clock).
static uint32_t dueFrame(CuImage im, uint32_t frames, uint64_t ms)
{
    uint64_t total = 0;
    for (uint32_t f = 0; f < frames; ++f) total += I->frameMs(H, im, f);
    if (!total) return 0;                        // a still picture
    ms %= total;
    uint32_t f = 0;
    while (ms >= (uint64_t)I->frameMs(H, im, f)) ms -= I->frameMs(H, im, f++);
    return f;
}

// Puts what is visible of the picture at x, y, `height` high, whatever empty margins the file has.
static void drawAt(CuCanvas c, CuImage im, float x, float y, float height)
{
    CuImageInfo i = { sizeof i };
    if (!I || I->info(H, im, &i) != CU_IMAGE_OK) return;
    if (i.state == CU_IMAGE_STATE_FAILED) {
        CuRect line = { x, y, 300, 18 };
        H->drawText(c, line, i.reason, CU_FONT_LABEL, H->styleColor(CU_COL_TEXT_DIM), CU_ALIGN_LEFT);
    }
    if (i.state != CU_IMAGE_STATE_READY || !i.visibleH) return;   // not ready, or nothing to see in it
    const float k = height / i.visibleH;
    CuRect dst = { x - i.visibleX * k, y - i.visibleY * k, i.width * k, i.height * k };   // the whole file, margins included
    I->draw(H, c, im, dueFrame(im, i.frameCount, GetTickCount64()), dst, 1.f);
}

static void paint(void* user, CuCanvas c)
{
    drawAt(c, figure, 10, 10, 185);
    drawAt(c, wave, 120, 10, 185);
}

static void timer(void* user, CuCanvas c) { H->canvasInvalidate(c); }   // runs as long as the canvas exists, hidden or not
```

- **Files.** The kind is read from the content, not from the name:

  | Kind | Still | Moving | Transparency |
  |---|---|---|---|
  | PNG | every colour type and bit depth, interlaced too | animated PNG (APNG) | soft |
  | GIF | yes | yes | on or off, no soft edge |
  | WebP | lossy and lossless | yes | soft |
  | JPEG | baseline and progressive, grey and CMYK too | no | none |

  Everything else fails with `CU_IMAGE_ERR_KIND`. PNG and GIF are read by the core, JPEG by a decoder every Windows has. A JPEG is turned the way the camera noted (Exif orientation); `width`, `height` and everything else mean the turned picture. WebP needs the WebP decoder of Windows, which some installations of Windows 10 lack; then the picture fails with `CU_IMAGE_ERR_NO_CODEC` ("This Windows has no decoder for WebP pictures."), and the user can install *WebP Image Extensions* from the Microsoft Store. For a loop with soft edges use animated PNG. Colours are taken as sRGB; a colour profile in the file is not applied.
- **Visible part.** `visibleX`, `visibleY`, `visibleW`, `visibleH` in `CuImageInfo`: the smallest rectangle that holds every pixel with an opacity of at least 24 of 255, over all frames together, in the pixels of the file (`width` x `height`). An opaque picture: all of it. A picture with nothing visible: 0, 0, 0, 0. `draw` always takes the rectangle of the whole file; the example shows how to place a picture by its visible part.
- **Shown size.** With `shownW`, `shownH` in `load` the mod says how large the visible part will be shown at most, in pixels of the screen (one canvas unit is 1.5 of them on a monitor set to 150 %); it fits into both, 0 is no limit that way. When the file is larger than 1.5 times that, the core keeps only what is needed: the empty margins are left out, and the rest is kept at 1.5 times the shown size, which looks like the full size on the screen. A smaller file is kept as it is, margins included. Long loops fit into the limits that way, and `width`, `height`, the visible part, `draw` and everything else stay the same. Drawn larger than said it is only softer; load it again to change the size. An animation that has to be made smaller is read twice (its visible part is known only at the end), so it takes about twice as long. 0, 0 keeps every pixel.
- **Frames** come out complete: what a frame adds to, replaces in or takes from the one before is worked out already, so any frame can be drawn at any time. The core starts no clock: the mod decides which frame is due. A duration under 11 ms counts as 100 ms, as in browsers. `plays` in `CuImageInfo` says how often the file wants to be played, 0 for ever; it is only information, the example plays for ever.
- **Damaged files** fail with `CU_IMAGE_ERR_DAMAGED`, and there is no half picture: cut off, too few pixels or frames, a block that contradicts itself. Only PNG has checksums, so only there every damage is found. In a GIF, WebP or JPEG a wrong byte among the pixels can go unnoticed and shows as wrong pixels. A JPEG counts as cut off when its end mark is missing.
- **Files that are not quite right** but that browsers show are shown too: a GIF without its end mark after the last whole frame, with stray bytes between its blocks, or with frames that reach past the picture (clipped); a colour number that is not in the palette (clear in a GIF, black in a PNG); more pixel data than the size needs.
- **Limits.** Over one of them the picture fails with `CU_IMAGE_ERR_TOO_LARGE`, or `CU_IMAGE_ERR_MOD_MEMORY` for the memory of all pictures of a mod:

  | | Limit |
  |---|---|
  | file | 128 MB |
  | width, height | 8192 pixels each |
  | frames | 1000 |
  | width x height x frames | 750 million pixels: 375 frames of 1000 x 2000 |
  | parts (chunks) of a WebP | 64 beside its frames, 16 in each frame |
  | data before the pixels of a still WebP (colour profile and the like) | 1 MB |
  | memory of one picture | 512 MB |
  | memory of all pictures of a mod | 1024 MB |
  | pictures a mod holds at once | 256 (`load` answers `CU_IMAGE_LIMIT`) |

  A picture is kept unpacked with smaller copies of itself, about width x height x 5.3 bytes per frame: 18 MB for a still picture of 1200 x 3000. While it loads it needs more, counted here in canvases: 4 bytes per pixel of the file. A GIF or a moving PNG takes three; a still picture loaded with a shown size one. A WebP takes what the decoder of Windows needs, and one canvas more when it is loaded with a shown size: a moving one two canvases, or three when it has frames that are lossless or have transparency; a still one two, or about one when it is lossy without transparency; each of them also the size of the file, and twice the size of its EXIF and XMP. A JPEG that is progressive, or that stores its colours one after the other, takes 3 to 6 bytes per pixel more. So 512 MB hold a loop of 1000 x 2000 with 48 frames, and with a shown height of 700 one with 174 frames, or more when it has empty margins; a moving WebP a few frames less, by the size of its file (10 MB: 47 and 168). A still WebP with transparency fits up to about 6200 x 6200, with a shown size 6500 x 6500. The file itself (while it loads) counts only towards the memory of all pictures of the mod, and a picture you release no longer counts as soon as the next one asks for memory. Not counted: small buffers of less than about 50 MB in all (a lossless WebP can be made on purpose to need far more in the decoder of Windows), and the copies on the graphics card (what the last paint drew, and up to 32 MB more in each canvas).

  The limit on the pixels of all frames keeps a load short: every frame costs the time of the whole picture, even when it changes one pixel. A JPEG that is stored in several passes counts once for each pass, a GIF frame that is larger than the picture with its own size, and a moving PNG with 16 bit twice. The slowest files that are let through take about a minute, a normal loop of 150 frames of 1000 x 2000 about 5 to 10 seconds. The core loads one picture after the other: load what is needed first, first.
- **Sizes.** Draw at any size: the core takes the smaller copy that fits (a smaller one still when the graphics card does not take that large a picture), so a picture 3000 pixels high looks smooth at 110 as well as at full size. Larger than its own size it gets soft.
- **Lifetime.** A picture belongs to the mod that loaded it and can be drawn in any number of its canvases. It is gone after `release`, and when the mod is unloaded, reloaded or stopped after a fault: load it again in `CubaysModMain`. A handle that is released, or another mod's, answers `CU_IMAGE_STALE`; handles are not used twice. The file is closed again once it is read, it may be moved or deleted while the picture is shown.
- The core never calls the mod about a picture: ask `info` in `paint` or in the canvas `timer`.

### `cubays.exp.backdrop` v1 (`cubays/service_backdrop.h`, experimental)

New in Cubays 1.3.0: a picture of `cubays.exp.image` behind the events of the Project window and the notes of the Key Editor, above their background and grid. UI thread only. Use `cuGetBackdropApi(H)`: on an older core, or on a Cubase build without a trusted symbol map, it returns `NULL`.

| Function | Does |
|---|---|
| `show(self, &desc, &backdrop)` | shows a picture; a later one stands in front of an earlier one. A mod may have 8 (`CU_BACKDROP_MAX`), then `CU_BACKDROP_LIMIT` |
| `update(self, backdrop, &desc)` | changes everything about it: picture, place, size, opacity, kinds of view. Cheap enough for every step of a slider |
| `remove(self, backdrop)` | it is gone |

```cpp
#include <cubays/service_backdrop.h>

static CuBackdrop fig;                           // 0 = none; the core removes it when the mod goes

static void showFigure(CuImage pic)              // of CuImageApi::load, it may still be loading
{
    const CuBackdropApi* bd = cuGetBackdropApi(H);
    if (!CU_SVC_HAS_FN(CuBackdropApi, bd, show)) return;
    CuBackdropDesc d = { sizeof d };
    d.views = CU_BACKDROP_ARRANGE | CU_BACKDROP_KEY_EDITOR;
    d.image = pic;
    d.height = 0.8f;                             // of the height of the visible area
    d.right = d.bottom = 0;                      // in the lower right corner
    d.opacity = 0.5f;
    const int rc = bd->show(H, &d, &fig);
    if (rc != CU_BACKDROP_OK) H->log(H, CU_LOG_WARN, "no figure: %d", rc);
}
```

- **Place and size** are shares of what is visible of the arrange area or the note display, and mean the visible part of the picture (`visibleX` ... in `CuImageInfo`), so empty margins of a file do not count. `height` is its height; it is made smaller where it would be wider than the area. `right` 0 is the right edge, 1 the left edge; `bottom` 0 is the bottom, 1 the top: the picture is always whole.
- **It stands still** while the content scrolls, zooms or plays, and follows the corner when the area changes its size. While the size changes the picture is stretched for a moment and then made anew. At a fractional scale of the monitor it stands on one and the same screen pixel too. It never takes the mouse.
- **Where it is not shown:** in the overview strip above the notes, in the In-Place Editor, in the other MIDI editors, and in an area less than 100 pixels high or wide. A divided track list is two areas, each with a picture of its own.
- **The picture.** It appears once it is loaded; one that failed shows nothing, `CuImageApi::info` says why. Load it with the size of the screen as its shown size: the core keeps its pixels as long as the mod does. Released, it is gone from the screen too. Of a moving picture the first frame is shown.
- **What it costs.** Nothing is hooked before the first backdrop with a kind of view is shown. Drawing the picture is almost free; but each scroll step makes Cubase paint the events in its rectangle again, so a large picture in a dense arrangement slows scrolling down.
- When a call into Cubase fails, every backdrop is gone for the rest of the session, the log says so, and every function answers `CU_BACKDROP_UNAVAILABLE`.

### `cubays.exp.marks` v1 (`cubays/service_marks.h`, experimental)

New in Cubays 1.3.0: a thin frame around events and around rows of the Track List in the Project window, for what a mod wants the user to see at a glance. UI thread only. Use `cuGetMarksApi(H)`: on an older core, or on a Cubase build without a trusted symbol map, it returns `NULL`. `events` or `tracks` alone can be `NULL`.

| Function | Does |
|---|---|
| `events(self, ids, count, change)` | which events have a frame: MIDI parts by their id of `cubays.exp.arrange`, audio events and audio parts by that of `cubays.exp.audio`, all of these and pattern events by that of `onTrack`. Answers how many of the ids name an event now |
| `tracks(self, tracks, count, change)` | which tracks have one, by the handles of `trackList` |
| `colors(self, events, tracks)` | the two colours of all frames of this mod, `0xAARRGGBB`; `AA` is how much a frame covers, 0 draws none. Until then `CU_MARKS_EVENT_COLOR` and `CU_MARKS_TRACK_COLOR` |
| `onTrack(track, out, cap)` | the ids of all that lies on a track in its active version and can have a frame, pattern events among them. Answers how many there are |

`change` is `CU_MARKS_REPLACE` (these and no others; with count 0: none any more), `CU_MARKS_ADD` or `CU_MARKS_REMOVE`.

```cpp
#include <cubays/service_marks.h>

static void markWhatWasDone(const CuArrPartId* parts, int count, CuTrack track)
{
    const CuMarksApi* m = cuGetMarksApi(H);
    if (CU_SVC_HAS_FN(CuMarksApi, m, events)) m->events(H, parts, count, CU_MARKS_ADD);
    if (CU_SVC_HAS_FN(CuMarksApi, m, tracks)) m->tracks(H, &track, 1, CU_MARKS_ADD);
}
```

- **Only on the screen.** The colours of tracks and events stay as they are; nothing is saved in the project, marks it as changed or stands in one of Cubase's histories.
- **It goes along by itself** when the content scrolls or zooms, when folders open and close, when a track gets another height and when an event is moved or resized, in both parts of a divided Track List. What is hidden or out of sight shows no frame anywhere else.
- **An id that has ended draws nothing**, and so does the handle of a deleted track; the marks keep nothing alive. When an undo or redo brings the same event or track back, it has its frame again. What Cubase makes anew (the two halves of a cut, a copy, an event of another track version) is another event with another id: mark that one.
- **One project.** Ids end when another project becomes active, and the frames with them. Mark again when the project is back (`CU_EVENT_PROJECT_CHANGED`).
- **Where the frame is.** Around an event along its edge, over what Cubase has drawn; two screen pixels wide at 150 %, thinner on an event that is only a few pixels wide. In the Track List around the row between its colour band and its level meter; on a selected track, whose row is light, it is drawn darker and stronger. Rows of automation and of lanes have none.
- **Several mods.** Each has its own marks and colours. Of two mods that mark the same event the first one's frame is drawn. A mod's marks go when it is unloaded, reloaded or stopped after a fault.
- **What it costs.** Nothing is hooked before the first mark. Then one comparison for every event that is drawn while nothing is marked. Every call that changes something has the event displays, or the rows that changed, drawn once more: hand over all ids in one call. A frame costs about 0.03 ms whenever its event is drawn, half of what Cubase needs for a small part.
- When a call into Cubase fails, the frames of that kind are gone for the rest of the session, the log says so, and the function answers `CU_MARKS_UNAVAILABLE`.

### `cubays.exp.popup` v1 (`cubays/service_popup.h`, experimental)

New in Cubays 1.3.0: a small canvas over one of Cubase's views that never takes the keyboard focus, for controls the user turns while Cubase goes on around them. UI thread only. Use `cuGetPopupApi(H)`: on an older core, or on a Cubase build without a trusted symbol map, it returns `NULL`.

| Function | Does |
|---|---|
| `open(self, &desc, &canvas)` | opens one of your canvas class: over which view, where, which keys it takes |
| `place(self, canvas, view, &rect)` | moves or resizes it; an empty rect takes it off the screen until the next call |
| `close(self, canvas)` | closes it, also from its own callbacks |
| `space(view, &shown, &window)` | the part of a view that is on the screen, and the whole window it is in |

```cpp
#include <cubays/service_popup.h>

static CuCanvas g_popup = nullptr;

static void openOver(CuView view, CuRect where)              // `where` in the coordinates of the view
{
    static const uint32_t keys[] = { VK_ESCAPE, VK_RETURN };
    const CuPopupApi* p = cuGetPopupApi(H);
    CuPopupDesc d = { sizeof d };
    d.canvas = &g_class;                                     // its `destroyed` sets g_popup to nullptr
    d.view = view;
    d.rect = where;
    d.keys = keys;
    d.keyCount = 2;
    if (p) p->open(H, &d, &g_popup);
}
```

- **No focus.** Neither opening it nor a click into it changes where the keyboard goes, and no window of Cubase is deactivated. So a text field of yours does not work in it.
- **Its keys.** Only the ones you name, without Ctrl, Alt or Shift, while the popup is on the screen and the focus is in the window it stands over. A text field, a menu, a list or a dialog that is open keeps its keys. Keys of the numeric keypad are never taken: Cubase has its transport there. The class gets a press through `key`, with `down` 1, a moment later; what it answers does not matter, for Cubase never sees that press, its repeats or its release, also when the popup closes in between.
- **Its place.** Coordinates are those of the view, so a view that scrolls or zooms needs a new `place`: call it from the canvas's `timer`; it does nothing when nothing changed. The size is in the units of the canvas. The popup is kept on the monitor. `shown` of `space` is empty while the view is not on the screen, for example behind another tab: hide the popup then.
- **The view is yours to watch.** The core only knows its window. Pass no view that is gone, and close the popup when it goes.
- **A menu** is a second popup with `CU_POPUP_CLOSE_ON_PRESS`: a mouse button pressed anywhere else in Cubase closes it, and still does there what it does. Of two popups that name the same key the newer one gets it.
- **Opened by a key command**, which works in every window of Cubase, give it `CU_POPUP_FOCUS_WINDOW`: the window of `view` becomes the active one, or the popup's keys would stay with the window the command was pressed in.
- **When it ends.** With `close`, with the window, with your mod (unloaded, reloaded, stopped after a fault) and at shutdown; the class hears `destroyed`. No key stays taken after that.

### `cubays.exp.commands` v1 (`cubays/service_commands.h`, experimental)

New in Cubays 1.3.0: Cubase's own commands, the ones of *Edit > Key Commands*, and the macros the user has made there. UI thread only. Use `cuGetCommandsApi(H)`: on an older core, or on a Cubase build without a trusted symbol map, it returns `NULL`. For key commands of your own mod see [Key commands](#key-commands).

| Function | Does |
|---|---|
| `list(fn, ctx)` | gives `fn` every command: category and name in English, both in Cubase's language, its keys, and whether it is a macro. Answers how many it gave |
| `macroSteps(category, name, fn, ctx)` | the same for the commands of a macro, in their order |
| `canRun(category, name)` | whether Cubase would take it now, 1 or 0; for a macro Cubase asks its first command |
| `run(self, category, name, firstRowMs, &run)` | runs it, as its key does; `firstRowMs` is 0, or how long its first row may take to come |
| `runState(self, run, &state)` | what became of it, and the title of a window that has opened meanwhile |
| `runRows(self, run, rows, cap)` | the rows it made in the Edit History, by the numbers of `cubays.exp.arrange` |
| `frontWindow(title, cap)` | the title of the window that is in front in Cubase, where a command goes |

```cpp
#include <cubays/service_commands.h>

static uint64_t g_run = 0;

static void duplicate()
{
    const CuCommandsApi* c = cuGetCommandsApi(H);
    if (c && c->run(H, "Edit", "Duplicate", 0, &g_run) != CU_CMD_OK) g_run = 0;     // CU_CMD_BUSY: try again later
}
static void later()                                          // from a timer, until it is over
{
    const CuCommandsApi* c = cuGetCommandsApi(H);
    CuCmdRun r = { sizeof r };
    if (!g_run || c->runState(H, g_run, &r) != CU_CMD_OK || r.state != CU_CMD_RUN_OVER) return;
    H->log(H, CU_LOG_INFO, "answer %d, %d row(s)", r.answer, r.rows);
    g_run = 0;
}
```

- **Names.** Category and name are those of `Key Commands.xml`; they are the same in every language of Cubase, but a later Cubase can have others: look a command up in `list`. The names of macros and of the user's presets are his own.
- **It does not run in the call.** `run` only takes the order; the command begins at Cubase's next turn. When it opens a dialog, Cubase stays in it until the user has closed that: `state` is `CU_CMD_RUN_INSIDE` then, timers and `postToUi` go on, and other runs answer `CU_CMD_BUSY`. One run at a time, for all mods together.
- **When it is over.** Cubase has given it back, no dialog is open, and for 0.3 s no new row has come into the Edit History. Ask `runState` until then: rows count as made by the command only while you ask. The offline processes (category `Process`) compute first and make their row afterwards, minutes later with much audio: give `firstRowMs` for those, and the run stays open until the row has come or the time is over.
- **What it works on** is Cubase's business: the selection, and the window or editor that is in front in Cubase. `CU_CMD_ANSWER_NOBODY` and `CU_CMD_ANSWER_REFUSED` say that nothing was done; `frontWindow` says which window it was.
- **Undo.** `rowsUndo` of `cubays.exp.arrange` takes the rows of `runRows` like your own. What a command changes in the mixer is in the MixConsole History (`cubays.exp.history`); many commands leave no row at all.
- **Nothing is held back.** Some commands save or close the project, start a recording or end Cubase. Decide which ones your mod may run.

## Internals (layer 3)

```cpp
void* fn = H->resolve("UIWizard::instance");            // from the loader's symbol map
void* vt = H->vtable(".?AVAPluginSlot@Steinberg@@", 0);  // MSVC RTTI
void* p  = H->findPattern("48 8B ?? ?? ?? ?? ?? C3");    // unique match in .text
H->hookSymbol(H, "UIWizard::addXml", &myDetour, (void**)&origAddXml);
```

Hooks are chained: two mods may hook the same function; each `original` calls the next one. This does not hold for
every function the core hooks itself: see [Cubase functions the core hooks](#cubase-functions-the-core-hooks).
Symbol names are stable across Cubase builds; the loader maps them to addresses through
`maps\<version>.json` (built in for Cubase Pro 16.0.10.208: 391 symbols and 409 field offsets / vtable
slots). Of those, 14 core symbols (`kRequired`) are mandatory for UI/zone/track/selection services;
the rest gate optional features (plug-in selector, embed, top-bar, Quick Controls, Inspector sections,
per-project data, key commands) so a missing optional symbol disables only its own feature rather than
the whole core. On a Cubase build whose version or symbols do not match the map, offsets are marked
untrusted and the core stays inactive: it touches nothing in Cubase, loads no mod and shows no Settings > Mods page. When the
version is another build than the map's, it says so once per Cubase start in a small popup at the lower right of Cubase's
window (not modal; it stays until its cross is pressed): Cubays is inactive, which Cubase build this Cubays
supports and which one is running. The log has the same in `Cubays inactive - ...`. A map for a new Cubase build is produced with the Cubays core's own tools.

A map file is for one build (Cubays 1.0.0). When `maps\<version>.json` names another build than the built-in map
(`"build": "16.0.11"`), nothing the built-in map read from 16.0.10 is carried over unless the file lists it: a symbol it
does not list keeps its signature but not its address (it resolves by signature or not at all: `resolve` returns
`NULL`, `hookSymbol` fails), and a field offset or vtable slot it does not list is unset (the core feature that needs
it stays off). So a map for a new build lists every symbol your mod resolves, and a mod checks what `resolve` returns.
A file with no `"build"`, or for the same build (`16.0.10.208` for `16.0.10`), only replaces and adds entries.

- `resolve(symbol)` returns the address the symbol map gave `symbol` on this Cubase, or `NULL` when it is unmapped. What
  you may call it with is up to you: the map holds an address, not a signature.
- `vtable(rttiName, offset)` returns the address of the virtual-function table of the class with that MSVC RTTI name (such
  as `".?AVAPluginSlot@Steinberg@@"`) at sub-object `offset` (0 for the primary table), or `NULL`.
- `findPattern(pattern)` scans Cubase's code for a byte pattern (hex bytes, `?` for any byte) and returns the address when
  exactly one place matches, `NULL` for none or several.
- `hook(self, target, detour, &original)` puts a chained inline hook on the code at `target`; `original` receives the
  function to call down to. It returns `0`, or `-1` when the core could not install it (for example after shutdown has
  started). `hookSymbol(self, symbol, detour, &original)` does the same for a symbol of the map and also returns `-2` when
  the symbol is unresolved (logged). The hook is active when the call returns, except during `CubaysModMain`: there the
  mod's hooks become active together (see *Start order and a failed start* under [Native entry points](#native-entry-points)).
- `loaderApi(self, version)` serves the loader's own settings UI module and is `NULL` for mods.

### Header-only helpers (`cubays/internals.hpp`)

`cubays/internals.hpp` (SDK header, namespace `cubays::native`, header-only, MSVC x64): the low-level helpers mods that touch
Cubase internals otherwise copy into every project. `vcall<R>(obj, slot, ...)` calls a virtual function by slot;
`isTypeOf` / `isExactClass` are Cubase's own class check (inherits / exact). `isReadable`, `isExecutable` and the fault-safe
`safeCopy` / `safeRead<T>` / `safeVtable` return false on a bad pointer instead of crashing (SEH inside, safe to call from
code that has C++ objects). `checkVtableSlot(vt, slot)` (and `requireVtableSlot`, which also logs through the host) checks,
before a slot is called, that the vtable is readable, the slot lies inside it (its entries are code of Cubase.exe), the
function page is executable and its first byte is a real instruction, never 0x00 / 0xCC padding. `readFString` /
`fstringUtf8` read a `Steinberg::FString` (narrow or wide) into UTF-16 / UTF-8 without touching Cubase's storage, with a length
cap and no crash on a stale string. Include it instead of keeping a private copy; UI thread only, like the rest of layer 3.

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
  per-build symbol map (`maps\<version>.json`, covered by offset protection: on a build the map is not for, the core stays inactive) and adds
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
  and remaining subsystems. The core reverts all byte patches (one pass; one that cannot be reverted stays in and is logged), disables core hooks and every mod
  hook that did not opt in, and leaves MinHook trampolines allocated until OS process exit (preventing
  in-flight threads from jumping into freed memory). A mod whose detours must keep protecting modified
  Cubase data structures until final process teardown can opt in by setting `"keepHooksOnExit": true`
  in `mod.json`; its hooks remain enabled after `CubaysModExit`, and its detours must avoid logging or
  calling retired host services once `CubaysModExit` has run. Only hooks are kept: the mod's code patches
  (`patchCode` / `patchSymbol`) are still reverted at exit, so a detour that stays enabled must keep working
  against stock bytes. The other way round, a patch that only works together with one of the mod's hooks needs
  `keepHooksOnExit`, because a patch that could not be reverted would stay in without the hook. At exit the core may also rewrite a kept hook's registered `original` variable (to skip non-kept hooks below it on the same function), so a kept detour must always call down through that same variable, never a copy of its value. After shutdown the core refuses every new hook install and every new `patchCode` / `patchSymbol` (`CU_PATCH_ERR_FAILED`).

### `cubays.internals` v1 (`cubays/service_internals.h`, every function any thread)

The checks a mod with its own internals makes before it resolves anything. The trust check has four outcomes, and each
function is guarded on its own (the typed getter proves only the 16-byte header):

```cpp
#include <cubays/service_internals.h>

const CuInternalsApi* in = cuGetInternalsApi(H);   // in CubaysModMain; NULL on a core before 1.0.0
if (!in || !CU_SVC_HAS_FN(CuInternalsApi, in, symbolsTrusted)) {   // no service, or no trust check in it: refuse
    H->log(H, CU_LOG_ERROR, "no trust check on this core: no internals used");
    return 1;                                       // after the mod's teardown, as on any failed start
}
if (!in->symbolsTrusted()) {                        // not trusted: refuse, with the reason when there is one
    H->log(H, CU_LOG_ERROR, "offsets not trusted: %s",
           CU_SVC_HAS_FN(CuInternalsApi, in, trustNote) ? in->trustNote() : "no reason given");
    return 1;
}
// trusted: resolve every entry of the mod's own table next
```

| Function | Answers |
|---|---|
| `symbolsTrusted()` | 1 when the symbol map is verified for the running Cubase build (offsets and vtable slot numbers from it may be used) |
| `trustNote()` | why not, "" when trusted |
| `isCodeAddr(addr)` | 1 when `addr` lies in an executable section of the Cubase image (not a plug-in, Windows or a mod) |
| `vtableSlotCount(vtable, maxSlots)` | how many leading entries of a Cubase vtable (in the image's read-only data) point into Cubase code, at most `maxSlots` (0 = 1024); 0 for anything else |
| `vtableSlot(object, slot, &fn)` | 1 and the function when `object`'s vtable is a Cubase one and every entry up to `slot` is Cubase code |
| `safeCopy(src, dst, size)` | 1 when all bytes were copied, 0 when reading or writing faulted (no crash) |
| `enableHooks(self)` | Cubays 1.3.0: makes the hooks `CubaysModMain` has installed so far active now, in one freeze: 0 when all the mod's hooks are active (also with none waiting, or outside a start), -1 when they could not be enabled: none of those waiting is active, and the start counts as failed |

Header-only helpers that need no core (`vcall`, `isTypeOf`, FString reads) are in
[`cubays/internals.hpp`](#header-only-helpers-cubaysinternalshpp).

### Rules for a mod's own internals

A mod may need Cubase internals that no [service](#services-service-tables) offers yet. The core cannot always take them
in first, so the mod carries them itself, in one shape and one place: the code stays reviewable, safe on a new Cubase
build and easy to move into core later. These rules apply to every mod that carries its own touchpoints, a mod shipped by
Cubays included (in its probe or under a documented exception), until they move into core (see
[Starting a new mod](#starting-a-new-mod)).

**Format: a private service**

- Adapter: the mod has one adapter, shaped like a core service. It is a set of named functions, one header per category
  (a category of [API by category](#api-by-category), or a new name when none fits). The rest of the mod calls only these
  functions.
- Touchpoint table: the adapter has one table with one entry per symbol, byte pattern, RTTI name, vtable slot, field
  offset, hook or code patch. An entry gives its id and kind, its anchor (below), the adapter function that uses it and
  the Cubase builds it was verified on.
- Anchors, best first:
  1. public APIs: VST3 / VST2, Windows, MIDI Remote;
  2. interface IDs with `queryInterface`; RTTI / `FObject` class names (`vtable`);
  3. Cubase names: [key commands](#key-commands), and symbols of the map through `resolve` / `hookSymbol` / `patchSymbol`;
  4. byte patterns through `findPattern`, anchored past the prologue, with displacements as `?`;
  5. offsets or vtable slots read from code;
  6. raw numbers; a raw number carries a comment saying where it was read and for which build.
- All or nothing: before installing anything, `CubaysModMain` makes the trust check (see
  [`cubays.internals` v1](#cubaysinternals-v1-cubaysservice_internalsh-every-function-any-thread)) and resolves every
  table entry. The core already keeps a mod off when the running build is not in its `cubase` list. On one miss the mod
  installs nothing, logs that entry and stays inactive. Hooks and code patches go in as the last step of
  `CubaysModMain`, behind a live gate (see *Start order and a failed start* in [Native entry points](#native-entry-points)).

**Location**

- Source: the adapter and its table live in `src/cubase/` (`<category>.h` / `.cpp`, `touchpoints.cpp`). Every call of
  `resolve`, `vtable`, `findPattern`, `hook`, `hookSymbol`, `patchCode`, `patchSymbol`, `vcall` and `safeRead`, and every
  offset, is in that folder. No other file sees a Cubase-internal type.
- Logic: decision logic goes in Cubase-free units with offline tests under `tests/` (required for mods shipped by Cubays,
  recommended for community mods).
- `mod.json`: the exact `cubase` builds (see [mod.json](#modjson)). The table can also be kept as a `cubase.json` beside
  `mod.json` (see [Merge-ready internals](#merge-ready-internals)).
- Published mod: what may be published is set in [CONTRIBUTING.md](../CONTRIBUTING.md#2-publishing-your-own-mod)
  (in short: no decompiled code, RE notes or dumps of Cubase symbols; code that references internals is fine).

**Forbidden**

- Writing to Cubase's code or read-only data except through `hook`, `hookSymbol`, `patchCode` or `patchSymbol` (see
  [Verified code patching](#verified-code-patching-check-cu_host_has_fn)). So no hook library of your own, no
  `VirtualProtect` writes, and no vtable or import-table edits in the image.
- An address or RVA without a build check.
- Running layer 3 on a Cubase build that is not in the `cubase` list.
- Running with any entry of the table missing.
- Calling Cubase functions or touching Cubase objects from a thread the mod started, unless a core service marks the
  function "any thread" (use `postToUi` instead).
- Changing what Cubase saves (projects, presets, preferences) so that Cubase without the mod cannot read it.
- Changing Cubase's files on disk.
- Using leaked Steinberg source code, or material given under a confidentiality agreement, even only as a reference: find
  what you need in the Cubase you installed.
- Shipping Cubase assets (icons, skin graphics, fonts): read them from the installed Cubase at run time.
- Driving Cubase with synthesized input (`SendInput`, posted keystrokes): use key commands or APIs. Until the core can run
  a Cubase key command by name (planned, see [ROADMAP](../ROADMAP.md)), a mod that needs one calls it through a
  touchpoint of its own in `src/cubase/`.
- Touching another mod's hooks, patches, settings or files.
- Copying `loader/` code into the mod: that code is GPL (see [Licensing](#licensing)).
- Keeping a private copy of an SDK helper (see [`cubays/internals.hpp`](#header-only-helpers-cubaysinternalshpp)).
- Using a touchpoint of your own where a core service already covers it.
- Hooking a Cubase function that the core hooks (see [Cubase functions the core hooks](#cubase-functions-the-core-hooks)).
- Circumventing Cubase's licensing (see [Licensing](#licensing)).

**Into core**

1. Mods shipped by Cubays decide per category (see [Starting a new mod](#starting-a-new-mod)): a general category
   moves into core before the feature that needs it; a category only that mod uses stays in its adapter until a second
   mod needs it. For community proposals, a category qualifies when another mod needs it
   too, or when it held across two Cubase builds: propose it to core with its header and its touchpoint table, through
   the service proposal form (see [Proposing a core service](#proposing-a-core-service)). Below that bar it is not a
   proposal yet: see [CONTRIBUTING.md](../CONTRIBUTING.md#when-your-mod-needs-cubase-internals).
2. Core serves it as `cubays.exp.<category>`, and later as `cubays.<category>`.
3. The mod switches to the service: it guards the calls with `CU_SVC_HAS_FN`, raises `minCubays` and deletes its own
   entries.

### Starting a new mod

- **Two halves.** Every mod that touches Cubase internals keeps that code in `src/cubase/` with its touchpoint table
  (see [Rules for a mod's own internals](#rules-for-a-mods-own-internals)). Put decision logic in Cubase-free units with
  offline tests under `tests/`: required for mods shipped by Cubays, recommended for community mods. A mod that needs
  no internals (layers 1 and 2 only) has no probe phase; it may keep the mod template's empty `src/cubase/` and
  `cubase.json`, or delete them.
- **Probing.** Verify how Cubase behaves in a probe: a throwaway probe mod (required for mods shipped by Cubays; probe
  code never becomes feature code) or, for a community mod, its own `src/cubase/`.
  - Follow all layer 3 rules (Format, Location, Forbidden). A probe may try candidate anchors and log each miss, but
    installs nothing while an entry it needs is missing.
  - Run it on disposable test projects (a separate Windows user keeps a separate `mods\` folder), never production
    projects.
  - Keep it small and stop once the touchpoints are verified.
  - A probe hot-reloads while it installs no hooks or code patches (see [Hot reload](#hot-reload)); with them it reloads
    at the next Cubase start.
  - Delete a throwaway probe when done (or remove probe-only code from `src/cubase/`); never publish probe findings
    (see [CONTRIBUTING.md](../CONTRIBUTING.md#2-publishing-your-own-mod)).
- **Mods shipped by Cubays: decide per category.** Before the first feature code that needs a Cubase internal (version
  0.1.0, or a later feature of an existing mod), sort its touchpoints into categories and decide for each:
  - General (other mods use it or would: a building block, not this mod's feature): move it into core first, as a new
    `cubays.exp.<category>` service or an addition to an existing service, with no `CuHost` slot. Check the service like
    any caller (`NULL`, `CU_SVC_HAS_FN`), set `"minCubays"` in [mod.json](#modjson), and ship the core release carrying
    the service before or with the mod.
  - Only this mod uses it: keep it in the mod's own adapter under [Rules for a mod's own
    internals](#rules-for-a-mods-own-internals), with a one-line reason on each table entry and exact `cubase` builds in
    `mod.json` (the mod then stays off after a Cubase update until re-released). Write the table so its entries can be
    copied into the core map.
  - When a second mod wants a category that stayed in a mod, move it into core and switch the first mod to the service.
  - A mod whose touchpoints all went into core leaves `"cubase"` empty.
  - Write Cubase-free decision logic and its tests at any time; only code that calls the Cubase side waits for its
    service or adapter.
- **Community mods.** Follow layer 3 under [Rules for a mod's own internals](#rules-for-a-mods-own-internals):
  - Use an existing service (`cubays.*` or `cubays.exp.*`) instead of a touchpoint of your own, and handle a `NULL`
    service.
  - Propose a core service when the category qualifies (**Into core** above; how: see
    [Proposing a core service](#proposing-a-core-service)). If it never qualifies or is declined, keep it in
    `src/cubase/` under the layer 3 rules.
  - Do not hook a Cubase function the core hooks: use its service or event, or ask for one (see
    [Cubase functions the core hooks](#cubase-functions-the-core-hooks)).
  - A community mod that becomes a mod shipped by Cubays meets the two-halves and per-category rules above before
    that release; moving its touchpoint code into the GPL core requires a compatible license (see [Licensing](#licensing)).
- **Graduation.** `cubays.exp.<category>` becomes `cubays.<category>` once its interface has come through a Cubase
  update without a breaking change (the core's own fixes for the new Cubase build do not count). The core keeps serving
  the `exp` name beside the stable one for at least one core release; update the mod to the stable name in its next
  release.

### Proposing a core service

A proposal is how a category gets into core (**Into core** above). It lives as an issue on
[`Cubays/cubays`](https://github.com/Cubays/cubays/issues), together with its status, and only there: what a
[pull request](../CONTRIBUTING.md#pull-requests) is for, and how we take one in, is in CONTRIBUTING.md.

- **Look first.** What you need may exist as a service (see [Services](#services-service-tables)), may be covered by a
  function in [Cubase functions the core hooks](#cubase-functions-the-core-hooks), or may be proposed already: all
  proposals are the issues with the label
  [`service-proposal`](https://github.com/Cubays/cubays/issues?q=label%3Aservice-proposal); the accepted ones are also
  under *Wanted services* in the [ROADMAP](https://github.com/Cubays/cubays/blob/main/ROADMAP.md).
- **Open it with the form.** Issues on this repository can only be opened through a form (blank issues are off):
  [Service proposal](https://github.com/Cubays/cubays/issues/new?template=service-proposal.yml). It asks for what the
  service is for, which bar it meets, which mods need it (links), the category, your `cubase.json` fragment and adapter
  header (or a link to a public mod), optionally the output of the [scanner](#cubase-functions-mods-touch) on your
  `cubase.json`, the behaviour list, the working implementation in your own mod (link), the exact Cubase builds it ran
  on, and the licence line below. Screenshots, a recording or an HTML page are welcome. Bugs of the core
  have their own form.
- **Publish line.** The fragment lists only what your code uses; what may never be posted is in
  [CONTRIBUTING.md](../CONTRIBUTING.md#2-publishing-your-own-mod).
- **Status.** Every proposal carries one status label, set only by the maintainers. The issue says what we decided.

| Label | Meaning | We answer with |
|---|---|---|
| `proposed` | read; open for discussion, nothing promised | questions or remarks in the issue |
| `accepted` | we want it, and its interface is agreed; you build it (below), unless the issue says that we do | the agreed interface and the target Cubays version in the issue; a line under *Wanted services* in the ROADMAP (what, target version, issue link) |
| `last call` | the decision is about to be taken | a comment saying what is still open: add what is missing now |
| `in core` | released | the issue is closed with a link to the release; the ROADMAP line moves to the CHANGELOG |
| `already exists` | a service or function covers it | the issue is closed with a pointer to it |
| `declined` | not taken into core | the issue is closed with the reason; the mod keeps its own touchpoints in `src/cubase/` under the rules above |

- **Build it only after `accepted`.** A proposal needs no core version: a category that is split out and works in your own
  mod is enough. Once it is accepted, build the agreed service in your fork of Cubays, under the agreed name, run it there with your
  mod, and send it as a [pull request](../CONTRIBUTING.md#pull-requests). If we need the service ourselves, we may build it; the
  issue then says so.
- **Licence line.** The form has one required checkbox, with this wording: *I may submit this, and I license what I post
  here under the licences this repository uses: GNU GPL version 3 with the additional permissions in
  `LICENSE-EXCEPTION` for the core, MIT for the SDK (`sdk/`, so the adapter header).* A pull request carries the same
  statement in its description. Nothing else is signed.

### Cubase functions the core hooks

A Cubase function that the core hooks belongs to the core. A mod uses the matching service or event; when there is none,
ask for one in [Discussions > Ideas](https://github.com/Cubays/cubays/discussions/categories/ideas), not with the Service proposal
form: a mod may not hook the function, so it has no implementation to propose. Hooking such a function yourself may simply
fail to install: some core hooks are not on the chain yet, so a second hook on the same function is refused (`hook` and
`hookSymbol` return `-1`; the log shows `MH_ERROR_ALREADY_CREATED`). There is no date for putting them on the chain.

The names are those of the core's symbol map (`symbols.cpp` in the core source). *Own hook* = the core's hook is not on the chain: yours
fails. *Chained* = the core's hook is on the chain like a mod's, so yours joins it; the service still owns the behaviour.
A hook exists only where the function is mapped on the running Cubase build.

| Cubase function | Hook | Use instead |
|---|---|---|
| `VstCtrlEffect::openEditorWindow` | own hook | `embedOpen` and its event `CU_EMBED_CLOSED_CUBASE_EDITOR` (see [Embedded plug-in GUIs](#embedded-plug-in-guis-and-lower-zone-height)) |
| `LowerZoneHeightPersistency::save`, `InnerResizeHandler::mouseMove` | own hook | `zoneHeightRequest`, `zoneHeightRequestFlex` and the other `zoneHeight*` functions |
| `Translator::translate` | own hook | `cubaseTranslate` for Cubase's text, `skinText` for your own text in skin XML |
| `PCubaseApplication::saveArrangement` | own hook | `projectDataGet` / `Set` / `Delete` and the event `CU_EVENT_PROJECT_FILE_CHANGED` (see [Per-project data](#per-project-data-check-cu_host_has_fn)); `cubays.exp.project` `snapshot` / `matches` (is it still the same file, unsaved since) |
| `UIWizard::setDescription` | own hook | `skinAddXml` |
| `UIDescription::findTemplate`, `UIWizard::createViewFromNode` | own hook | `skinTemplateExtend`, `skinViewRegister` (see [Extending Cubase skin templates](#extending-cubase-skin-templates-and-named-views-cubays-0160)) |
| `SettingsDialogController::ctor`, `SettingsDialog::walkViews` | own hook | `settings` in `mod.json` for a mod's options (see [Settings page](#settings-page)); a page of your own in Cubase's Settings dialog: none yet, ask for one |
| `UPlugView::attached`, `UPlugView::removed`, `UPlugView::dtor` | own hook, only with `CUBAYS_DIAG=1` (developer diagnostics) | none yet, ask for one |
| `DrawDevice::measureText` | own hook | `measureText` |
| `Win32PlugFrame::create` | own hook | `trackModPanel` (see [Track Modulators panel](#track-modulators-panel-cubays-0140)) |
| `ProviderRegistry::validatePath` | own hook | `zoneTabRegisterIn` with `CU_ZONE_CHANNEL` |
| `VstCtrlInternalEffect::restartComponent` | chained | the event `CU_EVENT_PARAMS_CHANGED`; `cubays.exp.plugins` `subscribeEvents` (`onRestartComponent`) |
| `VstCtrlInternalEffect::loadPreset` | chained, with `cubays.exp.plugins` | `cubays.exp.plugins` `subscribeEvents` (`onLoadPresetBegin`, `onLoadPresetEnd`) |
| `ASynthSlot::setFx` | chained, with `cubays.exp.plugins` or `cubays.exp.mixer_history` | `cubays.exp.plugins` `inSynthSetFx` |
| `MixerHistory::shouldTrack` | chained, with `cubays.exp.mixer_history` | `cubays.exp.mixer_history` `subscribe` (`onGate`) |
| `MixerHistory::GDeviceChange::initFromInstanceId` | chained, with `cubays.exp.mixer_history` | `cubays.exp.mixer_history` `subscribe` (`onChangeBound`) |
| `MixerHistory::TrackedCallListener::commitIdle` | chained, with `cubays.exp.mixer_history` | `cubays.exp.mixer_history` `subscribe` (`onCommitIdlePre`, `onCommitIdlePost`) |
| `MixerHistory::GDeviceChange::doUndo`, `MixerHistory::GDeviceChange::doRedo` | chained, with `cubays.exp.mixer_history` | `cubays.exp.mixer_history` `subscribe` (`onUndoRedo`) |
| `MixerHistory::GDeviceChange::deletingDtor` | chained, with `cubays.exp.mixer_history` | `cubays.exp.mixer_history` `subscribe` (`onChangeFreed`) |
| `MixerHistory::GDeviceChange::formatName` | chained, with `cubays.exp.mixer_history` | `cubays.exp.mixer_history` `subscribe` (`onFormatName`) |
| `PTrackViewList::drawGrid`, `PMidiViewer::drawGrid`, `UScrollView::update` | chained, from the first picture shown with `cubays.exp.backdrop` | `cubays.exp.backdrop` for a picture behind events and notes; for anything else none yet, ask for one |
| `PTrackViewList::dtor`, `PKeyEditViewer::dtor` | chained, from the first picture shown with `cubays.exp.backdrop` | none yet; a hook of yours that forgets a view that goes joins the chain |
| `MEventViewer::drawEvent`, `PTrackControls::draw` | chained, from the first event or track marked with `cubays.exp.marks` | `cubays.exp.marks` for a frame around events and tracks; a hook of yours that draws something else joins the chain |
| `VSTChannel::updateMeters` | chained, with `cubays.exp.meters` | `cubays.exp.meters`; a hook of yours joins the chain |
| `RenderOptions::ctor` | chained, from the first export with `cubays.exp.mixdown` | `cubays.exp.mixdown`; it changes one argument, and only while an export of the service runs |

When you hook a function the core does not hook, keep the hook chain-friendly: call `original` unless replacing the
function is the feature, hook the narrowest function that every path you need goes through, and never rely on being
first or last.

### Cubase functions mods touch

A mod that carries its own Cubase internals (see [Merge-ready internals](#merge-ready-internals)) lists them in
`cubase.json`. When two mods touch the same function, or one repeats something the core already has, the work belongs in
a core service instead: that is what a [proposal](#proposing-a-core-service) is for. `reuse_scan.py`, in the `scripts`
folder of the [Cubays repository](https://github.com/Cubays/cubays), finds these cases. It is Python 3 with the standard
library only, runs offline, and reads only the files you give it plus the core's symbol map, this guide and the list of
the mods (below). A community mod joins that list when it is in the planned list of mods (see the
[ROADMAP](https://github.com/Cubays/cubays/blob/main/ROADMAP.md)); until then its author compares it with the list
before proposing, as described next.

**Before you propose.** In a copy of the repository, run the scanner on your own table (nothing is sent anywhere):

```
cd cubays\scripts
python reuse_scan.py C:\path\to\my-mod\cubase.json
```

It compares your table with the core's symbol map, with the functions the core hooks (the section above) and with the
mods in that list, and prints, in plain text:

- a function or site that your mod and another mod both touch, by name, with how each touches it (`hook`, `patch`,
  `call`, `read`);
- the same function, signature, vtable slot or field under different names (by value);
- an entry of yours that the core's map already has under another name or value: a duplicate to remove (use the core's
  name), or a conflict (one of the two is wrong); an entry that only uses a core name is a reference and is fine;
- a category that another mod uses too;
- a function you hook or patch that the core hooks as well.

Paste that output into the optional field of the [service proposal form](https://github.com/Cubays/cubays/issues/new?template=service-proposal.yml).
`--focus <mod id>` limits the output to what involves your mod (an id that is not in the input prints nothing, which
looks like no overlap), `--strict` makes a duplicate, a conflict or a core-hooked function an exit code, and
`python reuse_scan.py --mods-dir <folder of mod folders> --markdown` prints the list for a set of mods.

What it compares: your table against the core's map (names and values), against the functions the core hooks, and
against the mods of the published list, which holds names, categories and uses only, so for those mods it finds the same
name, not the same value under another name. Give it several tables (`--mods-dir`) and it compares them in full. It
does not see community mods that are not in the list: look at the open proposals too.

**The list.** [Cubase functions the mods touch](https://github.com/Cubays/cubays/blob/main/docs/MOD-TOUCHPOINTS.md) is
the output of the scanner for the mods shipped by Cubays now: names only, for every function, class and category, with
how each mod uses it. The file is generated: `reuse_scan.py --mods-dir <mods folder> --update-md` rewrites its block and
nothing else, and `--check` exits with 1 when it is stale.

### Merge-ready internals

A mod with its own Cubase internals is merge-ready when we could take its touchpoints into core by copying entries and
renaming, without finding, probing or redesigning anything. A [service proposal](#proposing-a-core-service) is
expected to arrive in this shape; for a mod that proposes nothing it is advice. Nothing checks it automatically. After
a Cubase update the core moves first; a mod with its own touchpoints stays off until its author re-verifies and
re-releases it, and a mod on core services only usually needs no new release, as long as the services and functions it
needs are still served (an experimental service may stop serving an old version): try it after the update.

- **The table is a map fragment.** Keep the touchpoint table (see [Rules for a mod's own internals](#rules-for-a-mods-own-internals))
  as `cubase.json` beside `mod.json`. `build`, `symbols` and `offsets` have the format of `maps\<version>.json` (see
  [Internals](#internals-layer-3)); `vtables` names RTTI classes and their slots; `probes` holds the check of each offset
  and slot. Every entry has the Cubase `builds` it was verified on and a one-line `note` (where it was read). Use the
  core's naming (`Class::method`, `Class.field`, `Class.vslot.name`) and list a symbol of the core's map that you only use
  as a reference.
- **Say how each entry is used**, so that [the scanner](#cubase-functions-mods-touch) can compare mods. All of this is
  optional for the loader, which ignores what it does not know; the scanner reads it:
  - `mod` (your mod's `id`) and `reason` (why the mod carries its own internals) at the top.
  - A symbol has `use`, a list of `hook`, `call` (the mod calls it) and `read` (a global); and `categories`, the names of
    the services this code would become (the same names as in [Proposing a core service](#proposing-a-core-service)).
    `kind` is `func`, `call` (a call site) or `global`; a global also has `dispAt` and `len`.
  - `patches` lists each code patch: its `symbol` (which also gets `patch` in `use`), the `offset` into the function, the
    bytes `expect`ed there and the bytes to `replace` them with (`null` when the bytes are chosen at run time).
  - A `vtables` entry without `slot` is the class's vtable (`rtti`, `offset`); with `slot` it is that slot. A slot may say
    which function it must hold: `holds` (a symbol of the map) or `holdsRva` (a raw address).
  - `classes` lists the Cubase class names the mod checks with `isTypeOf`; `raw` lists addresses that are not functions of
    the map (`rva`).
  - Keep the table in code and write `cubase.json` from it, with a check that fails when the two differ, so that the
    file never goes stale. (The mods shipped by Cubays do this: the table is a C++ array, and a small function that walks
    the array writes the file. Do not parse your own source text.) For a community mod a hand-kept `cubase.json`, changed
    in the same commit as the code, is acceptable. The loader does not read `cubase.json` and the build does not put it
    into the zip: it is for review and for the scanner.
  - Keep the build lists in agreement: every build in `mod.json` `cubase` is in the `builds` of every entry, and `mod`
    is the mod's `id`. Nothing checks this. When the last internal goes, `cubase` goes back to empty.

```json
{
  "mod": "my-mod",
  "build": "16.0.10",
  "symbols": {
    "MyClass::doThing": {
      "rva": "0x1234560", "sig": "48 89 5C 24 ? 57 48 83 EC 20", "kind": "func",
      "use": ["hook"], "categories": ["my_category"],
      "builds": ["16.0.10.208"], "note": "caller of X, found by string Y"
    }
  },
  "offsets": { "MyClass.field": 24 },
  "vtables": {
    "MyClass.vslot.size": { "rtti": ".?AVMyClass@Ns@@", "offset": 0, "slot": 12, "builds": ["16.0.10.208"], "note": "..." }
  },
  "probes": {
    "MyClass.field": { "check": "0x18 of a live MyClass equals its child count", "builds": ["16.0.10.208"], "note": "..." },
    "MyClass.vslot.size": { "check": "slot 12 returns the child count", "builds": ["16.0.10.208"], "note": "..." }
  }
}
```

- **Every entry carries its check.** A symbol has a unique signature with the displacement bytes as `?`. An offset or a
  vtable slot has a probe: what to read or compare so that anyone can repeat the check.
- **The mod reaches Cubase only through those entries**, all in `src/cubase/`: no `findPattern`, `hook` or `patchCode` on an
  address that is not a table entry, and the `cubase` list in `mod.json` names the exact builds.
- **The adapter is a core service header**: C11, named `<vendor>.<category>`, with the 16-byte table header, append-only,
  `structSize` structs with `CU_SERVICE_LAYOUT_CHECK`, a typed getter, and only SDK handles (`CuTrack`, `CuInsert`, ...)
  and plain values. Each function says its thread, its return codes, and what it registers and when that is dropped. One
  all-or-nothing `init`, and per-owner disconnect, before-stop and shutdown as a core service has them.
- **Write the mod's behaviour down** as a short list (what it must keep doing); it is the baseline against which a move
  into core is compared.

Quality of mods is advice, not a check: the core does not verify any of the above. A mod that is shown to misbehave may be
put on a public blocklist (none exists yet).

## Loader configuration (`style.json` & dev switches)

Optional user overrides live in `%APPDATA%\Cubays\style.json` (read at start):

- `nativeSettingsPage` (bool, default `true`): hosts **Settings > Mods** with Cubase's native skin
  widgets (`ui.dll`); set `false` to fall back to the legacy canvas view.
- `fontScale` (number, `0.5 < scale < 3.0`, default `1.0`): scales canvas font sizes.
- `logLevel` (`"debug"`, `"info"`, `"warn"` or `"error"`, default `"info"`): the lowest level written to
  `cubays.log`; `"debug"` adds the `CU_LOG_DEBUG` lines of the core and the mods. The environment variable
  `CUBAYS_LOG_LEVEL` set before Cubase starts takes the same values and wins over it.
- `colors` (object): per-role `#RRGGBB` / `#AARRGGBB` palette overrides keyed by camelCase role
  name (e.g. `"background"`, `"panel"`, `"panelHeader"`, `"panelBorder"`, `"field"`, `"text"`,
  `"textDim"`, `"accent"`, `"bypass"`, `"warning"`, `"button"`, `"divider"`, `"selection"`, `"glyph"`).

Development diagnostics: set environment variable `CUBAYS_WATCHDOG=1` before launching Cubase to
enable the UI-thread stall watchdog (default off). When enabled, it snapshots the UI thread stack
and unwinds offline after resuming the thread if the UI stops pumping for 2 s+.

## Rules of the road

- UI thread only. From worker threads use `H->postToUi(H, fn, ctx)`; queued work is dropped if
  the mod is unloaded before it runs.
- Never block in callbacks; Cubase's UI and audio engine are one hop away.
- Don't free memory Cubase allocated and vice versa, except via the API.
- Prefer layer 2. Layer 3 mods must list exact `cubase` versions.
- Cubase internals that no service offers yet: follow [Rules for a mod's own internals](#rules-for-a-mods-own-internals).

Recommended (users expect it; the core checks nothing):

- Data the mod keeps on its own (histories, caches, files) can be cleared from the mod, after a question: for the active
  project where the data has that scope, and for all. Per-project data kept through the core needs nothing more:
  Settings > Mods offers its Clear (see [Per-project data](#per-project-data-check-cu_host_has_fn)).
- A message about something the user should know or act on stays until the user closes it; short feedback on an action
  may fade by itself. The core's own notices are not open to mods yet.

## Licensing

The SDK (`sdk/include/cubays/cubays.h`) is MIT. A mod that talks to Cubays only through it is your own work and can have any license, closed source included (the GPL of the rest of Cubays does not reach it; see `LICENSE-EXCEPTION`). Copying code from the Cubays core into a mod is different: that part stays GPL. Mods must not circumvent or weaken Cubase's licensing; such mods are not supported or accepted.
