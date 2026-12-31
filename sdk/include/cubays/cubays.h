/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Cubays mod SDK — C ABI between the loader and mods (see CUBAYS_API_VERSION).
 *
 * A small stub (Cubays.dll) lives in
 *   C:\Program Files\Common Files\Steinberg\Shared Components\
 * and is started by Cubase itself as a "Service" component: no launcher,
 * no patched files, no MIDI Remote. It shadow-loads the core
 * (%APPDATA%\Cubays\runtime\CubaysCore.dll), which in turn loads the
 * Settings > Mods UI module (%APPDATA%\Cubays\runtime\ui\ui.dll) and mods.
 * Remove the stub DLL and Cubase is stock.
 *
 * A mod is a folder  %APPDATA%\Cubays\mods\<id>\  containing:
 *   mod.json            manifest (sdk/docs/MODS.md)
 *   skin\*.xml          optional skin templates merged into Cubase's skin
 *   <id>.dll            optional native part exporting CubaysModMain
 *
 * Three layers, use the highest one that does the job:
 *   1. Skin       — XML templates merged into Cubase's live skin; drawn by
 *                   Cubase's own widgets. (experimental controller binding)
 *   2. Services   — Lower Zone tabs, a styled canvas (Cubase palette, fonts
 *                   and the Steinberg icon font), the track/insert/parameter
 *                   model, events, settings. Stable across Cubase versions.
 *   3. Internals  — named Cubase internals resolved per build from symbol
 *                   maps (maps\<version>.json), RTTI vtables, pattern scan,
 *                   chained inline hooks. Same spirit as Patchbay's @Hook.
 *
 * Threading: every callback runs on Cubase's UI thread; every function must
 * be called on the UI thread unless marked "any thread".
 *
 * Hot reload: the loader runs each mod DLL from a shadow copy and watches the
 * mod folder. Rebuilding / replacing a mod's files while Cubase runs unloads it
 * (CubaysModExit, then every canvas gets `destroyed`) and loads the new build
 * (CubaysModMain; re-registering the same tab id re-attaches the open views,
 * which get `created` + `resized` again). Keep no state you cannot rebuild, end
 * open parameter edits in CubaysModExit. Mods that install hooks (layer 3)
 * or set "hotReload": false in mod.json reload only on a Cubase restart.
 * Strings are UTF-8 unless typed wchar_t.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CuHost layout generation. Bumped when the table's layout changed in a way an older mod cannot survive, or the table
   grew: 2 = the merged layout (zone tabs at 976, child views at 1000, floating windows at 1056, Quick Controls at 1104,
   sizeof 1232); 3 = track Inspector sections at 1232, reserved3 from 1264, sizeof 1520 (Cubays 0.6.0; 0.7.0 took
   trackList / trackInfo / trackWatch from reserved3, 1264..1287; 0.8.0 the track Quick Controls, 1288..1327; 0.9.0 per-project
   data 1328..1351; 0.10.0 the track modulators and their connections, 1352..1495; 0.11.0 the track Quick Controls header, 1496..1503;
   0.14.0 the track Modulators panel, 1504..1511; 0.15.0 floatWindowSetAlwaysOnTop, 1512..1519; generation 3 is now full);
   4 = the skin-extension and Edit History functions at 1520, reserved4 from 1608, sizeof 1864 (Cubays 0.16.0; 1.0.0 took
   canvasTextInput from reserved4, 1608..1615, and service at 1616). The a-combo and
   zones-core builds that each put different functions at 976 and later are generation 1: a mod built for them never
   exports CubaysModApi (see the end of this header), so the core gives it a host table that ends at
   CU_HOST_COMMON_SIZE, and a mod built for this header on a generation-1 core finds CU_HOST_HAS_FN false for every
   function from CU_HOST_COMMON_SIZE on.

   The rule, for every generation: the core shows a mod built for generation G (CubaysModApi = G; none = 1) a table with
   apiVersion G whose structSize is CU_HOST_COMMON_SIZE_GEN(G) (what generation G and the core's agree on) and everything
   from there on zeroed; CU_HOST_HAS needs apiVersion >= CU_HOST_FIELD_GEN(field), the generation that introduced the
   field. A layout change that moves or reuses a slot, or grows the table, bumps CUBAYS_API_VERSION, and in the same
   commit extends CU_HOST_COMMON_SIZE_GEN and CU_HOST_FIELD_GEN with a row for the new generation (Cubays core
   makeHostTable applies them, nothing else there changes). */
#define CUBAYS_API_VERSION 4
/* Fields below this offset have the same place in every generation. */
#define CU_HOST_COMMON_SIZE 976
/* sizeof(CuHost) in generation 2 (0.5.x): where generation 3's fields start. */
#define CU_HOST_GEN2_SIZE 1232
/* sizeof(CuHost) in generation 3 (0.6.0 .. 0.15.x): where generation 4's fields start. */
#define CU_HOST_GEN3_SIZE 1520
/* The part of the table generation `g` and the current layout agree on (generation 1 = a-combo / zones-core / older). */
#define CU_HOST_COMMON_SIZE_GEN(g) \
    ((g) <= 1 ? (size_t)CU_HOST_COMMON_SIZE : (g) == 2 ? (size_t)CU_HOST_GEN2_SIZE : (g) == 3 ? (size_t)CU_HOST_GEN3_SIZE : \
     sizeof(CuHost))
/* The generation that introduced `field`: below CU_HOST_COMMON_SIZE generation 1, below CU_HOST_GEN2_SIZE generation 2,
   below CU_HOST_GEN3_SIZE generation 3, the rest generation 4. */
#define CU_HOST_FIELD_GEN(field) \
    (offsetof(CuHost, field) < CU_HOST_COMMON_SIZE ? 1 : offsetof(CuHost, field) < CU_HOST_GEN2_SIZE ? 2 : \
     offsetof(CuHost, field) < CU_HOST_GEN3_SIZE ? 3 : 4)

#if defined(_WIN32)
#  define CU_EXPORT __declspec(dllexport)
#else
#  define CU_EXPORT
#endif

typedef enum CuLogLevel { CU_LOG_DEBUG = 0, CU_LOG_INFO, CU_LOG_WARN, CU_LOG_ERROR } CuLogLevel;

/* ================================================================== */
/* Handles                                                             */
/* ================================================================== */
/* Opaque: never cast a handle or treat it as an address. A CuTrack names one track (not its
   channel): the same handle across Disable / Enable Track and undo of a delete, while its
   project stays active. A CuInsert names one plug-in instance for as long as Cubase keeps it.
   Both end when another project becomes active or the project closes: a project you switch
   back to has new handles.
   Re-query after the CU_EVENT_* that reports a change (sdk/docs/MODS.md, "Model"). */
typedef struct CuTrack_*      CuTrack;
typedef struct CuInsert_*     CuInsert;
typedef struct CuCanvas_*     CuCanvas;      /* a styled drawing surface owned by the loader  */
typedef struct CuController_* CuController;  /* skin controller (layer 1)                     */
typedef struct CuView_*       CuView;        /* native Cubase view                             */
typedef struct CuEmbed_*      CuEmbed;       /* an embedded plug-in GUI owned by the loader    */
typedef struct CuChildView_*  CuChildView;   /* managed native child HWND host                 */
typedef struct CuFloatWindow_* CuFloatWindow;/* Cubase-owned dark-titlebar floating window     */

/* ================================================================== */
/* Canvas: retained child surface hosted natively inside Cubase        */
/* (Lower Zone tab content). All coordinates are DIPs.                  */
/* ================================================================== */
typedef struct CuRect  { float x, y, w, h; } CuRect;
typedef struct CuPoint { float x, y; } CuPoint;
typedef uint32_t CuColor;                     /* 0xAARRGGBB */

/* Style roles. Surface, text and control colours follow Cubase's live
   Settings > Appearance (scene colour, mode, contrast), computed the way
   Cubase computes its own; accent, bypass, warning and modulation come from
   Cubase's skin (sequencer.* colours); fonts and icon glyphs from the skin.
   When the scene cannot be read the values measured in Cubase 16's default
   dark theme are used. Users can override every role in
   %APPDATA%\Cubays\style.json. Values in the comments are that default. */
typedef enum CuColorRole {
    CU_COL_BACKGROUND = 0,   /* zone, page, cells inside a card     38,40,41 */
    CU_COL_PANEL,            /* card fill                           27,28,29 */
    CU_COL_PANEL_HEADER,     /* name banner fill (only)             19,20,20 */
    CU_COL_PANEL_BORDER,     /* card frame, 2 px                    25,26,27 */
    CU_COL_ROW_HOVER,        /* hover on the zone; flat button      48,50,51 */
    CU_COL_FIELD,            /* sunken field / popup body on zone   29,30,31 */
    CU_COL_TEXT,             /* field, banner and menu text         210      */
    CU_COL_TEXT_DIM,         /* dimmed glyph, secondary text        125,126,127 */
    CU_COL_TEXT_DISABLED,    /* disabled readout, placeholder       101,103,103 */
    CU_COL_ACCENT,           /* sequencer.active: value fills, states */
    CU_COL_BYPASS,           /* sequencer.bypass                    */
    CU_COL_WARNING,          /* sequencer.warning                   */
    CU_COL_KNOB_TRACK,       /* knob value-track arc                61,62,63 */
    CU_COL_KNOB_VALUE,       /* parameter value arc (= accent)      */
    CU_COL_MODULATION,       /* sequencer.modulation                */
    CU_COL_SCROLLBAR,        /* overlay scrollbar thumb at opacity 1 (fades to 0.3) 244 */
    /* added later: an older core returns 0xFFFF00FF for these, so check */
    CU_COL_BUTTON,           /* raised fill on a card               61,62,63 */
    CU_COL_BUTTON_BORDER,    /* control outline on a card           83,84,85 */
    CU_COL_DIVIDER,          /* toolbar divider, control outline on the zone, popup frame 92,93,94 */
    CU_COL_BUTTON_ZONE,      /* raised fill on the zone (toolbar)   70,72,73 */
    CU_COL_FIELD_DEEP,       /* sunken popup / value box on a card  20,21,22 */
    CU_COL_BANNER_EDGE,      /* 1 px edge of the name banner        16,17,17 */
    CU_COL_SELECTION,        /* selected row / item fill            103,104,105 */
    CU_COL_SELECTION_BORDER, /* outline of a selection block        125,126,127 */
    CU_COL_POPUP_BORDER,     /* palette popup border, section header 59,61,62 */
    CU_COL_GLYPH,            /* icon glyphs on a raised button      216,216,217 */
    CU_COL_SCROLLBAR_TRACK,  /* overlay scrollbar track at opacity 1 (fades to 0.3) 92,93,94 */
    CU_COL_SCROLLBAR_THUMB_HI, /* project-style / popup list scrollbar thumb 244 */
    CU_COL_KNOB_PLATE,       /* knob backing plate                  23,24,25 */
    CU_COL_KNOB_FACE,        /* knob face inside the ring           55,72,73 */
    CU_COL_COUNT
} CuColorRole;

/* ink over surface at alpha a (0..1) per channel, alpha of the result FF. Cubase draws its
   controls this way (8-bit alpha), e.g. a raised button on a card is
   cuOverlay(PANEL, CU_WHITE, .15f), its outline .25f, text on a surface .8f. */
static inline CuColor cuOverlay(CuColor surface, CuColor ink, float a) {
    uint32_t k = a <= 0.f ? 0u : a >= 1.f ? 255u : (uint32_t)(a * 255.f);
    CuColor o = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        uint32_t x = ((ink >> s) & 0xFFu) * k + ((surface >> s) & 0xFFu) * (255u - k);
        o |= ((2u * x + 255u) / 510u) << s;           /* x / 255, rounded */
    }
    return o;
}
#define CU_WHITE 0xFFFFFFFFu   /* overlays in the dark theme (light mode swaps them) */
#define CU_BLACK 0xFF000000u

typedef enum CuFontRole {
    CU_FONT_LABEL = 0,       /* skin "label"      Segoe UI 12               */
    CU_FONT_SMALL,           /* skin "smalllabel" Segoe UI 11 (10 in zh/ja/ko) */
    CU_FONT_DATA,            /* skin "data"       Segoe UI 11 bold (zh: Microsoft Sans Serif 11) */
    CU_FONT_TITLE,           /* skin "largelabel" Segoe UI 13: Lower Zone field / option text */
    CU_FONT_ICON,            /* Steinberg Icons.ttf                         */
    /* added later: an older core draws it as CU_FONT_LABEL */
    CU_FONT_BANNER,          /* name banners: Segoe UI 13 bold              */
    CU_FONT_COUNT
} CuFontRole;

typedef enum CuAlign { CU_ALIGN_LEFT = 0, CU_ALIGN_CENTER = 1, CU_ALIGN_RIGHT = 2 } CuAlign;

typedef enum CuMouseKind {
    CU_MOUSE_DOWN = 0, CU_MOUSE_UP, CU_MOUSE_MOVE, CU_MOUSE_DOUBLE,
    CU_MOUSE_WHEEL, CU_MOUSE_LEAVE,
    CU_MOUSE_CAPTURE_LOST      /* capture taken away mid-drag (popup, Alt-Tab): end drags */
} CuMouseKind;

enum { CU_MOD_SHIFT = 1, CU_MOD_CTRL = 2, CU_MOD_ALT = 4 };
enum { CU_BUTTON_LEFT = 1, CU_BUTTON_RIGHT = 2, CU_BUTTON_MIDDLE = 4 };

typedef struct CuMouseEvent {
    CuMouseKind kind;
    CuPoint     pos;
    int         buttons;     /* DOWN/UP/DOUBLE: the button that changed; MOVE: buttons held */
    int         modifiers;   /* CU_MOD_* */
    float       wheelY;      /* notches, + = up */
    float       wheelX;
} CuMouseEvent;

typedef struct CuKeyEvent {
    int      down;           /* 1 key down, 0 key up                                  */
    uint32_t vkey;           /* Windows virtual key (VK_*), 0 for pure text input      */
    uint32_t ch;             /* Unicode code point (UTF-32) for text input, 0 otherwise */
    int      modifiers;      /* CU_MOD_*                                               */
} CuKeyEvent;

/* One CuCanvasClass can back several live canvases (one per project window).
   Keep per-window state with canvasSetData()/canvasData(). */
typedef struct CuCanvasClass {
    void* user;
    void (*paint)(void* user, CuCanvas c);                       /* draw with host->draw* */
    void (*resized)(void* user, CuCanvas c, float w, float h);
    void (*mouse)(void* user, CuCanvas c, const CuMouseEvent* e);
    int  (*key)(void* user, CuCanvas c, const CuKeyEvent* e);    /* return 1 if consumed */
    void (*focus)(void* user, CuCanvas c, int focused);
    void (*timer)(void* user, CuCanvas c);                       /* ~30 Hz as long as the canvas exists, hidden or not */
    void (*destroyed)(void* user, CuCanvas c);                   /* last call for this canvas */
    void (*created)(void* user, CuCanvas c);                     /* first call; set canvasData here */
    void (*detached)(void* user, CuCanvas c);                    /* removed from its window */
} CuCanvasClass;

/* ================================================================== */
/* Skin controllers (layer 1, experimental)                            */
/* Switches in a mod template with name="foo" bind to the on/off value  */
/* "foo"; <variant condition="bar"> asks checkCondition("bar").        */
/* ================================================================== */
typedef struct CuControllerClass {
    void* user;
    void (*onValue)(void* user, CuController c, int tag);         /* UI changed a value */
    int  (*checkCondition)(void* user, CuController c, const char* name); /* -1 unknown */
    void (*destroyed)(void* user, CuController c);
    /* Called before the template is built: add values here so name= bindings resolve. */
    void (*created)(void* user, CuController c);
} CuControllerClass;

/* ================================================================== */
/* Zone tabs (Lower, Right and Left Zone)                              */
/* ================================================================== */
/* Bitmask of Cubase Project window zones where a mod tab may live.
   CU_ZONE_LEFT / CU_ZONE_CHANNEL: Cubays 0.6.0; an older core puts a tab registered only there
   into the Lower Zone. */
