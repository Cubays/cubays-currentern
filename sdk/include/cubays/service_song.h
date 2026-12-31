/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.song" v1 (Cubays 1.3.0): plays and locates the active project, sets the tempo and
 * the time signature of a song that has one of each, puts an audio file onto a track, and renders a range of the mix
 * or of chosen tracks to a WAV file.
 *
 *   const CuSongApi* song = cuGetSongApi(host);       // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *   song->locate(host, 32.0);  song->play(host);      // from bar 9 of a song in 4/4
 *
 *   static void rendered(void* ctx, const CuSongResult* r)
 *   {
 *       if (r->status == CU_SONG_OK) listen(r->fileUtf8, r->seconds);
 *       else if (r->status == CU_SONG_NOT_RENDERED) say("There is no file: you cancelled.");
 *   }
 *   CuSongRender what = { sizeof what, 0, 32.0, 48.0, NULL, NULL };       // the whole mix, bars 9 to 12, into our folder
 *   int status = song->render(host, &what, rendered, NULL, NULL);         // CU_SONG_OK: started, `rendered` is called later
 *
 * UI thread only (elsewhere every function answers CU_SONG_BAD_ARG). Requires a trusted symbol map and every checked
 * Cubase function it uses: NULL otherwise (all-or-nothing). `self` is your live host table.
 *
 * Positions are quarter notes from the start of the project, as in cubays.exp.arrange, whose posAtBar, posAtSeconds and
 * posAtPpq turn bars and seconds into them and back.
 *
 * importAudio and render run after your call has returned and tell the outcome through your callback, once, on the UI
 * thread, never from inside the call. One of them at a time for all mods: while one runs, every function here that changes
 * something answers CU_SONG_BUSY. The callback does not come when your mod was unloaded or reloaded in the meantime; the
 * work is finished and cleaned up all the same. A callback may start the next one.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_SONG_NAME "cubays.exp.song"
#define CU_SONG_API_VERSION 1

typedef enum CuSongStatus {
    CU_SONG_OK              =   0,
    CU_SONG_NO_PROJECT      =  -1, /* no project is the active one */
    CU_SONG_PROJECT_CHANGED =  -2, /* another project became active before the work was done */
    CU_SONG_GONE            =  -3, /* a named track is not in the active project */
    CU_SONG_WRONG_KIND      =  -4, /* a named track has no audio channel that can be soloed (a MIDI track, a folder, an input or
                                      output). importAudio: the track is not an audio track */
    CU_SONG_OUT_OF_RANGE    =  -5, /* a position before the start or past the end of the project, an end that is not after its
                                      start, a tempo or time signature Cubase does not have */
    CU_SONG_BAD_ARG         =  -6, /* NULL, a structSize that is too small, text that is not UTF-8, not your live host table, not
                                      the UI thread */
    CU_SONG_BUSY            =  -7, /* not now: an import or a render runs, a dialog is open in Cubase, Cubase is undoing or redoing,
                                      or an Edit History group is open (for setTempo and setSignature: one that is not yours).
                                      importAudio and render: the user kept a mouse button or key down or a menu open */
    CU_SONG_RECORDING       =  -8, /* Cubase is recording, audio or MIDI */
    CU_SONG_SEVERAL         =  -9, /* not answered any more */
    CU_SONG_MUTED           = -10, /* every named track is muted, there would be nothing to hear */
    CU_SONG_FILE            = -11, /* import: not a WAV or AIFF file that can be read. render: the path is not absolute, does not end
                                      in .wav, its folder is not there, a file is there already, or the rendered file could not
                                      be moved there (then fileUtf8 says where it is) */
    CU_SONG_NOT_RENDERED    = -12, /* Cubase has finished and there is no file: the user cancelled. Where Cubase's exporter is not known
                                      also: Cubase could not write it, it does not say which of the two */
    CU_SONG_FAILED          = -13, /* Cubase refused it. render: also when it could not write the file; textUtf8 has its words.
                                      importAudio: also when the track is locked. setTempo and setSignature: also
                                      when something they need was not found in this Cubase (the log says what); the rest of the
                                      service works without it */
    CU_SONG_FAULT           = -14, /* Cubase faulted while the call only read; nothing was changed */
    CU_SONG_NEEDS_RESTART   = -15  /* render, until Cubase is started again: it dropped an earlier one when another project became
                                      active, and takes no more. Trying again does not help. Tell the user to
                                      save and restart Cubase before importing or exporting by hand: its own export can crash then */
} CuSongStatus;

