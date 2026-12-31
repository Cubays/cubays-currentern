/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.automation" v1 (Cubays 1.3.0): reads and writes the automation curves of the active
 * project: volume, pan and mute of a track, the sends, the parameters of inserts and instruments. Writing is part of an edit
 * of "cubays.exp.arrange", so a curve, its track and its notes can be one row of Cubase's Edit History.
 *
 *   const CuArrangeApi*    ar = cuGetArrangeApi(host);
 *   const CuAutomationApi* au = cuGetAutomationApi(host);   // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   // the volume of a track down to -20 dB over bars 5 and 6 (4/4), and what it was afterwards
 *   CuAutoTarget vol = { sizeof vol, CU_AUTO_VOLUME };
 *   CuAutoPoint  p[2] = { { 16.0 }, { 24.0 } };
 *   vol.track = track;
 *   au->valueAt(&vol, 16.0, &p[0].value);
 *   au->normOfDb(&vol, -20.0, &p[1].value);
 *   uint64_t row = 0;
 *   if (ar->begin(host, 0) == CU_ARR_OK) {
 *       au->pointsReplace(host, &vol, 16.0, 24.0, p, 2, CU_AUTO_AFTER_KEEP, NULL);
 *       ar->commit(host, "Fade the volume", &row);          // refused: ar->lastError says which call and why
 *   }
 *   // a curve does nothing while Read is off:
 *   CuAutoLane l = { sizeof l };
 *   if (au->laneInfo(&vol, &l) == CU_ARR_OK && !l.readOn) au->setSwitches(host, &vol, 1, -1);
 *
 * UI thread only (elsewhere every function answers CU_ARR_BAD_ARG). Requires a trusted symbol map, "cubays.exp.arrange",
 * "cubays.exp.mixer", "cubays.exp.chain" and every checked Cubase function it uses: NULL otherwise (all-or-nothing).
 * Everything is read from Cubase at the call.
 *
 * What a curve is. Points with a position and a value, and between two points a line (or a curved segment). Before the first
 * point the first value holds, after the last one the last, for the whole project. So two points alone on an empty curve
 * would move the value everywhere; pointsReplace therefore writes, besides yours, the points that keep the curve outside of
 * your range as it was: one 1 tick (1/480 quarter note) before the range, one 1 tick after it (on a track with linear time
 * base less where the tempo jumps), and in an empty curve one at the start of the project. Where there was no value after the
 * range, your last point gets CU_AUTO_POINT_ENDS instead. A switch or a list (CuAutoLane.stepped) keeps its value until
 * the next point and has no lines.
 *
 * Values are 0..1, as Cubase keeps them: for volume and send level the position of the fader (normOfDb and dbOfNorm; a line
 * is straight in fader position, not in dB), pan 0.5 + pan / 200 (0.5 is the center), a switch 0 or 1, a parameter the
 * plug-in's normalized value. Read back they differ from what you wrote by less than 1e-7.
 *
 * Positions are quarter notes from the start of the project, as in "cubays.exp.arrange", also on tracks with linear time base.
 *
 * Undo. Undo of the row takes the points back, exactly, and gives those that were replaced back. When the row held the first
 * points of a curve, Cubase also puts the value back where it was before the edit, in one of the next UI turns, not at once
 * (not while a modulator moves it). While Cubase plays with Write on, that counts as a move of the value and is recorded, as
 * after any Undo of the user; and rowUndo answers CU_ARR_FAILED while Cubase records automation. Making the lane of a curve is
 * no Edit History entry: after an undo, a refusal or an abort an empty lane stays, hidden, without any effect; Cubase leaves
 * the same.
 * Put back without Undo: keep pointList of the whole curve before you write (0 to the end of the project), and write what it
 * gave between CuAutoWritten.fromPpq and .toPpq there again with CU_AUTO_AFTER_NOTHING.
 *
 * Read and Write belong to the device the value is of (the channel, the send, the plug-in), not to one curve, and are in no
 * history. With Read off a curve has no effect. A row that is undone leaves them: put them back yourself.
 *
 * "trackContent" of "cubays.exp.arrange" counts every curve with points as the user's, also yours: compare pointList with what
 * you wrote.
 *
 * Not in here: MIDI controller lanes (controllers of a part: "cubays.exp.arrange"), trim curves.
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_arrange.h>
#include <cubays/service_plugins.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_AUTOMATION_NAME "cubays.exp.automation"
#define CU_AUTOMATION_API_VERSION 1

#define CU_AUTO_POINTS_MAX 20000   /* points one pointsReplace takes */

/* Every function answers CuArrStatus values, and these: */
enum {
    CU_AUTO_CANNOT    = -40, /* Cubase does not automate this value, or has no place for its curve on this track */
    CU_AUTO_WRITING   = -41, /* Cubase is writing this curve right now (Write is on and the project plays) */
    CU_AUTO_NO_CURVES = -42, /* curved segments cannot be written on this build (CuAutomationApi.flags), and one is asked
                                for or would be cut by the range */
    CU_AUTO_NO_VALUE  = -43  /* valueAt: there is no value at this position (CuAutoLane.openEnds, CU_AUTO_POINT_ENDS) */
};

