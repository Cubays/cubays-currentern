/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Core service "cubays.exp.backdrop" v1 (experimental, Cubays 1.3.0): stand a picture of "cubays.exp.image" behind the
 * events of the Project window and the notes of the Key Editor, above their background and grid.
 *
 *   const CuBackdropApi* bd = cuGetBackdropApi(host);        // UI thread, e.g. CubaysModMain; NULL on an older core
 *   CuBackdropDesc d = { sizeof d };
 *   d.views = CU_BACKDROP_ARRANGE | CU_BACKDROP_KEY_EDITOR;
 *   d.image = pic;                                           // of CuImageApi::load; it may still be loading
 *   d.height = 0.8f;
 *   d.opacity = 0.5f;
 *   CuBackdrop fig = 0;
 *   if (bd) bd->show(host, &d, &fig);
 *
 * The picture stands still while the content scrolls, zooms or plays, keeps its proportions, is always whole and never
 * takes the mouse. It is a view on the screen only: nothing of it gets into the project.
 * Every function is UI thread only. The core draws, follows and repaints by itself and calls nothing back. A backdrop
 * belongs to the mod that showed it; the core removes what is left when the mod is unloaded, reloaded or stopped after a
 * fault, and at shutdown. Limits and what is left out: sdk/docs/MODS.md, "cubays.exp.backdrop".
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_image.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_BACKDROP_NAME    "cubays.exp.backdrop"
#define CU_BACKDROP_API_VERSION 1

/* A backdrop. Never 0, never used twice in a session. */
typedef uint64_t CuBackdrop;

typedef enum CuBackdropResult {
    CU_BACKDROP_OK          =  0,
    CU_BACKDROP_BAD_ARG     = -1,
    CU_BACKDROP_THREAD      = -2,   /* not on the UI thread */
    CU_BACKDROP_STALE       = -3,   /* no backdrop of this mod (removed, another mod's), `self` is gone, or the picture is none of this mod's */
    CU_BACKDROP_LIMIT       = -4,   /* show: the mod has CU_BACKDROP_MAX of them */
    CU_BACKDROP_UNAVAILABLE = -5,   /* it cannot be drawn in this session (the log says why), or Cubays is shutting down */
} CuBackdropResult;

/* Bits of CuBackdropDesc::views. */
#define CU_BACKDROP_ARRANGE    1u   /* the event display of every Project window, both parts of a divided track list */
#define CU_BACKDROP_KEY_EDITOR 2u   /* the note display of every Key Editor, in the Lower Zone or in its own window */

#define CU_BACKDROP_MAX 8           /* per mod */

typedef struct CuBackdropDesc {
    uint32_t structSize;    /* set to sizeof(CuBackdropDesc) */
    uint32_t views;         /* CU_BACKDROP_ bits; 0 = shown nowhere */
    CuImage  image;         /* of this mod. Loading: it appears when it is ready. Failed or released: nothing is shown.
                               Of an animated picture its first frame */
    /* Everything is measured on the picture's visible part (CuImageInfo::visible...), in shares of the visible area. */
    float    height;        /* > 0 .. 1: its height; made smaller where it would be wider than the area */
    float    right;         /* 0 .. 1: 0 = at the right edge, 1 = at the left edge */
    float    bottom;        /* 0 .. 1: 0 = at the bottom, 1 = at the top */
    float    opacity;       /* 0 .. 1 */
} CuBackdropDesc;

typedef struct CuBackdropApi {
    uint32_t abiVersion;   /* CU_BACKDROP_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuBackdropApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* Shows a picture; a later one stands in front of an earlier one. CU_BACKDROP_OK: *out is the backdrop, else 0. */
    int (*show)(const CuHost* self, const CuBackdropDesc* desc, CuBackdrop* out);
    /* Changes everything about it at once; its place in front or behind stays. Cheap enough for every step of a slider. */
    int (*update)(const CuHost* self, CuBackdrop backdrop, const CuBackdropDesc* desc);
    int (*remove)(const CuHost* self, CuBackdrop backdrop);
} CuBackdropApi;

static inline const CuBackdropApi* cuGetBackdropApi(const CuHost* host)
{
    const CuBackdropApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuBackdropApi*)host->service(host, CU_SVC_BACKDROP_NAME, CU_BACKDROP_API_VERSION);
    if (!api || api->abiVersion != CU_BACKDROP_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropDesc, structSize) == 0, "CuBackdropDesc: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropDesc, views) == 4, "CuBackdropDesc: views moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropDesc, image) == 8, "CuBackdropDesc: image moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropDesc, height) == 16, "CuBackdropDesc: height moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropDesc, right) == 20, "CuBackdropDesc: right moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropDesc, bottom) == 24, "CuBackdropDesc: bottom moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropDesc, opacity) == 28, "CuBackdropDesc: opacity moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuBackdropDesc) == 32, "CuBackdropDesc: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropApi, abiVersion) == 0, "CuBackdropApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropApi, structSize) == 4, "CuBackdropApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropApi, flags) == 8, "CuBackdropApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropApi, reserved) == 12, "CuBackdropApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropApi, show) == CU_SERVICE_HEADER_SIZE, "CuBackdropApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropApi, update) == 24, "CuBackdropApi: update moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuBackdropApi, remove) == 32, "CuBackdropApi: remove moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuBackdropApi) == 40, "CuBackdropApi: size changed");

#ifdef __cplusplus
}
#endif
