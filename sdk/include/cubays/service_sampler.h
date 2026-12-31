/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.sampler" v1 (Cubays 1.3.0): the sound of a Sampler Track and its simple controls: which file
 * it plays, another one in its place, pitch, start and end, loop, volume, filter, and the amplitude envelope in seconds. Writing is
 * part of an edit of "cubays.exp.arrange", which also makes and deletes the track, so a new track, its sound, its controls and its
 * notes are one row of Cubase's Edit History.
 *
 *   const CuArrangeApi* ar = cuGetArrangeApi(host);
 *   const CuSamplerApi* sa = cuGetSamplerApi(host);         // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   CuArrTrackNew  track = { sizeof track };
 *   CuSamplerSet   set[] = { { CU_SAMPLER_ROOT_KEY, 0, 48 }, { CU_SAMPLER_PLAY_MODE, 0, CU_SAMPLER_PLAY_ONE_SHOT } };
 *   CuSamplerEnvelope env = { sizeof env };
 *   CuTrack t = NULL;
 *   track.type = CU_TRACK_SAMPLER;
 *   track.nameUtf8 = "Bell";
 *   env.sustain = 1; env.release = 0.8;
 *   if (ar->begin(host, 0) == CU_ARR_OK) {
 *       ar->trackCreate(host, &track, &t);
 *       sa->soundLoad(host, t, "D:\\Sounds\\bell.wav");
 *       sa->controlsSet(host, t, set, 2);
 *       sa->envelopeSet(host, t, &env);
 *       ar->commit(host, "New sampler track", NULL);        // refused: ar->lastError says which call and why
 *   }
 *
 * UI thread only (elsewhere every function answers CU_ARR_BAD_ARG). Requires a trusted symbol map and "cubays.exp.arrange": NULL
 * otherwise. Everything is read from Cubase at the call, also of tracks the user made by hand. Any other kind of track answers
 * CU_ARR_WRONG_KIND.
 *
 * The file. It is played from where it is: Cubase copies nothing into the project folder and does not ask, and the Pool lists it
 * a moment later as it does after a drop on the Sampler Control ("Plug-Ins" folder, marked as outside of the project). When the
 * project has to travel, "Prepare Archive" in the Pool takes it along. WAV and AIFF; the Sampler Track itself refuses all other
 * files.
 *
 * Undo. Cubase has no Edit History for a sound that is dropped on a Sampler Track or a knob that is turned there, only a list of
 * its own in the Sampler Control. What this service writes is in the Edit History: Undo of a load brings back the sound that was
 * there with everything set on it, Undo of a control or the envelope only that. The steps are your mod's: when it is unloaded, Undo
 * passes over them.
 *
 * Automation. A control with a curve and Read on goes back to the curve when Cubase plays, as with every parameter. The curves
 * themselves: "cubays.exp.automation".
 *
 * Parameters. The plug-in has over 200 more, for "cubays.exp.plugins". A setter here writes the whole state of the plug-in, and a
 * parameter reaches the part that plays only with the next stretch of audio. So do not write the one within settleMs of the other
 * on the same track, or the later one can take the earlier one back.
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_arrange.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_SAMPLER_NAME "cubays.exp.sampler"
#define CU_SAMPLER_API_VERSION 1

#define CU_SAMPLER_SETS_MAX 64         /* values one controlsSet takes */
#define CU_SAMPLER_ENVELOPE_MAX 30.0   /* seconds of attack, decay and release */

/* Every function answers CuArrStatus values, and these: */
enum {
    CU_SAMPLER_FILE_REFUSED = -60, /* the Sampler Track does not take this file: it is not there, or not WAV or AIFF */
    CU_SAMPLER_NOT_HERE     = -61, /* the Sampler Track of this Cubase has not got this control, or keeps its envelope another way */
    CU_SAMPLER_OTHER_STATE  = -62, /* stateSet: this is no state from stateGet, or one of another version of the Sampler Track */
    CU_SAMPLER_NOT_TAKEN    = -63  /* soundLoad: Cubase has paused its audio for a moment, and the plug-in does not take the sound in. See soundLoad */
};

