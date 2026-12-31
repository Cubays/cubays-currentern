/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.mixer" v1 (Cubays 1.3.0): reads and sets volume, pan, mute and solo of a
 * mixer channel of the active project, and says beforehand whether a write can hold (automation, solo).
 *
 *   const CuMixerApi* mx = cuGetMixerApi(host);   // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   // read volume and pan, set the volume to -8 dB, read back
 *   CuDeviceId ch = mx->channelOfTrack(track);                       // 0: this track has no mixer channel
 *   CuMixValue vol = { sizeof vol }, pan = { sizeof pan };
 *   int s = mx->get(ch, CU_MIX_VOLUME, &vol);                        // vol.value -6.3, vol.textUtf8 "-6.30"
 *   if (s == CU_MIX_OK) s = mx->get(ch, CU_MIX_PAN, &pan);           // pan.value -46.0, pan.textUtf8 "L46"
 *   if (s != CU_MIX_OK) return;                                      // e.g. CU_MIX_GONE, CU_MIX_NO_VALUE
 *   if (vol.unit != CU_MIX_UNIT_DB) return;                          // a MIDI channel: 0..127, there is no dB
 *   CuMixAutomation au = { sizeof au };
 *   if (mx->automation(ch, CU_MIX_VOLUME, &au) == CU_MIX_OK && !au.holds) return;   // Cubase would take it back
 *   CuMixEdit   want = { sizeof want, CU_MIX_VOLUME, -8.0 };
 *   CuMixResult got  = { sizeof got };
 *   s = mx->set(host, ch, &want, &got);
 *   // CU_MIX_OK: got.volume is -8.0.  CU_MIX_NOT_HELD: written, but it reads got.volume now.
 *   // Below 0: nothing was written; got.refused says for which value.
 *
 * UI thread only (elsewhere every function answers 0 or CU_MIX_BAD_ARG). Requires a trusted symbol map and every
 * checked Cubase function it uses: NULL otherwise (all-or-nothing). Everything is read from Cubase at the call.
 *
 * Channels are Cubase's runtime device ids, the same numbers as CuMixerValueKey.deviceId of "cubays.exp.mixer_history".
 * An id answers CU_MIX_GONE once its channel is deleted, and CU_MIX_OTHER_PROJECT when it was given for a project that
 * is not the active one now; an output channel can have the same id in both, and is then the active project's. Keep the
 * CuTrack to find a channel again (undo of Delete Track may make a new channel). Do not store ids: when the project is
 * opened again, some channels (MIDI ones, for example) get another number, and an old number can be another channel's.
 *
 * Units: what the owner sees in Cubase.
 *                 audio channel (audio, instrument, group, FX, output)     MIDI channel
 *   volume        dB; CU_MIX_SILENCE_DB for -oo; the top of the fader      whole numbers 0..127, -1 = off
 *                 (+12.04 or +6.02, by Preferences) is CuMixValue.max
 *   pan           -100..100: L46 is -46, C is 0, R23 is 23                 whole numbers -63..63, -64 = off
 *   mute, solo    0 or 1                                                   0 or 1
 * "Off" on a MIDI channel: Cubase sends no controller. A read is rounded to 0.0001 dB and 0.01 pan, which is finer than
 * Cubase keeps them, so a value that was set reads back as the number asked for (below -90 dB within 0.03 dB: the fader has
 * no finer positions there).
 * One number says a pan only while the channel's panner has one handle: the Stereo Balance Panner, a mono channel into a
 * stereo bus, a stereo channel into a mono bus. With the Stereo Combined or Dual Panner, a surround panner or none (a mono
 * channel into a mono bus) CU_MIX_PAN is not in CuMixChannelInfo.values and answers CU_MIX_OTHER_PANNER.
 *
 * MixConsole History: a change of volume or pan of an audio channel becomes one entry there about 0.3 s later; changes
 * of the same value within 10 s, also one the owner made just before, and changes of several values in one UI turn, become
 * one entry (resetMergeWindow of "cubays.exp.mixer_history" starts a new one). An entry whose value is set back to what it
 * was within these 10 s disappears. Another entry in between ends the 10 s. Mute, solo and everything on a MIDI channel
 * leave no entry: to take such a change back, write the old value. CuMixChannelInfo.historyValues says which is which.
 *
 * Linked channels: as with the owner's own fader, a write moves the channels that are linked to this one along: the
 * others of its Link Group for the values that group links, all selected channels while Q-Link is on, the channels a
 * VCA fader controls, and for the mute of a group, FX or output channel the channels routed into it, through others too: the
 * mute of "Stereo Out" takes nearly the whole project (when Preferences > "Mute Sources when Muting Group Channels" is on).
 * Volume and pan move by the same distance (or to the same value, when Cubase's Link is set to Absolute), mute and solo
 * become the same. CuMixChannelInfo.linkedValues and linked() say it before the write. Not at once: the volumes of a VCA
 * fader's channels follow in a later UI turn; and for the rest of the UI turn in which a channel was soloed or un-soloed
 * along with another one, its own changes take no channels along.
 * To put such a change back, read this channel and all of linked() before it. Write them back with CU_MIX_ONLY_THIS, which
 * leaves linked channels where they are. A VCA fader and a mute that goes on to sources refuse that flag (CU_MIX_LINKED):
 * write these first, without it, this channel before the others in the order of linked(); then the rest with the flag, after
 * the volume of a VCA fader in a later UI turn.
 *
 * Struct sizes: as in the other services. A struct starts with structSize: set it to sizeof before the call.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_MIXER_NAME "cubays.exp.mixer"
#define CU_MIXER_API_VERSION 1

#ifndef CU_DEVICE_ID_DEFINED
#define CU_DEVICE_ID_DEFINED
typedef uint64_t CuDeviceId;
#endif

#define CU_MIX_SILENCE_DB (-255.0)   /* the volume -oo, read and set */

typedef enum CuMixStatus {
    CU_MIX_NOT_HELD      =   1, /* set: written, but at least one value reads something else now, or could not be read back:
                                   CuMixResult.differs */
    CU_MIX_OK            =   0,
    CU_MIX_GONE          =  -1, /* no channel with this id is in the project any more */
    CU_MIX_OTHER_PROJECT =  -2, /* the channel belongs to a project that is not the active one now (or none is) */
    CU_MIX_NO_VALUE      =  -3, /* this channel has no such value (CuMixChannelInfo.values) */
    CU_MIX_OUT_OF_RANGE  =  -4, /* outside min..max, not finite, not whole on a MIDI channel, mute / solo not 0 or 1 */
    CU_MIX_BAD_TEXT      =  -5, /* fromText: not a value of this kind; nothing was guessed */
    CU_MIX_SOLO_ACTIVE   =  -6, /* set: a mute cannot be set while a channel is soloed (soloState, muteSettable) */
    CU_MIX_BUSY          =  -7, /* set: the user holds this control right now, or an edit of it is running; with
                                   CuMixResult.refused 0: Cubase waits for an answer in a dialog, or (CU_MIX_ONLY_THIS) a
                                   control with linked channels is being held on some channel */
    CU_MIX_BAD_ARG       =  -8, /* NULL, a structSize that is too small, an unknown value bit or none, more than one where
                                   one is meant, not your live host table, not the UI thread */
    CU_MIX_UNKNOWN       =  -9, /* Cubase's answer could not be read */
    CU_MIX_LINKED        = -10, /* set: CU_MIX_ONLY_THIS on a VCA fader that controls channels, or on the mute of a group, FX
                                   or output channel that mutes its sources */
    CU_MIX_OTHER_PANNER  = -11  /* the pan is not one number: two handles, a surround panner, or none (mono into mono) */
} CuMixStatus;

/* The values of a channel. `which` is exactly one of them, except in CuMixEdit. */
enum {
    CU_MIX_VOLUME = 1u << 0,
    CU_MIX_PAN    = 1u << 1,
    CU_MIX_MUTE   = 1u << 2,
    CU_MIX_SOLO   = 1u << 3
};

typedef enum CuMixKind {
    CU_MIX_KIND_AUDIO = 1,      /* volume in dB, pan L..R */
    CU_MIX_KIND_MIDI  = 2       /* volume and pan are MIDI numbers */
} CuMixKind;

typedef enum CuMixUnit {
    CU_MIX_UNIT_DB     = 1,
    CU_MIX_UNIT_PAN    = 2,     /* -100 (L) .. 100 (R) */
    CU_MIX_UNIT_MIDI   = 3,     /* a MIDI volume or pan, whole numbers */
    CU_MIX_UNIT_SWITCH = 4      /* 0 or 1 */
} CuMixUnit;

/* CuMixChannelInfo.flags */
enum {
    CU_MIX_IS_OUTPUT = 1u << 0,   /* an output channel ("Stereo Out") */
    CU_MIX_IS_VCA    = 1u << 1,   /* a VCA fader: it moves the channels of the Link Group it controls */
    CU_MIX_IN_GROUP  = 1u << 2,   /* in a Link Group (linkedValues says for which values it counts) */
    CU_MIX_QLINK_ON  = 1u << 3    /* the MixConsole's Q-Link switch is on (for the whole project) */
};

typedef struct CuMixChannelInfo {
    uint32_t structSize;
    int32_t  kind;              /* CuMixKind */
    uint32_t values;            /* CU_MIX_VOLUME | ...: what this channel has */
    uint32_t historyValues;     /* which of them leave an entry in the MixConsole History when changed */
    uint32_t flags;             /* CU_MIX_IS_OUTPUT | ... */
    uint32_t linkedValues;      /* the values whose change takes other channels along right now (linked() lists them) */
    uint32_t leadsValues;       /* the values that take channels along whatever you ask for: set with CU_MIX_ONLY_THIS answers
                                   CU_MIX_LINKED for them right now */
} CuMixChannelInfo;

/* CuMixValue.flags */
enum {
    CU_MIX_SILENT        = 1u << 0,   /* volume: Cubase shows -oo */
    CU_MIX_SWITCHED_OFF  = 1u << 1,   /* MIDI volume -1 / pan -64: Cubase shows "Off" */
    CU_MIX_MUTED_BY_SOLO = 1u << 2    /* mute reads 1 only because another channel is soloed (soloState) */
};

typedef struct CuMixValue {
    uint32_t structSize;
    int32_t  unit;              /* CuMixUnit */
    uint32_t flags;
    uint32_t reserved;          /* 0 */
    double   value;             /* in `unit`; mute: what the M button shows */
    double   min;               /* the lowest value set takes: CU_MIX_SILENCE_DB for dB (see set), -1 / -64 for MIDI */
    double   max;
    double   normalized;        /* Cubase's own number, 0..1 (the position of the fader) */
    char     textUtf8[32];      /* as Cubase shows it, in Cubase's language: "-6.30", "-oo", "L46", "C", "100", "Off" */
} CuMixValue;

/* CuMixEdit.flags */
enum { CU_MIX_ONLY_THIS = 1u << 0 };   /* leave linked channels where they are (Link Group and Q-Link; what a VCA fader or
                                          the mute of a channel with sources takes along cannot stay: CU_MIX_LINKED) */

typedef struct CuMixEdit {
    uint32_t structSize;
    uint32_t which;             /* CU_MIX_VOLUME | ...: the fields below to write; the others are not looked at */
    double   volume;
    double   pan;
    int32_t  mute;
    int32_t  solo;
    uint32_t flags;             /* CU_MIX_ONLY_THIS */
    uint32_t reserved;          /* 0 */
} CuMixEdit;

typedef struct CuMixResult {
    uint32_t structSize;
    uint32_t refused;           /* the first value that made set refuse; 0 when none did */
    uint32_t written;           /* the values that were written; a value that was as asked already is not written */
    uint32_t differs;           /* the asked values that read something else after the write; all of them when none could be read */
    double   volume;            /* what the asked values are now (also after a refusal); 0 for a value not asked for */
    double   pan;
    int32_t  mute;              /* the owner's own mute (CuMixSoloState.ownMute) */
    int32_t  solo;
} CuMixResult;

/* Automation of one value. With Read on and points on its curve Cubase takes a new value back: at once while stopped,
 * within a moment while playing. With Read on and no points it stays. */
typedef struct CuMixAutomation {
    uint32_t structSize;
    int32_t  readEnabled;       /* the channel's R button */
    int32_t  writeEnabled;      /* the channel's W button: a change while playing is written to the curve */
    int32_t  hasLane;           /* 1 / 0; -1: could not be read (a channel without a track in the Track List) */
    int32_t  points;            /* on the curve; -1 when hasLane is -1 */
    int32_t  holds;             /* 1 a write stays, 0 the curve takes it back, -1 not known (Read on, curve not readable) */
} CuMixAutomation;

/* Soloing mutes every other channel through the same mute the owner sets; Cubase keeps the owner's own mute aside and
 * brings it back when the last solo ends. */
typedef struct CuMixSoloState {
    uint32_t structSize;
    int32_t  soloedChannels;    /* 0: nothing is soloed. Above 0: Cubase's own count, which is higher than what the owner
                                   soloed: a solo takes the channels it is heard through along (the output, the instrument of
                                   a MIDI track) */
    int32_t  soloed;            /* this one is, by the owner or along with another one */
    int32_t  mutedNow;          /* what the M button shows */
    int32_t  ownMute;           /* the owner muted it: stays when the solo ends */
    int32_t  mutedBySolo;       /* muted now, and only because of the solo */
    int32_t  soloDefeated;      /* solo does not mute this channel (Solo Defeat, a channel it is heard through, a VCA fader) */
    int32_t  muteSettable;      /* 0: something is soloed. A mute written now, on this channel or on those it takes along, is
                                   lost (on a channel the solo mutes) or changes the solo (un-muting solos the channel), so
                                   set refuses it */
} CuMixSoloState;

typedef struct CuMixerApi {
    uint32_t abiVersion;   /* CU_MIXER_API_VERSION */
    uint32_t structSize;   /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuMixerApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* The mixer channel of a track (audio, instrument, sampler, group, FX, VCA, MIDI); 0 when it has none (folder, marker,
     * disabled track ...) or the track is not in the active project. */
    CuDeviceId (*channelOfTrack)(CuTrack track);
    /* The other way round, in sight or not: an input or output channel has its track in the Input/Output folder. NULL for an id that is
     * gone and for a track Cubays has given no handle yet (trackList and "cubays.exp.arrange" trackListAll give them). */
    CuTrack    (*trackOfChannel)(CuDeviceId channel);
    /* The output channels of the active project in MixConsole order. Returns how many there are and writes at most `cap`
     * of them (out NULL: only count). */
    int        (*outputs)(CuDeviceId* out, int cap);
    /* The channel's name as the MixConsole shows it, UTF-8, always NUL-terminated, cut at a character. Returns the bytes
     * written, or with buf NULL / cap 0 the bytes of the whole name without the NUL. Below 0: CuMixStatus. */
    int        (*channelName)(CuDeviceId channel, char* buf, int cap);
    /* Below here: returns CuMixStatus. */
    int        (*info)(CuDeviceId channel, CuMixChannelInfo* out);
    int        (*get)(CuDeviceId channel, uint32_t which, CuMixValue* out);

    /* Sets one value or several of one channel, each as if the owner moved it: fader, field, plug-ins and sound follow
     * at once. Every asked value is checked first; when one is refused nothing is written. `out` may be NULL.
     * Volume: from -120 dB to CuMixValue.max, or CU_MIX_SILENCE_DB. A pan position may lie between two that Cubase
     * shows. A value that is as asked already is not written and leaves no History entry.
     * Mute with solo in one call: solo is switched off before, and on after, the other values. When another channel is
     * still soloed after this one's solo went off, the mute is not written: CU_MIX_NOT_HELD, differs CU_MIX_MUTE.
     * A VCA fader has one or the other: its solo ends its mute, its mute ends its solo (CU_MIX_NOT_HELD for both at once),
     * and taking the one back does not bring the other back.
     * A solo also selects the channel when Preferences > "Select Channel/Track on Solo" is on, as the S button does.
     * Linked channels move along unless CU_MIX_ONLY_THIS is set (see the top). Cubase stops the whole group when one of
     * its channels reaches the end of its fader: then this one stops short too, which is CU_MIX_NOT_HELD.
     * It does not look at automation: ask automation() before. A value taken back at once is CU_MIX_NOT_HELD; one
     * taken back later, while playing, can only be seen by reading again.
     * Not from a callback that runs while Cubase itself changes a mixer channel: the value changes, but sound and solo
     * may not follow. Do it in your next UI turn.
     * A fault inside Cubase or a plug-in during the write is passed on (sdk/docs/MODS.md, faults), not turned into a status. */
    int        (*set)(const CuHost* self, CuDeviceId channel, const CuMixEdit* want, CuMixResult* out);

    /* Conversions for this channel and value; they change nothing in Cubase and take no range from you: out of range is
     * CU_MIX_OUT_OF_RANGE. `value` is in the unit of CuMixValue. */
    /* As Cubase shows it, except that "off" and mute / solo are always "Off" / "On". Returns the bytes written, else as
     * channelName. */
    int        (*toText)(CuDeviceId channel, uint32_t which, double value, char* buf, int cap);
    /* What a person types: "-8", "-8 dB", "-6,3", "+3", "-oo", "-inf"; "L46", "R 23", "C", "-46"; on a MIDI channel "100",
     * "-20", "off"; "on", "off", "1", "0". Anything else is CU_MIX_BAD_TEXT and *out is not touched. */
    int        (*fromText)(CuDeviceId channel, uint32_t which, const char* textUtf8, double* out);
    int        (*toNormalized)(CuDeviceId channel, uint32_t which, double value, double* out);
    int        (*fromNormalized)(CuDeviceId channel, uint32_t which, double normalized, double* out);

    /* Whether a write of this value can hold on this channel; a channel it takes along has its own automation: ask for each
     * of linked(). Creates no lane. Solo has no automation: hasLane 0, holds 1. */
    int        (*automation)(CuDeviceId channel, uint32_t which, CuMixAutomation* out);
    int        (*soloState)(CuDeviceId channel, CuMixSoloState* out);

    /* The other channels a change of `which` takes along right now. A channel in the list may still stay (a value Cubase has
     * switched off, a mute that is so already). Returns how many there are and writes at most `cap` of them (out NULL: only
     * count); below 0: CuMixStatus. */
    int        (*linked)(CuDeviceId channel, uint32_t which, CuDeviceId* out, int cap);
} CuMixerApi;

static inline const CuMixerApi* cuGetMixerApi(const CuHost* host)
{
    const CuMixerApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuMixerApi*)host->service(host, CU_SVC_MIXER_NAME, CU_MIXER_API_VERSION);
    if (!api || api->abiVersion != CU_MIXER_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, abiVersion) == 0, "CuMixerApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, structSize) == 4, "CuMixerApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, flags) == 8, "CuMixerApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, reserved) == 12, "CuMixerApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, channelOfTrack) == CU_SERVICE_HEADER_SIZE, "CuMixerApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, trackOfChannel) == 24, "CuMixerApi: trackOfChannel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, outputs) == 32, "CuMixerApi: outputs moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, channelName) == 40, "CuMixerApi: channelName moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, info) == 48, "CuMixerApi: info moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, get) == 56, "CuMixerApi: get moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, set) == 64, "CuMixerApi: set moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, toText) == 72, "CuMixerApi: toText moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, fromText) == 80, "CuMixerApi: fromText moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, toNormalized) == 88, "CuMixerApi: toNormalized moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, fromNormalized) == 96, "CuMixerApi: fromNormalized moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, automation) == 104, "CuMixerApi: automation moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, soloState) == 112, "CuMixerApi: soloState moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerApi, linked) == 120, "CuMixerApi: linked moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerApi) == 128, "CuMixerApi: size changed");

