/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Core service "cubays.exp.color_popup" v1 (experimental, Cubays 1.2.0): Cubase ColorSelectorPopupPanel integration
 * (entries 1-4: Colorize/toolbar, track colour, event colour, Add Track), popup-scoped palette ops, watchers,
 * swatch/Default hit-testing, and popup-scoped live preview. UI thread only; requires a verified symbol map.
 */
#pragma once
#include <cubays/service_color.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_COLOR_POPUP_NAME    "cubays.exp.color_popup"
#define CU_COLOR_POPUP_API_VERSION 1

typedef enum CuColorPopupKind {
    CU_COLOR_POPUP_NONE   = 0,  /* declined (e.g. PLEColorMenuController) */
    CU_COLOR_POPUP_APPLY  = 1,  /* Project > Colorize / toolbar */
    CU_COLOR_POPUP_TRACK  = 2,  /* Track colour */
    CU_COLOR_POPUP_EVENT  = 3,  /* Event colour */
    CU_COLOR_POPUP_SELECT = 4,  /* Add Track dialog */
} CuColorPopupKind;

typedef enum CuColorPopupEvent {
    CU_COLOR_POPUP_EV_INDEX_CHANGED = 1, /* value = observed slot index, active = 0 */
    CU_COLOR_POPUP_EV_USE_DEFAULT   = 2, /* value = ivGetInt, active = ivIsActive (0/1) */
    CU_COLOR_POPUP_EV_DESTROYED     = 3, /* value = 0 colorIndex, 1 useDefault, 2 ctrl (Entries 2/3): the object is gone, or
                                            (colorIndex / useDefault only) Cubase announced it is about to be destroyed;
                                            the core has detached its watcher in both cases and sends nothing more for it */
} CuColorPopupEvent;

typedef enum CuColorPopupHitKind {
    CU_COLOR_HIT_NONE        = 0,
    CU_COLOR_HIT_SWATCH      = 1, /* slot >= 0 */
    CU_COLOR_HIT_USE_DEFAULT = 2,
} CuColorPopupHitKind;

typedef enum CuColorPopupTargetRole {
    CU_POPUP_TARGET_FIRST_EVENT       = 1, /* Entry 1: first selected event of focused MTimeView */
    CU_POPUP_TARGET_FIRST_EVENT_TRACK = 2, /* Entry 1: parent track of first selected event */
    CU_POPUP_TARGET_FIRST_TRACK       = 3, /* Entry 1: first selected track of popup's MRoot */
    CU_POPUP_TARGET_CTRL_EVENT        = 4, /* Entry 3: the event the popup's controller edits */
    CU_POPUP_TARGET_CTRL_EVENT_TRACK  = 5, /* Entry 3: parent track of controller's event */
} CuColorPopupTargetRole;

/* Flags for previewCheck (choose one or combine so callers keep exact lazy check order). */
enum {
    CU_COLOR_PREVIEW_CHECK_ACTIVE_PROJECT = 1u, /* preview root == active project root */
    CU_COLOR_PREVIEW_CHECK_POPUP_ROOT     = 2u, /* popup root exists and == preview root */
    CU_COLOR_PREVIEW_CHECK_SELECTION      = 4u, /* Entry 1 selection unchanged */
};

/* Bits of CuColorPopupInfo::watched. */
enum {
    CU_COLOR_POPUP_WATCH_INDEX   = 1, /* colorIndex is followed: INDEX_CHANGED, DESTROYED (value 0) */
    CU_COLOR_POPUP_WATCH_DEFAULT = 2, /* useDefault is followed: USE_DEFAULT, DESTROYED (value 1) */
};

typedef struct CuColorPopupInfo {
    uint32_t structSize;            /* caller sets sizeof(CuColorPopupInfo); a smaller one from an older header (36, no
                                       `watched`) gets the fields it has, below 36 nothing is written */
    int32_t  kind;                  /* CuColorPopupKind */
    int32_t  slotNow;               /* current colorIndex (or Entry 1 tag 1), INT32_MIN if unreadable */
    int32_t  hasPalette;            /* 1 if popup exposes a UColorSet */
    int32_t  paletteCount;          /* popup palette slot count, -1 if unreadable */
    int32_t  paletteMatchesActive;  /* 1 iff popup palette == active project palette (or popup palette null) */
    int32_t  hasControllerResolved; /* TRACK/EVENT only (MEventColorControllerBase::getResolvedColor); 0 for APPLY/SELECT */
    uint32_t controllerResolvedArgb;
    int32_t  useDefaultActive;      /* initial IValue::isActive on useDefault (0/1) */
    int32_t  watched;               /* CU_COLOR_POPUP_WATCH_* bits: the values the core follows for `watch` now (0 before
                                       `watch`, after `unwatch`, or for a value that could not be followed or is gone) */
} CuColorPopupInfo;

