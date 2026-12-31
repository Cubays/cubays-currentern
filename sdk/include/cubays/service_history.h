/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.history" v1 (Cubays 1.3.0): reads what the rows of Cubase's two histories say: the
 * MixConsole History (faders, sends, plug-in parameters: which value of which channel, from what to what) and the project's
 * Edit History (which part, track or note a row was about). For a mod that has to tell what changed since it last looked.
 *
 *   const CuHistoryApi* hi = cuGetHistoryApi(host);   // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   CuHistPoint then = { sizeof then };
 *   hi->point(CU_HIST_MIXER, &then);                  // now; keep it, the project goes on
 *   ...
 *   CuHistRow rows[32];
 *   rows[0].structSize = sizeof rows[0];              // the size of every element
 *   int n = hi->rows(CU_HIST_MIXER, &then, rows, 32); // newest first; the answer may be more than 32
 *   for (int i = 0; i < n && i < 32; ++i) {
 *       CuHistMixChange c[8];
 *       c[0].structSize = sizeof c[0];
 *       int m = hi->mixChanges(rows[i].row, c, 8);
 *       for (int k = 0; k < m && k < 8; ++k)
 *           if (c[k].kind == CU_HIST_MIX_VALUE)       // "Lead: Volume -3.10 -> -4.58"
 *               printf("%s: %s %s -> %s\n", c[k].channelUtf8, c[k].valueUtf8, c[k].oldTextUtf8, c[k].newTextUtf8);
 *   }
 *
 * UI thread only (elsewhere every function answers CU_HIST_BAD_ARG). Requires a trusted symbol map, "cubays.exp.arrange",
 * "cubays.exp.mixer", "cubays.exp.plugins" and every checked Cubase function it uses: NULL otherwise (all-or-nothing). It
 * installs no hook.
 *
 * Changes nothing in the project. No call adds, changes or removes a row, sets a value (not even for a moment, as Cubase does
 * itself for some texts), marks the project as changed or keeps anything of Cubase after it returns: everything is copied into
 * your structs. The one thing a call can make: Cubase creates the MixConsole History of a project when it is first asked for,
 * and so does the first call with CU_HIST_MIXER in a project where nothing asked before; it is empty then.
 *
 * Lists. `out` NULL or `cap` 0: the number there is. Otherwise fills up to `cap` elements and answers the number there is.
 * out[0].structSize is the size of every element; the service sets it in the others. Negative: a CuHistStatus.
 *
 * Rows and "since". `row` names a row as long as it is in the history; `state` changes when Cubase adds to the row that is
 * there already: in the MixConsole History moves of the same values within 10 seconds become one row, whose title stays and
 * whose new value is the last one (that is what mixChanges gives). `rows` with a point answers only what differs from that
 * point, each with a flag that says how:
 *   CU_HIST_ROW_NEW      made after the point (without CU_HIST_ROW_DONE: and undone again)
 *   CU_HIST_ROW_CHANGED  the newest row at the point, and Cubase added to it since
 *   CU_HIST_ROW_UNDONE   done at the point, undone now
 *   CU_HIST_ROW_REDONE   undone at the point, done now
 * What is undone and overwritten by a new row is in no history any more; when that hit the row the point stands on, the rows
 * are picked by their clock (whole seconds) and also carry CU_HIST_ROW_BY_TIME: a row from the second of the point may then
 * be one from before it. When several rows were redone and then a new one was made on top, the later of the redone ones can
 * come as CU_HIST_ROW_NEW.
 *
 * Cubase puts a mixer value into the history about 0.3 seconds after its last move. A point you take right after your own
 * write is therefore too early: your own row would come as new. Take it when your row is there. And a move of the user on the
 * value you have just written, within 10 seconds, ends up in your row: keepApart of "cubays.exp.mixer_history" prevents it.
 *
 * What is in no history at all: transport, mute and solo of a channel, the fader of a MIDI channel, an instrument that is loaded,
 * automation being recorded, and values that follow automation or a modulator. "cubays.exp.mixer" and "cubays.exp.plugins" read
 * all of these for a comparison of your own.
 * What is moved or chosen in the window of an instrument makes no row by Cubase either, statePrint of "cubays.exp.plugins" shows
 * it. The mod VST History adds rows for it: they read like any other, a preset as one row with a change for each parameter. The
 * parameters of insert effects make rows by Cubase itself.
 */