/* CuSongTransport.flags */
enum {
    CU_SONG_PLAYING   = 1u << 0,
    CU_SONG_RECORDING_ON = 1u << 1,
    CU_SONG_CYCLE     = 1u << 2
};

typedef struct CuSongTransport {
    uint32_t structSize;
    uint32_t flags;
    double   positionPpq;     /* the project cursor, while playing too */
    double   positionSeconds;
    double   leftPpq;         /* the locators; left is after right when the user has turned them round */
    double   rightPpq;
} CuSongTransport;

/* CuSongTempo.flags */
enum { CU_SONG_TEMPO_FIXED = 1u << 0 };  /* the Tempo track is off: one fixed tempo, whatever events are on it */

typedef struct CuSongTempo {
    uint32_t structSize;
    uint32_t flags;
    double   bpm;             /* quarter notes per minute at the start of the song */
    int32_t  sigNumerator;    /* at the start of the song */
    int32_t  sigDenominator;
    int32_t  tempoEvents;     /* how many there are, the one at the start with them */
    int32_t  signatureEvents; /* the same of time signatures */
    double   nextTempoPpq;    /* where the second tempo event is: setTempo changes the song up to here; -1: there is none */
    double   nextSignaturePpq;   /* the same of time signatures and setSignature */
} CuSongTempo;

/* CuSongImport.tempo: Follow Tempo (Musical Mode) of the imported clip */
typedef enum CuSongImportTempo {
    CU_SONG_TEMPO_CUBASE  = 0, /* as with an import by hand: on for a file that carries a tempo or a number of beats (an ACID chunk; many
                                  one-shots have one, and Cubase does not look at its one-shot flag), whatever is set in Cubase; for any
                                  other file as the user has "Enable Follow Tempo" of Cubase's import options. A clip that is in the
                                  Pool already stays as it is */
    CU_SONG_TEMPO_OWN     = 1, /* off: the sound lasts as long as the file */
    CU_SONG_TEMPO_FOLLOWS = 2  /* on: stretched to the tempo of the project. The tempo of a file that does not say it is Cubase's guess
                                  from the length */
} CuSongImportTempo;

typedef struct CuSongImport {
    uint32_t    structSize;
    uint32_t    tempo;        /* CuSongImportTempo */
    double      startPpq;
    const char* fileUtf8;     /* absolute path of a WAV or AIFF file. The project goes on using this very file, so put it where it can
                                 stay (the project's Audio folder); only when its sample rate is not the project's does Cubase
                                 write a converted copy into the project and use that */
    const char* trackNameUtf8;   /* of a new track; NULL: the name of the file */
    CuTrack     track;        /* the audio track it goes onto; NULL, or a structSize that ends before it: a new one */
} CuSongImport;

typedef struct CuSongRender {
    uint32_t       structSize;
    int32_t        trackCount;   /* 0: the whole mix as it sounds now, with the user's solos and mutes */
    double         startPpq;
    double         endPpq;       /* the file ends here: what rings on after it is cut off */
    const CuTrack* tracks;       /* read during the call. They are soloed for the render: what they feed (groups, FX, the
                                    output) is heard with them. A muted one stays silent */
    const char*    fileUtf8;     /* absolute path ending in .wav, in a folder that exists; never overwrites. NULL: a new name in a
                                    folder of Cubays (%APPDATA%\Cubays\renders). In both cases the file is yours: delete it when
                                    you have no use for it */
} CuSongRender;

typedef struct CuSongResult {
    uint32_t    structSize;
    int32_t     status;       /* CuSongStatus */
    uint32_t    job;          /* the number the call gave */
    int32_t     mutedTracks;  /* render: how many of the named tracks are muted and so not in the file */
    CuTrack     track;        /* import: the track the file is on, valid like any CuTrack. render: NULL */
    double      seconds;      /* render: the length of the file */
    int64_t     frames;       /* the four below describe the rendered or the imported file */
    int32_t     sampleRate;
    int32_t     channels;
    int32_t     bits;
    int32_t     reserved;     /* 0 */
    const char* fileUtf8;     /* the rendered file, "" when there is none; valid during the callback */
    const char* textUtf8;     /* why it did not work, English, for a log; "" when it did; valid during the callback */
    int32_t     otherTracks;  /* render of named tracks: how many others were on Solo as well, so what they play is in the file too. Any
                                 Solo in Cubase takes along every track whose mute automation is read. Groups and FX are not counted */
    int32_t     reserved2;    /* 0 */
    const CuTrack* others;    /* these tracks; NULL when there is none; valid during the callback */
} CuSongResult;