typedef enum CuZone {
    CU_ZONE_LOWER   = 1u << 0,    /* Project window Lower Zone (default) */
    CU_ZONE_RIGHT   = 1u << 1,    /* Project window Right Zone           */
    CU_ZONE_LEFT    = 1u << 2,    /* Left Zone, Inspector column's tab strip (beside Inspector / Visibility),
                                     178-395 DIP wide */
    CU_ZONE_CHANNEL = 1u << 3,    /* Left Zone, Channel column (left of the Inspector), 80-160 DIP wide; only on a
                                     Cubase build whose map has it, see zoneTabRegisterIn */
} CuZone;

typedef struct CuZoneTabDesc {
    const char*    id;            /* unique; Cubase path project:<zone>:<id>    */
    const wchar_t* title;         /* tab caption                                */
    /* A canvas tab shows in the Cubays tab's sub-tab strip (the user may pop it
       out into Cubase's tab bar); a template tab is always a Cubase tab.        */
    const char*    icon;          /* skin icon name (e.g. "pluginIcon"). Ignored in
                                     Lower and Left Zone (like Cubase's own); used in Right
                                     Zone (defaults to "pluginIcon" when NULL). */
    int32_t        priority;      /* Lower: MixConsole 1000..Modulators 1050;
                                     Right: built-ins 0, FlowRack 1000, Cubays 1500 */
    /* Content: either a canvas ... */
    const CuCanvasClass*     canvas;
    /* ... or a skin template + controller (layer 1). */
    const char*              templateName;
    const CuControllerClass* controller;
} CuZoneTabDesc;

/* ================================================================== */
/* Track Inspector sections (CuHost.inspectorSection*)                 */
/* ================================================================== */
/* Track types as Cubase's Inspector tells them apart (its trackType: conditions). */
typedef enum CuTrackType {
    CU_TRACK_AUDIO      = 1u << 0,
    CU_TRACK_INSTRUMENT = 1u << 1,
    CU_TRACK_MIDI       = 1u << 2,
    CU_TRACK_SAMPLER    = 1u << 3,
    CU_TRACK_DRUM       = 1u << 4,
    CU_TRACK_GROUP      = 1u << 5,
    CU_TRACK_FX         = 1u << 6,
    CU_TRACK_VCA        = 1u << 7,
    CU_TRACK_FOLDER     = 1u << 8,
    CU_TRACK_OTHER      = 1u << 9,   /* every other track (chord, marker, video, ...) */
} CuTrackType;

typedef struct CuInspectorSectionDesc {
    uint32_t             structSize;   /* sizeof(CuInspectorSectionDesc)                    */
    const char*          id;           /* unique, [A-Za-z0-9._-]; Cubase keeps the section's
                                          order / hidden / expanded state under this id      */
    const wchar_t*       title;        /* header text                                       */
    const CuCanvasClass* canvas;       /* the body, drawn like a zone tab canvas            */
    float                height;       /* body height in DIPs (<= 0: 64); inspectorSectionSetHeight */
    uint32_t             trackTypes;   /* CuTrackType mask the section shows for; 0 = every track */
} CuInspectorSectionDesc;

/* The track a section's canvas shows (canvasInspectorTrack). */
typedef struct CuInspectorTrack {
    uint32_t structSize;               /* caller sets sizeof(CuInspectorTrack)              */
    CuTrack  track;                    /* the track's CuTrack while it is activeTrack(), else
                                          NULL (MIDI and folder tracks have none)            */
    uint32_t type;                     /* one CuTrackType bit, 0 = unknown                  */
    char     name[256];                /* UTF-8 track name as the Inspector shows it        */
} CuInspectorTrack;

/* ================================================================== */
/* Model                                                               */
/* ================================================================== */
typedef struct CuParamInfo {
    uint32_t id;               /* VST3 ParamID */
    char     title[128];
    char     shortTitle[32];
    char     units[32];
    int32_t  stepCount;        /* 0 continuous, 1 toggle, n discrete */
    double   defaultNormalized;
    int32_t  flags;            /* Steinberg::Vst::ParameterInfo::ParameterFlags */
} CuParamInfo;

/* Pass as `index` to paramInfo(insert, CU_PARAM_GENERATION, NULL) (Cubays 0.18.0):
   returns a positive monotonic parameter-metadata generation for `insert` (bumped on
   each coalesced restartComponent with kReloadComponent | kParamTitlesChanged |
   kParamIDMappingChanged for that insert), or -1 if `insert` is not live or on older
   cores (< 0.18.0). Calling it opts the mod into CU_EVENT_PARAMS_CHANGED. */
#define CU_PARAM_GENERATION (-1)

/* CuTrackInfo.flags */
enum {
    CU_TRACK_ENABLED     = 1 << 0,     /* has a channel (Disable Track takes it away)        */
    CU_TRACK_HAS_INSERTS = 1 << 1,     /* its channel has insert slots                       */
    CU_TRACK_SELECTED    = 1 << 2,     /* it, or one of its open lanes, is selected         */
    CU_TRACK_LISTED      = 1 << 3,     /* in trackList now (not hidden, not in a collapsed folder) */
    CU_TRACK_HAS_COLOR   = 1 << 4,     /* colorArgb holds the track colour                   */
};

typedef struct CuTrackInfo {
    int32_t  structSize;      /* caller sets sizeof(CuTrackInfo)                                   */
    int32_t  flags;           /* CU_TRACK_ENABLED, CU_TRACK_HAS_INSERTS, CU_TRACK_SELECTED,
                                 CU_TRACK_LISTED, CU_TRACK_HAS_COLOR                               */
    uint32_t colorArgb;       /* the track colour, 0xAARRGGBB; valid with CU_TRACK_HAS_COLOR       */
    int32_t  type;            /* one CuTrackType bit                                               */
} CuTrackInfo;

typedef enum CuEvent {
    CU_EVENT_ACTIVE_TRACK_CHANGED = 1,  /* selection moved to another track          */
    CU_EVENT_INSERTS_CHANGED      = 2,  /* slot plugin added, removed, swapped, moved
                                           or renamed; plugin loaded or unloaded;
                                           bypass or active state
                                           changed. CuInsert handles of swapped/removed
                                           plugins are now invalid (calls on them do
                                           nothing); moved, renamed and unloaded
                                           plugins keep theirs.                       */
    CU_EVENT_PROJECT_CHANGED      = 3,  /* active project switched/closed            */
    CU_EVENT_SHUTDOWN             = 4,
    CU_EVENT_INSERT_TOPBAR_CHANGED = 5, /* an insert's top-bar state changed (R/W,
                                           write-active, A/B, side-chain, MIDI lamp,
                                           preset name, modulation indicator, QC or
                                           modulations panel, or Focus QC lock/focus).
                                           Existing CuInsert handles remain valid;
                                           re-read insertTopbarState() and repaint
                                           without rebuilding cards or embeds.        */
    CU_EVENT_TRACKS_CHANGED       = 6,  /* a listed or watched track was renamed,
                                           recoloured, disabled, enabled, deleted or
                                           restored, or the list changed (added, moved,
                                           hidden, folder collapsed / expanded). Re-read
                                           trackList / trackInfo / trackName. Sent only
                                           to mods that have called trackList, trackInfo
                                           or trackWatch (Cubays 0.7.0).              */
    CU_EVENT_TRACK_QC_CHANGED     = 7,  /* a track Quick Control of the active or a
                                           watched track was assigned or cleared (by
                                           anyone: Inspector, learn, MIDI Remote, a
                                           mod), or Cubase's learn on it went on, off
                                           or to another slot. Not sent for value
                                           changes. Re-read trackQcRead. Sent only to
                                           mods that have called a trackQc function
                                           (Cubays 0.8.0).                            */
    CU_EVENT_PROJECT_DATA_CLEARED = 8,  /* the user cleared this mod's per-project data
                                           in Settings > Mods (this project or all
                                           projects): drop what you keep from it and
                                           read it again (projectDataGet). Sent only to
                                           that mod (Cubays 0.9.0).                   */
    CU_EVENT_MODULATIONS_CHANGED  = 9,  /* a modulation connection was made, removed
                                           or changed (depth, polarity, on), by anyone,
                                           on any track. Re-query modulationList. Sent
                                           only to mods that have called a modulation
                                           function (Cubays 0.10.0).                  */
    CU_EVENT_PROJECT_FILE_CHANGED = 10, /* the active project stayed active but is now
                                           another file: its first save (per-project
                                           data works from now on: reads and writes
                                           answered CU_PD_NO_PROJECT before), Save As,
                                           Save New Version, or a save Cubase redirected
                                           to <name>-01.cpr. Its per-project data is
                                           that file's now (a Save As copy has its own
                                           copy): read it again. A switch to another
                                           project sends CU_EVENT_PROJECT_CHANGED
                                           instead. Sent only to mods that have called
                                           projectDataGet / Set / Delete (Cubays
                                           0.9.0).                                    */
    CU_EVENT_MOD_PANEL_CLOSED     = 11, /* a Modulators panel this mod opened
                                           (trackModPanel) closed without its call:
                                           Cubase moved it off its track (track
                                           deleted or disabled, the panel's own pin
                                           or track picker), the project closed or
                                           the active project changed, or its canvas
                                           was hidden. Lay out again: trackModPanel
                                           opens it anew where it can. Sent only to
                                           that mod (Cubays 0.14.0).                  */
    CU_EVENT_PARAMS_CHANGED       = 12, /* a live insert on the active or a watched track
                                           called restartComponent with kReloadComponent,
                                           kParamTitlesChanged, or kParamIDMappingChanged
                                           (coalesced ~100 ms): parameter counts, titles,
                                           units, step counts or flags may have changed
                                           without the insert itself being replaced. Compare
                                           paramInfo(ins, CU_PARAM_GENERATION, NULL) to find
                                           which inserts changed and re-query paramCount /
                                           paramInfo on those. Sent only to mods that have
                                           called paramInfo(..., CU_PARAM_GENERATION, NULL)
                                           (Cubays 0.18.0). */
} CuEvent;

typedef void (*CuEventFn)(void* user, CuEvent ev);

/* ================================================================== */
/* Per-project data (Cubays 0.9.0; sdk/docs/MODS.md "Per-project data")    */
/* ================================================================== */
/* Where a key lives. LOCAL: on this computer only (%APPDATA%\Cubays\projects\<id>\<mod id>.json), for personal state;
   another person who opens the project sees nothing. SHARED: in the project folder (<project folder>\Cubays\<mod id>.json),
   travels with the project when it is copied or sent. */
typedef enum CuProjectPlace {
    CU_PROJECT_LOCAL  = 0,
    CU_PROJECT_SHARED = 1,
} CuProjectPlace;

/* Return codes of projectDataGet / Set / Delete (a get returns the value's length, >= 0, when found). */
typedef enum CuProjectDataResult {
    CU_PD_OK          =  0,
    CU_PD_NOT_FOUND   = -1,   /* no such key for this project (get, delete)                                      */
    CU_PD_NO_PROJECT  = -2,   /* no project open, or the active project was never saved (it has no folder yet)   */
    CU_PD_BAD_ARG     = -3,   /* bad key or place, NULL, value not one valid JSON text                           */
    CU_PD_TOO_LARGE   = -4,   /* value over CU_PD_VALUE_MAX, or the mod's keys for this project and place would
                                 pass CU_PD_SET_MAX                                                               */
    CU_PD_BUSY        = -5,   /* Cubase is saving the project right now: try again later (a set or delete)       */
    CU_PD_IO          = -6,   /* the file could not be read or written (logged); nothing changed                 */
    CU_PD_THREAD      = -7,   /* not called on Cubase's UI thread                                                 */
    CU_PD_UNAVAILABLE = -8,   /* project reads are off on this Cubase build (logged at start)                    */
} CuProjectDataResult;

#define CU_PD_KEY_MAX   64          /* key length in bytes: ASCII letters, digits, '.', '_', '-'           */
#define CU_PD_VALUE_MAX (64 * 1024) /* one value's JSON text in bytes                                     */
#define CU_PD_SET_MAX   (1024 * 1024) /* all keys of one mod for one project in one place, as JSON text   */

/* ================================================================== */
/* Plug-in window top-bar controls (Cubase VSTFxHeader)                */
/* ================================================================== */
typedef enum CuQcFocusLock {
    CU_QC_FOCUS_UNLOCKED     = 0,  /* Focus QC follows active window / selected track */
    CU_QC_FOCUS_LOCKED_HERE  = 1,  /* Focus QC is locked to this insert               */
    CU_QC_FOCUS_LOCKED_OTHER = 2,  /* Focus QC is locked to another device            */
} CuQcFocusLock;

typedef struct CuInsertTopbarState {
    uint32_t structSize;            /* caller sets sizeof(CuInsertTopbarState), or 0  */

    /* Capabilities (matching Cubase's VSTFxHeader visibility conditions) */
    int hasAutomation;              /* R / W switches available                       */
    int hasAB;                      /* A/B switch + copy available                    */
    int hasSidechain;               /* side-chain activate + setup available          */
    int hasMidiInput;               /* MIDI event-received lamp visible               */
    int multiProgram;               /* 1 = VST program list, 0 = MediaBay presets     */
    int supportsModulation;         /* Modulators button visible (VST3 + license)     */
    int hasQuickControls;           /* VST Quick Controls + Focus QC controls visible */

    /* Live states */
    int readEnabled;                /* R (Read Automation, track-level mirrored)      */
    int writeEnabled;               /* W (Write Automation, track-level mirrored)     */
    int writeActive;                /* W currently writing (sequencer.warning colour) */
    int abIsB;                      /* 0 = A, 1 = B                                   */
    int sidechainActive;            /* Side-chain active                              */
    int midiSignal;                 /* 1 while MIDI event received lamp is lit (~150ms) */
    int hasModulationConnections;   /* 1 if >= 1 modulator targets this plug-in       */
    int modulationsOpen;            /* 1 if modulation connections popup/drawer open  */
    int quickControlsOpen;          /* 1 if VST Quick Controls popup/drawer open      */
    int qcFocusActive;              /* 1 if Focus QC indicator (#2596BE) is lit       */
    int qcFocusLock;                /* CuQcFocusLock (0 unlocked, 1 here, 2 other)    */
} CuInsertTopbarState;

/* ================================================================== */
/* Quick Controls: the plug-in's own 8 slots                           */
/* ================================================================== */
/* The same data Cubase's QC strip, Focus QC and MIDI Remote use: an assignment made through
   these calls shows in Cubase and the other way round. One CuQcSlot per slot. */
typedef struct CuQcSlot {
    uint32_t structSize;    /* set to sizeof(CuQcSlot) in element 0 before insertQcRead: the stride, and what the core may write */
    int32_t  assigned;      /* 1 = the slot has a destination, 0 = empty (the rest is zero)          */
    int32_t  paramKnown;    /* 1 = the destination is a parameter of this insert and paramId is its VST3 ID (a destination
                               that belongs to something else keeps its name, assigned = 1, paramKnown = 0) */
    uint32_t paramId;
    int32_t  style;         /* Cubase's QDestVaStyle: 1 toggle, 2 continuous, 3 discrete, 0 unknown  */
    char     name[96];      /* the slot's title, as Cubase's QC strip shows it (UTF-8)               */
    char     value[48];     /* the formatted value, as Cubase's QC strip shows it (UTF-8)            */
} CuQcSlot;

enum { CU_QC_SLOTS = 8, CU_QC_FLAG_HAS_DEFAULTS = 1 };

/* ================================================================== */
/* Track Quick Controls: the track's own 8 (the Inspector's section)    */
/* ================================================================== */
/* The same slots as the Inspector's "Quick Controls" section of a track: an assignment made through these calls shows
   there and the other way round. A slot may drive any parameter of the track: one of its inserts' or the channel's own
   (volume, pan, a send, ...). One CuTrackQcSlot per slot. */
