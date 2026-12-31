/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.expression" v1 (Cubays 1.3.0): how a note is played. Reads and writes Note Expression
 * (curves that belong to one note), expression maps and the articulations a map offers. Writing is part of an edit of
 * "cubays.exp.arrange", so notes and their expression are one row of Cubase's Edit History.
 *
 *   const CuArrangeApi*    ar = cuGetArrangeApi(host);
 *   const CuExpressionApi* ex = cuGetExpressionApi(host);   // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   // a note that swells over two beats, and the second one of the part staccato
 *   CuExprKey   volume = { CU_EXPR_VST3, 0 };               // what the instrument calls it: ex->expressionList(track, ..)
 *   CuExprPoint p[2] = { { 0.0, 0.1, CU_EXPR_POINT_RAMP }, { 2.0, 0.25 } };
 *   if (ar->begin(host, 0) == CU_ARR_OK) {
 *       ex->curveSet(host, part, notes[0], &volume, p, 2);
 *       ex->articulationSet(host, part, &notes[1], 1, staccato);   // its number in ex->articulationList(..)
 *       ar->commit(host, "Swell", &row);                           // refused: ar->lastError says which call and why
 *   }
 *
 * UI thread only (elsewhere every function answers CU_ARR_BAD_ARG). Requires a trusted symbol map, "cubays.exp.arrange" and
 * every checked Cubase function it uses: NULL otherwise (all-or-nothing). Everything is read from Cubase at the call.
 *
 * NOTE EXPRESSION. A curve of points for one expression of one note. A point holds its value until the next one: Cubase has no
 * lines between them. CU_EXPR_POINT_RAMP asks for a line to the next point; it is written as Cubase's own line tool does, a
 * point every 10 ms, and curveGet gives these points back. A single point at 0 is what Cubase calls a one-shot: one value for
 * the whole note.
 * Positions are quarter notes from the start of the note, so a curve goes with its note when that is moved or copied. They reach
 * to the end of its release part (CuExprNote.releasePpq): the time after the end of the note in which a curve still acts on what
 * rings on.
 * Which expression it is says a CuExprKey. The instrument on the track names its own (expressionList, CU_EXPR_VST3); of the other
 * kinds, which are MIDI, any can be written, and it depends on the instrument what it does with them for a single note. An MPE
 * instrument takes pitch bend, aftertouch and controller 74.
 * Values are 0..1. Of the MIDI kinds 0.5 is the middle (64 of 127; no pitch bend). Of the VST3 ones each instrument decides,
 * except for those with a fixed meaning: number 0 is volume (dB = 20 log10(4 * value), 0.25 is 0 dB), 1 pan (0.5 the center),
 * 2 tuning (0.5 + semitones / 240).
 *
 * EXPRESSION MAPS. A map says how the articulations of a sound library are reached. A project keeps its maps in a list, each with
 * a name of its own; a MIDI or instrument track uses one or none. A map is named by that name here. It offers articulations
 * (articulationList), each in a group: of one group one holds at a time, those of different groups go together ("legato" and
 * "accent"). Its slots (slotList) say what Cubase sends for which articulations.
 *
 * ARTICULATIONS are of two kinds, and the map says which one each is (CuExprArticulation.isDirection):
 *  - an attribute belongs to a note, is only for that note and goes with it: articulationSet;
 *  - a direction stands in the part at a position and holds for every note from there on, until the next one of its group, also
 *    into the following parts of the track: directionSet writes one for a range and takes care of what comes after it.
 * Both need the map on the track: without one nothing can be set and nothing is told. When a track gets another map, the notes
 * and parts keep what is written in them, and what the new map has too goes on.
 *
 * Undo of the row takes all of it back, also a map loaded or given to a track. Cubase itself has no Undo for the map of a track:
 * the Undo of your row puts the one before back only if the track still has yours. This part of the row is your mod's: once the mod
 * was unloaded, Undo and Redo leave the map of the track as it is, and the one before does not come back.
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_arrange.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_EXPRESSION_NAME "cubays.exp.expression"
#define CU_EXPRESSION_API_VERSION 1