/* CuSongMarker.flags */
enum {
    CU_SONG_MARKER_CYCLE    = 1u << 0,  /* a cycle marker: it has a length and numbers of its own, which Cubase shows in brackets */
    CU_SONG_MARKER_SELECTED = 1u << 1   /* by the user, in the project window or the Marker window */
};

typedef struct CuSongMarker {
    double   startPpq;
    double   endPpq;          /* startPpq for a position marker */
    int32_t  number;          /* the number Cubase shows */
    uint32_t flags;           /* CU_SONG_MARKER_* */
    char     nameUtf8[256];   /* NUL-terminated, cut at a character; "" when it has none */
} CuSongMarker;

typedef void (*CuSongDoneFn)(void* ctx, const CuSongResult* result);

typedef struct CuSongApi {
    uint32_t abiVersion;   /* CU_SONG_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuSongApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* --- transport ---
     * Not in the Edit History, as in Cubase. All but `transport` answer CU_SONG_RECORDING while Cubase records. */
    int (*transport)(CuSongTransport* out);
    int (*play)(const CuHost* self);                      /* from the project cursor. Cubase begins a moment after the call: see transport */
    int (*stop)(const CuHost* self);                      /* a moment after the call; the cursor stays, or goes back to where playing began, as set in Cubase */
    int (*locate)(const CuHost* self, double ppq);        /* moves the project cursor, also while playing */
    int (*setLocators)(const CuHost* self, double leftPpq, double rightPpq);   /* inside the project. Left may be after right or the same,
                                                             so what `transport` tells can be given back */
    int (*setCycle)(const CuHost* self, int on);

    /* --- tempo and time signature ---
     * The tempo or time signature at the start of the song gets the new value, up to the next change; later changes stay as
     * they are (CuSongTempo says how many there are and where the next one is). With the Tempo track off (CU_SONG_TEMPO_FIXED)
     * setTempo sets the one tempo that plays then. For any other place, and to replace the later
     * ones: cubays.exp.global. What is on tracks with musical time base stays at its bars. One Edit History row
     * titled titleUtf8, or a part of the row when your undoGroupBegin / undoGroupEnd is open around it (then the title is
     * not used and may be NULL). The value the song has already: CU_SONG_OK and no row. */
    int (*tempo)(CuSongTempo* out);
    int (*setTempo)(const CuHost* self, double bpm, const char* titleUtf8);                 /* 30 .. 300 */
    int (*setSignature)(const CuHost* self, int numerator, int denominator, const char* titleUtf8);  /* 1 .. 32 / 1 2 4 8 16 32 */

    /* --- audio files ---
     * CU_SONG_OK: started, `done` is called with the outcome. Another answer: refused, `done` is not called. `jobOut`
     * (may be NULL) gets the number of this work.
     *
     * importAudio: the whole file at startPpq, on the track you name or on a new audio track, mono for a file with one
     * channel and stereo for any other. One Edit History row "Import <file name>", which your open undoGroupBegin cannot
     * take in: with a group open it answers CU_SONG_BUSY. How more than two channels are heard on the stereo track is up to
     * Cubase. The project plays the file from where it is, unless it has another sample rate than the project or is a
     * render in Cubays' own folder for renders: then a copy goes into the project's Audio folder. After an Undo the file
     * is still in the Pool, as with Cubase's own import. When the import fails, no track is left behind; the file may stay
     * in the Pool. A copy is made once per path: a file with other audio under the same path answers CU_SONG_FAILED.
     * `tempo` other than CU_SONG_TEMPO_CUBASE: when events already use this file the other way, they stay as they are and the
     * Pool gets another version of the clip. This too stays in the Pool after an Undo.
     *
     * render: Cubase stops playing, shows its own progress window and takes no other input until it is done or cancelled;
     * your callbacks and timers go on during that time. The file is WAV, that of the first output, 24 bit and in
     * the rate of the project (where Cubase's exporter is not known: stereo, 16 bit, 44100 Hz); the result says
     * what it really is. With tracks named, the solo buttons are switched before and put back
     * after it. Those, the locators, the cycle and the project cursor are as before when `done` is called, also after a
     * cancel or a failure; playing is not started again (`transport` can still say CU_SONG_PLAYING while `done` runs).
     * When another project became active before it was done, the answer is CU_SONG_PROJECT_CHANGED and no file is kept; the
     * solo buttons of the project that was left stay as the render had set them. When Cubase has dropped the request in
     * that switch, that answer comes some seconds after it, and further calls answer CU_SONG_NEEDS_RESTART. */
    int (*importAudio)(const CuHost* self, const CuSongImport* what, CuSongDoneFn done, void* ctx, uint32_t* jobOut);
    int (*render)(const CuHost* self, const CuSongRender* what, CuSongDoneFn done, void* ctx, uint32_t* jobOut);
    int (*working)(uint32_t* jobOut);                     /* 1: an import or a render runs (any mod's); jobOut: its number, 0: none */
} CuSongApi;