typedef struct CuSamplerSound {
    uint32_t structSize;
    uint32_t flags;                /* CU_SAMPLER_LOADED .. */
    int64_t  frames;               /* of the file; this and the next three are 0 when it cannot be read */
    double   sampleRate;
    double   seconds;
    int32_t  channels;
    int32_t  reserved;             /* 0 */
    char     fileUtf8[1024];       /* the full path; "" when no sound is loaded or it does not fit */
} CuSamplerSound;
/* CuSamplerSound.flags */
enum {
    CU_SAMPLER_LOADED  = 1u << 0,  /* the track has a sound */
    CU_SAMPLER_MISSING = 1u << 1   /* but its file is not where it was: the track is silent */
};

/* What can be set. The names in brackets are the ones Cubase shows. A sound that is loaded puts all of them back. */
typedef enum CuSamplerControl {
    CU_SAMPLER_ROOT_KEY       = 1,   /* the key that plays the sound as it is; 60 = C3 */
    CU_SAMPLER_FIXED_PITCH    = 2,   /* 1: every key plays it as it is [FIX] */
    CU_SAMPLER_OCTAVE         = 3,
    CU_SAMPLER_COARSE         = 4,
    CU_SAMPLER_FINE           = 5,
    CU_SAMPLER_START          = 6,   /* percent of the file: seconds = percent / 100 * CuSamplerSound.seconds. So are the next ones */
    CU_SAMPLER_END            = 7,
    CU_SAMPLER_PLAY_MODE      = 8,   /* CuSamplerPlayMode */
    CU_SAMPLER_LOOP_MODE      = 9,   /* CuSamplerLoopMode */
    CU_SAMPLER_LOOP_START     = 10,
    CU_SAMPLER_LOOP_END       = 11,
    CU_SAMPLER_LOOP_CROSSFADE = 12,
    CU_SAMPLER_FADE_IN        = 13,  /* at the start and the end of the sound, not of the note */
    CU_SAMPLER_FADE_OUT       = 14,
    CU_SAMPLER_GAIN           = 15,  /* of the sound, before the filter */
    CU_SAMPLER_VOLUME         = 16,  /* of the AMP section; -96 is silence, for the gain too */
    CU_SAMPLER_PAN            = 17,  /* -100 left .. 100 right */
    CU_SAMPLER_MONO           = 18,
    CU_SAMPLER_VOICES         = 19,
    CU_SAMPLER_ENVELOPE_MODE  = 20,  /* of the amplitude: CuSamplerEnvelopeMode */
    CU_SAMPLER_FILTER_ON      = 21,  /* 0 after a load: without it the four below are not heard */
    CU_SAMPLER_FILTER_TYPE    = 22,  /* controlChoice names them */
    CU_SAMPLER_FILTER_SHAPE   = 23,
    CU_SAMPLER_FILTER_CUTOFF  = 24,
    CU_SAMPLER_FILTER_RESO    = 25,
    CU_SAMPLER_KEY_LOW        = 26,  /* the keys that play */
    CU_SAMPLER_KEY_HIGH       = 27
} CuSamplerControl;

typedef enum CuSamplerPlayMode {
    CU_SAMPLER_PLAY_NORMAL           = 0,   /* as long as the key is held */
    CU_SAMPLER_PLAY_REVERSE          = 1,
    CU_SAMPLER_PLAY_ONE_SHOT         = 2,   /* to its end */
    CU_SAMPLER_PLAY_REVERSE_ONE_SHOT = 3
} CuSamplerPlayMode;

typedef enum CuSamplerLoopMode {
    CU_SAMPLER_LOOP_OFF                     = 0,
    CU_SAMPLER_LOOP_CONTINUOUS              = 1,
    CU_SAMPLER_LOOP_ALTERNATE               = 2,
    CU_SAMPLER_LOOP_ONCE                    = 3,
    CU_SAMPLER_LOOP_UNTIL_RELEASE           = 4,
    CU_SAMPLER_LOOP_ALTERNATE_UNTIL_RELEASE = 5
} CuSamplerLoopMode;

typedef enum CuSamplerEnvelopeMode {
    CU_SAMPLER_ENVELOPE_SUSTAIN     = 0,   /* holds the sustain level until the key is let go */
    CU_SAMPLER_ENVELOPE_LOOP        = 1,
    CU_SAMPLER_ENVELOPE_ONE_SHOT    = 2,
    CU_SAMPLER_ENVELOPE_SAMPLE_LOOP = 3,
    CU_SAMPLER_ENVELOPE_SHAPER      = 4
} CuSamplerEnvelopeMode;

