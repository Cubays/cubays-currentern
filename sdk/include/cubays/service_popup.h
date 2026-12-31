/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.popup" v1 (Cubays 1.3.0): a small canvas of a mod over one of Cubase's views, which
 * never takes the keyboard focus and stays open while the owner works on in Cubase. While it is open it can take a few keys.
 *
 *   const CuPopupApi* p = cuGetPopupApi(host);        // UI thread, e.g. CubaysModMain; NULL on an older core
 *   static const uint32_t keys[] = { VK_ESCAPE, VK_RETURN };
 *   CuPopupDesc d = { sizeof d };
 *   d.canvas = &myClass;  d.view = view;  d.rect = rect;      // in the coordinates of `view`
 *   d.keys = keys;  d.keyCount = 2;                           // they come to myClass.key, with down = 1
 *   CuCanvas c = NULL;
 *   if (p->open(host, &d, &c) == CU_POPUP_OK) ...
 *
 * Every key that is not named goes to Cubase as if the popup were not there. The core closes a popup when the window it stands
 * over goes, when the mod is unloaded, reloaded or stopped after a fault, and at shutdown; the class hears `destroyed` then,
 * as after `close`. All functions are UI-thread-only. sdk/docs/MODS.md, "cubays.exp.popup".
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_POPUP_NAME "cubays.exp.popup"
#define CU_POPUP_API_VERSION 1u
#define CU_POPUP_KEYS_MAX 32

typedef enum CuPopupStatus {
    CU_POPUP_OK       =  0,
    CU_POPUP_BAD_ARG  = -1,          /* also: not the UI thread, or `self` is gone */
    CU_POPUP_NO_VIEW  = -2,          /* `view` is in no window (any more) */
    CU_POPUP_FAILED   = -3           /* Windows made no window, or Cubays is shutting down */
} CuPopupStatus;

typedef enum CuPopupFlags {
    CU_POPUP_CLOSE_ON_PRESS = 1u << 0,   /* a menu: a mouse button pressed anywhere else in Cubase closes it, and still does there what it does */
    CU_POPUP_FOCUS_WINDOW   = 1u << 1    /* the window of `view` becomes the active one when another window of Cubase was: then the keys below
                                            are taken at once. For a popup the user opens with a key command, which reaches every window */
} CuPopupFlags;

typedef struct CuPopupDesc {
    uint32_t             structSize;
    uint32_t             flags;      /* CU_POPUP_* */
    const CuCanvasClass* canvas;     /* copied; `key` gets the keys below, once for each press and repeat (down 1, vkey), its answer is not used */
    CuView               view;       /* the view of Cubase it stands over; its window owns the popup */
    CuRect               rect;       /* where, in that view's own coordinates; empty: not on the screen yet */
    /* VK_* codes. Taken without Ctrl, Alt or Shift, while the popup is on the screen and the focus is in its window; never from a
     * text field, a menu, a list or a dialog that is open, and never from the numeric keypad (in Cubase that is the transport).
     * Of several popups the newest that names a key gets it. A key that is taken stays with this popup until it is released. */
    const uint32_t*      keys;
    int                  keyCount;   /* 0..CU_POPUP_KEYS_MAX */
    uint32_t             reserved;   /* 0 */
} CuPopupDesc;

typedef struct CuPopupApi {
    uint32_t abiVersion;             /* CU_POPUP_API_VERSION */
    uint32_t structSize;
    uint32_t flags;                  /* 0 */
    uint32_t reserved;               /* 0 */

    /* Opens one. *out is its canvas, for the canvas functions of the host; it ends with `destroyed`. CuPopupStatus. */
    int (*open)(const CuHost* self, const CuPopupDesc* desc, CuCanvas* out);
    /* Where it is from now on, in the coordinates of `view`, which is in the same window; an empty rect takes it off the screen,
     * and with that its keys back to Cubase, until the next call. It is kept on the monitor. Nothing happens when nothing changed,
     * so it can be called from the canvas's timer to follow a view that scrolls. CuPopupStatus. */
    int (*place)(const CuHost* self, CuCanvas popup, CuView view, const CuRect* rect);
    /* Also from the popup's own callbacks. CuPopupStatus. */
    int (*close)(const CuHost* self, CuCanvas popup);
    /* In the coordinates of `view`: the part of it that is on the screen (empty: none, as behind another tab), and the whole
     * window it is in. Either can be NULL. CuPopupStatus. */
    int (*space)(CuView view, CuRect* shown, CuRect* window);
} CuPopupApi;

/* The service table, or NULL: the core is older, or it does not work on this Cubase build. */
static inline const CuPopupApi* cuGetPopupApi(const CuHost* host)
{
    const CuPopupApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuPopupApi*)host->service(host, CU_SVC_POPUP_NAME, CU_POPUP_API_VERSION);
    if (!api || api->abiVersion != CU_POPUP_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, abiVersion) == 0, "CuPopupApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, structSize) == 4, "CuPopupApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, flags) == 8, "CuPopupApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, reserved) == 12, "CuPopupApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, open) == CU_SERVICE_HEADER_SIZE, "CuPopupApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, place) == 24, "CuPopupApi: place moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, close) == 32, "CuPopupApi: close moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupApi, space) == 40, "CuPopupApi: space moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPopupApi) == 48, "CuPopupApi: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPopupDesc, rect) == 24, "CuPopupDesc: rect moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPopupDesc) == 56, "CuPopupDesc: v1 size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