typedef struct CuTrackQcSlot {
    uint32_t structSize;    /* set to sizeof(CuTrackQcSlot) in element 0 before trackQcRead: the stride, and what the core may write */
    int32_t  assigned;      /* 1 = the slot drives a parameter, 0 = empty (the rest is zero)                      */
    CuInsert insert;        /* the track's insert whose parameter the slot drives; NULL = something else (the
                               channel's own volume, pan, a send, ...: `target` names it)                          */
    uint32_t paramId;       /* that insert parameter's VST3 ParamID (insert != NULL)                               */
    int32_t  style;         /* Cubase's QDestVaStyle: 1 toggle, 2 continuous, 3 discrete, 0 unknown               */
    int32_t  learning;      /* 1 = Cubase's learn is on for this track and a touch assigns this slot               */
    int32_t  reserved;
    double   normalized;    /* the value, 0..1 (what trackQcEdit takes)                                            */
    char     name[96];      /* the parameter's name, as the Inspector shows it (UTF-8)                             */
    char     value[48];     /* its formatted value, as the Inspector shows it (UTF-8)                              */
    char     target[96];    /* what the parameter belongs to: the insert's name, else Cubase's name for it (UTF-8) */
} CuTrackQcSlot;

/* trackQcClear slot: every slot. trackQcRead flags: Cubase's learn is on for the track. */
enum { CU_TRACK_QC_ALL = -1, CU_TRACK_QC_FLAG_LEARNING = 1 };
/* trackQcEdit phase: one gesture is BEGIN, any number of PERFORM, END (like the Inspector's knob). */
typedef enum CuQcEditPhase { CU_QC_EDIT_BEGIN = 0, CU_QC_EDIT_PERFORM = 1, CU_QC_EDIT_END = 2 } CuQcEditPhase;

/* One modulation connection: an output of a modulator drives a parameter of a plug-in on the same track
   (modulationList; sdk/docs/MODS.md "Modulation connections"). */
typedef struct CuModConnection {
    uint32_t structSize;    /* set to sizeof(CuModConnection) in element 0 before modulationList: the stride        */
    int32_t  output;        /* which output of the modulator (modulatorOutputs index; 0 for most modulators)        */
    CuInsert modulator;     /* the modulator; NULL in modulationList(insert) when Cubays has no handle for it: then
                               the entry is for reading only (modulationSet / Remove / Retarget refuse it)          */
    CuInsert target;        /* the plug-in whose parameter it drives; NULL = one without a CuInsert (an instrument,
                               ...): then targetKey names it                                                       */
    uint64_t targetKey;     /* Cubase's id of the target, as read; only to hand back to modulationSet / Remove      */
    uint32_t paramId;       /* the target parameter's VST3 ParamID (with CU_MOD_VST_PARAM)                          */
    uint32_t tag;           /* Cubase's value tag of the target parameter (paramId + 0x1069 for a VST3 parameter)   */
    double   depth;         /* 1.0 = 100 % (Cubase's slider shows depth x 100)                                     */
    int32_t  polarity;      /* CU_MOD_BIPOLAR / CU_MOD_UNIPOLAR                                                    */
    int32_t  active;        /* 1 on, 0 bypassed (the connection's own switch)                                      */
    uint32_t flags;         /* CU_MOD_VST_PARAM                                                                    */
    int32_t  reserved;
} CuModConnection;
enum { CU_MOD_BIPOLAR = 0, CU_MOD_UNIPOLAR = 1 };
enum { CU_MOD_VST_PARAM = 1 };
/* modulationSet fields */
enum { CU_MOD_SET_DEPTH = 1, CU_MOD_SET_POLARITY = 2, CU_MOD_SET_ACTIVE = 4 };
/* modulationConnect / modulationRetarget results (Cubase's own refusals). CU_MOD_TARGET_IS_MODULATOR: a device Cubase
   flags as not modulatable by a modulator; another modulator's parameter is accepted (live: LFO -> Random). */
enum { CU_MOD_OK = 0, CU_MOD_ERR = -1, CU_MOD_EXISTS = -2, CU_MOD_OTHER_TRACK = -3, CU_MOD_NOT_MODULATABLE = -4,
       CU_MOD_TARGET_IS_MODULATOR = -5 };

/* ================================================================== */
/* Embedded plug-in GUIs and Lower Zone height                         */
/* ================================================================== */
typedef enum CuEmbedEvent {
    /* Plug-in GUI changed its own size (e.g. internal resize handle or DPI change).
       The embed remains open; `info` holds the new size in canvas DIPs. */
    CU_EMBED_RESIZED                = 1,
    /* Forced teardowns: the core has already detached and closed `embed`
       synchronously before invoking the callback; the handle is invalid afterwards. */
    CU_EMBED_CLOSED_INSERT_GONE     = 2,  /* insert leaving its slot or unloaded; contract in
                                             sdk/docs/MODS.md (Embedded plug-in GUIs) */
    CU_EMBED_CLOSED_CUBASE_EDITOR   = 3,  /* Cubase's own plug-in window is opening     */
    CU_EMBED_CLOSED_PROJECT_CHANGED = 4,  /* active project switched or closed          */
    CU_EMBED_CLOSED_CANVAS_HIDDEN   = 5,  /* host canvas hidden, detached, or tab left  */
    CU_EMBED_CLOSED_REPLACED        = 6,  /* another embed opened for the same insert   */
    CU_EMBED_CLOSED_SHUTDOWN        = 7,  /* Cubays / Cubase shutting down              */
} CuEmbedEvent;

typedef struct CuEmbedInfo {
    CuInsert insert;               /* insert handle this embed was opened for           */
    CuCanvas canvas;               /* canvas hosting this embed                         */
    float    width;                /* current plug-in GUI width in canvas DIPs          */
    float    height;               /* current plug-in GUI height in canvas DIPs         */
    int      canResize;            /* 1 if the plug-in allows host-driven resizing      */
    int      cubaseWindowWasOpen;  /* 1 if Cubase's own window was open & closed first  */
    int      visible;              /* 1 if currently visible (shown & non-empty rect)   */
    /* Embed sizing v2 (read only when CU_HOST_HAS_FN(host, insertEmbedded); an older core does not
       write it): 1 in a CU_EMBED_RESIZED the core asked of the plug-in (not the user's size).
       Event info only: embedOpen / embedGetInfo leave it untouched (old mods' buffers end before it). */
    int      hostInitiated;
} CuEmbedInfo;

/* Called synchronously on Cubase's UI thread when an embedded GUI resizes itself or
   had to be torn down by the core. For CU_EMBED_CLOSED_* events, the handle is already
   closed (do not call embedClose on it); the mod may update state, release height
   requests and invalidate its canvas here. `info` is valid for the duration of the call. */
typedef void (*CuEmbedEventFn)(void* user, CuEmbed embed, CuEmbedEvent ev, const CuEmbedInfo* info);

typedef struct CuEmbedDesc {
    CuRect         viewport;       /* visible clip rect in canvas DIPs; empty = hidden  */
    float          scrollX;        /* content scroll offset in DIPs (>= 0 moves left)   */
    float          scrollY;        /* content scroll offset in DIPs (>= 0 moves up)     */
    int            visible;        /* 1 = show when viewport non-empty, 0 = start hidden*/
    CuEmbedEventFn onEvent;        /* optional synchronous lifecycle/resize callback    */
    void*          user;           /* passed to onEvent                                 */
} CuEmbedDesc;

typedef struct CuZoneHeightInfo {
    float currentCanvasHeight;     /* current/target height of the canvas in DIPs       */
    float baseCanvasHeight;        /* base (unboosted) canvas height in DIPs            */
    float minCanvasHeight;         /* Cubase's minimum allowed canvas height in DIPs    */
    float maxCanvasHeight;         /* Cubase's maximum allowed canvas height in DIPs    */
    int   boosted;                 /* 1 while at least one height request is active     */
} CuZoneHeightInfo;

/* Called synchronously on Cubase's UI thread when a canvas transitions between hidden (0)
   and visible on screen (1), e.g. switching back to the mod's sub-tab or Lower Zone tab.
   Always called outside paint(); `canvasVisible(c)` already reflects `visible`. */
typedef void (*CuCanvasVisibilityFn)(void* user, CuCanvas c, int visible);

/* Key command callback (CuHost.commandSetHandler): `commandId` is the mod.json "commands" id. */
typedef void (*CuCommandFn)(void* user, const char* commandId);

/* ================================================================== */
/* Verified code patching (layer 3)                                    */
/* ================================================================== */
typedef enum CuPatchResult {
    /* Return values > 0 from patchCode / patchSymbol are patch handles. */
    CU_PATCH_OK             =  0,  /* unpatchCode / repatchCodeBatch succeeded   */
    CU_PATCH_ERR_INVALID    = -1,  /* null args, bad size (0 or > 64), non-code  */
    CU_PATCH_ERR_UNRESOLVED = -2,  /* symbol unmapped or offset map not trusted  */
    CU_PATCH_ERR_MISMATCH   = -3,  /* current bytes did not match `expected`     */
    CU_PATCH_ERR_OVERLAP    = -4,  /* range overlaps an active code patch        */
    CU_PATCH_ERR_HOOKED     = -5,  /* range overlaps an installed inline hook    */
    CU_PATCH_ERR_FAILED     = -6,  /* VirtualProtect failed or thread IP in range*/
} CuPatchResult;

typedef struct CuRepatchItem {
    int         handle;      /* active patch handle returned by patchCode / patchSymbol */
    const void* replacement; /* new bytes (same size as the original patch)             */
} CuRepatchItem;

/* ================================================================== */
/* Mod settings declared in mod.json                                   */
/* ================================================================== */
typedef enum CuSettingType {
    CU_SETTING_BOOL = 1,
    CU_SETTING_INT  = 2,
} CuSettingType;

/* Called on Cubase's UI thread when the user changes one of this mod's
   declared settings on the Settings > Mods page. `key` is the setting key
   from mod.json; read the new value with settingGetInt / settingGetBool. */
typedef void (*CuSettingChangedFn)(void* user, const char* key);

/* ================================================================== */
/* Managed native child-window host & Cubase-owned floating window     */
/* ================================================================== */
typedef struct CuChildViewDesc {
    uint32_t structSize;
    /* Fired when the host HWND, parked state, physical pixel size, or DPI scale changes.
       `hostHwnd` is always a valid HWND (canvas child host, floating window child host,
       or the core's hidden parking HWND while `parked == 1`). Reparent native children /
       call WebView2 put_ParentWindow(hostHwnd) and update bounds to (0, 0, wPx, hPx) here. */
    void (*onHostChanged)(void* user, CuChildView v, void* hostHwnd,
                          int parked, int wPx, int hPx, float scale);
    /* Fired when effective on-screen visibility changes (0 -> 1 or 1 -> 0): sub-tab switch,
       zone hide/show, park/unpark, floating window hide/show, or childViewSetVisible(). */
    void (*onVisibilityChanged)(void* user, CuChildView v, int visible);
    /* Fired when keyboard focus should move into the hosted child (tab/zone return,
       host click/focus, floating window activation, or childViewFocus()). */
    void (*onFocusRequested)(void* user, CuChildView v);
    void* user;
} CuChildViewDesc;

typedef struct CuFloatWindowDesc {
    uint32_t    structSize;
    const char* title;      /* UTF-8 window title */
    float       w;          /* initial client width in DIPs (<= 0 -> default 720) */
    float       h;          /* initial client height in DIPs (<= 0 -> default 480) */
    float       minW;       /* minimum client width in DIPs (<= 0 -> default 240) */
    float       minH;       /* minimum client height in DIPs (<= 0 -> default 160) */
    /* Fired on WM_CLOSE. Return non-zero (or leave NULL) to hide and keep the window
       alive (dock-back pattern); return 0 to destroy the window immediately. */
    int  (*onClose)(void* user, CuFloatWindow w);
    /* Fired when client size (DIPs) or DPI scale changes. */
    void (*onResized)(void* user, CuFloatWindow w, float dipW, float dipH, float scale);
    /* Fired on window activation change (1 activated, 0 deactivated). */
    void (*onActivated)(void* user, CuFloatWindow w, int active);
    void* user;
    /* Optional (set desc.structSize = sizeof(desc)): fired if the floating window is
       destroyed externally (e.g. its owning Cubase project window closed), or by the core
       (editor window: project closed or switched, Cubase shutting down). Attached
       CuChildViews are already parked and the handle is dead (floatWindowHwnd == NULL);
       the window's canvas, if any, got `detached` and `destroyed` before. */
    void (*onDestroyed)(void* user, CuFloatWindow w);
    /* Editor windows (set desc.structSize = sizeof(desc); an older struct has none of these):
       CU_FLOATWIN_* bits. 0 = the window described above (owned by Cubase's project window). */
    uint32_t flags;
    /* When set, the window's client area is one canvas of this class (copied at creation; the
       window canvas): same callbacks and CuCanvas handle API as a zone canvas, `created` runs
       inside floatWindowCreate, `destroyed` when the window goes. Get it with floatWindowCanvas. */
    const CuCanvasClass* canvas;
    /* When set (UTF-8, per mod): the window's position and size are remembered under this key
       (saved when the window is moved or sized, restored by floatWindowCreate, clamped into a
       visible work area when the monitor layout or DPI changed). w / h are the first-run size. */
    const char* rectKey;
} CuFloatWindowDesc;

/* CuFloatWindowDesc.flags */
enum {
    /* A window that behaves like Cubase's own editor windows (MixConsole, Key Editor): no owner,
       a taskbar button, stays when Cubase is minimised, can sit behind the project window, same
       dark caption and icon. The core closes it (and tells the mod: onDestroyed, canvas
       `destroyed`) when its project window closes, the active project changes and when Cubase
       shuts down; it is disabled while Cubase shows a modal prompt. A key that reaches it and is
       not consumed (the canvas's `key` callback returned 0) goes to Cubase as a key command
       (Space, Ctrl+Z, user key commands); WM_CHAR and Alt+F4 do not. */
    CU_FLOATWIN_EDITOR = 1,
    /* A window that is there for all projects (Cubays 1.3.0; an older core ignores the flag: the owned window). It has its own
       taskbar button (set another icon than Cubase's with WM_SETICON) and stays above the project window of the active project:
       owned by it while it is on the screen, by nobody while it is minimised or there is no project (GetWindow(hwnd, GW_OWNER)
       may be NULL). It opens without a project and stays as it is when projects are opened, closed or switched and when the
       project window is minimised; the core closes it (as an editor window) only when Cubase shuts down. Keys that are not
       consumed go to Cubase as from an editor window, to the Hub without a project; so do key messages the mod sends to the
       window itself (floatWindowHwnd), e.g. those a web view did not take. `ownerCanvas` is not used. Not together with
       CU_FLOATWIN_EDITOR, which wins. */
    CU_FLOATWIN_TASKBAR = 2
};

/* ================================================================== */
/* Skin extension (Cubays 0.16.0; the functions are in CuHost, generation 4) */
/* ================================================================== */
typedef enum CuSkinWhere { CU_SKIN_BEFORE = 0, CU_SKIN_AFTER, CU_SKIN_FIRST_CHILD, CU_SKIN_LAST_CHILD,
                           CU_SKIN_WRAP_ROW /* anchored element -> horizontal container, xml placed after it */ } CuSkinWhere;
typedef struct CuSkinExtension {
    uint32_t    structSize;
    const char* templateName;   /* Cubase's template, e.g. "ColorSelectorPopupPanel" */
    const char* anchor;         /* exact start of the anchored element, e.g. "<variant condition=\"hasDefault\">" */
    int32_t     where;          /* CuSkinWhere */
    const char* xml;            /* fragment, ASCII (non-ASCII text through skinText) */
} CuSkinExtension;
typedef struct CuSkinViewSite {
    uint32_t    structSize;
    const char* name;           /* the registered name */
    void*       controller;     /* Cubase IController* the template is built against; borrowed */
} CuSkinViewSite;
typedef CuView (*CuSkinViewFactory)(void* user, const CuSkinViewSite* site);   /* NULL -> omit view (no layout space) */

