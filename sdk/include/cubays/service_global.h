/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.global" v1 (Cubays 1.3.0): what holds for the whole song of the active project: tempo,
 * time signatures, markers, chords, and the sections of the Arranger track. Writing is part of an edit of
 * "cubays.exp.arrange", so a tempo, the chords and the notes that go with them can be one row of Cubase's Edit History.
 *
 *   const CuArrangeApi* ar = cuGetArrangeApi(host);
 *   const CuGlobalApi*  gl = cuGetGlobalApi(host);          // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   // bars 5 to 8 (4/4) at 90, then as before; C Am F G below them, one a bar
 *   CuGlbTempoPoint slow = { 16.0, 90.0 };
 *   CuGlbChord c[4];
 *   const char* text[4] = { "C", "Am7", "F", "G/B" };
 *   for (int i = 0; i < 4; ++i) { c[i].structSize = sizeof c[i]; gl->chordParse(text[i], &c[i]); c[i].ppq = 16.0 + 4 * i; }
 *   if (ar->begin(host, 0) == CU_ARR_OK) {
 *       gl->tempoReplace(host, 16.0, 32.0, &slow, 1, CU_GLB_AFTER_KEEP, NULL);
 *       gl->chordsReplace(host, 16.0, 32.0, c, 4, CU_GLB_AFTER_KEEP, NULL);
 *       ar->commit(host, "Slow verse", &row);               // refused: ar->lastError says which call and why
 *   }
 *
 * UI thread only (elsewhere every function answers CU_ARR_BAD_ARG). Requires a trusted symbol map, "cubays.exp.arrange" and
 * every checked Cubase function it uses: NULL otherwise (all-or-nothing). Everything is read from Cubase at the call.
 *
 * Positions are quarter notes from the start of the project, as in "cubays.exp.arrange"; bars are counted as Cubase shows them.
 *
 * What moves with a new tempo or time signature. On a track with musical time base everything keeps its quarter note: with
 * another tempo it is heard earlier or later, and with another signature it is in another bar. On a track with linear time
 * base everything keeps its second, so a new tempo changes its quarter notes from there on. An edit takes effect call by
 * call: write the tempo first, and what you write after it, also on tracks with linear time base, lies where you say in the
 * new tempo. A time signature moves the later ones: each of them keeps its bar number, not its quarter note.
 *
 * Tracks that follow the chords (Chord Track > Follow Chord Track in the Inspector) get other notes from Cubase when a chord
 * changes, in the same row; an Undo gives them back. chordsReplace says which ones.
 *
 * A Marker, Chord or Arranger track the project does not have is made by the first write, in the same row. A project can have
 * several Marker tracks and several track versions: the active one is meant.
 *
 * v1 is experimental: it may change in an incompatible way under a new name or version. Ask for it with cuGetGlobalApi and do
 * without it on NULL.
 */
#pragma once
#include <cubays/service_arrange.h>
#include <cubays/service_song.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_GLOBAL_NAME "cubays.exp.global"
#define CU_GLOBAL_API_VERSION 1u

/* What a range call leaves behind its range [fromPpq, toPpq). */
typedef enum CuGlbAfter {
    CU_GLB_AFTER_KEEP = 0,         /* from toPpq on as it was before the call */
    CU_GLB_AFTER_HOLD = 1,         /* your last value holds up to the next point or chord behind the range */
    CU_GLB_AFTER_RAW  = 2          /* only what you give is written, nothing around it: to put back what a list gave before */
} CuGlbAfter;
#define CU_GLB_POINTS_MAX 2000     /* points or chords in one call */

/* ---- tempo ---- */
typedef struct CuGlbTempoInfo {
    uint32_t structSize;
    int32_t  trackOn;              /* 0: the Tempo track is off, Cubase plays everything in fixedBpm and the points have no effect */
    double   fixedBpm;
    int32_t  points;               /* at least 1, the one at the start */
    int32_t  reserved;             /* 0 */
    double   minBpm, maxBpm;       /* what Cubase takes */
} CuGlbTempoInfo;

typedef struct CuGlbTempoPoint {
    double  ppq;
    double  bpm;                   /* quarter notes per minute; Cubase keeps about 7 digits */
    int32_t ramp;                  /* 1: the tempo goes in a straight line from the point before to this one. 0: it jumps here */
    int32_t reserved;              /* 0 */
} CuGlbTempoPoint;

