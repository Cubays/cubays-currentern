/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Core service "cubays.exp.image" v1 (experimental, Cubays 1.3.0): load a picture file (PNG, animated PNG, GIF, WebP,
 * JPEG) and draw it, still or frame by frame, into a canvas.
 *
 *   const CuImageApi* im = cuGetImageApi(host);      // UI thread, e.g. CubaysModMain; NULL on an older core
 *   CuImage pic = 0;
 *   if (im) im->load(host, "C:\\...\\figure.png", 0, 0, &pic);   // returns at once, the file is read on a worker thread
 *   // in paint, every time: draws nothing until the picture is ready
 *   if (im) im->draw(host, canvas, pic, 0, rect, 1.f);
 *
 * Every function is UI thread only and none of them waits for the file. The core calls nothing back: look at info()
 * from your canvas timer to learn that a picture is ready. A picture belongs to the mod that loaded it; the core
 * releases what is left when the mod is unloaded, reloaded or stopped after a fault, and at shutdown.
 * Kinds of files, limits and an example: sdk/docs/MODS.md, "cubays.exp.image".
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_IMAGE_NAME    "cubays.exp.image"
#define CU_IMAGE_API_VERSION 1

/* A picture. Never 0, never used twice in a session: a released or foreign one is refused with CU_IMAGE_STALE. */
typedef uint64_t CuImage;

typedef enum CuImageResult {
    CU_IMAGE_OK      =  0,
    CU_IMAGE_BAD_ARG = -1,   /* also: draw outside paint */
    CU_IMAGE_THREAD  = -2,   /* not on the UI thread */
    CU_IMAGE_STALE   = -3,   /* no picture of this mod (released, another mod's), `self` or the canvas is gone */
    CU_IMAGE_LOADING = -4,   /* not ready yet */
    CU_IMAGE_FAILED  = -5,   /* the picture could not be loaded (info says why); load: Cubays is shutting down, or no memory */
    CU_IMAGE_LIMIT   = -6,   /* load: the mod holds too many pictures */
    CU_IMAGE_NOT_DRAWN = -7, /* draw: the picture is fine, but the graphics card did not take it this time (it was reset, or
                                its memory is full): draw it again in the next paint */
} CuImageResult;

typedef enum CuImageState {
    CU_IMAGE_STATE_LOADING = 0,
    CU_IMAGE_STATE_READY   = 1,
    CU_IMAGE_STATE_FAILED  = 2,
} CuImageState;

/* Why a picture failed. */
typedef enum CuImageError {
    CU_IMAGE_ERR_NONE        = 0,
    CU_IMAGE_ERR_READ        = 1,   /* no such file, or it cannot be read */
    CU_IMAGE_ERR_KIND        = 2,   /* not a PNG, GIF, WebP or JPEG file, or a variant this version does not know */
    CU_IMAGE_ERR_NO_CODEC    = 3,   /* this Windows has no decoder for it: WebP on some Windows 10 */
    CU_IMAGE_ERR_DAMAGED     = 4,   /* cut off, wrong checksum, contradicts itself */
    CU_IMAGE_ERR_TOO_LARGE   = 5,   /* over a limit of one picture: file size, width, height, frames, pixels of all frames, memory */
    CU_IMAGE_ERR_MOD_MEMORY  = 6,   /* over the memory limit of all pictures of the mod */
    CU_IMAGE_ERR_NO_MEMORY   = 7,   /* Windows has no memory for it */
} CuImageError;

typedef struct CuImageInfo {
    uint32_t structSize;    /* set to sizeof(CuImageInfo) */
    int32_t  state;         /* CuImageState */
    int32_t  error;         /* CuImageError; NONE unless failed */
    uint32_t width;         /* pixels, the file's own size, however it was loaded; 0 until ready */
    uint32_t height;
    uint32_t frameCount;    /* 1 = a still picture; 0 until ready */
    uint32_t plays;         /* how often the file wants its frames to be played; 0 = for ever (or not ready yet), 1 for a still
                               picture. Only information: the mod plays them */
    uint32_t visibleX;      /* what of width x height is visible, over all frames together: the smallest rectangle with */
    uint32_t visibleY;      /* every pixel of an opacity of at least 24 of 255. Opaque: 0, 0, width, height. */
    uint32_t visibleW;      /* Nothing visible: 0, 0, 0, 0 */
    uint32_t visibleH;
    char     reason[168];   /* one English sentence for a log or a tooltip, "" unless failed */
} CuImageInfo;