/* ================================================================== */
/* Project Edit History (Ctrl+Z / Ctrl+Shift+Z, Edit > History)       */
/* ================================================================== */
/* Lets any mod push custom undoable entries onto the active project's
   Edit History and group them with Cubase's own undoable commands into
   one History step. Payloads live in memory only and are freed on last
   GAction reference release (redo drop, Maximum Undo trim, project
   close, quit, or synchronously if Maximum Undo == 0 / group abort) or
   on clean mod unload. UI thread only. */

/* Return codes for undoPush / undoGroupBegin / undoGroupEnd / undoGroupAbort. */
typedef enum CuUndoResult {
    CU_UNDO_OK           =  0,
    CU_UNDO_NO_PROJECT   = -1,  /* no active project or IUndoManager unavailable        */
    CU_UNDO_BAD_ARG      = -2,  /* NULL self/undoFn/redoFn, bad name, NULL+size > 0, or */
                                /* opaque data != NULL with size == 0 and freeFn == NULL*/
    CU_UNDO_THREAD       = -3,  /* not called on Cubase's UI thread                     */
    CU_UNDO_REENTRANT    = -4,  /* called inside undoFn/redoFn/freeFn, a Cubase         */
                                /* undo/redo pass, or while the mod is unloading/faulted*/
    CU_UNDO_TOO_LARGE    = -5,  /* size > CU_UNDO_DATA_MAX or per-mod live copy cap hit */
    CU_UNDO_NO_GROUP     = -6,  /* undoGroupEnd / Abort with no open group of this mod  */
    CU_UNDO_UNAVAILABLE  = -7,  /* Edit History symbols/vtables unavailable on build    */
    CU_UNDO_FAILED       = -8,  /* Cubase addDoneAction returned 0, SEH failure, or     */
                                /* undoGroupAbort refused / rollback failed (caller's   */
                                /* group level is still closed)                         */
} CuUndoResult;

#define CU_UNDO_DATA_MAX       (4u * 1024u * 1024u)   /* 4 MB per core-copied entry    */
#define CU_UNDO_MOD_TOTAL_MAX  (32u * 1024u * 1024u)  /* 32 MB live core-copied bytes  */
                                                      /* per mod (incl. History-held   */
                                                      /* refs; opaque size==0 uncounted)*/

/* Undo / Redo callback invoked synchronously on Cubase's UI thread via callMod.
   Return 0 on success.
   Returning non-zero tells Cubase the step failed: Cubase rolls back sibling
   targets in the same grouped action, leaves the step on top of the stack
   (no dialog), and RETRIES this callback on the next Ctrl+Z / Ctrl+Shift+Z.
   If the target object is permanently gone, return 0 (no-op) so the user can
   still undo past the step.
   If the callback faults (SEH), the mod is quarantined by the loader, all live
   entries of that mod become tombstones (no-op success to Cubase), and freeFn
   will NOT be called for them. */
typedef int  (*CuUndoFn)(void* data, size_t size);

/* Optional cleanup callback invoked on Cubase's UI thread via callMod,
   at most once per accepted entry:
   - for a non-faulted mod, exactly once: on last GAction reference release
     (may run synchronously before undoPush / undoGroupEnd / undoGroupAbort
     returns, e.g. when Maximum Undo == 0 or on abort; or may trail redo-drop
     / trim while Edit > History holds a reference), OR on project close /
     quit (MRoot dtor), OR on clean mod unload / hot reload (after
     CubaysModExit, before FreeLibrary);
   - NEVER called for a faulted mod (core frees its own copies; opaque
     size == 0 payloads leak rather than executing faulted mod code) and
     never called for entries still live after stopMods during shutdown.
   When size > 0, core frees its buffer AFTER freeFn returns: freeFn MUST NOT
   call free(data) (only release inner resources referenced by the struct).
   Because freeFn may run after CubaysModExit or during MRoot teardown, touch
   only (data, size); never call undo* or Cubase project APIs and never rely
   on mod globals torn down in CubaysModExit. Pass NULL for flat core-copied
   structs. */
typedef void (*CuUndoFreeFn)(void* data, size_t size);