/* ---- time signature ---- */
typedef struct CuGlbSignature {
    int32_t bar;                   /* it holds from the start of this bar */
    int32_t numerator, denominator;
    int32_t reserved;              /* 0 */
    double  ppq;                   /* where this bar starts */
} CuGlbSignature;

/* ---- chords ---- */
typedef struct CuGlbChord {
    uint32_t structSize;           /* in a list only that of the first one is looked at */
    int32_t  root;                 /* 0..11, 0 is C */
    int32_t  bass;                 /* 0..11; the root when no other one is named */
    uint32_t notes;                /* the notes above the root: bit k is the one k + 1 semitones above it, bits 0 to 10. C 0x48,
                                      Cm7 0x244. A 9 is the 2, an 11 the 4, a 13 the 6. 0: no chord from here on */
    double   ppq;                  /* it holds up to the next one */
    char     nameUtf8[64];         /* only read: as Cubase shows it */
} CuGlbChord;

typedef struct CuGlbChordInfo {
    uint32_t structSize;
    int32_t  exists;               /* 0: the project has no Chord track; then the rest is 0 */
    int32_t  chords;
    int32_t  scales;               /* scale events, which this service neither reads nor writes */
    int32_t  autoScales;           /* 1: Cubase makes the scale events from the chords */
    int32_t  autoVoicings;         /* 1: Cubase chooses the voicing of a new chord */
    int32_t  followers;            /* tracks that follow it */
    int32_t  reserved;             /* 0 */
} CuGlbChordInfo;

/* How a track follows the Chord track (Inspector, Chords) */
typedef enum CuGlbFollow {
    CU_GLB_FOLLOW_OFF               = 0,
    CU_GLB_FOLLOW_CHORDS            = 1,
    CU_GLB_FOLLOW_SCALES            = 2,
    CU_GLB_FOLLOW_ROOT              = 3,
    CU_GLB_FOLLOW_CHORDS_AND_SCALES = 4,
    CU_GLB_FOLLOW_VOICINGS          = 5,
    CU_GLB_FOLLOW_SINGLE_VOICE      = 6
} CuGlbFollow;

/* What a write did. `out` may be NULL. */
#define CU_GLB_TRACKS_MAX 32
typedef struct CuGlbWritten {
    uint32_t structSize;
    int32_t  removed;              /* points, signatures or chords taken out .. */
    int32_t  added;                /* .. and put in: yours and the ones that keep what is outside of the range */
    int32_t  trackMade;            /* 1: the project had no such track before */
    int32_t  tracksChanged;        /* chordsReplace: so many tracks follow the chords and have other notes now */
    int32_t  reserved;             /* 0 */
    CuTrack  tracks[CU_GLB_TRACKS_MAX];   /* the first ones of them */
} CuGlbWritten;

/* ---- arranger ---- */
typedef struct CuGlbSection {
    uint32_t structSize;           /* in a list only that of the first one is looked at */
    int32_t  nth;                  /* only read: the how manieth section of this name from the left, 1 = the first; of how many: */
    int32_t  ofName;               /* only read */
    int32_t  reserved;             /* 0 */
    double   startPpq, endPpq;
    char     nameUtf8[256];        /* NUL-terminated, cut at a character */
} CuGlbSection;
/* sectionChange: which fields to write */
enum {
    CU_GLB_SECTION_START = 1u << 0,   /* it moves, its length stays unless the end is named too */
    CU_GLB_SECTION_END   = 1u << 1,
    CU_GLB_SECTION_NAME  = 1u << 2
};

/* A chain: an order in which the sections are played. */
typedef struct CuGlbChain {
    uint32_t structSize;           /* in a list only that of the first one is looked at */
    int32_t  active;               /* 1: the one the arranger mode plays */
    int32_t  steps;                /* what chainSteps gives */
    int32_t  reserved;             /* 0 */
    char     nameUtf8[256];
} CuGlbChain;

