/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.mixdown" v1 (Cubays 1.3.0): Cubase's own Export Audio Mixdown of several channels at
 * once, without its window: one WAV file for each channel, all from the same start and of the same length.
 *
 *   const CuMixdownApi* mix = cuGetMixdownApi(host);     // UI thread; NULL: not on this build
 *
 *   static void exported(void* ctx, const CuMixdownResult* r)
 *   {
 *       for (int32_t i = 0; r->status == CU_MIXDOWN_OK && i < r->fileCount; ++i) use(r->files[i].fileUtf8);
 *   }
 *   CuMixdownChannel ch[2] = { { drums, NULL }, { bass, "Bass (dry)" } };      // ids of cubays.exp.mixer; NULL: its own name
 *   CuMixdownWant w = { sizeof w };
 *   w.channels = ch;  w.channelCount = 2;  w.startPpq = 0;  w.endPpq = 128;  w.bits = 24;  w.tailSeconds = 10;
 *   w.folderUtf8 = "D:\\Songs\\My song\\Mixdown";                               // made when only its last part is missing
 *   uint32_t job = 0;
 *   int status = mix->start(host, &w, exported, NULL, &job);                    // CU_MIXDOWN_OK: started, `exported` comes later
 *
 * Nothing of it is in the Edit History, and the project does not become modified. In the MixConsole History there can be one row a
 * session after CU_MIXDOWN_COMPLETE, when the fader of an output is not at 0 dB: Cubase sets it to 0 dB for the pass and back, and
 * notes "<output> / Volume" from 0 dB to what it was all the time. Undo of that row would set the output to 0 dB. The settings of
 * Cubase's export window and its Job Queue are not touched, and nothing is imported into the project. UI thread only
 * (elsewhere every function answers CU_MIXDOWN_BAD_ARG). Requires a trusted symbol map and every checked Cubase function it
 * uses: NULL otherwise (all-or-nothing). `self` is your live host table. sdk/docs/MODS.md, "cubays.exp.mixdown".
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_mixer.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_MIXDOWN_NAME "cubays.exp.mixdown"
#define CU_MIXDOWN_API_VERSION 1u

typedef enum CuMixdownStatus {
    CU_MIXDOWN_OK              =   0,
    CU_MIXDOWN_BAD_ARG         =  -1, /* NULL, a structSize that is too small, text that is not UTF-8, bits, effects, a rate or a
                                         tail that are none of those below, not your live host table, not the UI thread */
    CU_MIXDOWN_NO_PROJECT      =  -2,
    CU_MIXDOWN_BUSY            =  -3, /* an import, a render or an export runs (cubays.exp.song), a dialog is open, Cubase undoes or
                                         redoes, an Edit History group is open, or the user kept a button, key or menu open */
    CU_MIXDOWN_RECORDING       =  -4,
    CU_MIXDOWN_GONE            =  -5, /* no such channel in the active project */
    CU_MIXDOWN_WRONG_KIND      =  -6, /* a MIDI channel, an input or a VCA fader: Cubase exports none of them */
    CU_MIXDOWN_OUT_OF_RANGE    =  -7, /* before the start or past the end of the project, or an end that is not after its start */
    CU_MIXDOWN_NAME            =  -8, /* a name Windows does not take, or two channels with the same one */
    CU_MIXDOWN_FOLDER          =  -9, /* not an absolute path, too long, more than its last part is missing, or nothing can be written there */
    CU_MIXDOWN_EXISTS          = -10, /* a file of that name is there already, and CU_MIXDOWN_REPLACE is not set */
    CU_MIXDOWN_CANCELLED       = -11, /* by `cancel` or by the user in Cubase's progress window; no file is left */
    CU_MIXDOWN_PROJECT_CHANGED = -12, /* another project became active before it had begun */
    CU_MIXDOWN_FAILED          = -13, /* Cubase did not do it; textUtf8 has its own message, in the language of Cubase */
    CU_MIXDOWN_FAULT           = -14, /* a call into Cubase failed; after one inside an export there is no other until Cubase is started again */
    CU_MIXDOWN_NO_WIDTH        = -15, /* a channel gives the export no audio channels, for example when it goes to a group that has none, or
                                         a group without its effects. Cubase itself hangs on it: tell the user which one (`why`) */
    CU_MIXDOWN_LOCKED          = -16  /* a file that would be replaced is write-protected or open in another program; asked before the
                                         export begins, so nothing was replaced. The text names it. Cubase does not hold the files of
                                         the project's own clips: such a one is replaced under it */
} CuMixdownStatus;

/* What a file holds. In Cubase's export window: "Inserts and Strip", "Off (Dry)", "+ Group/Sends (CSP)", "+ Master" */
typedef enum CuMixdownEffects {
    CU_MIXDOWN_CHANNEL_SETTINGS = 0,  /* the channel as it is heard, inserts, EQ, fader and pan. In every mode a channel that is muted, also
                                         by the solo of another one or at the output, gives a silent file */
    CU_MIXDOWN_DRY              = 1,  /* without all that */
    CU_MIXDOWN_COMPLETE         = 2,  /* and through the groups it goes to, with the FX channels it sends to. Cubase goes through the song once for each channel */
    CU_MIXDOWN_COMPLETE_MASTER  = 3   /* and through the output; once for each channel too */
} CuMixdownEffects;