typedef enum CuSamplerUnit {
    CU_SAMPLER_KEY       = 1,        /* MIDI note number */
    CU_SAMPLER_SWITCH    = 2,        /* 0 or 1 */
    CU_SAMPLER_CHOICE    = 3,        /* one of a list, from 0 */
    CU_SAMPLER_COUNT     = 4,
    CU_SAMPLER_OCTAVES   = 5,
    CU_SAMPLER_SEMITONES = 6,
    CU_SAMPLER_CENTS     = 7,
    CU_SAMPLER_PERCENT   = 8,
    CU_SAMPLER_MS        = 9,
    CU_SAMPLER_DB        = 10,
    CU_SAMPLER_HZ        = 11
} CuSamplerUnit;

typedef struct CuSamplerValue {
    uint32_t structSize;
    int32_t  control;              /* CuSamplerControl */
    int32_t  unit;                 /* CuSamplerUnit */
    int32_t  reserved;             /* 0 */
    double   value;                /* in that unit */
    double   min, max;
    char     textUtf8[32];         /* as Cubase shows it: "C  3", "One-Shot" */
} CuSamplerValue;

typedef struct CuSamplerSet {
    int32_t control;               /* CuSamplerControl */
    int32_t reserved;              /* 0 */
    double  value;                 /* in the unit of the control: from min to max, a whole number for the first five units */
} CuSamplerSet;

/* The envelope of the volume of a note, as its points are drawn in AMP > mod. */
typedef struct CuSamplerEnvelope {
    uint32_t structSize;
    uint32_t flags;                /* CU_SAMPLER_ENVELOPE_DRAWN .. ; not looked at when set */
    double   attack;               /* seconds: from silence to full */
    double   decay;                /* seconds: from there to the sustain level */
    double   sustain;              /* 0 .. 1 */
    double   release;              /* seconds: to silence, after the key is let go */
} CuSamplerEnvelope;
/* CuSamplerEnvelope.flags */
enum {
    CU_SAMPLER_ENVELOPE_DRAWN   = 1u << 0,  /* it has more points or bends than four numbers tell: these are its nearest, and
                                               envelopeSet takes its own shape away */
    CU_SAMPLER_ENVELOPE_SHIFTED = 1u << 1   /* the knobs Attack, Decay, Sustain, Release of Cubase's Quick Controls or automation
                                               ("Amp Env Attack" .. of the plug-in, -100 to 100 %) change it on top */
};

typedef struct CuSamplerApi {
    uint32_t abiVersion;           /* CU_SAMPLER_API_VERSION */
    uint32_t structSize;           /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuSamplerApi, api, fn) */
    uint32_t flags;                /* 0 */
    uint32_t reserved;             /* 0 */

    /* ---- reading ---- */
    int (*soundInfo)(CuTrack track, CuSamplerSound* out);
    int (*controlInfo)(CuTrack track, int control, CuSamplerValue* out);
    /* The name of `value` of a control whose unit is CU_SAMPLER_CHOICE, as Cubase shows it; from min to max of controlInfo. Answers
     * its length without the NUL. */
    int (*controlChoice)(CuTrack track, int control, int value, char* buf, int cap);
    int (*envelopeInfo)(CuTrack track, CuSamplerEnvelope* out);

    /* ---- editing: between begin and commit of "cubays.exp.arrange" ----
     * What an edit is refused for, and how, is said at begin in service_arrange.h; the edit is then taken back as a whole. A track
     * that is locked or frozen answers CU_ARR_LOCKED. */
    /* Puts the sound of `fileUtf8` (the full path) on the track, in place of the one it has. All controls, the envelope, slices and
     * modulation go back to what Cubase gives a new sound. Takes as long as reading the file and until the plug-in plays it, three
     * stretches of audio: 60 ms, or 150 with a buffer of 2048, now and then more.
     * CU_SAMPLER_FILE_REFUSED, CU_SAMPLER_NOT_TAKEN: nothing was changed.
     * Not taken: Cubase pauses its audio for a moment after a track was made or deleted, and this call holds the UI thread, for which
     * Cubase may be waiting. So trying again at once does not help: end the edit and call again half a second later. */
    int (*soundLoad)(const CuHost* self, CuTrack track, const char* fileUtf8);
    /* All of them are looked at first. Works on a track without a sound too, but loading one puts them back.
     * CU_ARR_OUT_OF_RANGE also when the sound would start at its end or behind it. Notes that sound at this moment are cut off, and
     * nothing is written as automation. */
    int (*controlsSet)(const CuHost* self, CuTrack track, const CuSamplerSet* sets, int count);
    /* Notes that sound at this moment are cut off. The envelope mode stays. */
    int (*envelopeSet)(const CuHost* self, CuTrack track, const CuSamplerEnvelope* envelope);

    /* ---- the whole sound, to put it back later ----
     * Everything that is heard of the track's Sampler Control as it is now: the sound, all controls, envelopes, slices, modulation, also
     * what this service has no control for. The bytes are for stateSet only and good until Cubase ends; what is in them can change
     * with every version. They name the sound by the path of its file and do not hold it. Two that are the same byte for byte sound
     * the same. Answers their number, also with NULL and 0; below 0 a CuArrStatus. */
    int (*stateGet)(CuTrack track, void* buf, int cap);
    /* Within an edit, as the three above: the track is again as it was at that stateGet, one step for Undo. Of any Sampler Track.
     * CU_SAMPLER_OTHER_STATE: nothing was changed. */
    int (*stateSet)(const CuHost* self, CuTrack track, const void* data, int size);
    /* Milliseconds until a parameter of the track's plug-in may be written by "cubays.exp.plugins" after a setter of this service, and
     * the other way round; sooner the later one can be lost. At least 100, more with a large audio buffer. */
    int (*settleMs)(CuTrack track);
} CuSamplerApi;