/* ================================================================== */
/* Host function table                                                 */
/* ================================================================== */
typedef struct CuHost {
    uint32_t       apiVersion;
    uint32_t       structSize;
    const char*    hostVersion;    /* Cubase file version, e.g. "16.0.5.174" */
    const char*    modId;
    const wchar_t* modDir;

    /* --- basics ------------------------------------------------------ */
    /* Calls that act "as the mod" take the mod's own table as first argument. */
    void (*log)(const struct CuHost* self, CuLogLevel lvl, const char* fmt, ...);   /* any thread */
    /* Queued work is dropped if the mod is unloaded before it runs. */
    void (*postToUi)(const struct CuHost* self, void (*fn)(void*), void* ctx);     /* any thread */
    /* settings\<modId>.json, flat object; numbers/bools are returned as text */
    int  (*settingGet)(const struct CuHost* self, const char* key, char* buf, int cap);
    void (*settingSet)(const struct CuHost* self, const char* key, const char* value);

    /* --- Lower Zone ----------------------------------------------------- */
    int  (*zoneTabRegister)(const struct CuHost* self, const CuZoneTabDesc* desc);
    void (*zoneTabUnregister)(const char* id);

    /* --- Canvas ---------------------------------------------------------- */
    void*   (*canvasUser)(CuCanvas c);                    /* CuCanvasClass.user */
    void    (*canvasSetData)(CuCanvas c, void* data);     /* per-canvas mod data */
    void*   (*canvasData)(CuCanvas c);
    CuRect  (*canvasBounds)(CuCanvas c);
    void    (*canvasInvalidate)(CuCanvas c);
    void    (*canvasCaptureMouse)(CuCanvas c, int capture);
    void    (*canvasFocus)(CuCanvas c);
    void    (*canvasSetCursor)(CuCanvas c, int cursor);   /* 0 arrow, 1 hand, 2 ibeam, 3 size-ns, 4 size-we, 5 size-nwse */
    CuColor (*styleColor)(CuColorRole role);
    CuColor (*skinColor)(const char* name, CuColor fallback);  /* any skin <color name=...> */
    uint32_t (*iconGlyph)(const char* iconName);         /* skin <iconglyph>, 0 if unknown */

    /* drawing — valid only inside paint() */
    void  (*drawFillRect)(CuCanvas c, CuRect r, CuColor col, float radius);
    void  (*drawStrokeRect)(CuCanvas c, CuRect r, CuColor col, float radius, float width);
    void  (*drawLine)(CuCanvas c, CuPoint a, CuPoint b, CuColor col, float width);
    void  (*drawArc)(CuCanvas c, CuPoint center, float radius, float startDeg, float sweepDeg,
                     CuColor col, float width);         /* 0 deg = 12 o'clock, clockwise */
    void  (*drawCircle)(CuCanvas c, CuPoint center, float radius, CuColor col, int filled, float width);
    void  (*drawText)(CuCanvas c, CuRect r, const char* utf8, CuFontRole f, CuColor col, CuAlign a);
    void  (*drawTextRotated)(CuCanvas c, CuRect r, const char* utf8, CuFontRole f, CuColor col); /* bottom-to-top */
    void  (*drawIcon)(CuCanvas c, CuRect r, uint32_t glyph, CuColor col, float size);
    float (*measureText)(CuCanvas c, const char* utf8, CuFontRole f);
    void  (*pushClip)(CuCanvas c, CuRect r);
    void  (*popClip)(CuCanvas c);

    /* --- Skin (layer 1) -------------------------------------------------- */
    int    (*skinAddXml)(const char* utf8Xml);     /* merge fragment; unique names only */
    int    (*skinHasTemplate)(const char* name);
    void   (*skinDefineCondition)(const char* name);
    CuController (*controllerCreate)(const struct CuHost* self, const CuControllerClass* cls);
    void   (*controllerRelease)(CuController c);
    void*  (*controllerUser)(CuController c);
    /* On/off values (Cubase Binding::Value): onoff-switch, check-box, exclusive-group of 2. */
    int    (*valueAdd)(CuController c, int tag, const char* name);
    int    (*valueGetBool)(CuController c, int tag);
    void   (*valueSetBool)(CuController c, int tag, int on);
    CuView (*skinCreateView)(const char* templateName, CuController c);

    /* --- Model ----------------------------------------------------------- */
    /* Two classes (sdk/docs/MODS.md, "Model"):
       1. Snapshot reads (activeTrack, trackName, insertCount, insertAt, insertSlotIndex,
          insertName, insertBypassed, insertActive): agree with the last CU_EVENT_* received.
          trackName follows a rename at once (its event: CU_EVENT_TRACKS_CHANGED for mods
          that use the track API).
       2. Live-validated operations (setInsert*, openInsertEditor, insertEditorShown,
          showInsertEditor, insertEditController, insertOpenSelector, param*, embedOpen,
          and all insertTopbar* / preset / functions / modulations / QC calls): check Cubase
          itself and do nothing (return 0, empty, -1 or NULL) once the target is gone. */
    CuTrack  (*activeTrack)(void);
    int      (*trackName)(CuTrack t, char* buf, int cap);
    int      (*insertCount)(CuTrack t);                       /* slots incl. empty */
    CuInsert (*insertAt)(CuTrack t, int slot);                /* NULL = empty slot */
    int      (*insertSlotIndex)(CuInsert i);
    int      (*insertName)(CuInsert i, char* buf, int cap);
    int      (*insertBypassed)(CuInsert i);
    void     (*setInsertBypassed)(CuInsert i, int on);
    int      (*insertActive)(CuInsert i);
    void     (*setInsertActive)(CuInsert i, int on);
    void     (*openInsertEditor)(CuInsert i);
    void*    (*insertEditController)(CuInsert i);  /* Steinberg::Vst::IEditController*, borrowed; NULL for non-VST3 */

    int      (*paramCount)(CuInsert i);
    int      (*paramInfo)(CuInsert i, int index, CuParamInfo* out);
    double   (*paramGet)(CuInsert i, uint32_t id);
    int      (*paramToString)(CuInsert i, uint32_t id, double normalized, char* buf, int cap);
    /* Edits go through Cubase's component handler: automation write, undo
       history and the plugin's own GUI all follow, exactly like a plugin GUI. */
    void     (*paramBeginEdit)(CuInsert i, uint32_t id);
    void     (*paramPerformEdit)(CuInsert i, uint32_t id, double normalized);
    void     (*paramEndEdit)(CuInsert i, uint32_t id);

    int  (*subscribe)(const struct CuHost* self, CuEventFn fn, void* user);
    void (*unsubscribe)(int token);

    /* --- Internals (layer 3) --------------------------------------------- */
    void* (*resolve)(const char* symbol);                        /* NULL if unmapped */
    void* (*vtable)(const char* rttiName, uint32_t subobjectOffset);
    void* (*findPattern)(const char* pattern);                   /* unique match or NULL */
    /* Chained inline hooks. Those CubaysModMain installs become active together: when it returns 0, or before (sdk/docs/MODS.md
       "Start order and a failed start"; enableHooks in cubays/service_internals.h). `original` works at once. */
    int   (*hook)(const struct CuHost* self, void* target, void* detour, void** original);
    int   (*hookSymbol)(const struct CuHost* self, const char* symbol, void* detour, void** original);

    /* --- Added after API 1.0: guard with CU_HOST_HAS_FN(host, fn) before use - */
    /* Text values (Cubase Binding::StringValue): text-search, text-entry. */
    int    (*valueAddText)(CuController c, int tag, const char* name);
    int    (*valueGetText)(CuController c, int tag, char* buf, int cap);   /* UTF-8; returns length, -1 unknown tag */
    /* Cubase stores skin attribute text 8 bits per character, so non-ASCII
       title= / tip= text cannot be written into XML directly. skinText returns an
       ASCII key to write instead; Cubase's translator shows the real text.
       NULL when unavailable (then use ASCII text). */
    const char* (*skinText)(const char* utf8);
    const char* (*uiLanguage)(void);       /* "zh" or "en": the language Cubase shows, "en" when skinText is unavailable */
    const void* (*loaderApi)(const struct CuHost* self, uint32_t version);  /* loader-internal; NULL for mods */

    /* --- Added later: NULL on an older core, so test the pointer before calling ----- */
    /* Opens Cubase's own plug-in selector for insert slot `slot` (0-based, empty or not)
       of track t at the mouse position, exactly like clicking that slot in the Inspector.
       The pick loads or replaces the plug-in (MixConsole history, Cubase's preferences);
       CU_EVENT_INSERTS_CHANGED follows. Call from a mouse handler. NULL when this Cubase
       build has no usable selector. 0 = opened, 1 = it was already open for this slot and
       is now closed (a second click toggles, as in Cubase), -1 = bad track / slot,
       -2 = failed (logged). A slot switched off with Cubase's "Deactivate Plug-in" ignores
       the pick, as in Cubase. */
    int (*insertOpenSelector)(CuTrack t, int slot);

    /* The plug-in window, as Cubase's "e" button drives it (the slot's "edit" value):
       insertEditorShown = 1 while the window is open; showInsertEditor opens (1) or
       closes (0) it. NULL on an older core. */
    int  (*insertEditorShown)(CuInsert i);
    void (*showInsertEditor)(CuInsert i, int show);

    /* --- Embedded plug-in GUIs & Lower Zone height (NULL on an older/unsupported core) - */
    /* 1 while canvas `c` is attached and visible on screen (0 while hidden, detached,
       or leaving its Lower Zone tab — including inside CU_EMBED_CLOSED_CANVAS_HIDDEN). */
    int     (*canvasVisible)(CuCanvas c);

    /* Embeds `insert`'s own plug-in GUI inside `canvas` (VST3 only; VST2 inserts are
       currently refused and return NULL). `insert` must belong to the currently active
       track, as with all other CuInsert functions. If Cubase's own window for `insert`
       is open (visible or hidden), the core closes it synchronously first and sets
       outInfo->cubaseWindowWasOpen to 1; if embedding then fails, Cubase's floating
       window is reopened if the insert is still live. If another embed is already open
       for `insert`, it is torn down first (CU_EMBED_CLOSED_REPLACED). `desc` may be NULL
       (starts hidden, no callback); `outInfo` is optional. NULL on older/unsupported core. */
    CuEmbed (*embedOpen)(const struct CuHost* self, CuCanvas canvas, CuInsert insert,
                         const CuEmbedDesc* desc, CuEmbedInfo* outInfo);

    /* Detaches and destroys an embedded GUI cleanly. Does NOT invoke onEvent.
       If `reopenCubaseWindow` is non-zero and the insert is still live, reopens Cubase's
       own floating window after teardown. Safe no-op on NULL or already-closed handles. */
    void    (*embedClose)(CuEmbed e, int reopenCubaseWindow);

    /* Places and clips the embedded GUI inside its canvas (DIPs). Does not resize the
       plug-in itself (use embedResize for resizable GUIs). An empty viewport (w <= 0 or
       h <= 0) hides the child HWND without detaching the plug-in. */
    void    (*embedSetBounds)(CuEmbed e, CuRect viewport, float scrollX, float scrollY);

    /* Explicitly shows (1) or hides (0) the embedded GUI without detaching it. */
    void    (*embedSetVisible)(CuEmbed e, int visible);

    /* Copies current size, resizability and state into `out`. Returns 0, or -1 if invalid. */
    int     (*embedGetInfo)(CuEmbed e, CuEmbedInfo* out);

    /* Queries the plug-in's allowed size closest to (*w, *h) in canvas DIPs
       (IPlugView::checkSizeConstraint). For non-resizable GUIs writes the current size.
       Returns 0 on success, -1 if invalid/failed. */
    int     (*embedCheckSize)(CuEmbed e, float* w, float* h);

    /* Resizes a resizable embedded GUI to (w, h) in canvas DIPs (constrained via
       checkSizeConstraint). Returns -1 for non-resizable GUIs or invalid handles.
       Optional actualW/actualH receive the resulting DIP size. Returns 0 on success. */
    int     (*embedResize)(CuEmbed e, float w, float h, float* actualW, float* actualH);

    /* Lower Zone height requests for fixed-size embedded GUIs (heights in canvas DIPs).
       The zone follows max(base, largest active request), clamped to Cubase's limits
       (keeping >= 150 DIPs for the edit area above). Releasing the largest drops to the
       next-largest, then to base. A manual divider drag sets a new base. The base height
       is always restored before Cubase saves its zone height (tab switch / hide / close).
       Returns a positive token (> 0), or 0 if unavailable / canvas not in Lower Zone.
       NULL when Lower Zone height control is unavailable on this Cubase build. */
    int     (*zoneHeightRequest)(const struct CuHost* self, CuCanvas canvas, float minCanvasHeight);
    int     (*zoneHeightUpdate)(int token, float minCanvasHeight);
    void    (*zoneHeightRelease)(int token);
    int     (*zoneHeightInfo)(CuCanvas canvas, CuZoneHeightInfo* out);

    /* Registers (or clears with fn == NULL) a synchronous visibility callback on canvas `c`.
       Recommended place to call: CuCanvasClass.created(). Fires with visible=1 when the
       canvas becomes visible on screen (initial display, sub-tab return, Lower Zone return)
       and visible=0 when hidden, detaching, or leaving its Lower Zone tab. */
    void    (*canvasSetVisibilityCallback)(CuCanvas c, CuCanvasVisibilityFn fn, void* user);

    /* --- Plug-in window top-bar controls ----------------------------------------------- */
    /* Always guard with CU_HOST_HAS_FN(H, <fn>) before reading or calling: an older
       840-byte core ends before insertQcFocusLockedName (reading past structSize hits
       loader metadata), and the pointers are NULL when top-bar symbols are unmapped.
       Anchor convention for native Cubase menus/popups: pass (canvas, &anchorDip) to anchor
       at that point in canvas DIPs (converted to Cubase screen units); pass NULL for `canvas`
       or `anchor` to anchor at Cubase's current mouse cursor position. */

    /* Fills `out` with capabilities & live states for `i`. Returns 0, or -1 if invalid. */
    int     (*insertTopbarState)(CuInsert i, CuInsertTopbarState* out);

    /* R / W automation switches (mirror and drive the parent track's Read / Write state). */
    void    (*setInsertReadEnabled)(CuInsert i, int on);
    void    (*setInsertWriteEnabled)(CuInsert i, int on);

    /* A/B settings: `isB` = 0 (A) or 1 (B). `insertCopyAB` applies current state to A & B. */
    void    (*setInsertAB)(CuInsert i, int isB);
    void    (*insertCopyAB)(CuInsert i);

    /* Side-chain: toggle active state, or open Cubase's native Side-Chain Routing popup
       (currently opens at the mouse cursor via Cubase's editSidechain command).
       Returns 0 on success, -1 if unavailable/unsupported on this insert. */
    void    (*setInsertSidechainActive)(CuInsert i, int on);
    int     (*insertOpenSidechainSetup)(CuInsert i, CuCanvas canvas, const CuPoint* anchor);

    /* Presets: current preset name (UTF-8, returns full length like insertName), step
       prev/next (`delta < 0` previous, `delta > 0` next), open Cubase's preset selector
       (MediaBay Load Preset or multi-program list/browser), and open Cubase's Preset
       Management menu (`VstFileMenu`: Load/Save/Save as Default). Return 0 on success, -1 on error. */
    int     (*insertPresetName)(CuInsert i, char* buf, int cap);
    int     (*insertStepPreset)(CuInsert i, int delta);
    int     (*insertOpenPresetBrowser)(CuInsert i, CuCanvas canvas, const CuPoint* anchor);
    int     (*insertOpenPresetMenu)(CuInsert i, CuCanvas canvas, const CuPoint* anchor);

    /* Opens Cubase's Plug-in Functions dropdown menu (`VstCtrlEffectWindowMenu`: Copy/Paste
       Setting, Reset, Randomize, Load/Save/Default Preset, A/B, Outputs, Side-Chain, Remote
       Control Editor, Move Pre/Post Fader, Plug-in Info, Auto-Scale). Works without Cubase's
       floating window (window-only items like Generic Editor / Screenshot safely no-op).
       Returns 0 if shown, -1 on failure. */
    int     (*insertOpenFunctionsMenu)(CuInsert i, CuCanvas canvas, const CuPoint* anchor);

    /* Toggles Cubase's native Modulation Connections / VST Quick Controls panel inside a
       Cubase popup anchored at `(canvas, anchor)` (or toggles the floating window's drawer if
       Cubase's floating plug-in window is open).
       Returns 1 if now open, 0 if closed by toggle, -1 if unsupported/failed. */
    int     (*insertToggleModulations)(const struct CuHost* self, CuInsert i,
                                       CuCanvas canvas, const CuPoint* anchor);
    int     (*insertToggleQuickControls)(const struct CuHost* self, CuInsert i,
                                         CuCanvas canvas, const CuPoint* anchor);

    /* Focus Quick Controls lock & other-device name:
       - `setInsertQcFocusLock(i, 1)` locks Focus QC to `i` (works without floating window).
       - `setInsertQcFocusLock(i, 0)` unlocks Focus QC.
       - `insertOpenQcFocusLockMenu` opens Cubase's 3-item lock menu (Unlock / Lock /
         Locked to <other>) anchored at `(canvas, anchor)`.
       - `insertQcFocusLockedName` copies the display name of the currently locked device
         (UTF-8, returns full length; empty when unlocked).
       Returns 0 on success (or length for insertQcFocusLockedName), -1 on failure. */
    int     (*setInsertQcFocusLock)(CuInsert i, int locked);
    int     (*insertOpenQcFocusLockMenu)(CuInsert i, CuCanvas canvas, const CuPoint* anchor);
    int     (*insertQcFocusLockedName)(CuInsert i, char* buf, int cap);

    /* --- Canvas tooltips & Cubase localization (guard with CU_HOST_HAS_FN) ------------- */
    /* Sets or updates the hover tooltip for canvas `c` (UTF-8; NULL or "" clears/hides
       immediately). When `anchorDip` is non-NULL, positions relative to that control rect
       in canvas DIPs; when NULL, positions near the cursor. The core owns the Cubase-styled
       tooltip window, hover delay, rapid-switch reshow, DPI scaling, work-area clamping,
       and automatic hide on leave / click / wheel / key / canvas hide / destroy. */
    void    (*canvasSetTooltip)(CuCanvas c, const char* utf8, const CuRect* anchorDip);

    /* Looks up an English UI string in Cubase's live Translator across all UI languages.
       Copies UTF-8 into `buf` and returns the full byte length (excluding NUL). When
       Cubase has no translation (or is in English, or Translator is unavailable), copies
       `englishKey` unchanged. */
    int     (*cubaseTranslate)(const char* englishKey, char* buf, int cap);

    /* --- Verified code patching (layer 3; guard with CU_HOST_HAS_FN) ------------------- */
    /* Replaces `size` bytes (1..64) at `target` with `replacement` only after verifying
       that the current bytes equal `expected`. Refuses ranges overlapping an existing
       patch or an installed inline hook. Suspends other threads while writing and flushing
       the instruction cache, marks the calling mod restart-only (like hook / hookSymbol),
       and reverts every patch automatically when the mod unloads or Cubase exits.
       Returns a positive patch handle (> 0) on success, or a negative CuPatchResult. */
    int     (*patchCode)(const struct CuHost* self, void* target,
                         const void* expected, const void* replacement, size_t size);

    /* Same as patchCode, resolving `symbol` through the per-build symbol map
       (maps\<version>.json) and adding `offset` bytes (0 when the symbol already points
       at the patch site). Refuses with CU_PATCH_ERR_UNRESOLVED when unmapped or when the
       running build's symbol map is not trusted. */
    int     (*patchSymbol)(const struct CuHost* self, const char* symbol, int32_t offset,
                           const void* expected, const void* replacement, size_t size);

    /* Reverts a single patch previously returned by patchCode / patchSymbol for this mod.
       Returns CU_PATCH_OK (0) on success, or a negative CuPatchResult. */
    int     (*unpatchCode)(const struct CuHost* self, int handle);

    /* Skin controller integer range value (layer 1, Cubase Binding::IntDefValue): binds to
       <value-box>, <wheel-box>, <strip-value-slider>. Clamps to [minVal, maxVal]; Ctrl-click
       resets to defVal. Initial value is set to defVal. Returns 0 on success, < 0 on failure. */
    int     (*valueAddInt)(CuController c, int tag, const char* name,
                           int32_t minVal, int32_t maxVal, int32_t defVal);
    int32_t (*valueGetInt)(CuController c, int tag);
    void    (*valueSetInt)(CuController c, int tag, int32_t value);

    /* Declared mod settings (mod.json "settings", stored in settings\<modId>.json):
       - settingGetInt / settingGetBool return the saved value (clamped to [min, max] for int),
         falling back to the mod.json default, or `fallback` if `key` is undeclared and unsaved.
       - settingSetInt / settingSetBool clamp (for int), persist to settings\<modId>.json, and
         sync Settings > Mods if open. Returns 0 on success, -1 on error.
       - settingSubscribe receives user edits from Settings > Mods on Cubase's UI thread.
         Returns a positive token (> 0), or 0 on failure; removed automatically on mod unload. */
    int32_t (*settingGetInt)(const struct CuHost* self, const char* key, int32_t fallback);
    int     (*settingSetInt)(const struct CuHost* self, const char* key, int32_t value);
    int     (*settingGetBool)(const struct CuHost* self, const char* key, int fallback);
    int     (*settingSetBool)(const struct CuHost* self, const char* key, int value);
    int     (*settingSubscribe)(const struct CuHost* self, CuSettingChangedFn fn, void* user);
    void    (*settingUnsubscribe)(int token);

    /* Atomically updates 1..64 active patches owned by `self` in a single thread freeze.
       Verifies every handle is active/owned and every site currently matches its last
       recorded replacement bytes before writing any site; rolls back within the same
       freeze if any write fails. Original pre-patch bytes remain stored so unpatchCode
       and exit cleanup still restore the stock bytes. Returns CU_PATCH_OK (0) or a
       negative CuPatchResult. Guard with CU_HOST_HAS_FN(host, repatchCodeBatch). */
    int     (*repatchCodeBatch)(const struct CuHost* self, const CuRepatchItem* items, size_t count);


    /* --- Key commands (guard with CU_HOST_HAS_FN) --------------------------------------- */
    /* Key commands declared in mod.json "commands". `fn` runs on the UI thread, once per key press (auto-repeat
       filtered), never while the mod is unloading. NULL fn clears. Returns 1 if `commandId` is declared in this mod's
       mod.json, 0 otherwise. UI thread only. */
    int     (*commandSetHandler)(const struct CuHost* self, const char* commandId, CuCommandFn fn, void* user);

    /* --- Multi-zone tabs (guard with CU_HOST_HAS_FN) ----------------------------------- */
    /* Registers a tab in one or more zones (`zones` = bitmask of CuZone).
       When more than one zone bit is set, the user picks which zone hosts the mod on
       Settings > Mods (default: manifest "defaultZone" or CU_ZONE_LOWER); the choice
       persists across restarts and moves the tab live.
       Old zoneTabRegister() forwards to zoneTabRegisterIn(self, CU_ZONE_LOWER, desc).
       Zones this Cubase build does not have (CU_ZONE_CHANNEL without it in the core's map) are left out;
       when only such zones are asked for, it returns -6 and registers nothing. Tab ids and track Inspector
       section ids are one namespace: an id a section has (or "inspectoraudio") returns -7. */
    int     (*zoneTabRegisterIn)(const struct CuHost* self, uint32_t zones, const CuZoneTabDesc* desc);
    /* Unregisters `id` from the specified zone bits; removes the tab completely once no
       supported zones remain. Old zoneTabUnregister() unregisters from all zones. */
    void    (*zoneTabUnregisterIn)(const char* id, uint32_t zones);
    /* Returns the zone hosting canvas `c` (one CuZone bit), or 0 if none. */
    int     (*canvasZone)(CuCanvas c);

    /* --- Native child-window host & floating window (guard with CU_HOST_HAS_FN) -------- */
    /* Creates a managed child-window host initially bound to `canvas` (or parked on the
       core's hidden parking HWND if `canvas == NULL` or not yet attached). Automatically
       parks before `canvas` detaches/destroys and cleans up on mod unload. */
    CuChildView   (*childViewCreate)(const struct CuHost* self, CuCanvas canvas, const CuChildViewDesc* desc);
    void          (*childViewDestroy)(CuChildView v);
    /* Places the child host inside its canvas (or floating window) in DIPs. On a canvas,
       w <= 0 or h <= 0 hides the host without parking. On a floating window, w <= 0 or
       h <= 0 reverts to filling the entire floating window client area. */
    void          (*childViewSetBounds)(CuChildView v, CuRect dipRect);
    /* Explicitly shows (1) or hides (0) the child host without parking or destroying it. */
    void          (*childViewSetVisible)(CuChildView v, int visible);
    /* Focuses the child host when visible and unparked, and invokes onFocusRequested. */
    void          (*childViewFocus)(CuChildView v);
    /* Re-docks `v` into `canvas` (or parks it when `canvas == NULL`). */
    void          (*childViewAttachCanvas)(CuChildView v, CuCanvas canvas);
    /* Moves `v` into floating window `w` (or parks it when `w == NULL`). */
    void          (*childViewAttachFloat)(CuChildView v, CuFloatWindow w);

    /* Creates a Cubase-owned dark-titlebar floating window (starts hidden; call
       floatWindowShow(w, 1) to show). `ownerCanvas` may be NULL (falls back to Cubase's
       active main window). Cleaned up automatically on mod unload. With
       desc->flags = CU_FLOATWIN_EDITOR it is an editor window instead (not owned: see the flag);
       `ownerCanvas` then only names the project window it belongs to. With CU_FLOATWIN_TASKBAR it is a
       window for all projects with its own taskbar button. */
    CuFloatWindow (*floatWindowCreate)(const struct CuHost* self, CuCanvas ownerCanvas, const CuFloatWindowDesc* desc);
    void          (*floatWindowDestroy)(CuFloatWindow w);
    void          (*floatWindowShow)(CuFloatWindow w, int show);
    void          (*floatWindowSetTitle)(CuFloatWindow w, const char* utf8Title);
    void*         (*floatWindowHwnd)(CuFloatWindow w);     /* HWND */

    /* --- Project info (guard with CU_HOST_HAS_FN) -------------------------------------- */
    /* Copies the directory of the active Cubase project (UTF-8, no trailing slash unless
       drive root) into `buf`. Returns full UTF-8 byte length, or 0 when unavailable (no
       project open, unsaved project, or symbols unmapped). */
    int           (*projectDir)(char* buf, int cap);

    /* --- Quick Controls (guard each pointer with CU_HOST_HAS_FN; NULL where Cubase's QC node is not reachable) --- */
    /* The insert's 8 Quick Control slots (the plug-in's own, shared with Cubase), read from Cubase again on every
       call: nothing is cached, so the data follows the QC strip, MIDI Remote and other mods within a tick.
       Writes up to `cap` slots into `out` and returns their number (CU_QC_SLOTS), or -1 when the insert is gone or
       has no Quick Controls. `flags` (optional) gets CU_QC_FLAG_HAS_DEFAULTS when "Get Default QCs from Plug-in"
       works for this plug-in. Cubase keeps no undo for QC changes and the project does not become modified. */
    int     (*insertQcRead)(CuInsert i, CuQcSlot* out, int cap, int* flags);   /* out[0].structSize = sizeof(CuQcSlot) */
    /* Assigns the insert's own parameter `paramId` to `slot` (0..7). A ParamID the plug-in does not have is refused
       (Cubase itself would store a foreign one). 0 = done, -1 = refused / failed. */
    int     (*insertQcAssign)(CuInsert i, int slot, uint32_t paramId);
    /* Empties `slot`. 0 / -1. */
    int     (*insertQcClear)(CuInsert i, int slot);
    /* "Get Default QCs from Plug-in": all 8 slots take the plug-in's defaults, no confirmation (Cubase asks none).
       0 = done, 1 = this plug-in has none, -1 = failed. */
    int     (*insertQcGetDefaults)(CuInsert i);
    /* "Remove All QC Assignments": empties all 8 slots at once, with NO confirmation (Cubase's own button asks
       "Do you really want to remove all Quick Control assignments?": the caller should too). 0 / -1. */
    int     (*insertQcRemoveAll)(CuInsert i);
    /* Learn, Cubays side (never Cubase's QCLearn: it reopens Cubase's plug-in window, which closes an embed).
       on = 1: every parameter of the insert gets a listener, and a touch of a control in the plug-in's own GUI
       (embedded or not) queues its ParamID for insertQcLearnPoll. on = 0: ends it. The session also ends, with
       every listener detached, when the insert goes or changes, the track or project changes, and when the mod
       unloads. Gestures the same mod makes itself through paramBeginEdit are not touches. One gesture is one touch:
       after a touch is queued, "editing started" of other parameters is ignored while the gesture is young (500 ms
       after the touch, kept open by changes of the touched parameter, at most 3 s; an ignored parameter touched again
       later is a touch), and the touched parameter reporting again is the same gesture for 20 s after the touch: a
       control that drives several parameters, a preset load, a randomise and a control that reports at the press and
       again at the release all give one touch, the first. The session belongs to the calling mod: another mod's
       learn on the same insert is separate. 0 / -1. */
    int     (*insertQcLearn)(const struct CuHost* self, CuInsert i, int on);
    /* Takes the oldest queued touch: 1 = *paramId filled, 0 = none queued, -1 = no learn session (never started,
       or it ended: re-read your state). */
    int     (*insertQcLearnPoll)(const struct CuHost* self, CuInsert i, uint32_t* paramId);

    /* Cubase's own Modulation Connections view (the drawer Cubase shows under its plug-in window's top bar) hosted in a
       child window of `canvas` (UI thread). It fills `rect` and is visible only inside `clip` (both canvas DIPs, the
       canvas's client space); an empty clip hides it and leaves it open. The first call opens it, later calls move or
       resize it (call it again whenever the card moves, scrolls or is clipped). The core closes it when the insert goes
       away, the track or project changes, the canvas is hidden, the mod unloads or faults. Cubase draws the content:
       the mod only places it. Returns 1 = open, -1 = unsupported or failed (nothing is left open). */
    int     (*insertModDrawerSet)(const struct CuHost* self, CuInsert i, CuCanvas canvas,
                                  const CuRect* rect, const CuRect* clip);
    void    (*insertModDrawerClose)(const struct CuHost* self, CuInsert i);
    /* 1 while the drawer of `i` is open for the calling mod (it may have been closed by the core), else 0. */
    int     (*insertModDrawerOpen)(const struct CuHost* self, CuInsert i);

    /* --- Embed sizing v2 (one block; guard each pointer with CU_HOST_HAS_FN) ----------- */
    /* 1 while an embed (any mod's) is open for `i`, else 0: the plug-in's own GUI is shown
       inside a canvas, so Cubase's floating window for it is closed. Reads the core's own
       table, so it stays valid while the insert is leaving (0 once the embed is torn down).
       UI thread only (0 elsewhere). NULL when embedding is unavailable. */
    int     (*insertEmbedded)(CuInsert i);

    /* Lower Zone height requests for content that can shrink (resizable embeds), and the
       same for fixed-size content. Heights are canvas DIPs, as for zoneHeightRequest.
         needCanvasHeight   the canvas height that shows the content at the size the USER
                            gave it, without vertical scrolling;
         floorCanvasHeight  the lowest canvas height it can live with (the plug-in's own
                            minimum size; equal to `need` for content that cannot shrink).
       Rules (sdk/docs/MODS.md, "Lower Zone height requests"): the zone is never lower than the
       highest floor; when a request is made, or its `need` changes, and `need` would not
       fit in the zone as it stands, the zone is pushed up to `need`; that push is taken
       back when the request is released, shrinks or is replaced by a lower need, and is
       dropped when the user drags the divider (the dragged height is then the user's
       and is never changed by the core, except up to the floors). Returns a token > 0
       (0 = unavailable); same token space and release as zoneHeightRequest. Calling
       Update with the same `need` and `floor` does nothing. NULL where zoneHeightRequest is. */
    int     (*zoneHeightRequestFlex)(const struct CuHost* self, CuCanvas canvas,
                                     float needCanvasHeight, float floorCanvasHeight);
    int     (*zoneHeightUpdateFlex)(int token, float needCanvasHeight, float floorCanvasHeight);

    /* --- Window canvases (guard each pointer with CU_HOST_HAS_FN) ------------------------- */
    /* The canvas of a floating window created with CuFloatWindowDesc.canvas, else NULL (also for a
       dead handle). Valid until the window is destroyed. */
    CuCanvas      (*floatWindowCanvas)(CuFloatWindow w);
    /* The floating window that hosts canvas `c`, or NULL when `c` is not a window canvas (a zone
       canvas, a canvas inside one, a popup). canvasZone(c) is 0 for a window canvas. */
    CuFloatWindow (*canvasFloatWindow)(CuCanvas c);

    /* 1 when canvas `c` (a zone canvas, a canvas inside one, or a window canvas) belongs to the project window of the active
       project, 0 when it belongs to another project's window, -1 when that cannot be told (a popup, a dead canvas, the active
       project has no window yet). Cubase names the window of its active project; only while no project is active the project
       windows on the screen decide (UI thread). For a window canvas it is the project window the window belongs to. With two
       projects open this tells which one's Lower Zone is "ours". */
    int           (*canvasInActiveProject)(CuCanvas c);

    /* --- Track Inspector sections (layout generation 3, from 1232; guard with CU_HOST_HAS_FN; sdk/docs/MODS.md) --- */
    /* Adds a collapsible section to the track Inspector, after Cubase's own; listed in its
       "Set up Sections". Any time, also while it is shown; registering the id again (mod
       reload) re-binds the open canvases. 0 = ok, -1 bad desc, -2 id taken by another mod,
       -3 unavailable on this Cubase build, -4 Cubase refused it, -5 a zone tab has the id
       (section and zone tab ids are one namespace; "inspectoraudio" is -1). */
    int     (*inspectorSectionRegister)(const struct CuHost* self, const CuInspectorSectionDesc* desc);
    void    (*inspectorSectionUnregister)(const struct CuHost* self, const char* id);
    /* New body height in DIPs. Applied later, when the user is not dragging, typing or in a menu /
       dialog and no mod code runs: each Inspector showing the section is built again, every section
       in it made anew (its canvases are replaced). Not from timers / every mouse move.
       0 = ok, -1 unknown id. */
    int     (*inspectorSectionSetHeight)(const struct CuHost* self, const char* id, float height);
    /* The track section canvas `c` shows. 0 = filled, -1 not a section canvas / not shown. */
    int     (*canvasInspectorTrack)(CuCanvas c, CuInspectorTrack* out);

    /* --- Every track (Cubays 0.7.0, from 1264; guard with CU_HOST_HAS_FN: NULL on 0.6.0; sdk/docs/MODS.md "Model") --- */
    /* Tracks the project window lists, in project order; returns the total count (may exceed cap).
       Hidden tracks and children of a collapsed folder are not listed (they still work if watched), nor are the lanes
       of a track (automation, takes, versions; since 1.3.0). */
    int     (*trackList)(CuTrack* out, int cap);
    /* 1 = filled, 0 = track gone (deleted), not a track, or neither listed nor watched (a mod keeps
       a track it shows by watching it). A watched track that is not listed reports its last name /
       colour and no CU_TRACK_LISTED. */
    int     (*trackInfo)(CuTrack t, CuTrackInfo* out);
    /* Counted per mod; while > 0 the core keeps the track's snapshot and listeners, so snapshot reads
       (trackName, insertCount, insertAt, insert*) and live operations (setInsert*, embedOpen, top-bar,
       Quick Control and param calls) work on it like on the active track. Returns the mod's count after
       the call, -1 when refused (not listed now, not watched by this mod, or listeners cannot be
       detached on this Cubase build). A track that is not in sight is taken too once "cubays.exp.arrange"
       runs (trackListAll there gives its handle), if it has a channel with inserts: a hidden MIDI, folder or
       marker track is refused. Dropped on mod unload and project change. UI thread. */
    int     (*trackWatch)(CuTrack t, int on);

    /* --- Track Quick Controls (Cubays 0.8.0, from 1288; guard each with CU_HOST_HAS_FN: NULL on 0.7.0 and where
       Cubase's track QC node is not reachable; sdk/docs/MODS.md "Track Quick Controls") --- */
    /* The track's 8 Quick Controls (the Inspector's), for the active track or a watched one, read from Cubase again on
       every call (nothing is cached). Writes up to `cap` slots into `out` and returns their number (CU_QC_SLOTS), or -1
       when the track is gone, neither active nor watched, or has no mixer channel (MIDI, folder). `flags` (optional)
       gets CU_TRACK_QC_FLAG_LEARNING while Cubase's learn is on for it. Cubase keeps no undo for assignments.
       UI thread, like every trackQc call. */
    int     (*trackQcRead)(CuTrack t, CuTrackQcSlot* out, int cap, int* flags);   /* out[0].structSize = sizeof(CuTrackQcSlot) */
    /* Assigns parameter `paramId` of insert `i`, an insert of track `t`, to `slot` (0..7). 0 = done, -1 = refused
       (another track's insert, a ParamID the plug-in does not have) or failed. */
    int     (*trackQcAssign)(CuTrack t, int slot, CuInsert i, uint32_t paramId);
    /* Empties `slot`, or every slot with CU_TRACK_QC_ALL, with NO confirmation (Cubase's own "Clear All" asks:
       the caller should too). 0 / -1. */
    int     (*trackQcClear)(CuTrack t, int slot);
    /* Changes the value of `slot`'s parameter as the Inspector's knob does (automation write, history): one gesture is
       CU_QC_EDIT_BEGIN, CU_QC_EDIT_PERFORM with `normalized` 0..1 as often as needed, CU_QC_EDIT_END. The core ends a
       gesture the mod left open when it unloads, the project changes or Cubays shuts down. 0 / -1 (empty slot, track
       not live, END without BEGIN). */
    int     (*trackQcEdit)(CuTrack t, int slot, int phase, double normalized);
    /* Cubase's own learn of the track's Quick Controls, as the Inspector's Learn button: on = 1 switches it on with
       `slot` selected (again with another slot: that slot); the next parameter the user touches (Cubase's window, a
       Cubays embed, MixConsole) is assigned to it, and learn stays on. on = 0 switches it off, whoever switched it on.
       Learn a mod switched on ends when the mod unloads or stops watching the track, the track is no longer the
       active or a watched one, or the project changes; Esc or the Inspector's button end it too (read
       CU_TRACK_QC_FLAG_LEARNING). on = 1 also ends a running modulation learn (modulatorLearn), whoever started it:
       one touch would feed both. 0 / -1. */
    int     (*trackQcLearn)(CuTrack t, int slot, int on);

    /* --- Per-project data (Cubays 0.9.0, from 1328; guard each with CU_HOST_HAS_FN: NULL on 0.8.0; sdk/docs/MODS.md
       "Per-project data") --- */
    /* A key of the calling mod for the active project, as JSON text, in `place` (CU_PROJECT_LOCAL / SHARED). The project is
       the one active in Cubase at the call (at a switch already the new one shortly before CU_EVENT_PROJECT_CHANGED); it
       keeps its data across close / reopen, a Cubase restart, a rename of its file and a move of its folder; Save As, Save
       New Version and Back up Project give the new file its own copy.
       UI thread only. Keys: 1..CU_PD_KEY_MAX bytes of [A-Za-z0-9._-].
       get: copies the value (UTF-8 JSON text, NUL-terminated) into `buf` when it fits (length < cap) and returns its length
       in bytes; when it does not fit, buf gets "" and the length is still returned: call again with cap > that. A negative
       CuProjectDataResult when there is no value (CU_PD_NOT_FOUND) or it cannot be read. */
    int     (*projectDataGet)(const struct CuHost* self, int place, const char* key, char* buf, int cap);
    /* Stores `json` (one valid JSON value of at most CU_PD_VALUE_MAX bytes, e.g. "{\"tabs\":[]}" or "3") under `key`,
       written to disk at once (atomically: the old file or the new, never half). 0 or a negative CuProjectDataResult. */
    int     (*projectDataSet)(const struct CuHost* self, int place, const char* key, const char* json);
    /* Removes `key`. 0, CU_PD_NOT_FOUND, or another negative CuProjectDataResult. */
    int     (*projectDataDelete)(const struct CuHost* self, int place, const char* key);

    /* --- Track modulators (Cubays 0.10.0, from 1352; guard each with CU_HOST_HAS_FN: NULL on 0.9.0 and where Cubase's
       modulator slots are not reachable; sdk/docs/MODS.md "Track modulators") --- */
    /* A track's modulators (the Lower Zone's Modulators tab) are plug-ins in slots, like its inserts: a modulator is a
       CuInsert, so insertName / insertActive / insertBypassed and their setters, insertEditController, param* and
       embedOpen work on it unchanged (the other insert calls are untried on modulators), and a change of a modulator
       slot (add, replace, remove, move) is CU_EVENT_INSERTS_CHANGED. For the active track or a watched one, like
       insertCount. */
    /* Modulator slots, empty ones included (snapshot read). 0 = the track has no modulators (no mixer channel, a track
       type without them, gone, neither active nor watched). */
    int      (*modulatorCount)(CuTrack t);
    /* The modulator in `slot` (0-based), NULL = empty slot (snapshot read). The same handle while the plug-in stays. */
    CuInsert (*modulatorAt)(CuTrack t, int slot);
    /* Cubase's own modulator selector for `slot` at the mouse position: adds (empty slot) or replaces. Returns as
       insertOpenSelector: 0 opened, 1 was open for this slot and is now closed, -1 bad track / slot, -2 failed.
       Call from a mouse handler. */
    int      (*modulatorOpenSelector)(CuTrack t, int slot);
    /* Removes modulator `m` (and its connections) as Cubase's own Remove does: history entry. 0 / -1. */
    int      (*modulatorRemove)(CuInsert m);
    /* Moves modulator `m` to modulator slot `toSlot` of its track, as dragging its card in Cubase does. 0 / -1. */
    int      (*modulatorMove)(CuInsert m, int toSlot);
    /* Bypass (on = 1) or un-bypass (0) every modulator of the track. 0 / -1. */
    int      (*modulatorsBypassAll)(CuTrack t, int on);
    /* Removes every modulator of the track, with NO confirmation (Cubase's own Remove All asks: the caller should
       too). 0 / -1. */
    int      (*modulatorsRemoveAll)(CuTrack t);
    /* Opens Cubase's own Modulators window pinned to track `t` (Cubase owns it; a second call brings it to front).
       A watched track only while it is listed (not hidden, not in a collapsed folder). 0 = opened, -1 = failed. */
    int      (*modulatorsOpenWindow)(CuTrack t);
    /* What `i` is (snapshot read): CU_INSERT_KIND_INSERT, CU_INSERT_KIND_MODULATOR, -1 = not a live handle. For a
       modulator, insertSlotIndex is its modulator slot. insertOpenSelector / insertAt / insertCount are inserts only. */
    int      (*insertKind)(CuInsert i);
    /* Cubase's modulation learn from modulator `m`, as the "+" on its card: on = 1 switches it on, and the next
       parameter the user touches (Cubase's window, a Cubays embed, MixConsole, paramTouch) that Cubase accepts is
       connected to m's output with Cubase's defaults. One learn at a time in Cubase: it replaces a running one (one
       already running from m becomes the caller's). It ends with the first connection made (a touch Cubase refuses
       keeps it on), with on = 0, when m is no longer live (removed, replaced, its track neither active nor watched),
       when the mod unloads or the project changes; Esc and Cubase's own "+" are Cubase's (no timeout). on = 1 also
       ends Cubase's track Quick Controls learn on the active and watched tracks (trackQcLearn), and
       trackQcLearn(on = 1) ends this one: one touch would feed both. on = -1 asks (a cheap read): 1 while Cubase's
       learn runs from m, whoever started it, else 0. No event: poll with on = -1. 0 / 1 / -1 (not a live modulator,
       no output, failed). */
    int      (*modulatorLearn)(CuInsert m, int on);
    /* A touch of parameter `id` of insert or modulator `i`: beginEdit + endEdit with nothing performed (the value
       stays), as the user touching it (with automation in Write it may write a point). Cubase's learns take it
       (modulation learn, track Quick Controls learn), and so do mods' Cubays-side learns, the calling mod's own
       included. -1 when `i` is not live, `id` is not one of its parameters, or a paramBeginEdit gesture is open on
       it. */
    int      (*paramTouch)(CuInsert i, uint32_t id);

    /* --- Modulation connections (from 1440; same guard; sdk/docs/MODS.md "Modulation connections") ---
       UI thread; any connection of the active or a watched track. A change by anyone is CU_EVENT_MODULATIONS_CHANGED
       (to mods that called one of these). Depth, polarity and on are connection settings, not parameters.
       Changes are MixConsole History entries (consecutive ones merge), as with Cubase's own connection controls;
       Edit > Undo and Edit History stay unchanged. A connection is named by modulator, output, target (or
       targetKey) and paramId / tag as modulationList filled them. */
    /* The connections of modulator `i` (all its outputs), or the connections into plug-in `i` (which of its
       parameters are modulated, and by what). Set out[0].structSize first. Fills up to `cap`, returns how many there
       are (out may be NULL with cap 0), -1 = not a live handle. */
    int      (*modulationList)(CuInsert i, CuModConnection* out, int cap);
    /* The outputs of modulator `m`: fills the VST3 ParamID of each (0xFFFFFFFF = not a VST3 parameter) up to `cap`
       and returns how many there are; -1 = not a live modulator. paramGet(m, id) is an output's value now (what
       Cubase's card meter shows). */
    int      (*modulatorOutputs)(CuInsert m, uint32_t* paramIds, int cap);
    /* Connects output `output` of modulator `m` to parameter `paramId` of plug-in `target`, as Cubase's learn does
       (Cubase's default depth and polarity; set them after with modulationSet). checkOnly = 1: only asks whether
       Cubase would. CU_MOD_OK or a CU_MOD_* refusal. */
    int      (*modulationConnect)(CuInsert m, int output, CuInsert target, uint32_t paramId, int checkOnly);
    /* Sets the CU_MOD_SET_* `fields` of connection `c` from c's depth (-1..1) / polarity / active, as the
       connection's controls in Cubase's Modulators window do. 0 / -1 (no such connection now, a value out of range,
       Cubase did not take it). */
    int      (*modulationSet)(const CuModConnection* c, uint32_t fields);
    /* Removes connection `c`. 0 / -1. */
    int      (*modulationRemove)(const CuModConnection* c);
    /* Moves connection `c` to parameter `paramId` of plug-in `target` (same track), keeping its depth, polarity and
       on. CU_MOD_OK or a CU_MOD_* refusal or CU_MOD_ERR (then `c` is unchanged). */
    int      (*modulationRetarget)(const CuModConnection* c, CuInsert target, uint32_t paramId);
    /* The value the user set for a modulated parameter, normalized (paramGet reads the modulated one): 1 = *out
       filled, 0 = the parameter is not modulated (*out untouched), -1 = not a live handle. */
    int      (*paramRootValue)(CuInsert i, uint32_t id, double* out);

    /* --- Track Quick Controls header (Cubays 0.11.0, at 1496; guard with CU_HOST_HAS_FN: NULL on 0.10.0 and where Cubase's
       track QC node is not reachable) --- */
    /* The values behind the Inspector's Quick Controls header buttons, for the active track or a watched one, read from
       Cubase again on every call. `name` is one of: "QCReadAll" / "QCWriteAll" (Read all / Write all: switch read / write
       automation on or off for the devices of the track's assigned Quick Controls; Write on also turns Read on, Write off
       leaves Read as it is), "QCActive" (the Quick Controls on / off button; one global value for every track),
       "resetToDefault" (Get Default QCs from Plug-in: write 1 only; refused unless "supportSetDefaultFactoryQC" reads 1;
       no confirmation, Cubase keeps no undo for it), "active" (at least one slot is assigned: the header's lamp; read
       only) and "supportSetDefaultFactoryQC" (1 on an instrument track, 0 on one without factory Quick Controls such as
       an audio track; read only). Read: set = 0, *value gets the value. Write: set = 1, *value is the value to set (0 / 1;
       resetToDefault 1), and gets the value read back. Any other name, a write to a read-only name, a read of
       resetToDefault, a value not allowed, a track that is gone, neither active nor watched, or has no mixer channel
       (MIDI, folder): -1. 0 / -1. Nothing here marks the project modified. UI thread, like every trackQc call. */
    int     (*trackQcHeader)(CuTrack t, const char* name, int32_t set, int32_t* value);

    /* --- Track Modulators panel (Cubays 0.14.0, at 1504; guard with CU_HOST_HAS_FN: NULL on 0.13.0 and where Cubase's
       panel cannot be hosted on this build; sdk/docs/MODS.md "Track Modulators panel") --- */
    /* Cubase's own Modulators panel of track t (the Lower Zone's Modulators tab, its horizontal card list: toolbar, cards
       with their plug-in GUIs, add, menus, rename, reorder, connections, learn; all of it Cubase's), pinned to t whatever
       is selected, as a child window of `canvas` at `rect`, cut to `clip` (canvas DIPs; an empty clip hides it). `id` is
       the mod's name for the panel (e.g. a row): one panel per id; an id given another track or canvas closes its old
       panel first, two ids may show the same track. Call again to move it (on every layout); the panel scrolls its own
       cards (wheel included). flags: 0 (others are refused). rect NULL: closes it. For the active track or a watched one
       the project window lists. 1 shown (opened or moved), 0 closed, -1 nothing shown: t gone, neither active nor
       watched, disabled, a track without modulators (MIDI, folder, ...), or it could not be made (a panel open under this
       id is closed). Cubase may close a panel itself: CU_EVENT_MOD_PANEL_CLOSED. Its height: Cubase's Lower Zone gives it
       350; the toolbar and one card whole take about 335. UI thread. */
    int     (*trackModPanel)(const struct CuHost* self, int id, CuTrack t, CuCanvas canvas, const CuRect* rect,
                             const CuRect* clip, int flags);

    /* --- Floating window Always on Top (Cubays 0.15.0, at 1512; guard with CU_HOST_HAS_FN) --- */
    /* Keeps a floating window above Cubase's windows (on = 1) or lets it go behind them (on = 0), matching Cubase's own
       plug-in windows' "Always on Top" option: when on, owned by its project window with no taskbar button and no
       WS_EX_TOPMOST (does not float over other apps); when off, an unowned window with a taskbar button that can sit
       behind the project window. Works before or after floatWindowShow. 0 = ok, -1 = invalid/dead handle, dead owner,
       off UI thread, or on = 0 on an owned (non-editor) window. CU_FLOATWIN_TASKBAR: 1 changes nothing, 0 is refused. */
    int     (*floatWindowSetAlwaysOnTop)(CuFloatWindow w, int on);

    /* --- Skin extension (Cubays 0.16.0, at 1520; guard each with CU_HOST_HAS_FN: NULL where the skin cannot be extended
       on this build; UI thread only) --- */
    /* > 0 handle; < 0: -1 bad arg, -2 template not in the skin, -3 anchor not found (WRAP_ROW: or no matching end tag),
       -4 merge failed (WRAP_ROW: or wrapped result not well-formed), -5 unavailable */
    int  (*skinTemplateExtend)(const struct CuHost* self, const CuSkinExtension* ext);
    void (*skinTemplateRemove)(const struct CuHost* self, int handle);
    /* name must start with "<modid>."; > 0 handle, < 0 error */
    int  (*skinViewRegister)(const struct CuHost* self, const char* name, CuSkinViewFactory fn, void* user);
    void (*skinViewUnregister)(const struct CuHost* self, int handle);
    void (*valueSetText)(CuController c, int tag, const char* utf8);
    /* Refreshes Cubase's Settings project colour-set page if it is open; no-op otherwise. */
    void (*colorSetPageRefresh)(const struct CuHost* self);

    /* --- Project Edit History (Cubays 0.16.0, at 1568; guard each with CU_HOST_HAS_FN: NULL where the Edit History
       symbols or vtables are not trusted; UI thread only) --- */

    /* Records an already-performed edit on the active project's Edit History
       (or appends it to the currently open undoGroup).
         nameUtf8 : Display title in Edit > History and Edit > Undo/Redo
                    (UTF-8, required non-empty outside a group; ignored inside
                    an open group where the outermost undoGroupEnd sets it).
         data/size: Mod payload owned by this entry:
                    - data != NULL, size > 0: core copies `size` bytes; core
                      frees its copy after calling `freeFn` (if non-NULL).
                      `freeFn` must NOT free `data`.
                    - data != NULL, size == 0: core stores the opaque pointer
                      verbatim; `freeFn` is REQUIRED (NULL -> CU_UNDO_BAD_ARG)
                      and owns freeing it.
                    - data == NULL, size == 0: stateless callback (`freeFn`
                      optional).
         undoFn   : Called on Ctrl+Z (non-NULL).
         redoFn   : Called on Ctrl+Shift+Z (non-NULL).
         freeFn   : Optional cleanup for flat/stateless entries; required for
                    opaque (data != NULL, size == 0) entries.
       Ownership contract:
         - On ANY non-OK return, core took nothing and NEVER calls `freeFn`.
         - On CU_UNDO_OK, the payload belongs to the entry; `freeFn` may
           already have run synchronously before undoPush returns (e.g. when
           Maximum Undo == 0). Never read or free the payload afterwards.
       Does NOT call redoFn when pushed (target state starts at 1 = done).
       Automatically marks the project modified when Maximum Undo > 0 (unless
       inside a group, which marks it at outermost undoGroupEnd); undoing back
       to the saved state clears modified. When Maximum Undo == 0, Cubase drops
       the step without marking the project modified (same as Cubase's own
       commands) and undoPush still returns CU_UNDO_OK (matching Cubase's
       addDoneAction).
       Returns CU_UNDO_OK (0) or negative CuUndoResult. */
    int  (*undoPush)(const struct CuHost* self, const char* nameUtf8,
                     const void* data, size_t size,
                     CuUndoFn undoFn, CuUndoFn redoFn, CuUndoFreeFn freeFn);

    /* Begins a grouped Edit History transaction on the active project.
       Every Cubase command committed AND every undoPush() called before the
       matching undoGroupEnd() is absorbed into ONE Edit History step:
       reverse order on Ctrl+Z, forward order on Ctrl+Shift+Z.
       Nestable; MUST be balanced synchronously within the same mod call on
       the UI thread (never split across a host-invoked callback boundary or
       left open across message-loop turns; while open,
       GUndoManager::isBlocked() is 1 and Ctrl+Z is disabled).
       Core enforces this invariant: any group left open when the mod call
       exits / faults, on the next UI turn after the opening frame unwinds,
       on mod disconnect/unload, or on project change is force-closed
       (committed under the mod's name) with an ERROR log. Returns CU_UNDO_OK
       or negative CuUndoResult. */
    int  (*undoGroupBegin)(const struct CuHost* self);

    /* Ends one open group level started by undoGroupBegin().
       Always closes the caller's level once an open level is found (even on
       error returns such as CU_UNDO_BAD_ARG).
       - Inner end (manager nesting depth > 1, whether from this mod or an
         enclosing Cubase group): drops `nameUtf8`, returns CU_UNDO_OK.
       - Empty outermost end (manager depth 1 -> 0, 0 targets): discards
         group, returns CU_UNDO_OK.
       - Non-empty outermost end (manager depth 1 -> 0, targets > 0): commits
         one History step titled `nameUtf8` (required non-empty UTF-8). If
         `nameUtf8` is NULL/empty, commits under a fallback title (mod name)
         so user edits and the modified flag are not lost, closes the level,
         and returns CU_UNDO_BAD_ARG. When Maximum Undo == 0, Cubase drops
         the step without marking the project modified (same as Cubase's own
         commands; `freeFn` runs synchronously) and undoGroupEnd returns
         CU_UNDO_OK. */
    int  (*undoGroupEnd)(const struct CuHost* self, const char* nameUtf8);

    /* Aborts an open group level started by undoGroupBegin() without pushing
       a History step. ALWAYS closes the caller's level once an open level is
       found (even when returning CU_UNDO_FAILED).
       Valid only when this mod's depth == 1 AND Cubase's manager depth == 1
       (truly outermost):
       - If nested (mod depth > 1 or manager depth > 1): closes only this
         caller's inner level without disturbing the enclosing outer group,
         and returns CU_UNDO_FAILED.
       - Outermost, rollback != 0: undoes already-recorded targets (Cubase
         commands and mod undoPush steps) in reverse order. On success,
         clears targets (invoking `freeFn` synchronously on absorbed mod
         entries), discards the group, and returns CU_UNDO_OK. If any target
         fails undo (Cubase rolls the partial pass back to done), commits the
         group under a fallback title (mod name) and returns CU_UNDO_FAILED
         so no partial model change is left without history.
       - Outermost, rollback == 0: permitted only when every target in the
         group belongs to the aborting mod's (modId, modGen) - the caller
         must have already reverted any of its own model changes (clears
         targets, invokes `freeFn`, discards group, returns CU_UNDO_OK). If
         any non-mod (Cubase) target OR any other mod's entry was absorbed,
         refuses silent discard (which would leave un-reverted changes
         without history and isModified false): commits under a fallback
         title and returns CU_UNDO_FAILED. */
    int  (*undoGroupAbort)(const struct CuHost* self, int rollback);

    /* Returns 1 while a mod's undoFn/redoFn is executing on the UI thread,
       while the active GUndoManager is in a batch undo/redo pass, OR while
       Cubase's own single-step undo/redo is on the call stack (detected
       hook-free via stack walk), else 0. Note: cannot detect after the fact
       that a ~30 Hz polled CU_EVENT_* was caused by a completed Ctrl+Z.
       UI thread only. */
    int  (*undoInProgress)(void);

    /* --- Text input (Cubays 1.0.0, at 1608; guard with CU_HOST_HAS_FN; UI thread only; sdk/docs/MODS.md "Text input") --- */
    /* A text field the mod draws on a docked canvas (a zone tab, a track Inspector section) takes typing away from
       Cubase's key commands while it shows its caret. on = 1 begins input for `c`, or moves its caret: caretDip is the
       caret's rect in canvas DIPs (the IME's composition window goes there, its candidate list below; NULL keeps the last
       one). on = 0 ends it (Enter, Esc, Tab, the mod's own click elsewhere). While input is on, keys and text still
       arrive through the canvas class's `key` callback, and no key goes on to Cubase whatever `key` returns (Ctrl+S and
       F-keys wait until input ends, as in Cubase's own text fields); Alt+letter never reaches `key` and opens no menu.
       The core ends input itself, and then calls the class's focus(c, 0), on a click outside the canvas, app
       deactivation, a modal dialog, the canvas hidden or detached (tab, zone or project switch), the mod's unload or
       reload, and core shutdown. Returns 1 while input is on for `c`, 0
       otherwise: ended, or not begun because it is not needed (window canvases and popups get every key already) or not
       possible now (the canvas hidden, Cubase's window not the active one, off the UI thread). */
    int  (*canvasTextInput)(CuCanvas c, int on, const CuRect* caretDip);

    /* --- Core services (Cubays 1.0.0, at 1616; guard with CU_HOST_HAS_FN: NULL before 1.0.0) --- */

    /* Returns the function table of the core service `name` ("cubays.<category>") for exactly ABI version `abiVersion`,
       or NULL: `self` is not a live table of this mod, not on the UI thread, Cubays is shutting down, the name or that
       version is unknown, or the service is not available on this Cubase build (symbols missing, untrusted map, a
       failed check; tried once per session). The table lives until Cubase exits and never changes once returned; it
       starts with the 16-byte service header (CU_SERVICE_HEADER_SIZE). Guard every function with CU_SVC_HAS_FN.
       Each service has its own header in cubays/ with a typed getter (e.g. cuGetInternalsApi in
       cubays/service_internals.h). UI thread only. */
    const void* (*service)(const struct CuHost* self, const char* name, uint32_t abiVersion);

    /* Generation 4's free slots (zeroed): a later field takes the next one (shrink the array by one) and adds its line
       to the layout check, so mods built for generation 4 still load on an older core and find that field NULL
       (CU_HOST_HAS_FN). Generation 5 only when it is used up. */
    void* reserved4[30];
} CuHost;

