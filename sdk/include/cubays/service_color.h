/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Core service "cubays.exp.color" v1 (experimental, Cubays 1.2.0): active-project colour palette read/append/replace/
 * delete, track colour read/set on CuTrack handles, non-undoable live track preview, and Cubase's native HSV picker.
 * Every function is UI thread only and requires a verified symbol map; host->service returns NULL otherwise.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_COLOR_NAME    "cubays.exp.color"
#define CU_COLOR_API_VERSION 1

typedef enum CuColorResult {
    CU_COLOR_OK              =  0,
    CU_COLOR_NO_PROJECT      = -1,
    CU_COLOR_BAD_ARG         = -2,
    CU_COLOR_THREAD          = -3,
    CU_COLOR_UNAVAILABLE     = -4,
    CU_COLOR_STALE           = -5,  /* track / preview / picker / popup handle no longer live */
    CU_COLOR_OUT_OF_RANGE    = -6,  /* slot < 0 or >= count */
    CU_COLOR_SETTINGS_LOCKED = -7,  /* Settings colour-set page unreachable (fail closed) */
    CU_COLOR_FAILED          = -8,
} CuColorResult;

typedef enum CuColorMode {
    CU_COLOR_MODE_DEFAULT = 0,
    CU_COLOR_MODE_SLOT    = 1,
    CU_COLOR_MODE_DIRECT  = 2,      /* read-only in trackColorGet; refused in tracksColorSet v1 */
} CuColorMode;

/* Bitmask for paletteFind (ARGB, name, or both; ARGB checked first when both set). */
enum {
    CU_COLOR_FIND_ARGB = 1u,
    CU_COLOR_FIND_NAME = 2u,
};

typedef struct CuColorPaletteInfo {
    uint32_t structSize;            /* caller sets sizeof(CuColorPaletteInfo) */
    int32_t  projectOpen;           /* 1 if active project has a readable colour set */
    int32_t  count;                 /* total slots in active project colour set */
    int32_t  presetCount;           /* Cubase default preset boundary (128); informational */
    int32_t  settingsReachable;     /* 1 if Settings colour-set page can be refreshed */
} CuColorPaletteInfo;

typedef struct CuColorSlot {
    uint32_t structSize;            /* caller sets sizeof(CuColorSlot) */
    uint32_t argb;                  /* 0xFFRRGGBB */
    char     name[384];             /* UTF-8, NUL-terminated (holds 127 3-byte CJK chars + NUL); a longer name is cut between characters */
} CuColorSlot;

typedef struct CuColorTrackInfo {
    uint32_t structSize;            /* caller sets sizeof(CuColorTrackInfo) */
    int32_t  mode;                  /* CuColorMode */
    int32_t  slot;                  /* >= 0 when mode == SLOT, else -1 */
    uint32_t directArgb;            /* valid when mode == DIRECT */
    uint32_t resolvedArgb;          /* effective drawn ARGB (Colr -> Farb -> controller default) */
    uint32_t defaultArgb;           /* track default ARGB when cleared */
} CuColorTrackInfo;

typedef struct CuColorSpec {        /* fixed 12-byte layout */
    int32_t  mode;                  /* CU_COLOR_MODE_DEFAULT or CU_COLOR_MODE_SLOT */
    int32_t  slot;                  /* 0 <= slot < paletteCount when mode == SLOT */
    uint32_t argb;                  /* reserved (0) in v1 */
} CuColorSpec;

typedef struct CuColorPickerState { /* fixed 16-byte layout */
    uint32_t argb;                  /* tag 8 "now" (0xFFRRGGBB) */
    int32_t  h;                     /* 0..359 */
    int32_t  s;                     /* 0..100 */
    int32_t  v;                     /* 0..100 */
} CuColorPickerState;

typedef struct CuColorPicker_* CuColorPicker;
typedef uint64_t               CuColorPreview; /* 0 = invalid */