typedef enum CuAutoKind {
    CU_AUTO_VOLUME     = 1,
    CU_AUTO_PAN        = 2,
    CU_AUTO_MUTE       = 3,
    CU_AUTO_SEND_LEVEL = 4,
    CU_AUTO_SEND_ON    = 5,
    CU_AUTO_PARAMETER  = 6         /* of a plug-in: insert, instrument, strip module, EQ, Pre section */
} CuAutoKind;

typedef struct CuAutoTarget {
    uint32_t   structSize;
    int32_t    kind;               /* CuAutoKind */
    CuDeviceId device;             /* the channel ("cubays.exp.mixer"), or 0 and `track`; CU_AUTO_PARAMETER: the plug-in
                                      ("cubays.exp.plugins") */
    int32_t    number;             /* the send, 0 = first; else 0 */
    uint32_t   paramId;            /* CU_AUTO_PARAMETER: the VST3 ParamID; else 0 */
    CuTrack    track;              /* only looked at when device is 0: the channel of this track. Also one that trackCreate has
                                      just made in the same edit, for which "cubays.exp.mixer" has no channel yet */
} CuAutoTarget;

typedef struct CuAutoLane {
    uint32_t structSize;
    int32_t  exists;               /* 0: Cubase has no lane for it yet; then there are no points */
    int32_t  points;
    int32_t  stepped;              /* 1: the value jumps from point to point (a switch or a list), 0: it moves in between */
    int32_t  readOn, writeOn;      /* of the device the value is of */
    int32_t  writable;             /* CU_ARR_OK: pointsReplace can write it now as far as the curve goes; else what it would
                                      answer (CU_AUTO_CANNOT, CU_AUTO_WRITING, CU_ARR_LOCKED, ..) */
    int32_t  openEnds;             /* 1: "Virgin Territory" is on in Cubase: an empty curve has no value, and what pointsReplace
                                      writes into one leaves the parts outside of the range without a value too */
    uint32_t combined;             /* CU_AUTO_COMBINED_*: what Cubase adds to this curve */
    int32_t  muted;                /* 1: the lane is muted in the Track List: the curve has no effect, also with Read on */
    double   value;                /* the present value, 0..1 */
} CuAutoLane;
enum {
    CU_AUTO_COMBINED_TRIM = 1u << 0    /* a trim curve: what is heard is the sum of both. A VCA fader's part is not told here */
};

typedef struct CuAutoPoint {
    double   ppq;
    double   value;                /* 0..1 */
    float    curveX, curveY;       /* the segment to the next point: its control point, 0..1 of the way in time and in value;
                                      0.5, 0.5 is a line */
    float    curveWeight;          /* how much it pulls, above 0; 1 = as Cubase draws it */
    uint32_t flags;                /* CU_AUTO_POINT_* */
} CuAutoPoint;
enum {
    CU_AUTO_POINT_CURVED = 1u << 0,    /* else curve* is 0 and not looked at. Cubase keeps about 160 KB for every different
                                          (curveX, curveY, curveWeight) until it quits: use few, rounded numbers */
    CU_AUTO_POINT_ENDS   = 1u << 1     /* no value after this point until the next one */
};

/* pointsReplace: what holds after the range */
typedef enum CuAutoAfter {
    CU_AUTO_AFTER_KEEP    = 0,     /* what was there before: the old curve, or the value of an empty curve */
    CU_AUTO_AFTER_HOLD    = 1,     /* your last value, up to the next point after the range */
    CU_AUTO_AFTER_NOTHING = 2      /* only your points are written, none around them, also not before the range */
} CuAutoAfter;

typedef struct CuAutoWritten {
    uint32_t structSize;
    int32_t  removed;              /* points taken out */
    int32_t  added;                /* points put in: yours and the ones around them */
    int32_t  laneMade;             /* 1: the curve had no lane before */
    double   fromPpq, toPpq;       /* every point that was taken out or put in lies in here; may be wider than your range */
    double   valueBefore;          /* the value before the edit: what an undo of the first points of a curve goes back to */
} CuAutoWritten;