/* insertKind */
enum { CU_INSERT_KIND_INSERT = 0, CU_INSERT_KIND_MODULATOR = 1 };

/* CU_HOST_HAS checks that `field` lies within `host->structSize` (memory safety) and that the core's layout generation
   (apiVersion) is the one that introduced it. A slot inside structSize that the core does not fill is NULL (a reserved
   slot, or a function an older core lacks), so always use CU_HOST_HAS_FN(host, fn) for post-1.0 function pointers
   (checks both bounds and non-NULL). Post-1.0 CuHost additions must remain function pointers. */
#define CU_HOST_HAS(host, field) \
    ((host) != NULL && (host)->structSize >= offsetof(CuHost, field) + sizeof((host)->field) && \
     (host)->apiVersion >= CU_HOST_FIELD_GEN(field))
#define CU_HOST_HAS_FN(host, field) \
    (CU_HOST_HAS(host, field) && (host)->field != NULL)

/* Core service tables (host->service). Every table struct starts with the same 16-byte header:
     uint32_t abiVersion;   the ABI version served (== the one asked for)
     uint32_t structSize;   the table's size in the running core: functions past it are absent
     uint32_t flags;        service-defined, 0 unless its header says otherwise
     uint32_t reserved;     0
   then function pointers only, append-only within one abiVersion (never reordered, removed or retyped; a breaking
   change is a new abiVersion served beside the old one). A function the running core lacks lies past structSize, one
   not available on this Cubase build is NULL: guard every call with CU_SVC_HAS_FN(Type, table, field). */
