/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.modifiers" v1 (Cubays 1.3.0): the MIDI Modifiers of a track, which change what is heard of
 * its notes and leave the notes as they are.
 *
 *   const CuModifiersApi* m = cuGetModifiersApi(host);     // UI thread, e.g. CubaysModMain; NULL on an older core
 *   CuModifiers is = { sizeof is };
 *   if (!CU_SVC_HAS_FN(CuModifiersApi, m, get) || m->get(track, 0, &is) != CU_MODIFIERS_OK) return;     // e.g. an audio track
 *   if (is.on && is.changes) ...                           // the notes are not what is heard: is.transpose, is.velocityPercent ..
 *
 *   CuModifiers want = { sizeof want, CU_MODIFIERS_TRANSPOSE };
 *   want.transpose = -12;
 *   m->set(host, track, 0, &want, 0, &is);                 // `is`: what the track has now
 *
 * They are written as the Inspector writes them, so there is no row in the Edit History, and Edit > Undo does not take them back:
 * keep what `get` gave and set it again. Of an instrument track Cubase puts some of them into the MixConsole
 * History, one row "MIDI Modifiers / " for each `set`. That row is not all of it, and its Undo and Redo lose ends of a random or a
 * range; the rows after a change by hand are the same.
 *
 * A MIDI, instrument, sampler or drum track has them. An instrument stack has three for each of its layers, and none for itself;
 * the tracks in it have their own. All functions are UI-thread-only. sdk/docs/MODS.md, "cubays.exp.modifiers".
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_MODIFIERS_NAME "cubays.exp.modifiers"
#define CU_MODIFIERS_API_VERSION 1u

typedef enum CuModifiersStatus {
    CU_MODIFIERS_OK           =  0,
    CU_MODIFIERS_BAD_ARG      = -1,  /* also: not the UI thread, or `self` is gone */
    CU_MODIFIERS_NO_PROJECT   = -2,
    CU_MODIFIERS_GONE         = -3,  /* the track is not in the active project */
    CU_MODIFIERS_WRONG_KIND   = -4,  /* this kind of track has none; also an instrument track that is disabled, a stack asked without a
                                        layer, and a layer no track plays */
    CU_MODIFIERS_OUT_OF_RANGE = -5,  /* a value Cubase would not take as it is, see CuModifiers. Nothing was written */
    CU_MODIFIERS_BUSY         = -6,  /* a dialog or a list is open, an Undo runs, or the keys are held with which Cubase writes to every
                                        selected track: try again. Nothing was written */
    CU_MODIFIERS_NOT_HELD     = -7,  /* written, but Cubase holds another value now: `out` has it */
    CU_MODIFIERS_FAULT        = -8   /* Cubase faulted while the values were read; the log says where. A fault while they are written
                                        ends your mod's call, as in every service, and some may be written then */
} CuModifiersStatus;

/* CuModifiersRandom.target: what the random number is added to */
enum {
    CU_MODIFIERS_RANDOM_OFF      = 0,
    CU_MODIFIERS_RANDOM_POSITION = 1,
    CU_MODIFIERS_RANDOM_PITCH    = 2,
    CU_MODIFIERS_RANDOM_VELOCITY = 3,
    CU_MODIFIERS_RANDOM_LENGTH   = 4
};
/* CuModifiersRange.target */
enum {
    CU_MODIFIERS_RANGE_OFF             = 0,
    CU_MODIFIERS_RANGE_VELOCITY_LIMIT  = 1,  /* a velocity outside becomes the nearest one inside */
    CU_MODIFIERS_RANGE_VELOCITY_FILTER = 2,  /* a note with a velocity outside is not played */
    CU_MODIFIERS_RANGE_NOTE_LIMIT      = 3,  /* a pitch below goes up by octaves until it is inside, one above goes down by one octave; where
                                                that is not inside, it becomes the middle of the range: 36 .. 60 makes 48 of 90 */
    CU_MODIFIERS_RANGE_NOTE_FILTER     = 4   /* a note with a pitch outside is not played */
};

typedef struct CuModifiersRandom {
    int32_t target;           /* CU_MODIFIERS_RANDOM_* */
    int32_t min;              /* not above max. Position and length: milliseconds, -500 .. 500. Pitch: semitones, velocity: steps of
                                 1 .. 127, both -120 .. 120 */
    int32_t max;
} CuModifiersRandom;

typedef struct CuModifiersRange {
    int32_t target;           /* CU_MODIFIERS_RANGE_* */
    int32_t min;              /* a velocity 1 .. 127 or a pitch 0 .. 127, by target; not above max */
    int32_t max;
} CuModifiersRange;

/* CuModifiers.fields. For `set`, which of the values count. From `get`, which there are: all of them for a track, for a layer of a
 * stack CU_MODIFIERS_OF_LAYER. */