#pragma once
#include <cubays/service_internals.h>   /* CU_SERVICE_HEADER_SIZE, the layout checks */

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_HISTORY_NAME "cubays.exp.history"
#define CU_HISTORY_API_VERSION 1u

typedef enum CuHistStatus {
    CU_HIST_OK            = 0,
    CU_HIST_BAD_ARG       = -1,   /* also: not on the UI thread */
    CU_HIST_NO_PROJECT    = -2,   /* no project is active */
    CU_HIST_GONE          = -3,   /* that row is not in the history (any more) */
    CU_HIST_OTHER_PROJECT = -4,   /* the point is of another project than the active one */
    CU_HIST_FAULT         = -5    /* Cubase faulted while it was read, or the history is not the object this build of Cubase
                                   * should have (logged). Not "nothing changed": nothing is known. */
} CuHistStatus;

/* `which` */
enum {
    CU_HIST_MIXER = 1,            /* MixConsole > History: the rows Cubase shows there */
    CU_HIST_EDIT  = 2             /* Edit > History */
};

/* Where a history stands. Compare points only with the service (rows). */
typedef struct CuHistPoint {
    uint32_t structSize;
    int32_t  secondOfDay;         /* when it was taken, local time */
    uint64_t row;                 /* the newest row that is done; 0: none */
    uint64_t state;               /* its state */
    uint64_t redoRow;             /* what Redo would take next; 0: nothing */
    uint64_t redoTop;             /* the last one Redo could take */
    uint64_t project;
} CuHistPoint;

enum {
    CU_HIST_ROW_DONE    = 1u << 0,   /* its effect is in the project; without: undone, Redo can take it */
    CU_HIST_ROW_NEW     = 1u << 1,   /* from here on only with a point, see above */
    CU_HIST_ROW_CHANGED = 1u << 2,
    CU_HIST_ROW_UNDONE  = 1u << 3,
    CU_HIST_ROW_REDONE  = 1u << 4,
    CU_HIST_ROW_BY_TIME = 1u << 5
};
typedef struct CuHistRow {
    uint32_t structSize;
    uint32_t flags;               /* CU_HIST_ROW_* */
    uint64_t row;
    uint64_t state;
    int32_t  secondOfDay;         /* the time Cubase shows, local */
    int32_t  parts;               /* how many changes Cubase keeps in it */
    char     titleUtf8[256];      /* as Cubase shows it */
} CuHistRow;

enum {
    CU_HIST_MIX_VALUE = 1,        /* one value moved */
    CU_HIST_MIX_OTHER = 2         /* a plug-in was loaded, moved or removed, a preset or channel settings were applied: only what
                                   * the title says, and the channel. Its values are not readable without changing them. */
};
enum {
    CU_HIST_MIX_HAS_OLD     = 1u << 0,   /* oldNorm is set */
    CU_HIST_MIX_HAS_NEW     = 1u << 1,
    CU_HIST_MIX_DEVICE_GONE = 1u << 2,   /* the plug-in, send or channel is not there any more */
    CU_HIST_MIX_PARAMETER   = 1u << 3    /* a plug-in's own parameter */
};
/* A value's old and new are those of the row, also when it is undone: Undo gives old, Redo new.
 *
 * Names. Values that change together are one row (linked channels, a point of the equalizer, a preset), and Cubase titles it
 * after the last of them. With one change the names are the two halves of the title, "<device> / <value>"; with several each
 * change has the names its device and value have now, "" when they are gone or have none. */