/* The data structs: a field never moves; a new field goes after the last one (the size grows, the line below changes). */
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixChannelInfo, structSize) == 0, "CuMixChannelInfo: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixChannelInfo, kind) == 4, "CuMixChannelInfo: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixChannelInfo, values) == 8, "CuMixChannelInfo: values moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixChannelInfo, historyValues) == 12, "CuMixChannelInfo: historyValues moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixChannelInfo, flags) == 16, "CuMixChannelInfo: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixChannelInfo, linkedValues) == 20, "CuMixChannelInfo: linkedValues moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixChannelInfo, leadsValues) == 24, "CuMixChannelInfo: leadsValues moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixChannelInfo) == 28, "CuMixChannelInfo: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, structSize) == 0, "CuMixValue: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, unit) == 4, "CuMixValue: unit moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, flags) == 8, "CuMixValue: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, reserved) == 12, "CuMixValue: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, value) == 16, "CuMixValue: value moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, min) == 24, "CuMixValue: min moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, max) == 32, "CuMixValue: max moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, normalized) == 40, "CuMixValue: normalized moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixValue, textUtf8) == 48, "CuMixValue: textUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixValue) == 80, "CuMixValue: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, structSize) == 0, "CuMixEdit: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, which) == 4, "CuMixEdit: which moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, volume) == 8, "CuMixEdit: volume moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, pan) == 16, "CuMixEdit: pan moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, mute) == 24, "CuMixEdit: mute moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, solo) == 28, "CuMixEdit: solo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, flags) == 32, "CuMixEdit: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixEdit, reserved) == 36, "CuMixEdit: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixEdit) == 40, "CuMixEdit: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, structSize) == 0, "CuMixResult: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, refused) == 4, "CuMixResult: refused moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, written) == 8, "CuMixResult: written moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, differs) == 12, "CuMixResult: differs moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, volume) == 16, "CuMixResult: volume moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, pan) == 24, "CuMixResult: pan moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, mute) == 32, "CuMixResult: mute moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixResult, solo) == 36, "CuMixResult: solo moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixResult) == 40, "CuMixResult: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixAutomation, structSize) == 0, "CuMixAutomation: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixAutomation, readEnabled) == 4, "CuMixAutomation: readEnabled moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixAutomation, writeEnabled) == 8, "CuMixAutomation: writeEnabled moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixAutomation, hasLane) == 12, "CuMixAutomation: hasLane moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixAutomation, points) == 16, "CuMixAutomation: points moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixAutomation, holds) == 20, "CuMixAutomation: holds moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixAutomation) == 24, "CuMixAutomation: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, structSize) == 0, "CuMixSoloState: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, soloedChannels) == 4, "CuMixSoloState: soloedChannels moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, soloed) == 8, "CuMixSoloState: soloed moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, mutedNow) == 12, "CuMixSoloState: mutedNow moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, ownMute) == 16, "CuMixSoloState: ownMute moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, mutedBySolo) == 20, "CuMixSoloState: mutedBySolo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, soloDefeated) == 24, "CuMixSoloState: soloDefeated moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixSoloState, muteSettable) == 28, "CuMixSoloState: muteSettable moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixSoloState) == 32, "CuMixSoloState: size changed");

#ifdef __cplusplus
}
#endif