#define CU_SERVICE_HEADER_SIZE 16
#define CU_SVC_HAS(Type, tbl, field) \
    ((tbl) != NULL && (tbl)->structSize >= offsetof(Type, field) + sizeof(((const Type*)0)->field))
#define CU_SVC_HAS_FN(Type, tbl, field) \
    (CU_SVC_HAS(Type, tbl, field) && (tbl)->field != NULL)

/* Compile-time layout pins for service headers (64-bit; nothing elsewhere). */
#if (defined(_WIN64) || defined(__x86_64__)) && defined(__cplusplus)
#  define CU_SERVICE_LAYOUT_CHECK(cond, msg) static_assert(cond, msg)
#elif (defined(_WIN64) || defined(__x86_64__)) && defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#  define CU_SERVICE_LAYOUT_CHECK(cond, msg) _Static_assert(cond, msg)
#else
#  define CU_SERVICE_LAYOUT_CHECK(cond, msg)
#endif

/* CuHost layout guard (64-bit). A field never moves: built mods read it by offset. A new field goes after the last
   one below and adds its own line here, so two branches that both add a field in the same place fail to build when
   merged instead of swapping slots silently. Generation 3 starts at CU_HOST_GEN2_SIZE and ends at 1520 (all slots
   used); generation 4 starts at CU_HOST_GEN3_SIZE (a bigger struct, CU_HOST_COMMON_SIZE_GEN / CUBAYS_API_VERSION) and
   ends with reserved4: a new field takes the next reserved4 slot (shrink the array by one) and adds its line;
   generation 5 only when reserved4 is used up. */
