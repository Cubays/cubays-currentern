/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.pattern" v1 (Cubays 1.3.0): the pattern events of a track and what is in the patterns
 * they play (Cubase's Pattern Editor). It only reads.
 *
 *   const CuPatternApi* p = cuGetPatternApi(host);    // UI thread, e.g. CubaysModMain; NULL on an older core
 *   int n = p ? p->eventList(track, NULL, 0) : 0;     // how many pattern events
 *
 * A MIDI, instrument, sampler or drum track has its own patterns, up to 1000, numbered from 0; Cubase shows them from 1. An event
 * plays one of them from its first step on, again and again until the event ends, and several events may play the same one. A
 * pattern has lanes, one for each sound or pitch, and a lane has steps. On a drum track the lanes are the same in all its
 * patterns. The MIDI parts of the track and their notes are those of "cubays.exp.arrange", which knows nothing of patterns.
 *
 * Every function answers a CuArrStatus below 0 when it cannot: another kind of track is CU_ARR_WRONG_KIND, a pattern or a lane the
 * track does not have CU_ARR_OUT_OF_RANGE. A list writes up to `cap` items and returns how many there are (out NULL: only the
 * count). Times are quarter notes (ppq), of a pattern from its start. An instrument stack stands for the MIDI track it keeps for
 * its own parts. All functions are UI-thread-only. sdk/docs/MODS.md, "cubays.exp.pattern".
 */
#pragma once
#include <cubays/service_arrange.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_PATTERN_NAME "cubays.exp.pattern"
#define CU_PATTERN_API_VERSION 1u

typedef enum CuPatEventFlags { CU_PAT_EVENT_MUTED = 1, CU_PAT_EVENT_SELECTED = 2 } CuPatEventFlags;

typedef struct CuPatEvent {
    uint64_t id;                     /* as that of a part; ends when another project becomes active */
    double   startPpq, lengthPpq;    /* in the project */
    int32_t  pattern;                /* which one it plays, from 0 */
    uint32_t flags;                  /* CuPatEventFlags */
} CuPatEvent;

typedef enum CuPatMode {
    CU_PAT_DRUM        = 0,
    CU_PAT_MELODIC     = 1,          /* one note at a time */
    CU_PAT_MELODIC_POLY = 2
} CuPatMode;

typedef struct CuPatTrack {
    uint32_t structSize;
    int32_t  mode;                   /* CuPatMode */
    int32_t  patterns;               /* 0: nobody used the Pattern Editor on this track yet */
    int32_t  active;                 /* the one the Pattern Editor shows */
} CuPatTrack;

typedef enum CuPatDirection { CU_PAT_FORWARD = 0, CU_PAT_BACKWARD = 1, CU_PAT_ALTERNATING = 2 } CuPatDirection;

typedef struct CuPatInfo {
    uint32_t structSize;
    int32_t  steps;
    double   stepPpq;                /* the length of one: 0.25 is 1/16, 1/6 is 1/16 triplet, 0.375 is 1/16 dotted */
    double   swing;                  /* 0..1, of the automation; a lane has its own */
    int32_t  direction;              /* CuPatDirection, of the automation; a lane has its own */
    int32_t  lanes, curves;          /* how many laneList and curveList have */
    int32_t  reserved;               /* 0 */
    char     nameUtf8[128];          /* empty: none */
} CuPatInfo;

typedef enum CuPatLaneFlags {
    CU_PAT_LANE_MUTED  = 1,
    CU_PAT_LANE_SOLO   = 2,
    CU_PAT_LANE_SILENT = 4,          /* it is not heard: muted, or another lane is solo */
    CU_PAT_LANE_FITS   = 8           /* its steps share the length of the pattern, however many there are */
} CuPatLaneFlags;

typedef struct CuPatLane {
    uint32_t structSize;
    uint32_t flags;                  /* CuPatLaneFlags */
    int32_t  pitch;                  /* 0..127, 60: C3 in Cubase */
    int32_t  steps;                  /* the lane starts again after them, also in the middle of the pattern */
    double   stepPpq;                /* the length of one */
    double   swing;                  /* 0..1: every second step is later by this part of a third of a step (of three steps with triplets: the last) */
    double   offsetPpq;              /* the whole lane is earlier (below 0) or later */
    int32_t  direction;              /* CuPatDirection */
    int32_t  sounding;               /* how many stepList has */
    char     nameUtf8[128];          /* the sound as the Pattern Editor shows it: the user's own name, that of a drum map or of a pad of
                                      * Drum Machine; empty: it shows the pitch */
} CuPatLane;

/* A step that starts a note. */
typedef struct CuPatStep {
    int32_t step;                    /* from 0 */
    int32_t length;                  /* how many steps are tied into this note, 1: none. Past the end of the lane it goes on at its start. */
    int32_t velocity;                /* 0..127 */
    int32_t repeats;                 /* how many notes the step, with those tied to it, is divided into, 1: one */
    double  velocityVariance;        /* -1..1: how far chance moves the velocity, 0: not at all */
    double  probability;             /* 0..1 */
    double  gate;                    /* 0..1: how much of its step the note has; of a tied one: of its last step */
    double  offsetPpq;               /* earlier (below 0) or later */
} CuPatStep;

typedef enum CuPatCurveKind { CU_PAT_AUTOMATION = 0, CU_PAT_CC = 1 } CuPatCurveKind;

/* A lane for a parameter or for a MIDI controller. */
typedef struct CuPatCurve {
    uint32_t structSize;
    int32_t  kind;                   /* CuPatCurveKind */
    int32_t  number;                 /* CU_PAT_CC: the controller; else 0 */
    int32_t  lane;                   /* it is for this lane, -1: for the whole pattern */
    int32_t  steps;
    int32_t  used;                   /* how many of them have a value of their own */
    char     nameUtf8[128];
} CuPatCurve;

typedef struct CuPatternApi {
    uint32_t abiVersion;             /* CU_PATTERN_API_VERSION */
    uint32_t structSize;             /* guard a function a later 1.x appends with CU_SVC_HAS_FN(CuPatternApi, api, fn) */
    uint32_t flags;                  /* 0 */
    uint32_t reserved;               /* 0 */

    /* The pattern events of the active version of a track, in the order of their start. */
    int (*eventList)(CuTrack track, CuPatEvent* out, int cap);
    /* Never makes patterns: a track without any answers with `patterns` 0. */
    int (*trackInfo)(CuTrack track, CuPatTrack* out);
    int (*patternInfo)(CuTrack track, int32_t pattern, CuPatInfo* out);
    /* The lanes from the top down, as the Pattern Editor shows them until the user turns its list round. Each struct with the
     * structSize of the first one. */
    int (*laneList)(CuTrack track, int32_t pattern, CuPatLane* out, int cap);
    /* The steps of a lane that start a note, in their order; those that are off, or tied to one before, are not among them. Played
     * backward a tied note starts with its last step. */
    int (*stepList)(CuTrack track, int32_t pattern, int32_t lane, CuPatStep* out, int cap);
    int (*curveList)(CuTrack track, int32_t pattern, CuPatCurve* out, int cap);
} CuPatternApi;

/* The running core's "cubays.exp.pattern" v1, or NULL. Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuPatternApi* cuGetPatternApi(const CuHost* host)
{
    const CuPatternApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuPatternApi*)host->service(host, CU_SVC_PATTERN_NAME, CU_PATTERN_API_VERSION);
    if (!api || api->abiVersion != CU_PATTERN_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatEvent, id) == 0, "CuPatEvent: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatEvent, startPpq) == 8, "CuPatEvent: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatEvent, lengthPpq) == 16, "CuPatEvent: lengthPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatEvent, pattern) == 24, "CuPatEvent: pattern moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatEvent, flags) == 28, "CuPatEvent: flags moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPatEvent) == 32, "CuPatEvent: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatTrack, structSize) == 0, "CuPatTrack: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatTrack, mode) == 4, "CuPatTrack: mode moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatTrack, patterns) == 8, "CuPatTrack: patterns moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatTrack, active) == 12, "CuPatTrack: active moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPatTrack) == 16, "CuPatTrack: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, structSize) == 0, "CuPatInfo: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, steps) == 4, "CuPatInfo: steps moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, stepPpq) == 8, "CuPatInfo: stepPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, swing) == 16, "CuPatInfo: swing moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, direction) == 24, "CuPatInfo: direction moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, lanes) == 28, "CuPatInfo: lanes moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, curves) == 32, "CuPatInfo: curves moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, reserved) == 36, "CuPatInfo: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatInfo, nameUtf8) == 40, "CuPatInfo: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPatInfo) == 168, "CuPatInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, structSize) == 0, "CuPatLane: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, flags) == 4, "CuPatLane: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, pitch) == 8, "CuPatLane: pitch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, steps) == 12, "CuPatLane: steps moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, stepPpq) == 16, "CuPatLane: stepPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, swing) == 24, "CuPatLane: swing moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, offsetPpq) == 32, "CuPatLane: offsetPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, direction) == 40, "CuPatLane: direction moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, sounding) == 44, "CuPatLane: sounding moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatLane, nameUtf8) == 48, "CuPatLane: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPatLane) == 176, "CuPatLane: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, step) == 0, "CuPatStep: step moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, length) == 4, "CuPatStep: length moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, velocity) == 8, "CuPatStep: velocity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, repeats) == 12, "CuPatStep: repeats moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, velocityVariance) == 16, "CuPatStep: velocityVariance moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, probability) == 24, "CuPatStep: probability moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, gate) == 32, "CuPatStep: gate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatStep, offsetPpq) == 40, "CuPatStep: offsetPpq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPatStep) == 48, "CuPatStep: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatCurve, structSize) == 0, "CuPatCurve: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatCurve, kind) == 4, "CuPatCurve: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatCurve, number) == 8, "CuPatCurve: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatCurve, lane) == 12, "CuPatCurve: lane moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatCurve, steps) == 16, "CuPatCurve: steps moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatCurve, used) == 20, "CuPatCurve: used moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatCurve, nameUtf8) == 24, "CuPatCurve: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPatCurve) == 152, "CuPatCurve: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, abiVersion) == 0, "CuPatternApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, structSize) == 4, "CuPatternApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, flags) == 8, "CuPatternApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, reserved) == 12, "CuPatternApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, eventList) == CU_SERVICE_HEADER_SIZE, "CuPatternApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, trackInfo) == 24, "CuPatternApi: trackInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, patternInfo) == 32, "CuPatternApi: patternInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, laneList) == 40, "CuPatternApi: laneList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, stepList) == 48, "CuPatternApi: stepList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPatternApi, curveList) == 56, "CuPatternApi: curveList moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPatternApi) == 64, "CuPatternApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