typedef struct CuAutomationApi {
    uint32_t abiVersion;           /* CU_AUTOMATION_API_VERSION */
    uint32_t structSize;           /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuAutomationApi, api, fn) */
    uint32_t flags;                /* CU_AUTO_CAN_CURVE */
    uint32_t reserved;             /* 0 */

    /* ---- reading: makes no lane ---- */
    int (*laneInfo)(const CuAutoTarget* target, CuAutoLane* out);
    /* The curves of a track with at least one point: how many there are; the first `cap` go to `out` (out[0].structSize set
     * by you). *others (may be NULL): curves with points this service has no CuAutoTarget for (MIDI controllers ..). */
    int (*laneList)(CuTrack track, CuAutoTarget* out, int cap, int* others);
    /* The points from `fromPpq` to `toPpq`, both included: how many there are; the first `cap` go to `out` (NULL with 0). */
    int (*pointList)(const CuAutoTarget* target, double fromPpq, double toPpq, CuAutoPoint* out, int cap);
    /* The value the curve gives at a position; without points the present value. */
    int (*valueAt)(const CuAutoTarget* target, double ppq, double* out);
    /* CU_AUTO_VOLUME and CU_AUTO_SEND_LEVEL of an audio channel; CU_MIX_SILENCE_DB is 0. Else CU_ARR_WRONG_KIND. */
    int (*normOfDb)(const CuAutoTarget* target, double db, double* out);
    int (*dbOfNorm)(const CuAutoTarget* target, double norm, double* out);

    /* ---- writing: between begin and commit of "cubays.exp.arrange" ---- */
    /* Takes out the points from `fromPpq` to `toPpq`, both included, and writes these (rising positions, inside the range).
     * count 0 only takes out. A curved segment the range cuts is split, its remaining part keeps its shape. What an edit is
     * refused for, and how, is said at begin in service_arrange.h; the edit is then taken back as a whole. `after`: CuAutoAfter.
     * `out`: may be NULL. */
    int (*pointsReplace)(const CuHost* self, const CuAutoTarget* target, double fromPpq, double toPpq, const CuAutoPoint* points,
                         int count, int after, CuAutoWritten* out);

    /* ---- the switches: no edit needed, takes effect at once ---- */
    /* Read and Write of the device the value is of: 0, 1, or -1 to leave it. Cubase couples them: Write on switches Read on
     * too, Read off switches Write off too. For a channel this is also Read and Write of its inserts and sends. */
    int (*setSwitches)(const CuHost* self, const CuAutoTarget* target, int readOn, int writeOn);
} CuAutomationApi;

/* CuAutomationApi.flags */
enum { CU_AUTO_CAN_CURVE = 1u << 0 };   /* CU_AUTO_POINT_CURVED can be written */

/* The running core's "cubays.exp.automation" v1, or NULL. Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuAutomationApi* cuGetAutomationApi(const CuHost* host)
{
    const CuAutomationApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuAutomationApi*)host->service(host, CU_SVC_AUTOMATION_NAME, CU_AUTOMATION_API_VERSION);
    if (!api || api->abiVersion != CU_AUTOMATION_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoTarget, structSize) == 0, "CuAutoTarget: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoTarget, kind) == 4, "CuAutoTarget: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoTarget, device) == 8, "CuAutoTarget: device moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoTarget, number) == 16, "CuAutoTarget: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoTarget, paramId) == 20, "CuAutoTarget: paramId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoTarget, track) == 24, "CuAutoTarget: track moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAutoTarget) == 32, "CuAutoTarget: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, structSize) == 0, "CuAutoLane: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, exists) == 4, "CuAutoLane: exists moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, points) == 8, "CuAutoLane: points moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, stepped) == 12, "CuAutoLane: stepped moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, readOn) == 16, "CuAutoLane: readOn moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, writeOn) == 20, "CuAutoLane: writeOn moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, writable) == 24, "CuAutoLane: writable moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, openEnds) == 28, "CuAutoLane: openEnds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, combined) == 32, "CuAutoLane: combined moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, muted) == 36, "CuAutoLane: muted moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoLane, value) == 40, "CuAutoLane: value moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAutoLane) == 48, "CuAutoLane: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoPoint, ppq) == 0, "CuAutoPoint: ppq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoPoint, value) == 8, "CuAutoPoint: value moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoPoint, curveX) == 16, "CuAutoPoint: curveX moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoPoint, curveY) == 20, "CuAutoPoint: curveY moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoPoint, curveWeight) == 24, "CuAutoPoint: curveWeight moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoPoint, flags) == 28, "CuAutoPoint: flags moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAutoPoint) == 32, "CuAutoPoint: fixed layout, never grows");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoWritten, structSize) == 0, "CuAutoWritten: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoWritten, removed) == 4, "CuAutoWritten: removed moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoWritten, added) == 8, "CuAutoWritten: added moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoWritten, laneMade) == 12, "CuAutoWritten: laneMade moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoWritten, fromPpq) == 16, "CuAutoWritten: fromPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoWritten, toPpq) == 24, "CuAutoWritten: toPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutoWritten, valueBefore) == 32, "CuAutoWritten: valueBefore moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAutoWritten) == 40, "CuAutoWritten: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, abiVersion) == 0, "CuAutomationApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, structSize) == 4, "CuAutomationApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, flags) == 8, "CuAutomationApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, reserved) == 12, "CuAutomationApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, laneInfo) == CU_SERVICE_HEADER_SIZE, "CuAutomationApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, laneList) == 24, "CuAutomationApi: laneList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, pointList) == 32, "CuAutomationApi: pointList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, valueAt) == 40, "CuAutomationApi: valueAt moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, normOfDb) == 48, "CuAutomationApi: normOfDb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, dbOfNorm) == 56, "CuAutomationApi: dbOfNorm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, pointsReplace) == 64, "CuAutomationApi: pointsReplace moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAutomationApi, setSwitches) == 72, "CuAutomationApi: setSwitches moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAutomationApi) == 80, "CuAutomationApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
