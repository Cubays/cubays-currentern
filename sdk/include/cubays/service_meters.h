/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.meters" v1 (Cubays 1.3.0): the level meters of the mixer channels, and where in the song
 * a channel went over 0 dB.
 *
 *   const CuMetersApi* m = cuGetMetersApi(host);      // UI thread, e.g. CubaysModMain; NULL on an older core
 *   CuDeviceId out;                                   // the main output, or the channels the user names
 *   if (cuGetMixerApi(host)->outputs(&out, 1) > 0) m->watch(host, &out, 1, 0);      // then the song plays
 *   CuMeterChannel c = { sizeof c };
 *   CuMeterOver overs[CU_METERS_MAX_OVERS];
 *   int n = m->channel(host, out, &c, overs, CU_METERS_MAX_OVERS);
 *
 * The values are those Cubase shows in the MixConsole, whether a MixConsole is open or not. They are only read: no meter, no
 * highest value and no clip lamp is changed or reset, and nothing is stopped or judged. An export has channels of its own and
 * moves no meter.
 *
 * Channels are the CuDeviceId of "cubays.exp.mixer" (channelOfTrack, outputs). The main output, "Stereo Out", is the first of outputs;
 * when there are several, which of them is the Main Mix is not told: take them all. A MIDI channel and a VCA fader have no level.
 *
 * Every mod has one watch of its own. It costs next to nothing while none runs. It ends by itself after its time, with the mod, when another
 * project becomes active, and at shutdown. All functions are UI-thread-only. sdk/docs/MODS.md, "cubays.exp.meters".
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_plugins.h>    /* CuDeviceId */

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_METERS_NAME "cubays.exp.meters"
#define CU_METERS_API_VERSION 1u

#define CU_METERS_SILENCE_DB      (-255.0)   /* no signal, as in "cubays.exp.mixer" */
#define CU_METERS_MAX_SIDES       16         /* sides beyond it are counted in the numbers for all sides, but not given */
#define CU_METERS_DEFAULT_SECONDS 600.0
#define CU_METERS_MAX_SECONDS     3600.0
#define CU_METERS_GAP_SECONDS     1.0        /* overs with at most this between them are one stretch */
#define CU_METERS_MAX_OVERS       64         /* stretches kept of a channel: when there are more, the ones with the lowest peak go */

typedef enum CuMetersStatus {
    CU_METERS_OK          =  0,
    CU_METERS_BAD_ARG     = -1,      /* also: not the UI thread, or `self` is gone */
    CU_METERS_NO_PROJECT  = -2,
    CU_METERS_GONE        = -3,      /* no channel with this id in the active project; `channel`: not one of the watch */
    CU_METERS_NO_LEVEL    = -4,      /* a MIDI channel, a VCA fader, a channel that is switched off */
    CU_METERS_NO_WATCH    = -5,      /* this mod has none */
    CU_METERS_UNAVAILABLE = -6       /* a call into Cubase failed in this session (the log says so), or Cubays is shutting down */
} CuMetersStatus;

typedef enum CuMeterPosition {       /* Meters > Meter Position of the MixConsole, one for all channels */
    CU_METERS_INPUT       = 1,
    CU_METERS_POST_FADER  = 2,
    CU_METERS_POST_PANNER = 3
} CuMeterPosition;

/* CuMeterLevels.flags */
enum { CU_METERS_CLIPPED = 1u << 0 };    /* the clip lamp is on: the signal was over 0 dB since the user's last reset */

typedef struct CuMeterLevels {
    uint32_t structSize;
    uint32_t flags;
    int32_t  position;               /* CuMeterPosition: a level at the input knows nothing of the fader */
    int32_t  sides;                  /* 1 mono, 2 stereo; can be above CU_METERS_MAX_SIDES */
    double   highest;                /* dB, of all sides, since the user's last reset: the number above the meter */
    double   loudest;                /* dB, the level of the louder side now */
    double   level[CU_METERS_MAX_SIDES];    /* dB, now, with the fall-off of the meter */
} CuMeterLevels;

typedef enum CuMeterWatchState {
    CU_METERS_RUNNING       = 1,
    CU_METERS_STOPPED       = 2,
    CU_METERS_TIME_OVER     = 3,
    CU_METERS_OTHER_PROJECT = 4      /* another project became active: what was seen is gone */
} CuMeterWatchState;

typedef struct CuMeterWatch {
    uint32_t structSize;
    int32_t  state;                  /* CuMeterWatchState */
    double   seconds;                /* how long it has run */
    double   limitSeconds;           /* when it ends by itself */
    int32_t  channels;
    int32_t  over;                   /* how many of them went over 0 dB */
    int32_t  runs;                   /* see CuMeterOver.run */
    int32_t  reserved;
} CuMeterWatch;

