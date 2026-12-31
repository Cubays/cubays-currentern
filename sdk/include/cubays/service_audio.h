/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.audio" v1 (Cubays 1.3.0): reads and edits the audio events of the active project: cut,
 * glue, move, copy, repeat, trim, delete, volume, fades, pitch, mute, name, crossfade, stretch. Writing is part of an edit of
 * "cubays.exp.arrange", so audio events, tracks, notes and automation can be one row of Cubase's Edit History.
 *
 *   const CuArrangeApi* ar = cuGetArrangeApi(host);
 *   const CuAudioApi*   ev = cuGetAudioApi(host);           // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   // everything of a track from bar 9 on one bar later; an event that crosses bar 9 is cut there
 *   CuArrPosition at = { sizeof at };
 *   CuAudioEvent  e[256];
 *   CuAudioEventId late[256];
 *   e[0].structSize = sizeof e[0];
 *   int n = ev->eventList(track, 0, e, 256), k = 0;
 *   uint64_t row = 0;
 *   if (n >= 0 && n <= 256 && ar->posAtBar(9, 1.0, &at) == CU_ARR_OK && ar->begin(host, 0) == CU_ARR_OK) {
 *       for (int i = 0; i < n; ++i) {
 *           if (e[i].endPpq <= at.ppq + 1e-5) continue;
 *           late[k] = e[i].id;
 *           if (e[i].startPpq < at.ppq - 1e-5) ev->eventCut(host, e[i].id, at.ppq, NULL, &late[k]);
 *           ++k;
 *       }
 *       ev->eventsMove(host, late, k, at.barLengthPpq);
 *       ar->commit(host, "One bar later from bar 9", &row);  // refused: ar->lastError says which call and why
 *   }
 *
 * UI thread only (elsewhere every function answers CU_ARR_BAD_ARG). Requires a trusted symbol map, "cubays.exp.arrange" and
 * every checked Cubase function it uses: NULL otherwise (all-or-nothing). Everything is read from Cubase at the call.
 *
 * What an audio event is. A window on a clip: it says which part of the clip is heard, where in the project, and how loud. Cutting,
 * trimming and deleting events changes no audio file and no clip. The file, the clip's name and its Musical Mode belong to the clip and
 * count for every event that shows it; only clipChange touches them.
 *
 * Positions are quarter notes from the start of the project, as in "cubays.exp.arrange", also on tracks with linear time base. The
 * length of an event is a time: it stays the same number of seconds wherever the event is, so in quarter notes it changes with the
 * tempo. An event whose clip is in Musical Mode keeps its quarter notes instead, and so does an audio part on a track with musical
 * time base.
 *
 * Audio parts. A part holds events of its own. On a track it is one object of eventList (kind CU_AUDIO_PART), and what is in it is
 * listed with its id. The events in a part can only be read in this version: an edit of one answers CU_AUDIO_IN_PART.
 *
 * Ids are those of "cubays.exp.arrange": they stay valid across edits and across undo and redo, and end when another project becomes
 * active. A cut makes two new events: the id of the one that was cut answers CU_ARR_GONE, brought back by undo it has it again.
 *
 * Automation does not move along: an edit of this service leaves every curve where it is. automationFollows tells whether the user has
 * Cubase's own switch "Automation follows Events" on; move the points yourself with "cubays.exp.automation".
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_arrange.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_AUDIO_NAME "cubays.exp.audio"
#define CU_AUDIO_API_VERSION 1

typedef uint64_t CuAudioEventId;
typedef uint64_t CuAudioKept;         /* 0: none. See eventKeep */

#define CU_AUDIO_EVENTS_MAX 20000     /* events one call takes */
#define CU_AUDIO_SILENCE_DB (-255.0)  /* the volume -oo, read and set */

/* Every function answers CuArrStatus values, and these: */
enum {
    CU_AUDIO_IN_PART      = -50, /* the event is in an audio part: only read in this version */
    CU_AUDIO_MUSICAL_MODE = -51, /* the clip is in Musical Mode: Cubase itself stretches it to the tempo */
    CU_AUDIO_NO_OVERLAP   = -52, /* eventsCrossfade: the first event does not reach into the second */
    CU_AUDIO_IN_CROSSFADE = -53, /* eventCut: the position is inside of a crossfade; eventChange: the fade is one of a crossfade */
    CU_AUDIO_STILL_THERE  = -54, /* eventRestore: the event is in the project, brought back by Undo or restored before */
    CU_AUDIO_NO_TEMPO     = -55, /* clipChange: Cubase has no tempo for the clip, so it cannot follow the one of the project */
    CU_AUDIO_SLICED       = -56  /* clipChange: the clip is cut into slices at its hitpoints; Cubase does not let it follow the tempo */
};
enum {
    CU_AUDIO_WORKING      = 1    /* processState */
};