/* CuMixdownWant.flags */
enum {
    CU_MIXDOWN_REPLACE = 1u << 0      /* files of the same names are replaced, once the new ones are complete */
};

typedef struct CuMixdownChannel {
    CuDeviceId  channel;              /* of cubays.exp.mixer: an instrument, audio, sampler, group, FX or output channel */
    const char* nameUtf8;             /* of the file, without ".wav"; NULL: the name of the channel. What Windows does not allow in a file
                                         name becomes "_" in the latter, and a second channel of one name gets " (2)" */
} CuMixdownChannel;

typedef struct CuMixdownWant {
    uint32_t    structSize;
    uint32_t    flags;
    const CuMixdownChannel* channels; /* read during the call, as every text here */
    int32_t     channelCount;         /* 1 .. 512 */
    int32_t     bits;                 /* 16, 24, or 32: floating point */
    double      startPpq;             /* quarter notes from the start of the project */
    double      endPpq;
    double      sampleRate;           /* 0: that of the project. Else one Cubase has: 8000 .. 384000 */
    double      tailSeconds;          /* 0 .. 600: added after the end, for what rings on. The project plays on there */
    int32_t     effects;              /* CuMixdownEffects */
    uint32_t    reserved;             /* 0 */
    const char* folderUtf8;           /* absolute */
} CuMixdownWant;

typedef struct CuMixdownFile {
    CuDeviceId  channel;
    int64_t     frames;               /* this and the three below are read from the file */
    int32_t     sampleRate;
    int32_t     channels;             /* 1: a mono channel */
    int32_t     bits;
    uint32_t    reserved;             /* 0 */
    const char* fileUtf8;             /* the whole path */
} CuMixdownFile;

typedef struct CuMixdownResult {
    uint32_t    structSize;
    int32_t     status;               /* CuMixdownStatus */
    uint32_t    job;                  /* the number `start` gave */
    int32_t     fileCount;            /* CU_MIXDOWN_OK: as many as there were channels, in their order. Else 0, or the ones that were
                                         finished before a later one could not be moved to its place */
    const CuMixdownFile* files;       /* the whole result is valid during the callback */
    const char* textUtf8;             /* why it did not work; "" when it did */
} CuMixdownResult;

/* Called once, on the UI thread, never from inside `start`; not when your mod was unloaded or reloaded in the meantime. */
typedef void (*CuMixdownDoneFn)(void* ctx, const CuMixdownResult* result);

typedef struct CuMixdownState {
    uint32_t structSize;
    int32_t  begun;                   /* 0: it waits for a quiet moment, 1: Cubase is at it */
    double   part;                    /* 0 .. 1: how far Cubase is, over all files */
} CuMixdownState;

typedef struct CuMixdownApi {
    uint32_t abiVersion;              /* CU_MIXDOWN_API_VERSION */
    uint32_t structSize;              /* guard later functions with CU_SVC_HAS_FN(CuMixdownApi, api, fn) */
    uint32_t flags;                   /* 0 */
    uint32_t reserved;                /* 0 */

    /* CU_MIXDOWN_OK: started. Another answer: refused, `done` is not called and nothing was touched. Playing stops at
     * once. The export begins when nothing has sounded for a second; Cubase then shows its own progress window and takes no other
     * input until it is done or cancelled, while your timers and tasks go on. One at a
     * time for all mods, together with the imports and renders of cubays.exp.song. */
    int (*start)(const CuHost* self, const CuMixdownWant* want, CuMixdownDoneFn done, void* ctx, uint32_t* jobOut);
    /* Why your last `start` was refused, in English, names included: "" when the status says it all. As every text here: the bytes
     * written, or with buf NULL the bytes there are; below 0: CuMixdownStatus. */
    int (*why)(const CuHost* self, char* buf, int cap);
    /* CU_MIXDOWN_GONE: it is over, or none of yours. */
    int (*state)(const CuHost* self, uint32_t job, CuMixdownState* out);
    /* Ends it a moment later: `done` comes with CU_MIXDOWN_CANCELLED, or with CU_MIXDOWN_OK when it was over just before. */
    int (*cancel)(const CuHost* self, uint32_t job);
} CuMixdownApi;

/* The service table, or NULL: the core is older, or it does not know the export of this Cubase build. */
static inline const CuMixdownApi* cuGetMixdownApi(const CuHost* host)
{
    const CuMixdownApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuMixdownApi*)host->service(host, CU_SVC_MIXDOWN_NAME, CU_MIXDOWN_API_VERSION);
    if (!api || api->abiVersion != CU_MIXDOWN_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixdownApi, start) == CU_SERVICE_HEADER_SIZE, "CuMixdownApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixdownApi, cancel) == 40, "CuMixdownApi: cancel moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixdownApi) == 48, "CuMixdownApi: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixdownChannel) == 16, "CuMixdownChannel: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixdownWant) == 72, "CuMixdownWant: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixdownFile) == 40, "CuMixdownFile: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixdownResult) == 32, "CuMixdownResult: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixdownState) == 16, "CuMixdownState: v1 size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