/* One pass of a section in a chain: a section that is repeated three times gives three. */
typedef struct CuGlbChainStep {
    int32_t section;               /* its index in sectionList */
    int32_t entry;                 /* the line of the Arranger Editor, 0 = first */
    int32_t pass, passes;          /* the 2nd (pass) of 3 (passes) of this line */
    int32_t nth, ofName;           /* the how manieth time the chain plays a section of this name, and how often it does: "the
                                      second chorus" as it is heard. All passes of one section are the same place in the
                                      project: an edit there changes each of them */
    double  startPpq, endPpq;      /* what is played; the last pass can end before the section does */
} CuGlbChainStep;

typedef struct CuGlobalApi {
    uint32_t abiVersion;           /* CU_GLOBAL_API_VERSION */
    uint32_t structSize;           /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuGlobalApi, api, fn) */
    uint32_t flags;                /* 0 */
    uint32_t reserved;             /* 0 */

    /* A list answers how many there are and writes the first `cap` to `out` (NULL with 0: only count), from the left; below 0
     * it is a CuArrStatus. A project without such a track has 0. The writing functions belong between begin and commit of
     * "cubays.exp.arrange"; what they are refused for, and how, is said at begin in service_arrange.h. */

    /* ---- tempo ---- */
    int (*tempoInfo)(CuGlbTempoInfo* out);
    /* The points from `fromPpq` up to, not including, `toPpq`. */
    int (*tempoList)(double fromPpq, double toPpq, CuGlbTempoPoint* out, int cap);
    /* Takes out the points from `fromPpq` up to `toPpq` and writes these (rising positions, inside the range). Where a ramp
     * crosses a border, what is left of it outside keeps its line. A first point of yours with `ramp` starts from the tempo
     * that arrives at fromPpq. CU_GLB_AFTER_KEEP: a last point with `ramp` may lie at toPpq itself, a ritardando up to there;
     * Cubase gets it 1 tick (1/480) earlier. CU_GLB_AFTER_HOLD: a last point may lie at toPpq and replaces the one there;
     * fromPpq = toPpq then changes the tempo from there up to the next point; a ramp to that next point becomes a jump.
     * count 0 only takes out. The point at the start of the project cannot be taken out: without one of yours there it keeps its tempo.
     * Also possible while the Tempo track is off (tempoInfo): then nothing of it is heard. */
    int (*tempoReplace)(const CuHost* self, double fromPpq, double toPpq, const CuGlbTempoPoint* points, int count, int after,
                        CuGlbWritten* out);
    /* Switches the Tempo track on or off. In your open edit it is a part of it (`titleUtf8` is not used and may be NULL);
     * without one an Edit History row of yours under `titleUtf8`. Before or after tempoReplace is the same: the points keep
     * their quarter notes. What you write for tracks with linear time base comes after both, else it is placed with the tempo
     * that played until then and stays at that second. */
    int (*setTempoTrack)(const CuHost* self, int on, const char* titleUtf8);

    /* ---- time signature ---- */
    int (*signatureList)(CuGlbSignature* out, int cap);
    /* From `bar` on, for `bars` bars; 0: up to the next one. After them the one that held there before comes back. 1..32 over
     * 1, 2, 4, 8, 16 or 32. The ones behind keep their bar numbers. */
    int (*signatureSet)(const CuHost* self, int32_t bar, int32_t bars, int32_t numerator, int32_t denominator, CuGlbWritten* out);
    /* The one that begins at `bar`; not the first of the project. None there: CU_ARR_GONE. */
    int (*signatureRemove)(const CuHost* self, int32_t bar);

    /* ---- markers: the list is markerList, below ---- */
    /* A cycle marker with CU_SONG_MARKER_CYCLE in m->flags, else a position marker. m->number 0: Cubase's next free one; a
     * number that is taken gives the next free one too. *numberOut (may be NULL): the one it has. */
    int (*markerAdd)(const CuHost* self, const CuSongMarker* m, int32_t* numberOut);
    /* `which`: number, CU_SONG_MARKER_CYCLE and startPpq as the list gives them. `to`: all of it as it should be; the kind of
     * a marker cannot change, and with a number another one has it keeps its own. */
    int (*markerChange)(const CuHost* self, const CuSongMarker* which, const CuSongMarker* to);
    int (*markerDelete)(const CuHost* self, const CuSongMarker* which);

    /* ---- chords ---- */
    int (*chordInfo)(CuGlbChordInfo* out);
    /* The chords that begin from `fromPpq` up to, not including, `toPpq`. */
    int (*chordList)(double fromPpq, double toPpq, CuGlbChord* out, int cap);
    /* Takes out the chords that begin from `fromPpq` up to `toPpq` and writes these (rising positions, in the range). One
     * that is there already as you want it stays, with its voicing; any other one gets the voicing Cubase gives it.
     * CU_GLB_AFTER_KEEP: the chord that held at toPpq begins there again; where none held, your last one goes on up to the
     * next. */
    int (*chordsReplace)(const CuHost* self, double fromPpq, double toPpq, const CuGlbChord* chords, int count, int after,
                         CuGlbWritten* out);
    /* "C", "Am7", "F#maj9", "Bbsus4", "Dm7b5/Ab", "N.C.": fills root, bass and notes, the rest with 0. CU_ARR_BAD_ARG: not
     * understood. Needs no project. */
    int (*chordParse)(const char* text, CuGlbChord* out);
    /* A CuGlbFollow; CU_ARR_WRONG_KIND for a track that cannot follow. */
    int (*follows)(CuTrack track);

    /* ---- arranger ----
     * A section or a chain is named by its index in the list, which changes when one before it is added, moved or deleted. */
    int (*sectionList)(CuGlbSection* out, int cap);
    /* structSize, borders and name are looked at; an empty name: it has none. *indexOut may be NULL. */
    int (*sectionAdd)(const CuHost* self, const CuGlbSection* section, int32_t* indexOut);
    int (*sectionChange)(const CuHost* self, int32_t index, uint32_t fields, const CuGlbSection* to);
    /* Cubase takes it out of the chains too, in the same row. What lies below it in the project stays. */
    int (*sectionDelete)(const CuHost* self, int32_t index);
    int (*chainList)(CuGlbChain* out, int cap);
    int (*chainSteps)(int32_t chain, CuGlbChainStep* out, int cap);
    /* The arranger mode: Cubase plays the active chain instead of the time line. 1, 0, or a CuArrStatus. */
    int (*arrangerMode)(void);
    /* At once, in no history. CU_ARR_FAILED also right after the Arranger track was made: Cubase has the switch a moment later. */
    int (*setArrangerMode)(const CuHost* self, int on);

    /* The markers and cycle markers of the Marker track, with CU_SONG_MARKER_SELECTED. Markers the user sets by key while the
     * project has no Marker track are in none of its tracks: they are not in the list, and markerChange and markerDelete
     * answer CU_ARR_GONE for them. */
    int (*markerList)(CuSongMarker* out, int cap);
} CuGlobalApi;