/* CuAudioEvent.kind */
enum {
    CU_AUDIO_EVENT = 1,
    CU_AUDIO_PART  = 2
};

typedef struct CuAudioEvent {
    uint32_t structSize;
    uint32_t flags;                /* CU_AUDIO_MUTED .. */
    CuAudioEventId id;
    CuAudioEventId part;           /* the audio part it is in; 0: directly on the track */
    CuTrack  track;
    int32_t  kind;                 /* CU_AUDIO_EVENT, CU_AUDIO_PART */
    int32_t  eventCount;           /* CU_AUDIO_PART: the events in it; else 0 */
    double   startPpq, endPpq;
    double   startSeconds, endSeconds;
    /* What follows, up to the name, is 0 for a part. */
    double   earliestPpq, latestPpq;   /* how far its edges can be drawn out (CU_AUDIO_START, CU_AUDIO_END) until the clip has no more
                                          sound; not before the start and past the end of the project */
    double   offsetSeconds;        /* the sound it starts with: seconds from the start of the clip, at the event's own stretch */
    double   gainDb;               /* the event volume; CU_AUDIO_SILENCE_DB for -oo */
    double   fadeInSeconds, fadeOutSeconds;
    double   fadeInPpq, fadeOutPpq;    /* the same lengths in quarter notes, where they are */
    CuAudioEventId crossfadeBefore, crossfadeAfter;    /* the event it is crossfaded with at its start / its end; 0: none */
    double   semitones;            /* its pitch; 0.5 = 50 cents higher */
    double   stretch;              /* its length by the length of the same sound in the clip: 2 = twice as long */
    char     nameUtf8[256];        /* its own name, else the clip's. NUL-terminated, cut at a character */
} CuAudioEvent;
/* CuAudioEvent.flags */
enum {
    CU_AUDIO_MUTED        = 1u << 0,  /* the event itself; a muted track is not in it */
    CU_AUDIO_SELECTED     = 1u << 1,  /* selected in the project window (in a part: in the Audio Part Editor) */
    CU_AUDIO_LOCKED       = 1u << 2,  /* the event itself; a locked or frozen track is not in it */
    CU_AUDIO_MUSICAL      = 1u << 3,  /* its clip is in Musical Mode */
    CU_AUDIO_OWN_NAME     = 1u << 4,  /* the event has a name of its own */
    CU_AUDIO_VOLUME_CURVE = 1u << 5   /* a volume curve is drawn in it; it counts on top of gainDb: volumeCurve */
};

/* The clip an event shows. */
typedef struct CuAudioClip {
    uint32_t structSize;
    uint32_t flags;                /* CU_AUDIO_CLIP_MUSICAL */
    int64_t  frames;
    double   sampleRate;
    double   lengthSeconds;        /* unstretched */
    double   bpm;                  /* the tempo Cubase has for it; 0: none. Cubase guesses it for some files: a hint, no fact */
    int32_t  uses;                 /* how many events show it */
    int32_t  reserved;             /* 0 */
    char     nameUtf8[256];
    char     fileUtf8[1024];       /* the full path; "" when it does not fit or Cubase has none */
    /* As the Sample Editor shows it under Definition; 0: Cubase has none. */
    int32_t  numerator, denominator;
    int32_t  bars, beats;          /* the length of the whole clip */
} CuAudioClip;
enum {
    CU_AUDIO_CLIP_MUSICAL = 1u << 0,   /* it follows the tempo of the project: Follow Tempo in the Sample Editor, once called Musical Mode */
    CU_AUDIO_CLIP_SLICED  = 1u << 1
};

/* clipChange: which fields to write */
enum {
    CU_AUDIO_CLIP_MODE      = 1u << 0,
    CU_AUDIO_CLIP_BPM       = 1u << 1,
    CU_AUDIO_CLIP_SIGNATURE = 1u << 2,
    CU_AUDIO_CLIP_LENGTH    = 1u << 3   /* sets the tempo, too: not together with CU_AUDIO_CLIP_BPM */
};
typedef struct CuAudioClipChange {
    uint32_t structSize;
    uint32_t fields;               /* CU_AUDIO_CLIP_MODE ..; the other fields are not looked at */
    int32_t  musical;              /* 1: follow the tempo of the project, 0: play as fast as the file */
    int32_t  reserved;             /* 0 */
    double   bpm;                  /* from 20 to 500 */
    int32_t  numerator, denominator;
    int32_t  bars, beats;          /* the length of the whole clip; beats less than a bar */
} CuAudioClipChange;