typedef struct CuHistMixChange {
    uint32_t structSize;
    int32_t  kind;                /* CU_HIST_MIX_* */
    uint32_t flags;
    uint32_t tag;                 /* which value of the device: a CuMixerValueKey is { deviceId, tag } */
    uint64_t deviceId;            /* a CuDeviceId: the plug-in, the channel or a part of it; 0: none */
    uint64_t channelId;           /* the channel it is on; 0: not known */
    CuTrack  track;               /* its track in the active project; NULL: none, or not known */
    double   oldNorm, newNorm;    /* 0..1, as Cubase keeps the value */
    char     channelUtf8[128];    /* its name now; "": not known */
    char     deviceUtf8[128];     /* the plug-in, the channel or its part; "": not known */
    char     valueUtf8[128];      /* the value's name; "": not known. For CU_HIST_MIX_OTHER the title, "" when the row also
                                   * has values, because the title is about one of them then */
    char     oldTextUtf8[64];     /* as Cubase shows it; "": not to be had without setting the value, oldNorm says it */
    char     newTextUtf8[64];
} CuHistMixChange;

typedef enum CuHistEditKind {
    CU_HIST_EDIT_CHANGED = 1,     /* something else about it: colour, mute, volume, quantize ... the title says what */
    CU_HIST_EDIT_DELETED = 2,
    CU_HIST_EDIT_ADDED   = 3,
    CU_HIST_EDIT_RENAMED = 4,
    CU_HIST_EDIT_MOVED   = 5,     /* in time, or to another track (fromTrackUtf8 is set then), or a track in the list */
    CU_HIST_EDIT_RESIZED = 6
} CuHistEditKind;
typedef enum CuHistObject {
    CU_HIST_OBJ_OTHER      = 0,
    CU_HIST_OBJ_TRACK      = 1,
    CU_HIST_OBJ_PART       = 2,   /* MIDI or audio part */
    CU_HIST_OBJ_EVENT      = 3,   /* audio event */
    CU_HIST_OBJ_NOTE       = 4,
    CU_HIST_OBJ_CONTROLLER = 5,   /* a controller event of a MIDI part */
    CU_HIST_OBJ_POINT      = 6,   /* automation point */
    CU_HIST_OBJ_LANE       = 7    /* automation, version or take lane */
} CuHistObject;
enum {
    CU_HIST_ITEM_GONE      = 1u << 0,   /* a track, part or audio event that is not in the project now; one in another version
                                         * of its track than the active one is there. One in a version that was deleted
                                         * comes without the flag, and without a track name */
    CU_HIST_ITEM_TRUNCATED = 1u << 1    /* the row holds more than the service looks at (4096 steps); on the last item */
};
/* One thing a row was about. Things without a name of their own (notes, points, controllers) that agree in the rest are one
 * item with a count. The names are of now, also of deleted things: Undo keeps them. */
typedef struct CuHistEditItem {
    uint32_t structSize;
    int32_t  kind;                /* CuHistEditKind */
    int32_t  object;              /* CuHistObject */
    int32_t  count;               /* 1 or more */
    uint32_t flags;               /* CU_HIST_ITEM_* */
    uint32_t reserved;
    CuTrack  track;               /* the track it is on, or that it is; NULL: not in the project now */
    char     nameUtf8[128];       /* RENAMED: the name the row gave it */
    char     oldNameUtf8[128];    /* RENAMED: the one before */
    char     partUtf8[128];       /* the part it is in; "": it is in none */
    char     trackUtf8[128];      /* the track it is or was on; MOVED: where it went. "": not known, or it is a track */
    char     fromTrackUtf8[128];  /* MOVED to another track: the one it came from; otherwise "" */
} CuHistEditItem;

typedef struct CuHistoryApi {
    uint32_t abiVersion;   /* CU_HISTORY_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuHistoryApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* Where the history stands now. Of the Edit History it costs the same however many rows are done, and while row, state, redoRow, redoTop
     * and project stay what they were nothing has happened in it: to ask every second whether something has. */
    int (*point)(int which, CuHistPoint* out);
    /* The rows, newest first (the undone ones are the newest); with `since` only what differs from that point, see above. */
    int (*rows)(int which, const CuHistPoint* since, CuHistRow* out, int cap);
    /* What a row of the MixConsole History changed, one element for each value. */
    int (*mixChanges)(uint64_t row, CuHistMixChange* out, int cap);
    /* What a row of the Edit History was about. 0: nothing this service can name; description may still say something. */
    int (*editItems)(uint64_t row, CuHistEditItem* out, int cap);
    /* Cubase's own text about a row, the Details column of its window: UTF-8. Answers the bytes written; without a buffer all
     * there are. 0: Cubase says nothing about it. */
    int (*description)(int which, uint64_t row, char* buf, int cap);
} CuHistoryApi;