typedef struct CuColorPopupTargetColor {
    uint32_t structSize;            /* caller sets sizeof(CuColorPopupTargetColor) */
    int32_t  exists;                /* 1 if target role resolved to a live object */
    int32_t  hasDirect;             /* 1 if 'Colr' present */
    uint32_t directArgb;
    int32_t  hasSlot;               /* 1 if 'Farb' present */
    int32_t  slot;
    int32_t  hasControllerColor;    /* 1 if the colour resolved by the track's controller is readable */
    uint32_t controllerColorArgb;
    int32_t  hasDefaultColor;       /* 1 if the track's default colour is readable */
    uint32_t defaultColorArgb;
} CuColorPopupTargetColor;

typedef struct CuColorPopupHit {    /* fixed 8-byte layout */
    int32_t kind;                   /* CuColorPopupHitKind */
    int32_t slot;                   /* >= 0 when SWATCH, else -1 */
} CuColorPopupHit;

typedef struct CuColorPopupPreviewEndInfo {
    uint32_t structSize;            /* caller sets sizeof(CuColorPopupPreviewEndInfo) */
    int32_t  restored;              /* 1 if restored on live open root, 0 if dropped (project closed) */
    int32_t  hasSavedSlot;          /* 1 on Entry 2/3 when saved colorIndex was restored silently */
    int32_t  savedSlot;             /* value to arm mod's RestoreEchoGuard */
} CuColorPopupPreviewEndInfo;

typedef struct CuColorPopup_* CuColorPopup;
typedef void (*CuColorPopupEventFn)(void* user, CuColorPopup popup, int32_t ev, int32_t value, int32_t active);

typedef struct CuColorPopupApi {
    uint32_t abiVersion;   /* CU_COLOR_POPUP_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuColorPopupApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    CuColorPopup (*attach)(const CuHost* self, void* siteController, CuColorPopupInfo* outInfo);
    void (*detach)(CuColorPopup popup);
    int (*info)(CuColorPopup popup, CuColorPopupInfo* outInfo);

    /* Plain-data reads feeding decision units (zero raw Cubase pointers). */
    int (*readTargetColor)(CuColorPopup popup, int32_t role, CuColorPopupTargetColor* out);
    int (*selectColorAt)(CuColorPopup popup, int32_t index, uint32_t* outArgb); /* Entry 4 IColorSet::getColor */
    int (*paletteGet)(CuColorPopup popup, int32_t index, CuColorSlot* out);
    int (*paletteFind)(CuColorPopup popup, uint32_t argb, const char* nameUtf8, uint32_t matchFlags, int32_t* outIndex);
    int (*paletteAppend)(const CuHost* self, CuColorPopup popup, const char* nameUtf8, uint32_t argb, int32_t* outIndex);

    /* Applies slot via this popup's Cubase path (ApplyIndex, or raise-max + setIntNotify). */
    int (*applySlot)(CuColorPopup popup, int32_t slot, int wasAppended);
    /* Refuses if !settingsReachable (CU_COLOR_SETTINGS_LOCKED), !paletteMatchesActive (CU_COLOR_BAD_ARG), out of range,
       or an undo group is already open (CU_COLOR_FAILED). Runs remap + removeAt + Settings refresh + undo push +
       Entry 4 colorIndex = -1 reset inside one outermost History group. */
    int (*deleteSlot)(const CuHost* self, CuColorPopup popup, int32_t index, const char* undoTitleUtf8);
    /* Raises Entry 1's cached tag-1 max to paletteCount - 1 on open; returns 1 if raised (+ *outPriorIndex). */
    int (*raiseMaxOnOpen)(CuColorPopup popup, int32_t* outPriorIndex);

    /* Registers `fn` (a second call replaces it) and starts core-owned IDependent watchers on colorIndex and useDefault
       (auto-detached on detach / modDisconnect). CU_COLOR_OK once `fn` is registered, also when a value could not be
       followed: CuColorPopupInfo::watched tells which values are. */
    int (*watch)(CuColorPopup popup, CuColorPopupEventFn fn, void* user);
    void (*unwatch)(CuColorPopup popup);
    /* Hit-tests swatches (Command/ValueIndexColorCell) & useDefault in popup client px (skipping skipView). */
    int (*hitTest)(CuColorPopup popup, CuView anyView, CuView skipView, int32_t clientX, int32_t clientY,
                   CuColorPopupHit* outHit);

    /* Popup-scoped live preview (popup tokens only; rejects standalone track tokens with CU_COLOR_BAD_ARG). */
    int (*previewPreflight)(CuColorPopup popup, int32_t* outHasRoot, int32_t* outRootIsActive, int32_t* outRootIsOpen);
    CuColorPreview (*previewBegin)(const CuHost* self, CuColorPopup popup, uint32_t argb, int* outTargetCount);
    int (*previewSet)(CuColorPreview token, uint32_t argb, int runListNotifies);
    int (*previewFlush)(CuColorPreview token);
    int (*previewEnd)(CuColorPopup popup, CuColorPreview token, CuColorPopupPreviewEndInfo* outInfo);
    /* Step-wise check per checkFlags (0 or unknown bits -> CU_COLOR_BAD_ARG): 0 valid, 1 project/root mismatch, 2 selection changed, <0 error. */
    int (*previewCheck)(CuColorPopup popup, CuColorPreview token, uint32_t checkFlags);
} CuColorPopupApi;