/* eventChange: which fields to write */
enum {
    CU_AUDIO_START    = 1u << 0,   /* trims: the sound stays where it is in the project. eventsMove moves */
    CU_AUDIO_END      = 1u << 1,
    CU_AUDIO_GAIN     = 1u << 2,
    CU_AUDIO_FADE_IN  = 1u << 3,
    CU_AUDIO_FADE_OUT = 1u << 4,
    CU_AUDIO_PITCH    = 1u << 5,
    CU_AUDIO_MUTE     = 1u << 6,
    CU_AUDIO_NAME     = 1u << 7,
    /* how some of them are meant */
    CU_AUDIO_GAIN_BY   = 1u << 16, /* gainDb is added to the present volume */
    CU_AUDIO_PITCH_BY  = 1u << 17, /* semitones are added to the present pitch: -1 = a semitone lower, a fine tune stays */
    CU_AUDIO_FADES_PPQ = 1u << 18  /* fadeIn and fadeOut are quarter notes: from the start on, and up to the end of the event */
};
typedef struct CuAudioChange {
    uint32_t    structSize;
    uint32_t    fields;            /* CU_AUDIO_START ..; the other fields are not looked at */
    double      startPpq, endPpq;
    double      gainDb;            /* from -120 to 24, or CU_AUDIO_SILENCE_DB */
    double      fadeIn, fadeOut;   /* seconds, or quarter notes with CU_AUDIO_FADES_PPQ; 0: none */
    double      semitones;         /* from -24 to 24 */
    int32_t     muted;             /* 0 or 1 */
    int32_t     reserved;          /* 0 */
    const char* nameUtf8;          /* ""; back to the name of the clip */
} CuAudioChange;

/* The volume curve drawn in an event: one point. Before the first one its volume holds, after the last one that of the last. */
#define CU_AUDIO_VOLUME_POINTS_MAX 20000
typedef struct CuAudioVolumePoint {
    double   ppq;                  /* in the project, not in the event */
    double   gainDb;               /* from -60 to 24 */
    float    curveX, curveY;       /* CU_AUDIO_POINT_CURVED: as in CuAutoPoint of "cubays.exp.automation" */
    float    curveWeight;
    uint32_t flags;                /* how it goes on to the next point; 0: straight */
} CuAudioVolumePoint;
enum {
    CU_AUDIO_POINT_CURVED = 1u << 0,
    CU_AUDIO_POINT_STEP   = 1u << 1    /* the volume holds until the next point */
};

/* The shape of a fade: from the first point, x 0, to the last one, x 1, over the length of the fade. */
#define CU_AUDIO_SHAPE_POINTS_MAX 1000
typedef struct CuAudioShapePoint {
    double x;                      /* part of the length */
    double y;                      /* 0: silent, 1: the full volume of the event */
} CuAudioShapePoint;
/* How it goes through its points: the three buttons of Cubase's fade editor */
enum {
    CU_AUDIO_SHAPE_OTHER  = 0,     /* read only */
    CU_AUDIO_SHAPE_LINES  = 1,
    CU_AUDIO_SHAPE_SPLINE = 2,
    CU_AUDIO_SHAPE_DAMPED = 3      /* a spline that does not swing over its points */
};