#define CU_EXPR_POINTS_MAX 20000   /* points of one curve, those of its ramps counted */

/* Every function answers CuArrStatus values, and these: */
enum {
    CU_EXPR_NO_MAP       = -60,    /* the track has no expression map, or the project has none with this name */
    CU_EXPR_OTHER_SORT   = -61,    /* articulationSet with a direction, or directionSet with an attribute */
    CU_EXPR_NOT_A_MAP    = -62     /* mapLoad: the file is not there or holds no expression map */
};

/* ---- Note Expression ---- */
typedef enum CuExprKind {
    CU_EXPR_CC            = 1,     /* number: the controller, 0..127 */
    CU_EXPR_PITCH_BEND    = 2,     /* these three without a number: 0 */
    CU_EXPR_AFTERTOUCH    = 3,
    CU_EXPR_POLY_PRESSURE = 4,
    CU_EXPR_VST3          = 5      /* number: the VST3 NoteExpressionTypeID, as expressionList gives it */
} CuExprKind;

typedef struct CuExprKey {
    int32_t kind;                  /* CuExprKind */
    int32_t number;
} CuExprKey;

typedef struct CuExprInfo {
    uint32_t  structSize;
    uint32_t  flags;               /* CU_EXPR_BIPOLAR, .. */
    CuExprKey key;
    double    defaultValue;        /* what a note has without a curve */
    int32_t   steps;               /* 0: continuous, 1: a switch, n: n + 1 values */
    int32_t   reserved;            /* 0 */
    char      nameUtf8[128];       /* NUL-terminated, cut at a character, as all names here */
    char      shortUtf8[64];
    char      unitUtf8[32];
} CuExprInfo;
enum {
    CU_EXPR_BIPOLAR  = 1u << 0,    /* 0.5 is the middle */
    CU_EXPR_ONE_SHOT = 1u << 1,    /* the instrument takes one value, at the start of the note */
    CU_EXPR_ABSOLUTE = 1u << 2     /* takes the place of the instrument's value, else it is added to it */
};

typedef struct CuExprPoint {
    double   ppq;                  /* from the start of the note */
    double   value;                /* 0..1 */
    uint32_t flags;                /* CU_EXPR_POINT_RAMP; read: 0 */
    uint32_t reserved;             /* 0 */
} CuExprPoint;
enum {
    CU_EXPR_POINT_RAMP = 1u << 0   /* in a line to the next point; the last point has none */
};

typedef struct CuExprUsed {
    CuExprKey key;
    int32_t   points;
    int32_t   oneShot;             /* 1: a single point at 0 */
} CuExprUsed;

typedef struct CuExprNote {
    uint32_t structSize;
    int32_t  expressions;          /* how many curves it has: curveList */
    double   lengthPpq;
    double   releasePpq;           /* its release part, from the end of the note on */
} CuExprNote;

/* ---- expression maps ---- */
typedef struct CuExprMap {
    uint32_t structSize;
    int32_t  articulations;
    int32_t  slots;
    int32_t  reserved;             /* 0 */
    char     nameUtf8[256];
} CuExprMap;

typedef struct CuExprArticulation {
    uint32_t structSize;
    int32_t  number;               /* its place in the map, from 0; another one once the user has changed the map */
    int32_t  group;                /* from 0 */
    int32_t  isDirection;          /* 1: direction, 0: attribute of a note */
    char     nameUtf8[128];        /* what the map calls it */
    char     textUtf8[64];         /* what is written in the score, "": a symbol */
    char     groupUtf8[64];        /* name of the group, "": none */
} CuExprArticulation;

typedef struct CuExprMessage { uint8_t status, data1, data2, reserved; } CuExprMessage;   /* status without the channel */