typedef struct CuColorApi {
    uint32_t abiVersion;   /* CU_COLOR_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuColorApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* --- Active-project palette (6) --- */
    int (*paletteInfo)(CuColorPaletteInfo* out);
    int (*paletteGet)(int32_t index, CuColorSlot* out);
    /* Searches per matchFlags (CU_COLOR_FIND_ARGB and/or CU_COLOR_FIND_NAME; 0 or unknown bits -> CU_COLOR_BAD_ARG;
       CU_COLOR_FIND_NAME with nameUtf8 == NULL -> CU_COLOR_BAD_ARG, empty "" -> CU_COLOR_OK with *outIndex = -1).
       Returns CU_COLOR_OK with *outIndex = slot (or -1 if absent), or negative CuColorResult on error. */
    int (*paletteFind)(uint32_t argb, const char* nameUtf8, uint32_t matchFlags, int32_t* outIndex);
    /* Appends at end (not undoable, matches Cubase '+'), refreshes Settings page, refuses if !settingsReachable.
       nameUtf8 required (non-NULL; "" allowed). *outIndex receives new count - 1 (safe on duplicates). */
    int (*paletteAppend)(const CuHost* self, const char* nameUtf8, uint32_t argb, int32_t* outIndex);
    /* Replaces slot 0 <= index < count in place; pushes one History step. nameUtf8 required (non-NULL). */
    int (*paletteReplace)(const CuHost* self, int32_t index, uint32_t argb, const char* nameUtf8,
                          const char* undoTitleUtf8);
    /* Deletes slot 0 <= index < count, remaps project tracks/events + removes slot in one outermost History group.
       Refuses with CU_COLOR_SETTINGS_LOCKED if !settingsReachable, and CU_COLOR_FAILED if an undo group is open. */
    int (*paletteDelete)(const CuHost* self, int32_t index, const char* undoTitleUtf8);

    /* --- Track colours using existing CuTrack handles (2) --- */
    int (*trackColorGet)(CuTrack track, CuColorTrackInfo* out);
    /* Applies DEFAULT or SLOT (bounds-checked 0 <= slot < count) to live tracks in one History step.
       CU_COLOR_MODE_DIRECT returns CU_COLOR_UNAVAILABLE in v1. */
    int (*tracksColorSet)(const CuHost* self, const CuTrack* tracks, int count,
                          const CuColorSpec* spec, const char* undoTitleUtf8);

    /* --- Non-undoable live preview on CuTrack handles (4; standalone tokens only) --- */
    CuColorPreview (*trackPreviewBegin)(const CuHost* self, const CuTrack* tracks, int count, uint32_t argb);
    int (*previewSet)(CuColorPreview token, uint32_t argb, int runListNotifies);
    int (*previewFlush)(CuColorPreview token);
    int (*previewEnd)(CuColorPreview token);

    /* --- Native Cubase HSV picker (6) --- */
    CuColorPicker (*pickerCreate)(const CuHost* self, uint32_t startArgb);
    /* Instantiates templateName against the picker's ViewController. On NULL failure, picker stays valid (inert)
       until pickerRelease(picker) is called. */
    CuView (*pickerCreateView)(CuColorPicker picker, const char* templateName);
    /* Maps site->controller inside a child skinViewRegister factory back to this mod's CuColorPicker, or NULL. */
    CuColorPicker (*pickerFromSite)(const CuHost* self, void* siteController);
    int (*pickerRead)(CuColorPicker picker, CuColorPickerState* out);
    /* Writes exact ARGB (HSV + RGB + optional "was" + "now", one changed(1)); the core keeps the picker's window out of the write. */
    int (*pickerWrite)(CuColorPicker picker, uint32_t argb, int resetWas, CuColorPickerState* outActual);
    void (*pickerRelease)(CuColorPicker picker);
} CuColorApi;

static inline const CuColorApi* cuGetColorApi(const CuHost* host)
{
    const CuColorApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuColorApi*)host->service(host, CU_SVC_COLOR_NAME, CU_COLOR_API_VERSION);
    if (!api || api->abiVersion != CU_COLOR_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorPaletteInfo) == 20, "CuColorPaletteInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorSlot) == 392, "CuColorSlot: size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorTrackInfo) == 24, "CuColorTrackInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorSpec) == 12, "CuColorSpec: size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorPickerState) == 16, "CuColorPickerState: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, abiVersion) == 0, "CuColorApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, structSize) == 4, "CuColorApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, flags) == 8, "CuColorApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, reserved) == 12, "CuColorApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, paletteInfo) == CU_SERVICE_HEADER_SIZE, "CuColorApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, paletteGet) == 24, "CuColorApi: paletteGet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, paletteFind) == 32, "CuColorApi: paletteFind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, paletteAppend) == 40, "CuColorApi: paletteAppend moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, paletteReplace) == 48, "CuColorApi: paletteReplace moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, paletteDelete) == 56, "CuColorApi: paletteDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, trackColorGet) == 64, "CuColorApi: trackColorGet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, tracksColorSet) == 72, "CuColorApi: tracksColorSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, trackPreviewBegin) == 80, "CuColorApi: trackPreviewBegin moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, previewSet) == 88, "CuColorApi: previewSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, previewFlush) == 96, "CuColorApi: previewFlush moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, previewEnd) == 104, "CuColorApi: previewEnd moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, pickerCreate) == 112, "CuColorApi: pickerCreate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, pickerCreateView) == 120, "CuColorApi: pickerCreateView moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, pickerFromSite) == 128, "CuColorApi: pickerFromSite moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, pickerRead) == 136, "CuColorApi: pickerRead moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, pickerWrite) == 144, "CuColorApi: pickerWrite moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorApi, pickerRelease) == 152, "CuColorApi: pickerRelease moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorApi) == 160, "CuColorApi: size changed");

#ifdef __cplusplus
}
#endif