#if defined(_WIN64) || defined(__x86_64__)
#  if defined(__cplusplus)
#    define CU_LAYOUT_CHECK(cond, msg) static_assert(cond, msg)
#  elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#    define CU_LAYOUT_CHECK(cond, msg) _Static_assert(cond, msg)
#  endif
#  ifdef CU_LAYOUT_CHECK
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcFocusLockedName) == 840, "CuHost: insertQcFocusLockedName moved");
CU_LAYOUT_CHECK(offsetof(CuHost, canvasSetTooltip) == 848, "CuHost: canvasSetTooltip moved");
CU_LAYOUT_CHECK(offsetof(CuHost, cubaseTranslate) == 856, "CuHost: cubaseTranslate moved");
CU_LAYOUT_CHECK(offsetof(CuHost, patchCode) == 864, "CuHost: patchCode moved");
CU_LAYOUT_CHECK(offsetof(CuHost, repatchCodeBatch) == 960, "CuHost: repatchCodeBatch moved");
CU_LAYOUT_CHECK(offsetof(CuHost, commandSetHandler) == 968, "CuHost: commandSetHandler moved");
CU_LAYOUT_CHECK(offsetof(CuHost, zoneTabRegisterIn) == 976, "CuHost: zoneTabRegisterIn moved");
CU_LAYOUT_CHECK(offsetof(CuHost, zoneTabUnregisterIn) == 984, "CuHost: zoneTabUnregisterIn moved");
CU_LAYOUT_CHECK(offsetof(CuHost, canvasZone) == 992, "CuHost: canvasZone moved");
CU_LAYOUT_CHECK(offsetof(CuHost, childViewCreate) == 1000, "CuHost: childViewCreate moved");
CU_LAYOUT_CHECK(offsetof(CuHost, childViewDestroy) == 1008, "CuHost: childViewDestroy moved");
CU_LAYOUT_CHECK(offsetof(CuHost, childViewSetBounds) == 1016, "CuHost: childViewSetBounds moved");
CU_LAYOUT_CHECK(offsetof(CuHost, childViewSetVisible) == 1024, "CuHost: childViewSetVisible moved");
CU_LAYOUT_CHECK(offsetof(CuHost, childViewFocus) == 1032, "CuHost: childViewFocus moved");
CU_LAYOUT_CHECK(offsetof(CuHost, childViewAttachCanvas) == 1040, "CuHost: childViewAttachCanvas moved");
CU_LAYOUT_CHECK(offsetof(CuHost, childViewAttachFloat) == 1048, "CuHost: childViewAttachFloat moved");
CU_LAYOUT_CHECK(offsetof(CuHost, floatWindowCreate) == 1056, "CuHost: floatWindowCreate moved");
CU_LAYOUT_CHECK(offsetof(CuHost, floatWindowDestroy) == 1064, "CuHost: floatWindowDestroy moved");
CU_LAYOUT_CHECK(offsetof(CuHost, floatWindowShow) == 1072, "CuHost: floatWindowShow moved");
CU_LAYOUT_CHECK(offsetof(CuHost, floatWindowSetTitle) == 1080, "CuHost: floatWindowSetTitle moved");
CU_LAYOUT_CHECK(offsetof(CuHost, floatWindowHwnd) == 1088, "CuHost: floatWindowHwnd moved");
CU_LAYOUT_CHECK(offsetof(CuHost, projectDir) == 1096, "CuHost: projectDir moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcRead) == 1104, "CuHost: insertQcRead moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcAssign) == 1112, "CuHost: insertQcAssign moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcClear) == 1120, "CuHost: insertQcClear moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcGetDefaults) == 1128, "CuHost: insertQcGetDefaults moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcRemoveAll) == 1136, "CuHost: insertQcRemoveAll moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcLearn) == 1144, "CuHost: insertQcLearn moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertQcLearnPoll) == 1152, "CuHost: insertQcLearnPoll moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertModDrawerSet) == 1160, "CuHost: insertModDrawerSet moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertModDrawerClose) == 1168, "CuHost: insertModDrawerClose moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertModDrawerOpen) == 1176, "CuHost: insertModDrawerOpen moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertEmbedded) == 1184, "CuHost: insertEmbedded moved");
CU_LAYOUT_CHECK(offsetof(CuHost, zoneHeightRequestFlex) == 1192, "CuHost: zoneHeightRequestFlex moved");
CU_LAYOUT_CHECK(offsetof(CuHost, zoneHeightUpdateFlex) == 1200, "CuHost: zoneHeightUpdateFlex moved");
CU_LAYOUT_CHECK(offsetof(CuHost, floatWindowCanvas) == 1208, "CuHost: floatWindowCanvas moved");
CU_LAYOUT_CHECK(offsetof(CuHost, canvasFloatWindow) == 1216, "CuHost: canvasFloatWindow moved");
CU_LAYOUT_CHECK(offsetof(CuHost, canvasInActiveProject) == 1224, "CuHost: canvasInActiveProject moved");
CU_LAYOUT_CHECK(offsetof(CuHost, inspectorSectionRegister) == CU_HOST_GEN2_SIZE, "CuHost: generation 3 does not start at 1232");
CU_LAYOUT_CHECK(offsetof(CuHost, inspectorSectionRegister) == 1232, "CuHost: inspectorSectionRegister moved");
CU_LAYOUT_CHECK(offsetof(CuHost, inspectorSectionUnregister) == 1240, "CuHost: inspectorSectionUnregister moved");
CU_LAYOUT_CHECK(offsetof(CuHost, inspectorSectionSetHeight) == 1248, "CuHost: inspectorSectionSetHeight moved");
CU_LAYOUT_CHECK(offsetof(CuHost, canvasInspectorTrack) == 1256, "CuHost: canvasInspectorTrack moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackList) == 1264, "CuHost: trackList moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackInfo) == 1272, "CuHost: trackInfo moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackWatch) == 1280, "CuHost: trackWatch moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackQcRead) == 1288, "CuHost: trackQcRead moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackQcAssign) == 1296, "CuHost: trackQcAssign moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackQcClear) == 1304, "CuHost: trackQcClear moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackQcEdit) == 1312, "CuHost: trackQcEdit moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackQcLearn) == 1320, "CuHost: trackQcLearn moved");
CU_LAYOUT_CHECK(offsetof(CuHost, projectDataGet) == 1328, "CuHost: projectDataGet moved");
CU_LAYOUT_CHECK(offsetof(CuHost, projectDataSet) == 1336, "CuHost: projectDataSet moved");
CU_LAYOUT_CHECK(offsetof(CuHost, projectDataDelete) == 1344, "CuHost: projectDataDelete moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorCount) == 1352, "CuHost: modulatorCount moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorAt) == 1360, "CuHost: modulatorAt moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorOpenSelector) == 1368, "CuHost: modulatorOpenSelector moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorRemove) == 1376, "CuHost: modulatorRemove moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorMove) == 1384, "CuHost: modulatorMove moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorsBypassAll) == 1392, "CuHost: modulatorsBypassAll moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorsRemoveAll) == 1400, "CuHost: modulatorsRemoveAll moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorsOpenWindow) == 1408, "CuHost: modulatorsOpenWindow moved");
CU_LAYOUT_CHECK(offsetof(CuHost, insertKind) == 1416, "CuHost: insertKind moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorLearn) == 1424, "CuHost: modulatorLearn moved");
CU_LAYOUT_CHECK(offsetof(CuHost, paramTouch) == 1432, "CuHost: paramTouch moved");
CU_LAYOUT_CHECK(sizeof(CuModConnection) == 64 && offsetof(CuModConnection, targetKey) == 24 &&
                offsetof(CuModConnection, depth) == 40, "CuModConnection layout");
CU_LAYOUT_CHECK(offsetof(CuHost, modulationList) == 1440, "CuHost: modulationList moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulatorOutputs) == 1448, "CuHost: modulatorOutputs moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulationConnect) == 1456, "CuHost: modulationConnect moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulationSet) == 1464, "CuHost: modulationSet moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulationRemove) == 1472, "CuHost: modulationRemove moved");
CU_LAYOUT_CHECK(offsetof(CuHost, modulationRetarget) == 1480, "CuHost: modulationRetarget moved");
CU_LAYOUT_CHECK(offsetof(CuHost, paramRootValue) == 1488, "CuHost: paramRootValue moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackQcHeader) == 1496, "CuHost: trackQcHeader moved");
CU_LAYOUT_CHECK(offsetof(CuHost, trackModPanel) == 1504, "CuHost: trackModPanel moved");
CU_LAYOUT_CHECK(offsetof(CuHost, floatWindowSetAlwaysOnTop) == 1512, "CuHost: floatWindowSetAlwaysOnTop moved");
CU_LAYOUT_CHECK(offsetof(CuHost, skinTemplateExtend) == CU_HOST_GEN3_SIZE, "CuHost: generation 4 does not start at 1520");
CU_LAYOUT_CHECK(offsetof(CuHost, skinTemplateExtend) == 1520, "CuHost: skinTemplateExtend moved");
CU_LAYOUT_CHECK(offsetof(CuHost, skinTemplateRemove) == 1528, "CuHost: skinTemplateRemove moved");
CU_LAYOUT_CHECK(offsetof(CuHost, skinViewRegister) == 1536, "CuHost: skinViewRegister moved");
CU_LAYOUT_CHECK(offsetof(CuHost, skinViewUnregister) == 1544, "CuHost: skinViewUnregister moved");
CU_LAYOUT_CHECK(offsetof(CuHost, valueSetText) == 1552, "CuHost: valueSetText moved");
CU_LAYOUT_CHECK(offsetof(CuHost, colorSetPageRefresh) == 1560, "CuHost: colorSetPageRefresh moved");
CU_LAYOUT_CHECK(offsetof(CuHost, undoPush) == 1568, "CuHost: undoPush moved");
CU_LAYOUT_CHECK(offsetof(CuHost, undoGroupBegin) == 1576, "CuHost: undoGroupBegin moved");
CU_LAYOUT_CHECK(offsetof(CuHost, undoGroupEnd) == 1584, "CuHost: undoGroupEnd moved");
CU_LAYOUT_CHECK(offsetof(CuHost, undoGroupAbort) == 1592, "CuHost: undoGroupAbort moved");
CU_LAYOUT_CHECK(offsetof(CuHost, undoInProgress) == 1600, "CuHost: undoInProgress moved");
CU_LAYOUT_CHECK(offsetof(CuHost, canvasTextInput) == 1608, "CuHost: canvasTextInput moved");
CU_LAYOUT_CHECK(offsetof(CuHost, service) == 1616, "CuHost: service moved");
CU_LAYOUT_CHECK(offsetof(CuHost, reserved4) == 1624, "CuHost: a field was added without a layout line here");
CU_LAYOUT_CHECK(sizeof(CuHost) == 1864, "CuHost: size changed (take new slots from reserved4; generation 5 only when it is used up)");
#    undef CU_LAYOUT_CHECK
#  endif
#endif

/* Native mod entry points. CubaysModMain returns 0 on success. */
typedef int  (*CuModMainFn)(const CuHost* host);
typedef void (*CuModExitFn)(void);

#define CU_MOD_MAIN_NAME "CubaysModMain"
#define CU_MOD_EXIT_NAME "CubaysModExit"
#define CU_MOD_API_NAME  "CubaysModApi"

/* Every C++ mod DLL built with this header exports CubaysModApi: the CUBAYS_API_VERSION it was built against. The core
   reads it before CubaysModMain: a mod without it (built before the merged layout) gets a host table that ends at
   CU_HOST_COMMON_SIZE; a mod with a number above the core's is refused. No code in the mod is needed.
   CU_NO_MOD_API_EXPORT / CU_MOD_API_VALUE exist for the loader's own tests. */
#ifndef CU_MOD_API_VALUE
#  define CU_MOD_API_VALUE CUBAYS_API_VERSION
#endif
#if defined(__cplusplus) && defined(_MSC_VER) && !defined(CU_NO_MOD_API_EXPORT)
__declspec(dllexport) __declspec(selectany) uint32_t CubaysModApi = CU_MOD_API_VALUE;
#endif

#ifdef __cplusplus
}
#endif
