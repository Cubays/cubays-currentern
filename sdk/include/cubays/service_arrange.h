/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.arrange" v1 (Cubays 1.3.0): reads and edits the arrangement of the active
 * project: musical positions, tracks, MIDI parts, notes, controllers. Everything between begin and commit is one row of Cubase's
 * Edit History under your title, or, when anything in it is refused, nothing.
 *
 *   const CuArrangeApi* ar = cuGetArrangeApi(host);   // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   // a new MIDI track with one part of 2 bars and 8 notes, one Edit History row
 *   CuArrPosition from = { sizeof from }, to = { sizeof to };
 *   if (ar->posAtBar(17, 1.0, &from) || ar->posAtBar(19, 1.0, &to)) return;
 *   CuArrTrackNew nt = { sizeof nt, CU_TRACK_MIDI, "Bass", NULL };
 *   CuArrPartNew  np = { sizeof np, 0, from.ppq, to.ppq, "Bass line" };
 *   CuArrNote     n[8] = { 0 };
 *   for (int i = 0; i < 8; ++i) {
 *       n[i].startPpq = from.ppq + i;  n[i].lengthPpq = 0.5;
 *       n[i].pitch = (uint8_t)(36 + i); n[i].velocity = 100;
 *   }
 *   CuTrack track; CuArrPartId part; uint64_t row = 0;
 *   if (ar->begin(host, 0) == CU_ARR_OK) {
 *       ar->trackCreate(host, &nt, &track);              // no need to look at each answer: after a refusal the rest
 *       ar->partCreate(host, track, &np, &part);         // does nothing, and commit gives the first refusal
 *       ar->notesAdd(host, part, n, 8, NULL);
 *       if (ar->commit(host, "Write a bass line", &row) != CU_ARR_OK) {
 *           CuArrError e = { sizeof e };
 *           ar->lastError(host, &e);                     // which call, which item, why; nothingLeft: 1
 *       }
 *   }
 *
 * UI thread only (elsewhere every function answers CU_ARR_BAD_ARG). Requires a trusted symbol map and every checked
 * Cubase function it uses: NULL otherwise (all-or-nothing). Everything is read from Cubase at the call.
 *
 * Positions and lengths are quarter notes ("ppq", as projectTimeMusic in VST3; Cubase's 480 ticks are 1.0) counted from
 * the start of the project, whatever the time signature is. A position you read can differ from the one you wrote by
 * about 1/1000 tick (Cubase rounds, and calculates in seconds in between), so compare with a tolerance (1e-5). The posAt
 * functions convert from and to bars, beats and seconds.
 *
 * Ids: a CuTrack is the handle trackList gives. The ids of parts, notes and controllers are numbers of this service, 0 is
 * none. They stay valid across edits and across undo and redo (a deleted note answers CU_ARR_GONE, brought back by undo it has its
 * id again), are never given to another object while the project stays the active one, and end when another project
 * becomes active. An object may have been changed by the user since you read it: before you change or delete something
 * you read in an earlier UI turn, read it again and compare.
 *
 * Struct sizes: as in the other services. A struct with structSize starts with it: set it to sizeof before the call.
 * CuArrNote and CuArrController are plain values of fixed layout and have none.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_ARRANGE_NAME "cubays.exp.arrange"
#define CU_ARRANGE_API_VERSION 1

typedef uint64_t CuArrPartId;
typedef uint64_t CuArrNoteId;
typedef uint64_t CuArrControllerId;
typedef uint64_t CuArrKeptPart;       /* 0: none. See partKeep */

/* What every function answers below 0. */
typedef enum CuArrStatus {
    CU_ARR_OK              =   0,
    CU_ARR_NO_PROJECT      =  -1, /* no project is the active one (also while others are open) */
    CU_ARR_PROJECT_CHANGED =  -2, /* the active project is not the one meant (projectId of begin / canEdit), or it changed
                                     before commit */
    CU_ARR_GONE            =  -3, /* the id names nothing in the active project now: deleted, undone, another project */
    CU_ARR_WRONG_KIND      =  -4, /* not possible on this kind of track */
    CU_ARR_OUT_OF_RANGE    =  -5, /* a position before the start or past the end of the project, a beat the bar does not
                                     have, a pitch / velocity / channel / number / value out of range */
    CU_ARR_BAD_ARG         =  -6, /* NULL, an empty name or title, a structSize that is too small, the same id twice in one
                                     call, not your live host table, not the UI thread */
    CU_ARR_BUSY            =  -7, /* not now: a modal dialog, a menu, a drop-down list or another popup is open, the mouse holds
                                     something in Cubase, Cubase is undoing or redoing, or an Edit History group is open
                                     (undoGroupBegin, yours too). Where a track may go also: Cubase has not written a change of
                                     the mixer into the MixConsole History yet, try again in a later UI turn */
    CU_ARR_RECORDING       =  -8, /* Cubase is recording, audio or MIDI */
    CU_ARR_LOCKED          =  -9, /* the track, part, note or controller is locked (a track also: frozen) in Cubase.
                                     trackRename does not look at it */
    CU_ARR_NO_EDIT         = -10, /* no open edit of yours: call begin first */
    CU_ARR_ROLLED_BACK     = -11, /* an earlier call of this edit was refused and the edit taken back; nothing was done */
    CU_ARR_NOT_NEWEST      = -12, /* rowUndo, rowsUndo: the row is not the newest one any more, or it is undone already */
    CU_ARR_FAILED          = -13, /* Cubase refused it */
    CU_ARR_FAULT           = -14  /* Cubase faulted while the call only read, nothing was changed. Never from an editing
                                     call: see "Faults" at the editing functions */
} CuArrStatus;

/* CuArrProject.flags */
enum {
    CU_ARR_PLAYING     = 1u << 0,
    CU_ARR_RECORDING_ON = 1u << 1,
    CU_ARR_TEMPO_FIXED = 1u << 2  /* the Tempo track is off: one fixed tempo */
};

typedef struct CuArrProject {
    uint32_t structSize;
    uint32_t flags;
    uint64_t projectId;       /* the active project while it stays the active one; never 0, never given twice */
    int32_t  firstBar;        /* the number of the first bar as Cubase shows it (1 plus the Bar Offset of Project Setup) */
    int32_t  reserved;        /* 0 */
    double   lengthPpq;       /* the project's length (Project Setup): the last position an edit may reach */
    double   lengthSeconds;
} CuArrProject;

/* One position in every unit, with the time signature and the tempo that hold there. */
typedef struct CuArrPosition {
    uint32_t structSize;
    int32_t  bar;             /* as Cubase shows it (firstBar is the first one) */
    double   beat;            /* 1.0 = the bar's first beat; a beat is 1 / sigDenominator note; 2.5 = half a beat after the second */
    double   ppq;
    double   seconds;         /* from the start of the project, through all tempo changes and ramps */
    double   barPpq;          /* where this bar starts */
    double   barLengthPpq;    /* its length by its time signature */
    double   bpm;             /* quarter notes per minute */
    int32_t  sigNumerator;
    int32_t  sigDenominator;
} CuArrPosition;

typedef struct CuArrPart {
    uint32_t structSize;
    uint32_t flags;           /* CU_ARR_PART_* */
    CuTrack  track;
    double   startPpq;
    double   endPpq;
    int32_t  noteCount;       /* all its notes, also those outside its borders */
    int32_t  reserved;        /* 0 */
    char     nameUtf8[256];   /* NUL-terminated, cut at a character */
} CuArrPart;
enum {
    CU_ARR_PART_LOCKED = 1u << 0,
    CU_ARR_PART_MUTED  = 1u << 1, /* the part itself is muted; a muted track is not in it */
    CU_ARR_PART_SELECTED = 1u << 2  /* selected in the project window */
};

typedef struct CuArrNote {
    CuArrNoteId id;           /* noteList fills it; notesAdd ignores it; notesChange needs it */
    double   startPpq;        /* in the project, not from the start of the part */
    double   lengthPpq;
    uint8_t  pitch;           /* 0..127, the MIDI number (Cubase calls 60 C3) */
    uint8_t  velocity;        /* 1..127 */
    uint8_t  channel;         /* 0..15 (Cubase shows 1..16) */
    uint8_t  flags;           /* CU_ARR_NOTE_*; only read: notesAdd and notesChange do not look at it */
    uint32_t reserved;        /* 0 */
} CuArrNote;
enum {
    CU_ARR_NOTE_MUTED    = 1u << 0,  /* the note itself is muted; a note written from a muted one sounds */
    CU_ARR_NOTE_SELECTED = 1u << 1   /* selected in an editor */
};

/* notesChange: which fields of the notes to write */
enum {
    CU_ARR_NOTE_PITCH    = 1u << 0,
    CU_ARR_NOTE_VELOCITY = 1u << 1,
    CU_ARR_NOTE_CHANNEL  = 1u << 2,
    CU_ARR_NOTE_START    = 1u << 3,  /* the length stays: in quarter notes, or in seconds on a track with linear time base
                                        (there lengthPpq changes when the tempo does: name both to fix it) */
    CU_ARR_NOTE_LENGTH   = 1u << 4
};
#define CU_ARR_NOTES_MAX 20000  /* notes in one call */

typedef struct CuArrTrackNew {
    uint32_t    structSize;
    uint32_t    type;         /* one CuTrackType: CU_TRACK_MIDI, _INSTRUMENT (without a plug-in), _SAMPLER (without a sound:
                                 cubays.exp.sampler), _AUDIO, _GROUP, _FX (without an effect), _VCA (without channels) or _FOLDER */
    const char* nameUtf8;     /* NULL: the name Cubase gives */
    /* Where it goes: at most one of before, after and folder. All NULL: at the end of the top level; a group, FX or VCA track
     * at the end of the folder Cubase keeps for its kind ("Group Tracks" ..), which is made when there is none. Not above or
     * into the Input/Output folder: CU_ARR_WRONG_KIND. */
    CuTrack     before;       /* directly above this track, in the same folder as it */
    /* A core without trackPlace does not read what follows, and has no `before` in folders, FX, VCA and folder tracks. */
    CuTrack     after;        /* directly below this track, in the same folder; below a folder: after all that is in it */
    CuTrack     folder;       /* in this folder, at the end */
    uint32_t    channels;     /* CU_TRACK_AUDIO: 0 or 1 mono, 2 stereo, 6 = 5.1. CU_TRACK_GROUP and _FX: 1 mono, 0 or 2 stereo, 6 = 5.1.
                                 The others: 0, as Cubase makes them */
    uint32_t    reserved;     /* 0 */
} CuArrTrackNew;

/* Where a track goes, as in CuArrTrackNew: at most one of the three; all NULL: at the end of the top level. */
typedef struct CuArrTrackPlace {
    uint32_t    structSize;
    uint32_t    reserved;     /* 0 */
    CuTrack     before;
    CuTrack     after;
    CuTrack     folder;
} CuArrTrackPlace;

typedef struct CuArrPartNew {
    uint32_t    structSize;
    uint32_t    reserved;     /* 0 */
    double      startPpq;
    double      endPpq;
    const char* nameUtf8;     /* NULL: the name of the track, as Cubase does */
} CuArrPartNew;

/* partChange: which fields to write */
enum {
    CU_ARR_CHANGE_START = 1u << 0,  /* the part moves with all that is in it; its length stays unless the end is named too */
    CU_ARR_CHANGE_END   = 1u << 1,  /* its notes stay, also those behind the new end */
    CU_ARR_CHANGE_NAME  = 1u << 2,
    CU_ARR_CHANGE_MUTED = 1u << 3
};
typedef struct CuArrPartChange {
    uint32_t    structSize;
    uint32_t    fields;       /* CU_ARR_CHANGE_*; the other fields are not looked at */
    double      startPpq;
    double      endPpq;
    const char* nameUtf8;
    int32_t     muted;        /* 0 or 1 */
    int32_t     reserved;     /* 0 */
} CuArrPartChange;

/* A Track Version. Its index in the list is its number for the calls; it changes when one before it is deleted. */
typedef struct CuArrVersion {
    int32_t active;           /* 1: the track plays and shows this one */
    int32_t id;               /* Cubase's own number, the same for versions made for several tracks at once; 0: none */
    char    nameUtf8[256];
} CuArrVersion;

/* CuArrController.kind */
enum {
    CU_ARR_CTL_CC            = 1,  /* a controller, `number` says which: 1 modulation, 7 volume, 11 expression, 64 sustain .. */
    CU_ARR_CTL_PITCH_BEND    = 2,
    CU_ARR_CTL_AFTERTOUCH    = 3,  /* pressure of the whole channel */
    CU_ARR_CTL_POLY_PRESSURE = 4,  /* pressure of one key, `number` is its pitch */
    CU_ARR_CTL_PROGRAM       = 5   /* a program change */
};
/* One controller event of a MIDI part. Its value holds until the next event of the same kind, number and channel, a step, or
 * moves to that one's: CU_ARR_CTL_RAMP, CU_ARR_CTL_CURVED. So two events are a whole swell. With no flag you write steps, also
 * into a lane Cubase shows as ramps. For a switch (64 sustain ..), a bank number (0, 32) or an (N)RPN (98 to 101) a step is the
 * only sensible one. */
typedef struct CuArrController {
    CuArrControllerId id;     /* controllerList fills it; the editing calls ignore it */
    double   positionPpq;     /* in the project, not from the start of the part */
    double   exact;           /* the value as Cubase keeps it, 0..1; a program change has none (0) */
    int32_t  value;           /* 0..127; pitch bend: -8192..8191 with all its 14 bits, 0 is the middle */
    uint16_t number;          /* CC and poly pressure: 0..127 (a CC you read can have a higher one of Cubase's own); else 0 */
    uint8_t  kind;            /* CU_ARR_CTL_CC .. */
    uint8_t  channel;         /* 0..15 (Cubase shows 1..16) */
    uint32_t flags;           /* CU_ARR_CTL_MUTED .. */
    float    curveX, curveY;  /* CU_ARR_CTL_CURVED, else 0 and not looked at: the control point, 0..1 of the way to the next event
                                 in time and in value. 0.5, 0.5 is a ramp; 0.8, 0.2 starts slowly, 0.2, 0.8 fast */
    float    curveWeight;     /* how much it pulls, above 0; 1 = as Cubase draws it */
} CuArrController;
enum {
    CU_ARR_CTL_MUTED    = 1u << 0,  /* only read, as with a note */
    CU_ARR_CTL_SELECTED = 1u << 1,  /* only read */
    CU_ARR_CTL_EXACT    = 1u << 2,  /* read: the value lies between two MIDI steps, `value` is the nearest one or the one below.
                                       Written: take `exact`, not `value`. So an event you read can be written back as it was */
    CU_ARR_CTL_RAMP     = 1u << 3,  /* a straight line to the next event. Not for a program change */
    CU_ARR_CTL_CURVED   = 1u << 4   /* a curve to it: curveX, curveY, curveWeight. Goes before CU_ARR_CTL_RAMP. Cubase keeps about
                                       160 KB for every different curve until it quits: use few, rounded numbers */
};
#define CU_ARR_CONTROLLERS_MAX CU_ARR_NOTES_MAX  /* events in one call */
#define CU_ARR_PIECES_MAX 1000  /* parts or audio events glued, or copies made, in one call */

/* Which controllers. Zero is a real number and a real channel: set -1 where every one is meant. */
typedef struct CuArrControllerRange {
    uint32_t structSize;
    uint32_t kind;            /* CU_ARR_CTL_CC ..; 0: every kind */
    int32_t  number;          /* -1: every one. Looked at for CC and poly pressure only */
    int32_t  channel;         /* -1: every one */
    double   fromPpq;         /* from here .. */
    double   toPpq;           /* .. to before here */
} CuArrControllerRange;

/* A row of the Edit History. */
typedef struct CuArrRow {
    uint32_t structSize;
    int32_t  done;            /* 1: Undo would take it back. 0: it is undone, Redo would do it again */
    uint64_t row;             /* its number, for rowState, rowUndo and rowsUndo, when you made it: with commit, undoPush, an
                                 undoGroupEnd around undoPush, or "cubays.exp.song". 0: not one of yours. It keeps the
                                 number while its project is open, also when another one is active in between */
    int32_t  secondOfDay;     /* when it was made, in the time of the computer's clock */
    int32_t  reserved;        /* 0 */
    char     titleUtf8[256];  /* as Cubase shows it, in its language; cut when it is longer */
} CuArrRow;

/* The first refusal of your last edit. */
typedef struct CuArrError {
    uint32_t structSize;
    int32_t  status;          /* CuArrStatus; CU_ARR_OK: nothing was refused */
    int32_t  call;            /* which editing call after begin, 1 = the first; 0: begin or commit itself */
    int32_t  item;            /* which note, controller or id of that call, 0 = the first; -1: the call as a whole */
    int32_t  nothingLeft;     /* 1: the project is as it was before begin. 0: the edit could not be taken back (Cubase
                                 refused, or another project became active during it); what it did is one Edit History
                                 row under your mod's name, in the project it was made in */
    int32_t  reserved;        /* 0 */
    char     textUtf8[256];   /* English, for a log or a message */
} CuArrError;

/* rowState */
enum {
    CU_ARR_ROW_OTHER  = 0,    /* under newer rows, or no longer in the history */
    CU_ARR_ROW_NEWEST = 1,    /* the next Undo takes it back */
    CU_ARR_ROW_UNDONE = 2     /* the next Redo brings it back */
};

/* What a part holds that partInfo and noteList do not show. */
typedef struct CuArrPartContent {
    uint32_t structSize;
    int32_t  otherContent;    /* 1: yes, 0: nothing, -1: could not be told (treat it as a yes). If you read the controllers
                                 with controllerList, look at hiddenContent instead. Yes: controllers, pitch bend,
                                 pressure, SysEx and any other event that is no note, note expression and other extras of a
                                 note, a mute (its own or a note's), a transposition or another part parameter that is not
                                 as in a new part. Not looked at: its name, start and end, and the values of the notes that
                                 noteList gives */
    int32_t  sharedPlaces;    /* how many parts of the project share this content, this one included. 1: it has no shared
                                 copies; 0: it has, but how many could not be told; -1: could not be told */
    int32_t  reserved;        /* 0 */
    char     whatUtf8[128];   /* otherContent 1 or -1: the first reason found, English, for a log; else empty */
    /* A core without controllerList does not write what follows. */
    int32_t  hiddenContent;   /* as otherContent, but the controllers that controllerList gives do not count: 0 = partInfo,
                                 noteList and controllerList show all there is */
    int32_t  controllerCount; /* how many controllerList gives without a range */
    int32_t  expressionNotes; /* how many notes have Note Expression; -1: could not be told. Articulations of an expression map do
                                 not count here. "cubays.exp.expression" reads and writes both */
    int32_t  reserved2;       /* 0 */
    char     hiddenUtf8[128]; /* as whatUtf8, for hiddenContent */
} CuArrPartContent;

/* What is on a track besides MIDI parts, volume, pan, mute and solo, which other reads show. */
typedef struct CuArrTrackContent {
    uint32_t structSize;
    int32_t  otherContent;    /* 1: yes, 0: nothing, -1: could not be told (treat it as a yes). Yes: automation, sends, EQ and
                                 the rest of the channel strip, a changed routing, a plug-in, Pattern Editor events, track
                                 versions, audio events, inspector settings, a text in the notepad, or anything else that is not as
                                 it was right after trackCreate, or after importAudio of cubays.exp.song (the event it made does
                                 not count then). Not looked at: its name, the tracks in a folder, and how it is shown
                                 (height, colour, picture, selected, the lanes of the Key Editor).
                                 -1 for every track that was not made with one of these two under the present projectId: also
                                 for one you made before the project was opened again, or another one was active */
    char     whatUtf8[128];   /* otherContent 1 or -1: the first reason found, English, for a log; else empty */
} CuArrTrackContent;

/* One track of the project, whether the project window has a row for it or not. */
typedef struct CuArrTrack {
    uint32_t structSize;
    uint32_t type;            /* one CuTrackType. An instrument stack is a CU_TRACK_FOLDER with CU_ARR_TRACK_STACK */
    CuTrack  track;
    CuTrack  folder;          /* the folder or stack it lies in; NULL: the top level */
    uint32_t infoFlags;       /* as CuTrackInfo.flags. CU_TRACK_LISTED: the project window has a row for it now */
    uint32_t flags;           /* CU_ARR_TRACK_* */
    uint32_t colorArgb;       /* as in CuTrackInfo */
    int32_t  number;          /* what Cubase shows in front of its name: the number of its channel in the MixConsole, no row.
                                 0: it has none (a plain folder, a marker or tempo track ..) */
    int32_t  layer;           /* directly in a stack: 1..8, the place among the tracks the stack plays; else 0. A stack plays the
                                 first eight tracks with an instrument that lie directly in it */
    int32_t  reserved;        /* 0 */
    char     nameUtf8[512];   /* NUL-terminated, cut at a character */
} CuArrTrack;
enum {
    CU_ARR_TRACK_CLOSED    = 1u << 0, /* a folder or stack that is closed: what is in it has no row */
    CU_ARR_TRACK_HIDDEN    = 1u << 1, /* the user hid it (Visibility tab, a configuration, an agent, the filter for track types) */
    CU_ARR_TRACK_STACK     = 1u << 2, /* an instrument stack. The part calls take it as a MIDI track: its own parts */
    CU_ARR_TRACK_LAYER_OFF = 1u << 3, /* the stack does not play it now: it has no instrument, is muted in the stack, or another one is solo there */
    CU_ARR_TRACK_IO        = 1u << 4, /* the Input/Output folder, which every project has at the top, and what is in it */
    CU_ARR_TRACK_UPPER     = 1u << 5  /* in the upper part of a divided Track List ("Divide Track List"), as the track or the folder on
                                         the top level it lies in; without it: in the lower one, hidden, or the list is not divided. The
                                         order trackListAll gives has nothing to do with it: tracks of both parts lie between each
                                         other, and trackMove and trackPlace do not take one to the other part */
};

typedef struct CuArrangeApi {
    uint32_t abiVersion;   /* CU_ARRANGE_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuArrangeApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* --- positions --- */
    int (*projectInfo)(CuArrProject* out);
    /* The position at quarter note `ppq` / at `bar`, `beat` as Cubase counts them / at `seconds`, in every unit. Before the
     * start of the project, or a beat its bar does not have (5 in 4/4): CU_ARR_OUT_OF_RANGE. Past its end they answer. */
    int (*posAtPpq)(double ppq, CuArrPosition* out);
    int (*posAtBar)(int32_t bar, double beat, CuArrPosition* out);
    int (*posAtSeconds)(double seconds, CuArrPosition* out);

    /* --- reading --- */
    /* The MIDI parts of a MIDI, instrument, sampler or drum track in the order of their start: writes up to `cap` ids and
     * returns how many there are (out NULL: only the count), or a status. Pattern events are not in it ("cubays.exp.pattern"). An instrument
     * stack (see trackListAll) has parts of its own, which it plays with the tracks in it: here and in every call for parts it
     * stands for the MIDI track Cubase keeps for them. Every call takes a track that is not in sight too. */
    int (*partList)(CuTrack track, CuArrPartId* out, int cap);
    int (*partInfo)(CuArrPartId part, CuArrPart* out);
    /* The notes of a part, in the order of their start; count and `cap` as partList. */
    int (*noteList)(CuArrPartId part, CuArrNote* out, int cap);

    /* --- editing ---
     * An edit starts and ends in one mod call: never keep it open across postToUi, a timer or a message box. Each call
     * takes effect at once, so the next one can use what it made. The first refused call takes the whole edit back; the
     * calls after it answer CU_ARR_ROLLED_BACK. A refused call sets its outputs to 0. Every call checks all its items
     * before it writes the first. An edit left open when the mod call returns is committed under your mod's name
     * (undoGroupBegin's rule) and logged as an error.
     * Editing works while Cubase plays. Start it from postToUi, not from inside a mouse event of your view (the mouse
     * still holds the view: CU_ARR_BUSY).
     *
     * What a refused or aborted edit leaves behind: nothing in the project and nothing in the Edit History. It has no row
     * and no Redo entry, and what the user could redo before begin can still be redone. (A committed row ends that, like
     * any edit in Cubase.) One exception: when another project becomes active between begin and commit
     * (CU_ARR_PROJECT_CHANGED), what the edit did until then stays in the old project. CuArrError.nothingLeft is 0 then.
     *
     * Close every undoGroupBegin of your own inside an edit before you commit or abort; more than 16 left open are not
     * closed for you until the mod call returns.
     *
     * Faults: a fault inside Cubase during an editing call is not answered with a status, because the project may be half
     * changed. The core treats it like any fault under your mod: your code after the call does not run, the mod is stopped
     * and Cubase goes into its unstable mode (it tells the user, and saves only as a new version from then on). What the
     * edit did until then stays as one Edit History row under your mod's name. */

    /* CU_ARR_OK when begin would work now, else why not. projectId: the project the edit is meant for (projectInfo),
     * 0 = the active one. Give it when the edit was planned in an earlier UI turn. */
    int (*canEdit)(const CuHost* self, uint64_t projectId);
    int (*begin)(const CuHost* self, uint64_t projectId);

    /* *out works in this service at once; trackList, trackInfo and trackName know the track from the next UI turn on.
     * cubays.exp.chain takes its channel right after commit: plug-ins, sends and outputs, also as where they go. */
    int (*trackCreate)(const CuHost* self, const CuArrTrackNew* spec, CuTrack* out);
    /* Not a folder, marker, tempo .. track, and not an FX, group or VCA track that is disabled: CU_ARR_WRONG_KIND.
     * trackName gives the new name from the next UI turn on, the same after an undo. */
    int (*trackRename)(const CuHost* self, CuTrack track, const char* nameUtf8);
    /* A MIDI, instrument, sampler, audio, group, FX or VCA track with all that is on it, or a folder with no track in it.
     * CU_ARR_WRONG_KIND: any other (a drum track), an instrument stack, a folder with tracks in it, and one that Cubase does not delete
     * by itself either, such as the group channel a folder track has. Cubase's question about tracks
     * with data is not asked. What was routed to a deleted group has no output then, a send to it or to a
     * deleted FX track goes nowhere; an Undo gives both back; to delete a
     * group and tracks routed to it, delete the group first (the other way round Cubase brings these tracks back with
     * the default output). CU_ARR_BUSY while a text field of Cubase is open (the name of a track, but also a search):
     * Cubase would write the name afterwards, in a row on top of yours. */
    int (*trackDelete)(const CuHost* self, CuTrack track);

    /* On a MIDI, instrument, sampler or drum track, or into an instrument stack. Parts may overlap, as in Cubase. */
    int (*partCreate)(const CuHost* self, CuTrack track, const CuArrPartNew* spec, CuArrPartId* out);
    int (*partDelete)(const CuHost* self, CuArrPartId part);

    /* A note stays inside the project and is at least 1 tick (1/480) long. The borders of its part are not limits: what
     * lies before or behind them is kept but not heard. In a shared copy of a part the change shows in every copy, as in
     * the Key Editor. idsOut (NULL: not wanted) gets `count` ids in the order of `notes`. count 0 does nothing. */
    int (*notesAdd)(const CuHost* self, CuArrPartId part, const CuArrNote* notes, int count, CuArrNoteId* idsOut);
    /* Writes the fields named in `fields` (CU_ARR_NOTE_*) to the notes with these ids; the other fields are not looked at. */
    int (*notesChange)(const CuHost* self, CuArrPartId part, const CuArrNote* notes, int count, uint32_t fields);
    int (*notesDelete)(const CuHost* self, CuArrPartId part, const CuArrNoteId* ids, int count);

    /* Ends the edit as one Edit History row called `titleUtf8`. Answers the first refusal of the edit when there was one
     * (it is taken back already). *rowOut (may be NULL): the row for rowState / rowUndo; 0 when there is none (nothing was
     * edited, or Maximum Undo is 0). */
    int (*commit)(const CuHost* self, const char* titleUtf8, uint64_t* rowOut);
    /* Takes back everything since begin and ends the edit; no row. CU_ARR_FAILED: see CuArrError.nothingLeft. */
    int (*abort)(const CuHost* self);
    /* Keeps its answer until your next begin. CU_ARR_OK when `out` was filled. */
    int (*lastError)(const CuHost* self, CuArrError* out);

    /* --- taking back a finished edit --- */
    /* Where a row of yours stands now (CU_ARR_ROW_*), or a status (CU_ARR_GONE: a row of another project than the active one, or no such row). */
    int (*rowState)(const CuHost* self, uint64_t row);
    /* Undoes your row, only while it is the newest one; also with Cubase in the background. The user can redo it as any
     * other. Refused like begin, with CU_ARR_BUSY also while a text field of Cubase is open (see trackDelete),
     * and with CU_ARR_NOT_NEWEST. */
    int (*rowUndo)(const CuHost* self, uint64_t row);

    /* --- what else is there ---
     * Before you delete or undo what you made: did the user put work of his own on it that the other reads do not show?
     * (Sends, EQ and the like leave no row in the Edit History, so NEWEST does not answer that.) They look at all that
     * Cubase would save of the object, which takes some milliseconds for a long part: ask for the one you mean to delete,
     * not for a whole list. They only read, and answer while Cubase plays. */
    int (*partContent)(CuArrPartId part, CuArrPartContent* out);
    /* The track itself: ask partContent for each of its parts. -1 in the first second after it was made. */
    int (*trackContent)(CuTrack track, CuArrTrackContent* out);

    /* --- changing what is there; within an edit, as the ones above --- */
    int (*partChange)(const CuHost* self, CuArrPartId part, const CuArrPartChange* change);
    /* A copy of its own (not a shared one) with everything in and on the part: notes, controllers, name, colour, part
     * parameters. It starts at `startPpq`, on the same track or another MIDI, instrument, sampler or drum track. CU_ARR_WRONG_KIND
     * also: one of the tracks is in bars, the other in seconds (linear time base). */
    int (*partCopy)(const CuHost* self, CuArrPartId part, CuTrack track, double startPpq, CuArrPartId* out);
    /* Puts a track directly above `before`, which has to be in the same list (the top level, or the same folder); NULL: to
     * the end of that list. The Input/Output folder stays the first. */
    int (*trackMove)(const CuHost* self, CuTrack track, CuTrack before);
    /* `slot`: a colour of the project's palette (cubays.exp.color paletteGet), -1: the default colour. The palette of the
     * project is needed: CU_ARR_WRONG_KIND without the colour functions of this build. cubays.exp.color trackColorGet
     * reads it. It works for a track made in the same edit too. */
    int (*trackColor)(const CuHost* self, CuTrack track, int32_t slot);

    /* The MIDI parts the user has selected in the project window, in the order of the tracks; count and `cap` as partList. */
    int (*selectedParts)(CuArrPartId* out, int cap);

    /* --- Track Versions. partList and all other calls see the active version only: the ids of parts of another one answer
     * CU_ARR_GONE until it is active again. --- */
    /* Count and `cap` as partList. 1: the track has only what is on it. CU_ARR_WRONG_KIND: a track that cannot have any. */
    int (*versionList)(CuTrack track, CuArrVersion* out, int cap);
    /* Makes one behind the others and switches to it. `copy`: 1 = with everything the active one has, 0 = empty. Cubase names it. */
    int (*versionCreate)(const CuHost* self, CuTrack track, int32_t copy, int32_t* indexOut);
    int (*versionSwitch)(const CuHost* self, CuTrack track, int32_t index);
    int (*versionDelete)(const CuHost* self, CuTrack track, int32_t index);   /* not the active one */

    /* --- controllers: CC, pitch bend, aftertouch, poly pressure and program changes in a part. Not note expression, not
     * SysEx, not the automation of the track. --- */
    /* Those of a part that are in `range` (NULL: all, also outside the borders of the part), in the order of their
     * positions; count and `cap` as partList. */
    int (*controllerList)(CuArrPartId part, const CuArrControllerRange* range, CuArrController* out, int cap);
    /* Within an edit, as notesAdd: an event may lie anywhere in the project. A ramp is as many events as you send. */
    int (*controllersAdd)(const CuHost* self, CuArrPartId part, const CuArrController* events, int count, CuArrControllerId* idsOut);
    /* Takes away what the part has in `range` (NULL is refused), then writes `events`, which may lie anywhere, as above;
     * count 0 only takes away. After the range the last value you wrote holds on: end with the value it should go on with. */
    int (*controllersReplace)(const CuHost* self, CuArrPartId part, const CuArrControllerRange* range, const CuArrController* events,
                              int count, CuArrControllerId* idsOut);
    int (*controllersDelete)(const CuHost* self, CuArrPartId part, const CuArrControllerId* ids, int count);

    /* --- is it still as you left it? ---
     * A number, never 0, for all that Cubase would save of the part: name, place, notes, controllers, expression, mute, colour ..
     * The same number later: nobody changed it. Another one: somebody did, or it cannot be told. Being selected and what an
     * editor shows, lanes and zoom, do not count. As slow as partContent; keep it for this project only, not across a restart. */
    int (*partPrint)(CuArrPartId part, uint64_t* out);
    /* The same for everything that lies on the track in its active version: MIDI and audio parts, audio and pattern events; on
     * any kind of track. Not its automation, its mixer channel or its other versions. */
    int (*trackPrint)(CuTrack track, uint64_t* out);

    /* --- bringing back a part you deleted ---
     * rowUndo is the exact way, but only while your row is the newest. For later: partKeep before partDelete. It copies the
     * part with everything partCopy takes along; the copy is in no project, nobody sees it and it makes no row. It costs the
     * memory of the part and ends with partLetGo, with your mod, and when another project becomes active (CU_ARR_GONE then). */
    int (*partKeep)(const CuHost* self, CuArrPartId part, CuArrKeptPart* out);
    /* Within an edit: writes the kept part to `track`, where it was in time, into the version that is active now. A new id, not
     * a shared copy any more. What is kept stays, for the case that this edit is undone. CU_ARR_WRONG_KIND also: the track is in
     * bars and the part was kept from one in seconds, or the other way round, or the track was switched since. */
    int (*partRestore)(const CuHost* self, CuArrKeptPart kept, CuTrack track, CuArrPartId* out);
    int (*partLetGo)(const CuHost* self, CuArrKeptPart kept);

    /* --- the Edit History of the active project ---
     * Its rows, what is newest first: those that are undone, then those Undo would take. Reading only; count and `cap` as
     * partList, `structSize` of out[0] counts for all. For the last rows a small `cap` will do. */
    int (*rowList)(const CuHost* self, CuArrRow* out, int cap);
    /* Undoes your row and all above it in one go, whatever they hold, as the user does with a click on a row in the Edit
     * History window. Only while all of these are yours: CU_ARR_NOT_NEWEST otherwise, and nothing is undone; rowList says whose
     * is in the way. Refused like rowUndo. CU_ARR_FAILED: Cubase stopped on the way, rowList says where. */
    int (*rowsUndo)(const CuHost* self, uint64_t row);

    /* Puts a track elsewhere in the Track List, also into another folder (an empty one too) or out of one; within an edit. A
     * folder goes with all that is in it. CU_ARR_WRONG_KIND: the Input/Output folder and its tracks, and the group channel or
     * MIDI track a folder has for itself, and where Cubase does not let the user drop the track: an instrument stack takes
     * instrument, sampler and drum tracks, up to ten. The output goes as with a drag: into a folder with a group channel it is
     * that group, out of it the main output. An Undo puts it back to the folder's group or to the main output: a track that
     * played to another group before it came into the folder does not get that one back. trackMove stays inside one list. */
    int (*trackPlace)(const CuHost* self, CuTrack track, const CuArrTrackPlace* place);

    /* Every track of the project in its order, a folder before what is in it: also hidden ones and those in a closed folder, which
     * trackList leaves out. Not the group channel and the MIDI track a folder keeps for itself. Count and `cap` as partList,
     * `structSize` of out[0] counts for all. From then on trackWatch takes these handles, and the other services find their
     * channels, in sight or not. */
    int (*trackListAll)(CuArrTrack* out, int cap);

    /* Calls fn(ctx) at once, for reading many things in one go, such as the volume of every track. Every function of every
     * service that is given a track, a channel or a plug-in looks for it in the list of all tracks; inside fn the core reads
     * that list once and keeps it. The calls inside answer what they would answer without it. What ends the keeping by itself,
     * and from there on each call looks again: a call that changes something (it takes a `self`), and any message that reaches
     * a window of this thread, for example because a plug-in that is asked for a text runs a message loop. So a track that the
     * user deletes meanwhile is gone here too. Not noticed: a change fn makes in Cubase without the core; do not make one in fn.
     * Calls inside each other count as one. CU_ARR_OK, or CU_ARR_BAD_ARG and fn was not called. */
    int (*readTogether)(void (*fn)(void* ctx), void* ctx);

    /* --- pieces of parts; within an edit. The new parts have new ids, the old ones are gone. For bars of the whole song:
     * cubays.exp.time. partCut and partsGlue: CU_ARR_FAILED on a build of Cubase that has them not where the core looks for them; the
     * rest of the service works without them. --- */
    /* Cuts a part in two at `ppq`, as Cubase's Split: at least 1 tick inside it. Notes and controllers across the cut go as the
     * preference says (Editing > MIDI: "Split MIDI Events", "Split MIDI Controllers"): a note is cut in two, or stays whole in the
     * first part. A shared copy: only this one is cut, the others stay. Either output may be NULL. */
    int (*partCut)(const CuHost* self, CuArrPartId part, double ppq, CuArrPartId* beforeOut, CuArrPartId* afterOut);
    /* Makes one part out of 2 to CU_ARR_PIECES_MAX of one track, as Cubase's Glue, with the name and colour of the first: from the
     * earliest start to the latest end, also over gaps. What lies outside the borders of its part, where it is not heard, is lost,
     * and a note that reaches over the end of its part ends there. */
    int (*partsGlue)(const CuHost* self, const CuArrPartId* parts, int count, CuArrPartId* out);
    /* `times` copies behind each other on the same track, the first `everyPpq` after the part (0: its length, so they follow without
     * a gap), up to the end of the project. `shared` 1: shared copies, a change of one shows in all; 0: each with content of its
     * own, as partCopy. idsOut (NULL: not wanted) gets `times` ids. */
    int (*partRepeat)(const CuHost* self, CuArrPartId part, int times, double everyPpq, int shared, CuArrPartId* idsOut);

    /* Gives a Track Version another name, the active one or not; within an edit. CU_ARR_WRONG_KIND: the track has only what is on
     * it, which Cubase gives no name. Names need not differ; an empty one is CU_ARR_BAD_ARG. */
    int (*versionRename)(const CuHost* self, CuTrack track, int32_t index, const char* nameUtf8);

    /* rowsUndo also through rows that are not yours: `row` is one of yours, and all above it goes along, whoever made it. Ask the user
     * first, rowList has the titles. *undoneOut (NULL: not wanted): how many rows were undone. It stops between two rows when a dialog
     * or a popup is open by then or Cubase is busy otherwise: CU_ARR_BUSY with *undoneOut above 0; what is undone stays undone. */
    int (*rowsUndoAll)(const CuHost* self, uint64_t row, int* undoneOut);

    /* As partCopy, but a shared copy: a change of the notes or controllers in one shows in all, also on another track. Name, mute, colour
     * and part parameters are each its own. With a transpose per track (cubays.exp.modifiers) one line plays on several tracks at
     * several pitches. */
    int (*partCopyShared)(const CuHost* self, CuArrPartId part, CuTrack track, double startPpq, CuArrPartId* out);
} CuArrangeApi;

static inline const CuArrangeApi* cuGetArrangeApi(const CuHost* host)
{
    const CuArrangeApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuArrangeApi*)host->service(host, CU_SVC_ARRANGE_NAME, CU_ARRANGE_API_VERSION);
    if (!api || api->abiVersion != CU_ARRANGE_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, abiVersion) == 0, "CuArrangeApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, structSize) == 4, "CuArrangeApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, flags) == 8, "CuArrangeApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, reserved) == 12, "CuArrangeApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, projectInfo) == CU_SERVICE_HEADER_SIZE, "CuArrangeApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, posAtPpq) == 24, "CuArrangeApi: posAtPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, posAtBar) == 32, "CuArrangeApi: posAtBar moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, posAtSeconds) == 40, "CuArrangeApi: posAtSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partList) == 48, "CuArrangeApi: partList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partInfo) == 56, "CuArrangeApi: partInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, noteList) == 64, "CuArrangeApi: noteList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, canEdit) == 72, "CuArrangeApi: canEdit moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, begin) == 80, "CuArrangeApi: begin moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackCreate) == 88, "CuArrangeApi: trackCreate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackRename) == 96, "CuArrangeApi: trackRename moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackDelete) == 104, "CuArrangeApi: trackDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partCreate) == 112, "CuArrangeApi: partCreate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partDelete) == 120, "CuArrangeApi: partDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, notesAdd) == 128, "CuArrangeApi: notesAdd moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, notesChange) == 136, "CuArrangeApi: notesChange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, notesDelete) == 144, "CuArrangeApi: notesDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, commit) == 152, "CuArrangeApi: commit moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, abort) == 160, "CuArrangeApi: abort moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, lastError) == 168, "CuArrangeApi: lastError moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, rowState) == 176, "CuArrangeApi: rowState moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, rowUndo) == 184, "CuArrangeApi: rowUndo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partContent) == 192, "CuArrangeApi: partContent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackContent) == 200, "CuArrangeApi: trackContent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partChange) == 208, "CuArrangeApi: partChange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partCopy) == 216, "CuArrangeApi: partCopy moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackMove) == 224, "CuArrangeApi: trackMove moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackColor) == 232, "CuArrangeApi: trackColor moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, selectedParts) == 240, "CuArrangeApi: selectedParts moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, versionList) == 248, "CuArrangeApi: versionList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, versionCreate) == 256, "CuArrangeApi: versionCreate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, versionSwitch) == 264, "CuArrangeApi: versionSwitch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, versionDelete) == 272, "CuArrangeApi: versionDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, controllerList) == 280, "CuArrangeApi: controllerList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, controllersAdd) == 288, "CuArrangeApi: controllersAdd moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, controllersReplace) == 296, "CuArrangeApi: controllersReplace moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, controllersDelete) == 304, "CuArrangeApi: controllersDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partPrint) == 312, "CuArrangeApi: partPrint moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackPrint) == 320, "CuArrangeApi: trackPrint moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partKeep) == 328, "CuArrangeApi: partKeep moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partRestore) == 336, "CuArrangeApi: partRestore moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partLetGo) == 344, "CuArrangeApi: partLetGo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, rowList) == 352, "CuArrangeApi: rowList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, rowsUndo) == 360, "CuArrangeApi: rowsUndo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackPlace) == 368, "CuArrangeApi: trackPlace moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, trackListAll) == 376, "CuArrangeApi: trackListAll moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, readTogether) == 384, "CuArrangeApi: readTogether moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partCut) == 392, "CuArrangeApi: partCut moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partsGlue) == 400, "CuArrangeApi: partsGlue moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partRepeat) == 408, "CuArrangeApi: partRepeat moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, versionRename) == 416, "CuArrangeApi: versionRename moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, rowsUndoAll) == 424, "CuArrangeApi: rowsUndoAll moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrangeApi, partCopyShared) == 432, "CuArrangeApi: partCopyShared moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrangeApi) == 440, "CuArrangeApi: size changed (append a function and add its line)");