/* The running core's "cubays.exp.global" v1, or NULL. Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuGlobalApi* cuGetGlobalApi(const CuHost* host)
{
    const CuGlobalApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuGlobalApi*)host->service(host, CU_SVC_GLOBAL_NAME, CU_GLOBAL_API_VERSION);
    if (!api || api->abiVersion != CU_GLOBAL_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoInfo, trackOn) == 4, "CuGlbTempoInfo: trackOn moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoInfo, fixedBpm) == 8, "CuGlbTempoInfo: fixedBpm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoInfo, points) == 16, "CuGlbTempoInfo: points moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoInfo, reserved) == 20, "CuGlbTempoInfo: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoInfo, minBpm) == 24, "CuGlbTempoInfo: minBpm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoInfo, maxBpm) == 32, "CuGlbTempoInfo: maxBpm moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbTempoInfo) == 40, "CuGlbTempoInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoPoint, bpm) == 8, "CuGlbTempoPoint: bpm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoPoint, ramp) == 16, "CuGlbTempoPoint: ramp moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbTempoPoint, reserved) == 20, "CuGlbTempoPoint: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbTempoPoint) == 24, "CuGlbTempoPoint: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSignature, numerator) == 4, "CuGlbSignature: numerator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSignature, denominator) == 8, "CuGlbSignature: denominator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSignature, reserved) == 12, "CuGlbSignature: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSignature, ppq) == 16, "CuGlbSignature: ppq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbSignature) == 24, "CuGlbSignature: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChord, root) == 4, "CuGlbChord: root moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChord, bass) == 8, "CuGlbChord: bass moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChord, notes) == 12, "CuGlbChord: notes moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChord, ppq) == 16, "CuGlbChord: ppq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChord, nameUtf8) == 24, "CuGlbChord: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbChord) == 88, "CuGlbChord: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChordInfo, exists) == 4, "CuGlbChordInfo: exists moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChordInfo, chords) == 8, "CuGlbChordInfo: chords moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChordInfo, scales) == 12, "CuGlbChordInfo: scales moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChordInfo, autoScales) == 16, "CuGlbChordInfo: autoScales moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChordInfo, autoVoicings) == 20, "CuGlbChordInfo: autoVoicings moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChordInfo, followers) == 24, "CuGlbChordInfo: followers moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChordInfo, reserved) == 28, "CuGlbChordInfo: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbChordInfo) == 32, "CuGlbChordInfo: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbWritten, removed) == 4, "CuGlbWritten: removed moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbWritten, added) == 8, "CuGlbWritten: added moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbWritten, trackMade) == 12, "CuGlbWritten: trackMade moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbWritten, tracksChanged) == 16, "CuGlbWritten: tracksChanged moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbWritten, reserved) == 20, "CuGlbWritten: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbWritten, tracks) == 24, "CuGlbWritten: tracks moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbWritten) == 280, "CuGlbWritten: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSection, nth) == 4, "CuGlbSection: nth moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSection, ofName) == 8, "CuGlbSection: ofName moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSection, reserved) == 12, "CuGlbSection: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSection, startPpq) == 16, "CuGlbSection: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSection, endPpq) == 24, "CuGlbSection: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbSection, nameUtf8) == 32, "CuGlbSection: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbSection) == 288, "CuGlbSection: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChain, active) == 4, "CuGlbChain: active moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChain, steps) == 8, "CuGlbChain: steps moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChain, reserved) == 12, "CuGlbChain: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChain, nameUtf8) == 16, "CuGlbChain: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbChain) == 272, "CuGlbChain: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChainStep, entry) == 4, "CuGlbChainStep: entry moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChainStep, pass) == 8, "CuGlbChainStep: pass moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChainStep, passes) == 12, "CuGlbChainStep: passes moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChainStep, nth) == 16, "CuGlbChainStep: nth moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChainStep, ofName) == 20, "CuGlbChainStep: ofName moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChainStep, startPpq) == 24, "CuGlbChainStep: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlbChainStep, endPpq) == 32, "CuGlbChainStep: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlbChainStep) == 40, "CuGlbChainStep: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, tempoInfo) == CU_SERVICE_HEADER_SIZE, "CuGlobalApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, tempoList) == 24, "CuGlobalApi: tempoList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, tempoReplace) == 32, "CuGlobalApi: tempoReplace moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, setTempoTrack) == 40, "CuGlobalApi: setTempoTrack moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, signatureList) == 48, "CuGlobalApi: signatureList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, signatureSet) == 56, "CuGlobalApi: signatureSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, signatureRemove) == 64, "CuGlobalApi: signatureRemove moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, markerAdd) == 72, "CuGlobalApi: markerAdd moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, markerChange) == 80, "CuGlobalApi: markerChange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, markerDelete) == 88, "CuGlobalApi: markerDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, chordInfo) == 96, "CuGlobalApi: chordInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, chordList) == 104, "CuGlobalApi: chordList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, chordsReplace) == 112, "CuGlobalApi: chordsReplace moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, chordParse) == 120, "CuGlobalApi: chordParse moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, follows) == 128, "CuGlobalApi: follows moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, sectionList) == 136, "CuGlobalApi: sectionList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, sectionAdd) == 144, "CuGlobalApi: sectionAdd moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, sectionChange) == 152, "CuGlobalApi: sectionChange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, sectionDelete) == 160, "CuGlobalApi: sectionDelete moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, chainList) == 168, "CuGlobalApi: chainList moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, chainSteps) == 176, "CuGlobalApi: chainSteps moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, arrangerMode) == 184, "CuGlobalApi: arrangerMode moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, setArrangerMode) == 192, "CuGlobalApi: setArrangerMode moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuGlobalApi, markerList) == 200, "CuGlobalApi: markerList moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuGlobalApi) == 208, "CuGlobalApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