/* One process in the list of an event, as Cubase's Direct Offline Processing window has it. */
#define CU_AUDIO_PROCESSES_MAX 32      /* one processRun takes */
typedef struct CuAudioProcess {
    uint32_t structSize;
    int32_t  kind;                 /* CU_AUDIO_PROCESS_* */
    uint32_t flags;                /* read only: CU_AUDIO_PROCESS_OFF .. */
    int32_t  mode;                 /* NORMALIZE, PHASE, FLIP: CU_AUDIO_NORMALIZE_PEAK ..; the fades and ENVELOPE: CU_AUDIO_SHAPE_* */
    double   value;                /* GAIN: dB, from -120 to 24. NORMALIZE: dB or LUFS, from -60 to 0. RESAMPLE: Hz, from 1000 to 384000.
                                      STRETCH: the new length by the old one, 0.1 to 10. PITCH: semitones from -24 to 24, 0.5 = 50 cents */
    double   startSeconds, lengthSeconds;   /* read only: what it was used on, in the clip as it was then */
    const CuAudioShapePoint* points;   /* the fades and ENVELOPE, to write: as fadeShapeSet, over the length of the event. processShape reads them */
    int32_t  pointCount;
    int32_t  reserved;             /* 0 */
    char     algorithmUtf8[64];    /* STRETCH and PITCH: a name of processAlgorithm; "" to write: the first one for that kind */
    char     nameUtf8[64];         /* read only: as Cubase shows it, in its language; of a plug-in: its name */
} CuAudioProcess;
enum {
    CU_AUDIO_PROCESS_OTHER     = 0,    /* read only: a plug-in, or one that is not in this list */
    CU_AUDIO_PROCESS_REVERSE   = 1,
    CU_AUDIO_PROCESS_GAIN      = 2,
    CU_AUDIO_PROCESS_NORMALIZE = 3,
    CU_AUDIO_PROCESS_SILENCE   = 4,
    CU_AUDIO_PROCESS_PHASE     = 5,    /* Invert Phase */
    CU_AUDIO_PROCESS_DC        = 6,    /* Remove DC Offset */
    CU_AUDIO_PROCESS_FLIP      = 7,    /* Stereo Flip: only a stereo clip */
    CU_AUDIO_PROCESS_FADE_IN   = 8,
    CU_AUDIO_PROCESS_FADE_OUT  = 9,
    CU_AUDIO_PROCESS_ENVELOPE  = 10,
    CU_AUDIO_PROCESS_RESAMPLE  = 11,   /* pitch and length change; not while the clip is in Musical Mode */
    CU_AUDIO_PROCESS_STRETCH   = 12,
    CU_AUDIO_PROCESS_PITCH     = 13    /* the length stays */
};
/* CuAudioProcess.flags */
enum {
    CU_AUDIO_PROCESS_OFF      = 1u << 0,   /* bypassed */
    CU_AUDIO_PROCESS_NOT_DONE = 1u << 1,   /* it is in the list, but the sound does not have it */
    CU_AUDIO_PROCESS_PLUGIN   = 1u << 2
};
/* CuAudioProcess.mode */
enum { CU_AUDIO_NORMALIZE_PEAK = 0, CU_AUDIO_NORMALIZE_LOUDNESS = 1 };
enum { CU_AUDIO_PHASE_ALL = 0, CU_AUDIO_PHASE_LEFT = 1, CU_AUDIO_PHASE_RIGHT = 2 };
enum {
    CU_AUDIO_FLIP_SWAP     = 0,        /* left becomes right */
    CU_AUDIO_FLIP_LEFT     = 1,        /* the left one on both */
    CU_AUDIO_FLIP_RIGHT    = 2,
    CU_AUDIO_FLIP_MERGE    = 3,        /* both, mixed, on both */
    CU_AUDIO_FLIP_SUBTRACT = 4
};
typedef struct CuAudioProcessAt {
    CuAudioEventId event;
    int32_t index;                 /* in processList of that event */
    int32_t reserved;              /* 0 */
} CuAudioProcessAt;

/* eventStretch: what `value` is */
typedef enum CuAudioStretch {
    CU_AUDIO_STRETCH_BY     = 1,   /* a factor for the present length: 2 = twice as long */
    CU_AUDIO_STRETCH_TO     = 2,   /* the new CuAudioEvent.stretch: 1 = as the clip is. To a tempo: CuAudioClip.bpm / that tempo */
    CU_AUDIO_STRETCH_LENGTH = 3    /* the new length in quarter notes */
} CuAudioStretch;