/* The data structs: a field never moves; a new field goes after the last one (the size grows, the line below changes). */
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrProject, structSize) == 0, "CuArrProject: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrProject, flags) == 4, "CuArrProject: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrProject, projectId) == 8, "CuArrProject: projectId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrProject, firstBar) == 16, "CuArrProject: firstBar moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrProject, reserved) == 20, "CuArrProject: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrProject, lengthPpq) == 24, "CuArrProject: lengthPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrProject, lengthSeconds) == 32, "CuArrProject: lengthSeconds moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrProject) == 40, "CuArrProject: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, structSize) == 0, "CuArrPosition: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, bar) == 4, "CuArrPosition: bar moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, beat) == 8, "CuArrPosition: beat moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, ppq) == 16, "CuArrPosition: ppq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, seconds) == 24, "CuArrPosition: seconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, barPpq) == 32, "CuArrPosition: barPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, barLengthPpq) == 40, "CuArrPosition: barLengthPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, bpm) == 48, "CuArrPosition: bpm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, sigNumerator) == 56, "CuArrPosition: sigNumerator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPosition, sigDenominator) == 60, "CuArrPosition: sigDenominator moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrPosition) == 64, "CuArrPosition: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, structSize) == 0, "CuArrPart: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, flags) == 4, "CuArrPart: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, track) == 8, "CuArrPart: track moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, startPpq) == 16, "CuArrPart: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, endPpq) == 24, "CuArrPart: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, noteCount) == 32, "CuArrPart: noteCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, reserved) == 36, "CuArrPart: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPart, nameUtf8) == 40, "CuArrPart: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrPart) == 296, "CuArrPart: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, id) == 0, "CuArrNote: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, startPpq) == 8, "CuArrNote: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, lengthPpq) == 16, "CuArrNote: lengthPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, pitch) == 24, "CuArrNote: pitch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, velocity) == 25, "CuArrNote: velocity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, channel) == 26, "CuArrNote: channel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, flags) == 27, "CuArrNote: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrNote, reserved) == 28, "CuArrNote: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrNote) == 32, "CuArrNote: fixed layout, never grows");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, structSize) == 0, "CuArrTrackNew: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, type) == 4, "CuArrTrackNew: type moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, nameUtf8) == 8, "CuArrTrackNew: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, before) == 16, "CuArrTrackNew: before moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, after) == 24, "CuArrTrackNew: after moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, folder) == 32, "CuArrTrackNew: folder moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, channels) == 40, "CuArrTrackNew: channels moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackNew, reserved) == 44, "CuArrTrackNew: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrTrackNew) == 48, "CuArrTrackNew: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackPlace, structSize) == 0, "CuArrTrackPlace: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackPlace, reserved) == 4, "CuArrTrackPlace: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackPlace, before) == 8, "CuArrTrackPlace: before moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackPlace, after) == 16, "CuArrTrackPlace: after moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackPlace, folder) == 24, "CuArrTrackPlace: folder moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrTrackPlace) == 32, "CuArrTrackPlace: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartNew, structSize) == 0, "CuArrPartNew: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartNew, reserved) == 4, "CuArrPartNew: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartNew, startPpq) == 8, "CuArrPartNew: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartNew, endPpq) == 16, "CuArrPartNew: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartNew, nameUtf8) == 24, "CuArrPartNew: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrPartNew) == 32, "CuArrPartNew: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartChange, structSize) == 0, "CuArrPartChange: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartChange, fields) == 4, "CuArrPartChange: fields moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartChange, startPpq) == 8, "CuArrPartChange: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartChange, endPpq) == 16, "CuArrPartChange: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartChange, nameUtf8) == 24, "CuArrPartChange: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartChange, muted) == 32, "CuArrPartChange: muted moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartChange, reserved) == 36, "CuArrPartChange: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrPartChange) == 40, "CuArrPartChange: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrVersion, active) == 0, "CuArrVersion: active moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrVersion, id) == 4, "CuArrVersion: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrVersion, nameUtf8) == 8, "CuArrVersion: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrVersion) == 264, "CuArrVersion: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, id) == 0, "CuArrController: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, positionPpq) == 8, "CuArrController: positionPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, exact) == 16, "CuArrController: exact moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, value) == 24, "CuArrController: value moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, number) == 28, "CuArrController: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, kind) == 30, "CuArrController: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, channel) == 31, "CuArrController: channel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, flags) == 32, "CuArrController: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, curveX) == 36, "CuArrController: curveX moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, curveY) == 40, "CuArrController: curveY moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrController, curveWeight) == 44, "CuArrController: curveWeight moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrController) == 48, "CuArrController: fixed layout, never grows");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrControllerRange, structSize) == 0, "CuArrControllerRange: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrControllerRange, kind) == 4, "CuArrControllerRange: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrControllerRange, number) == 8, "CuArrControllerRange: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrControllerRange, channel) == 12, "CuArrControllerRange: channel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrControllerRange, fromPpq) == 16, "CuArrControllerRange: fromPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrControllerRange, toPpq) == 24, "CuArrControllerRange: toPpq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrControllerRange) == 32, "CuArrControllerRange: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrError, structSize) == 0, "CuArrError: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrError, status) == 4, "CuArrError: status moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrError, call) == 8, "CuArrError: call moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrError, item) == 12, "CuArrError: item moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrError, nothingLeft) == 16, "CuArrError: nothingLeft moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrError, reserved) == 20, "CuArrError: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrError, textUtf8) == 24, "CuArrError: textUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrError) == 280, "CuArrError: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, structSize) == 0, "CuArrPartContent: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, otherContent) == 4, "CuArrPartContent: otherContent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, sharedPlaces) == 8, "CuArrPartContent: sharedPlaces moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, reserved) == 12, "CuArrPartContent: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, whatUtf8) == 16, "CuArrPartContent: whatUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, hiddenContent) == 144, "CuArrPartContent: hiddenContent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, controllerCount) == 148, "CuArrPartContent: controllerCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, expressionNotes) == 152, "CuArrPartContent: expressionNotes moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, reserved2) == 156, "CuArrPartContent: reserved2 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrPartContent, hiddenUtf8) == 160, "CuArrPartContent: hiddenUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrPartContent) == 288, "CuArrPartContent: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackContent, structSize) == 0, "CuArrTrackContent: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackContent, otherContent) == 4, "CuArrTrackContent: otherContent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrackContent, whatUtf8) == 8, "CuArrTrackContent: whatUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrTrackContent) == 136, "CuArrTrackContent: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, structSize) == 0, "CuArrTrack: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, type) == 4, "CuArrTrack: type moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, track) == 8, "CuArrTrack: track moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, folder) == 16, "CuArrTrack: folder moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, infoFlags) == 24, "CuArrTrack: infoFlags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, flags) == 28, "CuArrTrack: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, colorArgb) == 32, "CuArrTrack: colorArgb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, number) == 36, "CuArrTrack: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, layer) == 40, "CuArrTrack: layer moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, reserved) == 44, "CuArrTrack: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuArrTrack, nameUtf8) == 48, "CuArrTrack: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuArrTrack) == 560, "CuArrTrack: size changed");

#ifdef __cplusplus
}
#endif