/* The running core's "cubays.exp.sampler" v1, or NULL. Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuSamplerApi* cuGetSamplerApi(const CuHost* host)
{
    const CuSamplerApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuSamplerApi*)host->service(host, CU_SVC_SAMPLER_NAME, CU_SAMPLER_API_VERSION);
    if (!api || api->abiVersion != CU_SAMPLER_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, structSize) == 0, "CuSamplerSound: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, flags) == 4, "CuSamplerSound: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, frames) == 8, "CuSamplerSound: frames moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, sampleRate) == 16, "CuSamplerSound: sampleRate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, seconds) == 24, "CuSamplerSound: seconds moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, channels) == 32, "CuSamplerSound: channels moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, reserved) == 36, "CuSamplerSound: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSound, fileUtf8) == 40, "CuSamplerSound: fileUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSamplerSound) == 1064, "CuSamplerSound: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, structSize) == 0, "CuSamplerValue: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, control) == 4, "CuSamplerValue: control moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, unit) == 8, "CuSamplerValue: unit moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, reserved) == 12, "CuSamplerValue: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, value) == 16, "CuSamplerValue: value moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, min) == 24, "CuSamplerValue: min moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, max) == 32, "CuSamplerValue: max moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerValue, textUtf8) == 40, "CuSamplerValue: textUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSamplerValue) == 72, "CuSamplerValue: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSet, control) == 0, "CuSamplerSet: control moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSet, reserved) == 4, "CuSamplerSet: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerSet, value) == 8, "CuSamplerSet: value moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSamplerSet) == 16, "CuSamplerSet: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerEnvelope, structSize) == 0, "CuSamplerEnvelope: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerEnvelope, flags) == 4, "CuSamplerEnvelope: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerEnvelope, attack) == 8, "CuSamplerEnvelope: attack moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerEnvelope, decay) == 16, "CuSamplerEnvelope: decay moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerEnvelope, sustain) == 24, "CuSamplerEnvelope: sustain moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerEnvelope, release) == 32, "CuSamplerEnvelope: release moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSamplerEnvelope) == 40, "CuSamplerEnvelope: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, abiVersion) == 0, "CuSamplerApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, structSize) == 4, "CuSamplerApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, flags) == 8, "CuSamplerApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, reserved) == 12, "CuSamplerApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, soundInfo) == CU_SERVICE_HEADER_SIZE, "CuSamplerApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, controlInfo) == 24, "CuSamplerApi: controlInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, controlChoice) == 32, "CuSamplerApi: controlChoice moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, envelopeInfo) == 40, "CuSamplerApi: envelopeInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, soundLoad) == 48, "CuSamplerApi: soundLoad moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, controlsSet) == 56, "CuSamplerApi: controlsSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, envelopeSet) == 64, "CuSamplerApi: envelopeSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, stateGet) == 72, "CuSamplerApi: stateGet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, stateSet) == 80, "CuSamplerApi: stateSet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSamplerApi, settleMs) == 88, "CuSamplerApi: settleMs moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSamplerApi) == 96, "CuSamplerApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