typedef struct CuImageApi {
    uint32_t abiVersion;   /* CU_IMAGE_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuImageApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* Starts loading the file at `utf8Path` (a full path) and returns at once. CU_IMAGE_OK: *out is the picture, still
       loading; whether the file is any good is learned from info(). Else *out is 0.
       shownW, shownH: the largest size the picture's visible part will be shown at, in pixels of the screen (one canvas
       unit is 1.5 of them on a monitor set to 150 %); it fits into both, 0 = no limit that way. The core then keeps no
       more pixels than that needs, so that long loops fit into its limits; everything else stays the same, and drawn
       larger the picture is only softer. 0, 0: every pixel of the file is kept. */
    int (*load)(const CuHost* self, const char* utf8Path, uint32_t shownW, uint32_t shownH, CuImage* out);
    /* Fills `out` (structSize set by you). CU_IMAGE_OK also for a picture that is loading or failed: see `state`. */
    int (*info)(const CuHost* self, CuImage image, CuImageInfo* out);
    /* How long frame `frame` (from 0) stays, in milliseconds: at least 11, or 0 for a still picture. < 0: CuImageResult,
       CU_IMAGE_BAD_ARG for a frame the picture does not have. */
    int (*frameMs)(const CuHost* self, CuImage image, uint32_t frame);
    /* Draws frame `frame` stretched into `dst` (canvas DIPs; keep the picture's proportions yourself), inside `paint`
       with the canvas it got. opacity 0..1. The current clip applies. Frames are complete pictures: draw any, in any
       order. Every other answer than CU_IMAGE_OK: nothing drawn; CU_IMAGE_BAD_ARG also for a frame the picture does not
       have. */
    int (*draw)(const CuHost* self, CuCanvas canvas, CuImage image, uint32_t frame, CuRect dst, float opacity);
    /* The picture is gone at once and its handle refused; a load still running is given up. Nothing is painted for it: what
       a canvas shows stays on the screen until its next paint, so invalidate it. */
    int (*release)(const CuHost* self, CuImage image);
} CuImageApi;

static inline const CuImageApi* cuGetImageApi(const CuHost* host)
{
    const CuImageApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuImageApi*)host->service(host, CU_SVC_IMAGE_NAME, CU_IMAGE_API_VERSION);
    if (!api || api->abiVersion != CU_IMAGE_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, structSize) == 0, "CuImageInfo: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, state) == 4, "CuImageInfo: state moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, error) == 8, "CuImageInfo: error moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, width) == 12, "CuImageInfo: width moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, height) == 16, "CuImageInfo: height moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, frameCount) == 20, "CuImageInfo: frameCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, plays) == 24, "CuImageInfo: plays moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, visibleX) == 28, "CuImageInfo: visibleX moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, visibleY) == 32, "CuImageInfo: visibleY moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, visibleW) == 36, "CuImageInfo: visibleW moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, visibleH) == 40, "CuImageInfo: visibleH moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageInfo, reason) == 44, "CuImageInfo: reason moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuImageInfo) == 212, "CuImageInfo: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, abiVersion) == 0, "CuImageApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, structSize) == 4, "CuImageApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, flags) == 8, "CuImageApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, reserved) == 12, "CuImageApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, load) == CU_SERVICE_HEADER_SIZE, "CuImageApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, info) == 24, "CuImageApi: info moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, frameMs) == 32, "CuImageApi: frameMs moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, draw) == 40, "CuImageApi: draw moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuImageApi, release) == 48, "CuImageApi: release moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuImageApi) == 56, "CuImageApi: size changed");

#ifdef __cplusplus
}
#endif