typedef struct CuAudioApi {
    uint32_t abiVersion;           /* CU_AUDIO_API_VERSION */
    uint32_t structSize;           /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuAudioApi, api, fn) */
    uint32_t flags;                /* 0 */
    uint32_t reserved;             /* 0 */

    /* ---- reading ---- */
    /* The audio events and parts of an audio track, or with `part` not 0 the events of that part (`track` is not looked at then), in the
     * order of their starts: how many there are; the first `cap` go to `out` (out[0].structSize set by you). */
    int (*eventList)(CuTrack track, CuAudioEventId part, CuAudioEvent* out, int cap);
    int (*eventInfo)(CuAudioEventId event, CuAudioEvent* out);
    /* The audio events and parts that are selected in the project window, on every track, as eventList counts and fills. */
    int (*selectedList)(CuAudioEventId* out, int cap);
    /* CU_ARR_WRONG_KIND for a part. */
    int (*clipInfo)(CuAudioEventId event, CuAudioClip* out);
    /* 1: "Automation follows Events" is on in Cubase, 0: off. */
    int (*automationFollows)(void);

    /* ---- editing: between begin and commit of "cubays.exp.arrange" ----
     * What an edit is refused for, and how, is said at begin in service_arrange.h; the edit is then taken back as a whole. An event or
     * a track that is locked answers CU_ARR_LOCKED. `event` may be a part where nothing else is said. eventCut and eventsGlue:
     * CU_ARR_FAILED on a build of Cubase that has them not where the core looks for them. */
    /* Both sides play on without a gap. `beforeOut`, `afterOut`: the two new events; may be NULL. When the event is in a group
     * (Edit > Group), the cut ends that group, as Cubase's own does; undo brings it back. */
    int (*eventCut)(const CuHost* self, CuAudioEventId event, double ppq, CuAudioEventId* beforeOut, CuAudioEventId* afterOut);
    /* All by the same distance on their tracks; below 0: earlier. */
    int (*eventsMove)(const CuHost* self, const CuAudioEventId* events, int count, double byPpq);
    /* With volume, fades, pitch and stretch, without a crossfade. The copy shows the same clip and lies on top of what is there. */
    int (*eventCopy)(const CuHost* self, CuAudioEventId event, CuTrack track, double startPpq, CuAudioEventId* out);
    /* To another audio track: as eventCopy, and the event itself is taken away. */
    int (*eventToTrack)(const CuHost* self, CuAudioEventId event, CuTrack track, double startPpq, CuAudioEventId* out);
    int (*eventsDelete)(const CuHost* self, const CuAudioEventId* events, int count);
    /* The edges first, then the fades. A part takes CU_AUDIO_START, _END, _MUTE and _NAME, all else CU_ARR_WRONG_KIND.
     * Crossfaded events: whenever one of them gets another edge or place, Cubase makes both fades as long as the new overlap, and
     * without one the crossfade ends; read them again after the commit. */
    int (*eventChange)(const CuHost* self, CuAudioEventId event, const CuAudioChange* change);
    /* on 1: over the whole overlap of the two, whose first one must reach into the second (draw out an edge before); their fades there
     * are replaced. 0: takes it away and its two fades too. CU_ARR_WRONG_KIND for a part. */
    int (*eventsCrossfade)(const CuHost* self, CuAudioEventId first, CuAudioEventId second, int on);
    /* The start stays, the pitch too; the fades keep their length. `how`: CuAudioStretch. CU_ARR_WRONG_KIND for a part. */
    int (*eventStretch)(const CuHost* self, CuAudioEventId event, int how, double value);

    /* ---- bringing back an event you deleted or cut ----
     * rowUndo of "cubays.exp.arrange" is the exact way, but only while your row is the newest. For later: eventKeep before the edit. It
     * copies the event or the audio part with all that is in it. The copy is in no project, nobody sees it and it makes no row. It
     * holds its clips, as Cubase's clipboard does: the Pool can show them as not used. One the user takes out of it there comes back
     * with the event; one he puts into the Trash there stays in the Trash, in use. It ends with eventLetGo, with your mod, and when another project becomes active (CU_ARR_GONE then). Not possible
     * with an event in a part (CU_AUDIO_IN_PART): keep the part. */
    int (*eventKeep)(const CuHost* self, CuAudioEventId event, CuAudioKept* out);
    /* Within an edit: writes what is kept to `track`, an audio track, where it was in time, into the version that is active now, with
     * a new id. Everything an event has comes back, also its place in the stack where events overlap, but not its crossfades
     * (eventsCrossfade makes them again) and not the group it was in. CU_ARR_GONE: the track is gone, or the event is not kept any more.
     * After a cut: delete the pieces that are still there first, in the same edit. What is kept stays, for the case that this edit
     * is undone. */
    int (*eventRestore)(const CuHost* self, CuAudioKept kept, CuTrack track, CuAudioEventId* out);
    int (*eventLetGo)(const CuHost* self, CuAudioKept kept);

    /* ---- within an edit, too ---- */
    /* Makes one out of 2 to CU_ARR_PIECES_MAX events or parts of one track, as Cubase's Glue: two halves of a cut are one event again,
     * all else becomes one audio part with the events in it (their edits then answer CU_AUDIO_IN_PART). */
    int (*eventsGlue)(const CuHost* self, const CuAudioEventId* events, int count, CuAudioEventId* out);
    /* `times` copies on the same track, each as eventCopy makes it, the first `everyPpq` after the event (0: they follow each other
     * without a gap), up to the end of the project. `shared` counts for an audio part: 1: shared copies, a change in one shows in all;
     * 0: each with events of its own. idsOut (NULL: not wanted) gets `times` ids. */
    int (*eventRepeat)(const CuHost* self, CuAudioEventId event, int times, double everyPpq, int shared, CuAudioEventId* idsOut);

    /* ---- the clip ---- */
    /* Reading: the events that show the same clip as `event`, itself among them, on every track and in audio parts, counted and filled as
     * by eventList. */
    int (*clipEvents)(CuAudioEventId event, CuAudioEventId* out, int cap);
    /* Within an edit: changes the clip `event` shows, as Sample Editor > Definition does, and so every event that shows it, on every track
     * and in audio parts. The starts stay. Switched on, each event becomes as many bars long as its sound has at the
     * tempo of the clip, and loses a stretch of its own; switched off, it plays the same piece as fast as the file. In between a new tempo
     * or length of the clip makes the events shorter or longer at once. The fades keep their seconds. CU_ARR_FAILED on a build of Cubase
     * where the core does not find what this takes. */
    int (*clipChange)(const CuHost* self, CuAudioEventId event, const CuAudioClipChange* change);

    /* ---- the volume curve in an event, the shape of its fades ----
     * CU_ARR_WRONG_KIND for a part, CU_ARR_FAILED on a build of Cubase where the core does not find what they take. */
    /* The points in their order, also those a trimmed edge hides: how many there are; the first `cap` go to `out`. 0: none is drawn. */
    int (*volumeCurve)(CuAudioEventId event, CuAudioVolumePoint* out, int cap);
    /* `which`: CU_AUDIO_FADE_IN or CU_AUDIO_FADE_OUT; `kind` (may be NULL): CU_AUDIO_SHAPE_*. How many points; 0: no fade. */
    int (*fadeShape)(CuAudioEventId event, int which, int* kind, CuAudioShapePoint* out, int cap);
    /* Within an edit: the whole curve anew, no point outside of the event (CU_ARR_OUT_OF_RANGE). count 0: takes it away. */
    int (*volumeCurveSet)(const CuHost* self, CuAudioEventId event, const CuAudioVolumePoint* points, int count);
    /* Within an edit: at least the points at x 0 and x 1. The length of the fade stays; an event without one there (eventChange makes
     * it) answers CU_ARR_OUT_OF_RANGE. */
    int (*fadeShapeSet)(const CuHost* self, CuAudioEventId event, int which, int kind, const CuAudioShapePoint* points, int count);

    /* ---- Direct Offline Processing ----
     * Cubase's own processes on the sound of an event. The file of the user stays as it is: Cubase writes a new one, and the process
     * goes to the end of a list the event keeps, from which each can be taken away again. Its window is not needed and does not open.
     * CU_ARR_WRONG_KIND for a part, CU_ARR_FAILED on a build of Cubase where the core does not find what they take. */
    /* Reading: how many there are, the first one used first; the first `cap` go to `out` (out[0].structSize set by you). */
    int (*processList)(CuAudioEventId event, CuAudioProcess* out, int cap);
    /* The points of a fade or an envelope in that list, counted and filled as by fadeShape. */
    int (*processShape)(CuAudioEventId event, int index, int* kind, CuAudioShapePoint* out, int cap);
    /* The algorithms of Time Stretch and Pitch Shift: how many there are; the name of number `index` goes to `nameUtf8` (NULL: not wanted). */
    int (*processAlgorithm)(int index, char* nameUtf8, int cap);
    /* Not within an edit: Cubase computes on a thread of its own and stays free meanwhile, then it makes one Edit History row
     * with this title for all of it. CU_ARR_OK: it has begun; ask processState until it has ended, and make no edit before. All
     * the processes, in this order, on each of the events. Only the part of the clip an event shows is changed. An event whose clip
     * others show too (CuAudioClip.uses) gets a clip of its own first, in the same row: the others keep their sound.
     * Refused as begin of "cubays.exp.arrange", and lastError there tells why: also Cubase's own reason why a process is not possible with
     * this clip (CU_ARR_WRONG_KIND). CU_ARR_BUSY: also while Cubase still computes another one. Cubase shows these settings as
     * its last ones the next time the process is chosen by hand, as after every use. */
    int (*processRun)(const CuHost* self, const CuAudioEventId* events, int eventCount, const CuAudioProcess* processes, int processCount, const char* titleUtf8);
    /* The same for taking some out of their lists; those behind them are computed anew. */
    int (*processDrop)(const CuHost* self, const CuAudioProcessAt* which, int count, const char* titleUtf8);
    /* How the last processRun or processDrop of your mod goes on. CU_AUDIO_WORKING; then CU_ARR_OK and its row, as commit gives it, or
     * CU_ARR_FAILED: Cubase could not do it, and its row was taken back if there was one (lastError says whether). Another project
     * became active meanwhile: CU_ARR_PROJECT_CHANGED, the row stays in the one it was begun in. CU_ARR_NO_EDIT: none was begun, or its
     * end was told already, and Cubase computes nothing: Undo and Redo of a process compute too, and it is CU_AUDIO_WORKING until then.
     * The other editing calls are not refused while Cubase computes. */
    int (*processState)(const CuHost* self, uint64_t* rowOut);
} CuAudioApi;