static inline const CuHistoryApi* cuGetHistoryApi(const CuHost* host)
{
    const CuHistoryApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuHistoryApi*)host->service(host, CU_SVC_HISTORY_NAME, CU_HISTORY_API_VERSION);
    if (!api || api->abiVersion != CU_HISTORY_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistPoint, structSize) == 0, "CuHistPoint: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistPoint, secondOfDay) == 4, "CuHistPoint: secondOfDay moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistPoint, row) == 8, "CuHistPoint: row moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistPoint, state) == 16, "CuHistPoint: state moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistPoint, redoRow) == 24, "CuHistPoint: redoRow moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistPoint, redoTop) == 32, "CuHistPoint: redoTop moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistPoint, project) == 40, "CuHistPoint: project moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuHistPoint) == 48, "CuHistPoint: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistRow, structSize) == 0, "CuHistRow: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistRow, flags) == 4, "CuHistRow: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistRow, row) == 8, "CuHistRow: row moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistRow, state) == 16, "CuHistRow: state moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistRow, secondOfDay) == 24, "CuHistRow: secondOfDay moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistRow, parts) == 28, "CuHistRow: parts moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistRow, titleUtf8) == 32, "CuHistRow: titleUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuHistRow) == 288, "CuHistRow: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, structSize) == 0, "CuHistMixChange: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, kind) == 4, "CuHistMixChange: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, flags) == 8, "CuHistMixChange: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, tag) == 12, "CuHistMixChange: tag moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, deviceId) == 16, "CuHistMixChange: deviceId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, channelId) == 24, "CuHistMixChange: channelId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, track) == 32, "CuHistMixChange: track moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, oldNorm) == 40, "CuHistMixChange: oldNorm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, newNorm) == 48, "CuHistMixChange: newNorm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, channelUtf8) == 56, "CuHistMixChange: channelUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, deviceUtf8) == 184, "CuHistMixChange: deviceUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, valueUtf8) == 312, "CuHistMixChange: valueUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, oldTextUtf8) == 440, "CuHistMixChange: oldTextUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistMixChange, newTextUtf8) == 504, "CuHistMixChange: newTextUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuHistMixChange) == 568, "CuHistMixChange: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, structSize) == 0, "CuHistEditItem: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, kind) == 4, "CuHistEditItem: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, object) == 8, "CuHistEditItem: object moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, count) == 12, "CuHistEditItem: count moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, flags) == 16, "CuHistEditItem: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, reserved) == 20, "CuHistEditItem: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, track) == 24, "CuHistEditItem: track moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, nameUtf8) == 32, "CuHistEditItem: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, oldNameUtf8) == 160, "CuHistEditItem: oldNameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, partUtf8) == 288, "CuHistEditItem: partUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, trackUtf8) == 416, "CuHistEditItem: trackUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistEditItem, fromTrackUtf8) == 544, "CuHistEditItem: fromTrackUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuHistEditItem) == 672, "CuHistEditItem: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, abiVersion) == 0, "CuHistoryApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, structSize) == 4, "CuHistoryApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, flags) == 8, "CuHistoryApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, reserved) == 12, "CuHistoryApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, point) == CU_SERVICE_HEADER_SIZE, "CuHistoryApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, rows) == 24, "CuHistoryApi: rows moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, mixChanges) == 32, "CuHistoryApi: mixChanges moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, editItems) == 40, "CuHistoryApi: editItems moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuHistoryApi, description) == 48, "CuHistoryApi: description moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuHistoryApi) == 56, "CuHistoryApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