#define CU_EXPR_SLOT_ARTICULATIONS 16
#define CU_EXPR_SLOT_MESSAGES 16
typedef struct CuExprSlot {
    uint32_t structSize;
    int32_t  number;               /* from 0; the first one that is no add-on plays when no other does */
    int32_t  isAddOn;              /* 1: comes on top of another slot instead of taking its place */
    int32_t  color;                /* its colour as the map has it, a number */
    int32_t  remoteKey;            /* the key that switches to it, 0..127, -1: none */
    int32_t  remoteIsProgram;      /* 1: remoteKey is a program number */
    int32_t  articulationCount;    /* the articulations it stands for; the first CU_EXPR_SLOT_ARTICULATIONS of them: */
    int32_t  articulations[CU_EXPR_SLOT_ARTICULATIONS];
    /* what becomes of a note played with it */
    int32_t  channel;              /* 0..15, -1: stays */
    int32_t  transpose;            /* semitones */
    int32_t  minPitch, maxPitch;
    int32_t  minVelocity, maxVelocity;
    int32_t  reserved;             /* 0 */
    double   velocityFactor, lengthFactor;
    int32_t  messageCount;         /* sent before the note, for example a key switch (status 0x90); the first CU_EXPR_SLOT_MESSAGES: */
    CuExprMessage messages[CU_EXPR_SLOT_MESSAGES];
    char     nameUtf8[124];
} CuExprSlot;

typedef struct CuExprDirection {
    double   ppq;                  /* in the project */
    int32_t  number;               /* of the articulation, -1: the group ends here */
    int32_t  group;
} CuExprDirection;

typedef struct CuExpressionApi {
    uint32_t abiVersion;           /* CU_EXPRESSION_API_VERSION */
    uint32_t structSize;           /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuExpressionApi, api, fn) */
    uint32_t flags;                /* 0 */
    uint32_t reserved;             /* 0 */

    /* ---- reading ----
     * A function that lists answers how many there are; the first `cap` go to `out`. Where the struct has a structSize, set
     * out[0].structSize; the others follow at that distance. */
    /* What the instrument of the track offers (CU_EXPR_VST3); 0: it has no list of its own, or there is none. */
    int (*expressionList)(CuTrack track, CuExprInfo* out, int cap);
    int (*noteInfo)(CuArrPartId part, CuArrNoteId note, CuExprNote* out);
    int (*curveList)(CuArrPartId part, CuArrNoteId note, CuExprUsed* out, int cap);
    /* In the order of their positions. */
    int (*curveGet)(CuArrPartId part, CuArrNoteId note, const CuExprKey* key, CuExprPoint* out, int cap);

    int (*mapList)(CuExprMap* out, int cap);                             /* those of the project */
    int (*mapOfTrack)(CuTrack track, CuExprMap* out);                    /* CU_EXPR_NO_MAP: none */
    int (*articulationList)(const char* mapUtf8, CuExprArticulation* out, int cap);
    int (*slotList)(const char* mapUtf8, CuExprSlot* out, int cap);

    /* The numbers of the articulations a note has itself. */
    int (*noteArticulations)(CuArrPartId part, CuArrNoteId note, int32_t* out, int cap);
    /* The directions written in a part. What holds at its start may stand in an earlier part of the track. */
    int (*directionList)(CuArrPartId part, CuExprDirection* out, int cap);

    /* ---- editing: between begin and commit of "cubays.exp.arrange" ----
     * What an edit is refused for, and how, is said at begin in service_arrange.h; the edit is then taken back as a whole. */
    /* Writes the curve of one expression in place of the one there is; count 0 takes it away. Points at one position: the last one
     * counts. */
    int (*curveSet)(const CuHost* self, CuArrPartId part, CuArrNoteId note, const CuExprKey* key, const CuExprPoint* points, int count);
    /* Every curve of the note. */
    int (*curvesDelete)(const CuHost* self, CuArrPartId part, CuArrNoteId note);
    /* The points stay, also those after the new end. */
    int (*releaseSet)(const CuHost* self, CuArrPartId part, CuArrNoteId note, double releasePpq);

    /* Reads a map file (.expressionmap) into the project. `out` (may be NULL): what it is called there. A map that is there already
     * is not added again, one with a name that is taken gets a number behind it. */
    int (*mapLoad)(const CuHost* self, const char* pathUtf8, CuExprMap* out);
    /* NULL: the track has none from now on. */
    int (*mapSet)(const CuHost* self, CuTrack track, const char* mapUtf8);

    /* On these notes, in place of the one of the same group they have. */
    int (*articulationSet)(const CuHost* self, CuArrPartId part, const CuArrNoteId* notes, int count, int32_t number);
    /* Takes those of a group off these notes, -1: of every group. Directions stay. */
    int (*articulationClear)(const CuHost* self, CuArrPartId part, const CuArrNoteId* notes, int count, int32_t group);
    /* The direction holds from `fromPpq` until `toPpq`, both in the project and in the part; the directions of its group in between
     * go. After `toPpq` holds what held there before, or none of the group. With `toPpq` at the end of the part directionList shows
     * the change one tick (1/480) before it: Cubase would not play one at the end itself.
     * Directions of the other parts of the track count wherever they stand, also where a part hides them, but not those of muted
     * parts. CU_ARR_FAILED: one in a later part would count in the range, and nothing written here helps against it. */
    int (*directionSet)(const CuHost* self, CuArrPartId part, int32_t number, double fromPpq, double toPpq);
    /* The same with none of the group in the range. */
    int (*directionClear)(const CuHost* self, CuArrPartId part, int32_t group, double fromPpq, double toPpq);
} CuExpressionApi;