/* The running core's "cubays.exp.audio" v1, or NULL. Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuAudioApi* cuGetAudioApi(const CuHost* host)
{
    const CuAudioApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuAudioApi*)host->service(host, CU_SVC_AUDIO_NAME, CU_AUDIO_API_VERSION);
    if (!api || api->abiVersion != CU_AUDIO_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, structSize) == 0, "CuAudioEvent: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, flags) == 4, "CuAudioEvent: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, id) == 8, "CuAudioEvent: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, part) == 16, "CuAudioEvent: part moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, track) == 24, "CuAudioEvent: track moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, kind) == 32, "CuAudioEvent: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, eventCount) == 36, "CuAudioEvent: eventCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, startPpq) == 40, "CuAudioEvent: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, endPpq) == 48, "CuAudioEvent: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, startSeconds) == 56, "CuAudioEvent: startSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, endSeconds) == 64, "CuAudioEvent: endSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, earliestPpq) == 72, "CuAudioEvent: earliestPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, latestPpq) == 80, "CuAudioEvent: latestPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, offsetSeconds) == 88, "CuAudioEvent: offsetSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, gainDb) == 96, "CuAudioEvent: gainDb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, fadeInSeconds) == 104, "CuAudioEvent: fadeInSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, fadeOutSeconds) == 112, "CuAudioEvent: fadeOutSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, fadeInPpq) == 120, "CuAudioEvent: fadeInPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, fadeOutPpq) == 128, "CuAudioEvent: fadeOutPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, crossfadeBefore) == 136, "CuAudioEvent: crossfadeBefore moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, crossfadeAfter) == 144, "CuAudioEvent: crossfadeAfter moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, semitones) == 152, "CuAudioEvent: semitones moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, stretch) == 160, "CuAudioEvent: stretch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioEvent, nameUtf8) == 168, "CuAudioEvent: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioEvent) == 424, "CuAudioEvent: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, structSize) == 0, "CuAudioClip: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, flags) == 4, "CuAudioClip: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, frames) == 8, "CuAudioClip: frames moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, sampleRate) == 16, "CuAudioClip: sampleRate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, lengthSeconds) == 24, "CuAudioClip: lengthSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, bpm) == 32, "CuAudioClip: bpm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, uses) == 40, "CuAudioClip: uses moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, reserved) == 44, "CuAudioClip: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, nameUtf8) == 48, "CuAudioClip: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, fileUtf8) == 304, "CuAudioClip: fileUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, numerator) == 1328, "CuAudioClip: numerator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, denominator) == 1332, "CuAudioClip: denominator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, bars) == 1336, "CuAudioClip: bars moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClip, beats) == 1340, "CuAudioClip: beats moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioClip) == 1344, "CuAudioClip: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, structSize) == 0, "CuAudioClipChange: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, fields) == 4, "CuAudioClipChange: fields moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, musical) == 8, "CuAudioClipChange: musical moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, reserved) == 12, "CuAudioClipChange: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, bpm) == 16, "CuAudioClipChange: bpm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, numerator) == 24, "CuAudioClipChange: numerator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, denominator) == 28, "CuAudioClipChange: denominator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, bars) == 32, "CuAudioClipChange: bars moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioClipChange, beats) == 36, "CuAudioClipChange: beats moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioClipChange) == 40, "CuAudioClipChange: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, structSize) == 0, "CuAudioChange: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, fields) == 4, "CuAudioChange: fields moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, startPpq) == 8, "CuAudioChange: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, endPpq) == 16, "CuAudioChange: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, gainDb) == 24, "CuAudioChange: gainDb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, fadeIn) == 32, "CuAudioChange: fadeIn moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, fadeOut) == 40, "CuAudioChange: fadeOut moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, semitones) == 48, "CuAudioChange: semitones moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, muted) == 56, "CuAudioChange: muted moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, reserved) == 60, "CuAudioChange: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioChange, nameUtf8) == 64, "CuAudioChange: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioChange) == 72, "CuAudioChange: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioVolumePoint, ppq) == 0, "CuAudioVolumePoint: ppq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioVolumePoint, gainDb) == 8, "CuAudioVolumePoint: gainDb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioVolumePoint, curveX) == 16, "CuAudioVolumePoint: curveX moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioVolumePoint, curveY) == 20, "CuAudioVolumePoint: curveY moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioVolumePoint, curveWeight) == 24, "CuAudioVolumePoint: curveWeight moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioVolumePoint, flags) == 28, "CuAudioVolumePoint: flags moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioVolumePoint) == 32, "CuAudioVolumePoint: size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioShapePoint) == 16, "CuAudioShapePoint: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, structSize) == 0, "CuAudioProcess: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, kind) == 4, "CuAudioProcess: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, flags) == 8, "CuAudioProcess: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, mode) == 12, "CuAudioProcess: mode moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, value) == 16, "CuAudioProcess: value moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, startSeconds) == 24, "CuAudioProcess: startSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, lengthSeconds) == 32, "CuAudioProcess: lengthSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, points) == 40, "CuAudioProcess: points moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, pointCount) == 48, "CuAudioProcess: pointCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, reserved) == 52, "CuAudioProcess: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, algorithmUtf8) == 56, "CuAudioProcess: algorithmUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcess, nameUtf8) == 120, "CuAudioProcess: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioProcess) == 184, "CuAudioProcess: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcessAt, event) == 0, "CuAudioProcessAt: event moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcessAt, index) == 8, "CuAudioProcessAt: index moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioProcessAt, reserved) == 12, "CuAudioProcessAt: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioProcessAt) == 16, "CuAudioProcessAt: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, abiVersion) == 0, "CuAudioApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, structSize) == 4, "CuAudioApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, flags) == 8, "CuAudioApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, reserved) == 12, "CuAudioApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventList) == CU_SERVICE_HEADER_SIZE, "CuAudioApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventInfo) == 24, "CuAudioApi: eventInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, selectedList) == 32, "CuAudioApi: selectedList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, clipInfo) == 40, "CuAudioApi: clipInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, automationFollows) == 48, "CuAudioApi: automationFollows moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventCut) == 56, "CuAudioApi: eventCut moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventsMove) == 64, "CuAudioApi: eventsMove moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventCopy) == 72, "CuAudioApi: eventCopy moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventToTrack) == 80, "CuAudioApi: eventToTrack moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventsDelete) == 88, "CuAudioApi: eventsDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventChange) == 96, "CuAudioApi: eventChange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventsCrossfade) == 104, "CuAudioApi: eventsCrossfade moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventStretch) == 112, "CuAudioApi: eventStretch moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventKeep) == 120, "CuAudioApi: eventKeep moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventRestore) == 128, "CuAudioApi: eventRestore moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventLetGo) == 136, "CuAudioApi: eventLetGo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventsGlue) == 144, "CuAudioApi: eventsGlue moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, eventRepeat) == 152, "CuAudioApi: eventRepeat moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, clipEvents) == 160, "CuAudioApi: clipEvents moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, clipChange) == 168, "CuAudioApi: clipChange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, volumeCurve) == 176, "CuAudioApi: volumeCurve moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, fadeShape) == 184, "CuAudioApi: fadeShape moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, volumeCurveSet) == 192, "CuAudioApi: volumeCurveSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, fadeShapeSet) == 200, "CuAudioApi: fadeShapeSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, processList) == 208, "CuAudioApi: processList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, processShape) == 216, "CuAudioApi: processShape moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, processAlgorithm) == 224, "CuAudioApi: processAlgorithm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, processRun) == 232, "CuAudioApi: processRun moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, processDrop) == 240, "CuAudioApi: processDrop moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuAudioApi, processState) == 248, "CuAudioApi: processState moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuAudioApi) == 256, "CuAudioApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
