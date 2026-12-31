/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.marks" v1 (Cubays 1.3.0): thin frames around events and around tracks in the
 * Project window, for what a mod wants the owner to see at a glance.
 *
 *   const CuMarksApi* m = cuGetMarksApi(host);        // UI thread, e.g. CubaysModMain; NULL on an older core
 *   if (CU_SVC_HAS_FN(CuMarksApi, m, tracks)) m->tracks(host, &track, 1, CU_MARKS_ADD);
 *   if (CU_SVC_HAS_FN(CuMarksApi, m, events)) m->events(host, partIds, count, CU_MARKS_REPLACE);
 *
 * A frame is on the screen only: the colours of tracks and events stay as they are, nothing gets into the project or into one
 * of Cubase's histories. It goes with its event or track through scrolling, zooming, folding, moving and resizing by itself.
 *
 * Every mod has its own marks. The core takes them away when the mod is unloaded, reloaded or stopped after a fault, and at
 * shutdown. They hold nothing alive: an event or a track that is deleted is simply not framed, and when an undo brings the same
 * one back, it is framed again. All functions are UI-thread-only. sdk/docs/MODS.md, "cubays.exp.marks".
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_MARKS_NAME "cubays.exp.marks"
#define CU_MARKS_API_VERSION 1u

/* What a mod has until it calls `colors`: 0xAARRGGBB, AA is how much covers what is behind. */
#define CU_MARKS_EVENT_COLOR 0xBFECC848u
#define CU_MARKS_TRACK_COLOR 0x8CECC848u

typedef enum CuMarksStatus {
    CU_MARKS_OK          =  0,
    CU_MARKS_BAD_ARG     = -1,       /* also: not the UI thread, or `self` is gone */
    CU_MARKS_NO_PROJECT  = -2,       /* and nothing was changed */
    CU_MARKS_UNAVAILABLE = -3        /* it cannot be drawn in this session (the log says why), or Cubays is shutting down */
} CuMarksStatus;

typedef enum CuMarksChange {
    CU_MARKS_REPLACE = 0,            /* these and no others; count 0: none any more */
    CU_MARKS_ADD     = 1,
    CU_MARKS_REMOVE  = 2
} CuMarksChange;

typedef struct CuMarksApi {
    uint32_t abiVersion;             /* CU_MARKS_API_VERSION */
    uint32_t structSize;             /* guard each function with CU_SVC_HAS_FN(CuMarksApi, api, fn): one can be NULL while the other is there */
    uint32_t flags;                  /* 0 */
    uint32_t reserved;               /* 0 */

    /* Changes which events are framed: MIDI parts by their id of "cubays.exp.arrange", audio events and audio parts by that of
     * "cubays.exp.audio", pattern events and any of these by that of `onTrack`. Answers how many of `ids` name an event now (the others are passed over), or a
     * CuMarksStatus below 0. The ids end when another project becomes active, and the frames with them. */
    int (*events)(const CuHost* self, const uint64_t* ids, int count, int change);
    /* The same for rows of the Track List, by the handles of the host's trackList: the frame goes around the row beside its colour
     * band and its level meter. The rows of its automation and of its lanes are not framed. On a selected track, whose row is
     * light, the frame is drawn darker and stronger, so that it is seen as well as on the others. */
    int (*tracks)(const CuHost* self, const CuTrack* tracks, int count, int change);
    /* The colours of all frames of this mod, 0xAARRGGBB, from now on. AA 0: that kind is not drawn. CuMarksStatus. */
    int (*colors)(const CuHost* self, CuColor events, CuColor tracks);
    /* What lies on a track in its active version and can have a frame: MIDI parts, pattern events, audio events and audio parts.
     * Writes up to `cap` ids and returns how many there are (out NULL: only the count), or a CuMarksStatus below 0. For a part or
     * an audio event it is the id the other services have for it too. A folder has none. */
    int (*onTrack)(CuTrack track, uint64_t* out, int cap);
} CuMarksApi;

/* The service table, or NULL: the core is older, or neither kind of frame works on this Cubase build. */
static inline const CuMarksApi* cuGetMarksApi(const CuHost* host)
{
    const CuMarksApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuMarksApi*)host->service(host, CU_SVC_MARKS_NAME, CU_MARKS_API_VERSION);
    if (!api || api->abiVersion != CU_MARKS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, abiVersion) == 0, "CuMarksApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, structSize) == 4, "CuMarksApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, flags) == 8, "CuMarksApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, reserved) == 12, "CuMarksApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, events) == CU_SERVICE_HEADER_SIZE, "CuMarksApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, tracks) == 24, "CuMarksApi: tracks moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, colors) == 32, "CuMarksApi: colors moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMarksApi, onTrack) == 40, "CuMarksApi: onTrack moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMarksApi) == 48, "CuMarksApi: v1 size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