/* The running core's "cubays.exp.expression" v1, or NULL. Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuExpressionApi* cuGetExpressionApi(const CuHost* host)
{
    const CuExpressionApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuExpressionApi*)host->service(host, CU_SVC_EXPRESSION_NAME, CU_EXPRESSION_API_VERSION);
    if (!api || api->abiVersion != CU_EXPRESSION_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprKey, kind) == 0, "CuExprKey: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprKey, number) == 4, "CuExprKey: number moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprKey) == 8, "CuExprKey: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, structSize) == 0, "CuExprInfo: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, flags) == 4, "CuExprInfo: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, key) == 8, "CuExprInfo: key moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, defaultValue) == 16, "CuExprInfo: defaultValue moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, steps) == 24, "CuExprInfo: steps moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, reserved) == 28, "CuExprInfo: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, nameUtf8) == 32, "CuExprInfo: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, shortUtf8) == 160, "CuExprInfo: shortUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprInfo, unitUtf8) == 224, "CuExprInfo: unitUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprInfo) == 256, "CuExprInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprPoint, ppq) == 0, "CuExprPoint: ppq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprPoint, value) == 8, "CuExprPoint: value moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprPoint, flags) == 16, "CuExprPoint: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprPoint, reserved) == 20, "CuExprPoint: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprPoint) == 24, "CuExprPoint: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprUsed, key) == 0, "CuExprUsed: key moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprUsed, points) == 8, "CuExprUsed: points moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprUsed, oneShot) == 12, "CuExprUsed: oneShot moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprUsed) == 16, "CuExprUsed: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprNote, structSize) == 0, "CuExprNote: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprNote, expressions) == 4, "CuExprNote: expressions moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprNote, lengthPpq) == 8, "CuExprNote: lengthPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprNote, releasePpq) == 16, "CuExprNote: releasePpq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprNote) == 24, "CuExprNote: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMap, structSize) == 0, "CuExprMap: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMap, articulations) == 4, "CuExprMap: articulations moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMap, slots) == 8, "CuExprMap: slots moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMap, reserved) == 12, "CuExprMap: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMap, nameUtf8) == 16, "CuExprMap: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprMap) == 272, "CuExprMap: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprArticulation, structSize) == 0, "CuExprArticulation: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprArticulation, number) == 4, "CuExprArticulation: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprArticulation, group) == 8, "CuExprArticulation: group moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprArticulation, isDirection) == 12, "CuExprArticulation: isDirection moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprArticulation, nameUtf8) == 16, "CuExprArticulation: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprArticulation, textUtf8) == 144, "CuExprArticulation: textUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprArticulation, groupUtf8) == 208, "CuExprArticulation: groupUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprArticulation) == 272, "CuExprArticulation: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMessage, status) == 0, "CuExprMessage: status moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMessage, data1) == 1, "CuExprMessage: data1 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMessage, data2) == 2, "CuExprMessage: data2 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprMessage, reserved) == 3, "CuExprMessage: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprMessage) == 4, "CuExprMessage: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, structSize) == 0, "CuExprSlot: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, number) == 4, "CuExprSlot: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, isAddOn) == 8, "CuExprSlot: isAddOn moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, color) == 12, "CuExprSlot: color moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, remoteKey) == 16, "CuExprSlot: remoteKey moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, remoteIsProgram) == 20, "CuExprSlot: remoteIsProgram moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, articulationCount) == 24, "CuExprSlot: articulationCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, articulations) == 28, "CuExprSlot: articulations moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, channel) == 92, "CuExprSlot: channel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, transpose) == 96, "CuExprSlot: transpose moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, minPitch) == 100, "CuExprSlot: minPitch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, maxPitch) == 104, "CuExprSlot: maxPitch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, minVelocity) == 108, "CuExprSlot: minVelocity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, maxVelocity) == 112, "CuExprSlot: maxVelocity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, reserved) == 116, "CuExprSlot: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, velocityFactor) == 120, "CuExprSlot: velocityFactor moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, lengthFactor) == 128, "CuExprSlot: lengthFactor moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, messageCount) == 136, "CuExprSlot: messageCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, messages) == 140, "CuExprSlot: messages moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprSlot, nameUtf8) == 204, "CuExprSlot: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprSlot) == 328, "CuExprSlot: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprDirection, ppq) == 0, "CuExprDirection: ppq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprDirection, number) == 8, "CuExprDirection: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExprDirection, group) == 12, "CuExprDirection: group moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExprDirection) == 16, "CuExprDirection: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, abiVersion) == 0, "CuExpressionApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, structSize) == 4, "CuExpressionApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, flags) == 8, "CuExpressionApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, reserved) == 12, "CuExpressionApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, expressionList) == CU_SERVICE_HEADER_SIZE, "CuExpressionApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, noteInfo) == 24, "CuExpressionApi: noteInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, curveList) == 32, "CuExpressionApi: curveList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, curveGet) == 40, "CuExpressionApi: curveGet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, mapList) == 48, "CuExpressionApi: mapList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, mapOfTrack) == 56, "CuExpressionApi: mapOfTrack moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, articulationList) == 64, "CuExpressionApi: articulationList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, slotList) == 72, "CuExpressionApi: slotList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, noteArticulations) == 80, "CuExpressionApi: noteArticulations moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, directionList) == 88, "CuExpressionApi: directionList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, curveSet) == 96, "CuExpressionApi: curveSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, curvesDelete) == 104, "CuExpressionApi: curvesDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, releaseSet) == 112, "CuExpressionApi: releaseSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, mapLoad) == 120, "CuExpressionApi: mapLoad moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, mapSet) == 128, "CuExpressionApi: mapSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, articulationSet) == 136, "CuExpressionApi: articulationSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, articulationClear) == 144, "CuExpressionApi: articulationClear moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, directionSet) == 152, "CuExpressionApi: directionSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuExpressionApi, directionClear) == 160, "CuExpressionApi: directionClear moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuExpressionApi) == 168, "CuExpressionApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