enum {
    CU_MODIFIERS_ON        = 1u << 0,
    CU_MODIFIERS_TRANSPOSE = 1u << 1,
    CU_MODIFIERS_VEL_SHIFT = 1u << 2,
    CU_MODIFIERS_VEL_COMP  = 1u << 3,
    CU_MODIFIERS_LEN_COMP  = 1u << 4,
    CU_MODIFIERS_RANDOM_1  = 1u << 5,        /* target, min and max together, as the three below */
    CU_MODIFIERS_RANDOM_2  = 1u << 6,
    CU_MODIFIERS_RANGE_1   = 1u << 7,
    CU_MODIFIERS_RANGE_2   = 1u << 8,
    CU_MODIFIERS_ALL       = (1u << 9) - 1,
    CU_MODIFIERS_OF_LAYER  = (1u << 1) | (1u << 7) | (1u << 8)
};

/* In the order in which Cubase applies them to a note. */
typedef struct CuModifiers {
    uint32_t structSize;
    uint32_t fields;          /* CU_MODIFIERS_ON .. */
    int32_t  on;              /* 0: the section is bypassed and none of the values below is heard. A layer: always 1 */
    int32_t  changes;         /* read only. 1: at least one value is not as on a new track, also one that Cubase shows elsewhere */
    int32_t  transpose;       /* semitones, -127 .. 127 */
    int32_t  velocityShift;   /* added to each velocity, -126 .. 126; the result stays in 1 .. 127 */
    double   velocityPercent; /* Velocity Compression: each velocity times this, after the shift. 1 .. 1000 in steps of 0.1; 100: as it is */
    double   lengthPercent;   /* Length Compression: the same for the length of each note */
    CuModifiersRandom random[2];
    CuModifiersRange  range[2];
} CuModifiers;

typedef struct CuModifiersApi {
    uint32_t abiVersion;             /* CU_MODIFIERS_API_VERSION */
    uint32_t structSize;             /* guard each function with CU_SVC_HAS_FN(CuModifiersApi, api, fn) */
    uint32_t flags;                  /* 0 */
    uint32_t reserved;               /* 0 */

    /* What a track has. `layer` 0: the track itself; 1 .. 8, for the handle of an instrument stack: one of its layers
     * (CuArrTrack.layer of "cubays.exp.arrange"), which has a transpose, a key range (range[0], CU_MODIFIERS_RANGE_NOTE_FILTER)
     * and a velocity range (range[1], CU_MODIFIERS_RANGE_VELOCITY_FILTER) for the notes on the stack. The ranges look at a note as it
     * is written, in front of the transpose. The modifiers of a track in the stack are for its own notes, not for those of the stack. */
    int (*get)(CuTrack track, int32_t layer, CuModifiers* out);
    /* Writes the values `want->fields` names, as the Inspector does; when one of them cannot be taken, none. Only this track changes, also
     * with Q-Link on. A value that is there already is not written.
     * `flags` CU_MODIFIERS_CHECK_ONLY: only whether it would. `out` (NULL: not wanted): what the track has after it. */
    int (*set)(const CuHost* self, CuTrack track, int32_t layer, const CuModifiers* want, uint32_t flags, CuModifiers* out);
} CuModifiersApi;

#define CU_MODIFIERS_CHECK_ONLY 1u   /* `set`: writes nothing */

/* The service table, or NULL: the core is older, or it does not work on this Cubase build. */
static inline const CuModifiersApi* cuGetModifiersApi(const CuHost* host)
{
    const CuModifiersApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuModifiersApi*)host->service(host, CU_SVC_MODIFIERS_NAME, CU_MODIFIERS_API_VERSION);
    if (!api || api->abiVersion != CU_MODIFIERS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiersApi, abiVersion) == 0, "CuModifiersApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiersApi, structSize) == 4, "CuModifiersApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiersApi, flags) == 8, "CuModifiersApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiersApi, reserved) == 12, "CuModifiersApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiersApi, get) == CU_SERVICE_HEADER_SIZE, "CuModifiersApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiersApi, set) == 24, "CuModifiersApi: set moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuModifiersApi) == 32, "CuModifiersApi: v1 size changed");

CU_SERVICE_LAYOUT_CHECK(sizeof(CuModifiersRandom) == 12, "CuModifiersRandom: fixed layout, never grows");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuModifiersRange) == 12, "CuModifiersRange: fixed layout, never grows");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, structSize) == 0, "CuModifiers: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, fields) == 4, "CuModifiers: fields moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, on) == 8, "CuModifiers: on moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, changes) == 12, "CuModifiers: changes moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, transpose) == 16, "CuModifiers: transpose moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, velocityShift) == 20, "CuModifiers: velocityShift moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, velocityPercent) == 24, "CuModifiers: velocityPercent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, lengthPercent) == 32, "CuModifiers: lengthPercent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, random) == 40, "CuModifiers: random moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModifiers, range) == 64, "CuModifiers: range moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuModifiers) == 88, "CuModifiers: size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