static inline const CuSongApi* cuGetSongApi(const CuHost* host)
{
    const CuSongApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuSongApi*)host->service(host, CU_SVC_SONG_NAME, CU_SONG_API_VERSION);
    if (!api || api->abiVersion != CU_SONG_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, abiVersion) == 0, "CuSongApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, structSize) == 4, "CuSongApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, flags) == 8, "CuSongApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, reserved) == 12, "CuSongApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, transport) == CU_SERVICE_HEADER_SIZE, "CuSongApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, play) == 24, "CuSongApi: play moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, stop) == 32, "CuSongApi: stop moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, locate) == 40, "CuSongApi: locate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, setLocators) == 48, "CuSongApi: setLocators moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, setCycle) == 56, "CuSongApi: setCycle moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, tempo) == 64, "CuSongApi: tempo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, setTempo) == 72, "CuSongApi: setTempo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, setSignature) == 80, "CuSongApi: setSignature moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, importAudio) == 88, "CuSongApi: importAudio moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, render) == 96, "CuSongApi: render moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongApi, working) == 104, "CuSongApi: working moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSongApi) == 112, "CuSongApi: v1 size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTransport, flags) == 4, "CuSongTransport: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTransport, positionPpq) == 8, "CuSongTransport: positionPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTransport, positionSeconds) == 16, "CuSongTransport: positionSeconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTransport, leftPpq) == 24, "CuSongTransport: leftPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTransport, rightPpq) == 32, "CuSongTransport: rightPpq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSongTransport) == 40, "CuSongTransport: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, flags) == 4, "CuSongTempo: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, bpm) == 8, "CuSongTempo: bpm moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, sigNumerator) == 16, "CuSongTempo: sigNumerator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, sigDenominator) == 20, "CuSongTempo: sigDenominator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, tempoEvents) == 24, "CuSongTempo: tempoEvents moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, signatureEvents) == 28, "CuSongTempo: signatureEvents moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, nextTempoPpq) == 32, "CuSongTempo: nextTempoPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongTempo, nextSignaturePpq) == 40, "CuSongTempo: nextSignaturePpq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSongTempo) == 48, "CuSongTempo: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongImport, startPpq) == 8, "CuSongImport: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongImport, fileUtf8) == 16, "CuSongImport: fileUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongImport, trackNameUtf8) == 24, "CuSongImport: trackNameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongImport, track) == 32, "CuSongImport: track moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSongImport) == 40, "CuSongImport: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongRender, trackCount) == 4, "CuSongRender: trackCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongRender, startPpq) == 8, "CuSongRender: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongRender, endPpq) == 16, "CuSongRender: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongRender, tracks) == 24, "CuSongRender: tracks moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongRender, fileUtf8) == 32, "CuSongRender: fileUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSongRender) == 40, "CuSongRender: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, status) == 4, "CuSongResult: status moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, job) == 8, "CuSongResult: job moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, mutedTracks) == 12, "CuSongResult: mutedTracks moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, track) == 16, "CuSongResult: track moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, seconds) == 24, "CuSongResult: seconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, frames) == 32, "CuSongResult: frames moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, sampleRate) == 40, "CuSongResult: sampleRate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, channels) == 44, "CuSongResult: channels moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, bits) == 48, "CuSongResult: bits moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, reserved) == 52, "CuSongResult: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, fileUtf8) == 56, "CuSongResult: fileUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, textUtf8) == 64, "CuSongResult: textUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, otherTracks) == 72, "CuSongResult: otherTracks moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongResult, others) == 80, "CuSongResult: others moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSongResult) == 88, "CuSongResult: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongMarker, endPpq) == 8, "CuSongMarker: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongMarker, number) == 16, "CuSongMarker: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongMarker, flags) == 20, "CuSongMarker: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSongMarker, nameUtf8) == 24, "CuSongMarker: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSongMarker) == 280, "CuSongMarker: size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