/* CuMeterChannel.flags */
enum { CU_METERS_CUT = 1u << 0 };    /* there were more stretches than are kept */

typedef struct CuMeterChannel {
    uint32_t structSize;
    uint32_t flags;
    int32_t  sides;                  /* 0: the meter has not moved since the watch began */
    int32_t  stretches;              /* all of them, those that are not kept too */
    double   highest[CU_METERS_MAX_SIDES];  /* dB, of each side since the watch began */
} CuMeterChannel;

/* CuMeterOver.flags */
enum { CU_METERS_NOT_PLAYING = 1u << 0 };   /* Cubase was not playing: from and to are where the project cursor stood */

/* A stretch of the song in which a channel was over 0 dB again and again. */
typedef struct CuMeterOver {
    double   fromPpq, toPpq;         /* place in the project: within 0.05 s with audio blocks of 480 samples, 0.1 s at 2048, 0.2 s at 4096.
                                        The end of a sound that fades out can be told earlier (docs).
                                        By the tempo at the time of the call */
    double   fromSeconds, toSeconds;
    double   highest;                /* dB */
    int32_t  overs;                  /* how many times it went over, as the meter shows it: after a loud peak it hides a quieter over while
                                        it falls, so one long over with a peak in it can count as more */
    int32_t  run;                    /* counts from 1; a new one begins whenever playback starts, stops or jumps (cycle, a click in the
                                        ruler). A stretch never goes across, so a cycle gives the same place once for each round */
    uint32_t flags;
    uint32_t reserved;
} CuMeterOver;

typedef struct CuMetersApi {
    uint32_t abiVersion;             /* CU_METERS_API_VERSION */
    uint32_t structSize;             /* guard functions added later with CU_SVC_HAS_FN(CuMetersApi, api, fn) */
    uint32_t flags;                  /* 0 */
    uint32_t reserved;               /* 0 */

    /* What the meter of a channel shows now. CuMetersStatus. */
    int (*read)(CuDeviceId channel, CuMeterLevels* out);

    /* Starts watching these channels, usually the main output or a few that the user names. NULL and 0: every channel of the active project
     * there is now, inputs and outputs too. An earlier watch of this mod ends and its results go. `seconds`: 0 is
     * CU_METERS_DEFAULT_SECONDS, at most CU_METERS_MAX_SECONDS. Answers how many channels are watched (ids without a level are passed
     * over), or a CuMetersStatus below 0 and the earlier watch goes on. A channel that is deleted keeps what was seen of it, and is watched
     * again about a second after Undo has brought it back. */
    int (*watch)(const CuHost* self, const CuDeviceId* channels, int count, double seconds);
    /* The state of the watch, also after its end. CuMetersStatus. */
    int (*result)(const CuHost* self, CuMeterWatch* out);
    /* The channels of the watch, `overOnly` not 0: only those that went over 0 dB. Writes up to `cap` ids, answers how many there are, or a
     * CuMetersStatus below 0. */
    int (*watched)(const CuHost* self, int overOnly, CuDeviceId* out, int cap);
    /* What was seen of one channel, while the watch runs too; `out` or `overs` can be NULL. Writes up to `cap` stretches in the order they
     * happened, answers how many are kept, or a CuMetersStatus below 0. */
    int (*channel)(const CuHost* self, CuDeviceId channel, CuMeterChannel* out, CuMeterOver* overs, int cap);
    /* Ends the watch; its results stay until the next one. CuMetersStatus. */
    int (*stop)(const CuHost* self);
} CuMetersApi;

/* The service table, or NULL: the core is older, or the meters are not known on this Cubase build. */
static inline const CuMetersApi* cuGetMetersApi(const CuHost* host)
{
    const CuMetersApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuMetersApi*)host->service(host, CU_SVC_METERS_NAME, CU_METERS_API_VERSION);
    if (!api || api->abiVersion != CU_METERS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMetersApi, abiVersion) == 0, "CuMetersApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMetersApi, structSize) == 4, "CuMetersApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMetersApi, flags) == 8, "CuMetersApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMetersApi, reserved) == 12, "CuMetersApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMetersApi, read) == CU_SERVICE_HEADER_SIZE, "CuMetersApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMetersApi, stop) == 56, "CuMetersApi: stop moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMetersApi) == 64, "CuMetersApi: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMeterLevels) == 160, "CuMeterLevels: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMeterWatch) == 40, "CuMeterWatch: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMeterChannel) == 144, "CuMeterChannel: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMeterOver) == 56, "CuMeterOver: v1 size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