static inline const CuColorPopupApi* cuGetColorPopupApi(const CuHost* host)
{
    const CuColorPopupApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuColorPopupApi*)host->service(host, CU_SVC_COLOR_POPUP_NAME, CU_COLOR_POPUP_API_VERSION);
    if (!api || api->abiVersion != CU_COLOR_POPUP_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorPopupInfo) == 40, "CuColorPopupInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupInfo, watched) == 36, "CuColorPopupInfo: watched moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorPopupTargetColor) == 40, "CuColorPopupTargetColor: size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorPopupHit) == 8, "CuColorPopupHit: size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorPopupPreviewEndInfo) == 16, "CuColorPopupPreviewEndInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, abiVersion) == 0, "CuColorPopupApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, structSize) == 4, "CuColorPopupApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, flags) == 8, "CuColorPopupApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, reserved) == 12, "CuColorPopupApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, attach) == CU_SERVICE_HEADER_SIZE, "CuColorPopupApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, detach) == 24, "CuColorPopupApi: detach moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, info) == 32, "CuColorPopupApi: info moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, readTargetColor) == 40, "CuColorPopupApi: readTargetColor moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, selectColorAt) == 48, "CuColorPopupApi: selectColorAt moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, paletteGet) == 56, "CuColorPopupApi: paletteGet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, paletteFind) == 64, "CuColorPopupApi: paletteFind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, paletteAppend) == 72, "CuColorPopupApi: paletteAppend moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, applySlot) == 80, "CuColorPopupApi: applySlot moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, deleteSlot) == 88, "CuColorPopupApi: deleteSlot moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, raiseMaxOnOpen) == 96, "CuColorPopupApi: raiseMaxOnOpen moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, watch) == 104, "CuColorPopupApi: watch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, unwatch) == 112, "CuColorPopupApi: unwatch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, hitTest) == 120, "CuColorPopupApi: hitTest moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, previewPreflight) == 128, "CuColorPopupApi: previewPreflight moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, previewBegin) == 136, "CuColorPopupApi: previewBegin moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, previewSet) == 144, "CuColorPopupApi: previewSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, previewFlush) == 152, "CuColorPopupApi: previewFlush moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, previewEnd) == 160, "CuColorPopupApi: previewEnd moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuColorPopupApi, previewCheck) == 168, "CuColorPopupApi: previewCheck moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuColorPopupApi) == 176, "CuColorPopupApi: size changed");

#ifdef __cplusplus
}
#endif
