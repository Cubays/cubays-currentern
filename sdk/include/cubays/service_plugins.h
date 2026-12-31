/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.plugins" v1 (Cubays 1.2.0): plug-in discovery,
 * state snapshot/restore, editor-open status, and load/restart events for track instruments,
 * F11 rack instruments, and insert effects keyed by Cubase's runtime device id (CuDeviceId).
 * Cubays 1.3.0 appends (from instrumentOfTrack on): the instrument of a track, and the name and the
 * parameters of a plug-in by its CuDeviceId (list, value, text, edit). A module of the channel strip, the EQ and the Pre section
 * of a channel are plug-ins in this sense too: "cubays.exp.chain" slot() gives their CuDeviceId.
 *
 *   const CuPluginsApi* pl = cuGetPluginsApi(host);   // UI thread, e.g. in CubaysModMain
 *   if (CU_SVC_HAS_FN(CuPluginsApi, pl, list)) { ... }
 *
 * All functions and callbacks are UI-thread-only unless noted otherwise.
 * Requires a trusted symbol map; returns NULL on untrusted builds or if any required
 * Cubase symbol, vtable, or hook is unavailable (all-or-nothing).
 *
 * Struct sizes: a struct you pass in or get back starts with a uint32_t structSize. Set it to
 * sizeof of the struct you were built with. The core reads or writes only the part that lies
 * inside both that size and its own struct, so a struct can grow at its end in a later 1.x
 * release without breaking a built mod (a field your struct lacks reads as zero). In a struct the
 * core fills, a field the running core does not know keeps what you put there (start from {0}),
 * and structSize is not changed. A size below the first version's, and 0, is refused (readState
 * skips such a metaOut and still reads the state). The CuPluginStateView the core passes to a
 * readState sink carries its structSize too: check it before you read a field added after 1.2.0
 * (there is none yet). CuPluginParamDesc and CuPluginAutomation are new in 1.3.0: that is their first version.
 * CuPluginListEntry is a plain value of fixed layout and has no structSize.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_PLUGINS_NAME "cubays.exp.plugins"
#define CU_PLUGINS_API_VERSION 1

#ifndef CU_DEVICE_ID_DEFINED
#define CU_DEVICE_ID_DEFINED
typedef uint64_t CuDeviceId;
#endif

typedef enum CuPluginDeviceKind {
    CU_PDEV_NONE             = 0,
    CU_PDEV_TRACK_INSTRUMENT = 1,
    CU_PDEV_RACK_INSTRUMENT  = 2,
    CU_PDEV_INSERT           = 3,
    /* Cubays 1.3.0; list() has no filter bit for them */
    CU_PDEV_CHANNEL_EQ       = 4,   /* the EQ of a channel */
    CU_PDEV_CHANNEL_PRE      = 5,   /* its Pre section: input gain, phase, low-cut and high-cut */
    CU_PDEV_CHANNEL_STRIP    = 6,   /* a module of its channel strip */
    CU_PDEV_MODULATOR        = 7    /* a modulator of its track */
} CuPluginDeviceKind;

/* Filter bitmask for CuPluginsApi::list().
 * - CU_PLIST_RACK_INSTRUMENTS selects rack instruments with rackOutputActive == 1.
 * - CU_PLIST_UNBOUND_RACK independently selects rack instruments with rackOutputActive == 0
 *   (works both standalone and OR'd with CU_PLIST_RACK_INSTRUMENTS).
 * - filterFlags == 0 returns 0.
 * - out == NULL (with any cap) returns the total matching count without writing. */
enum {
    CU_PLIST_TRACK_INSTRUMENTS = 1u << 0,
    CU_PLIST_RACK_INSTRUMENTS  = 1u << 1,
    CU_PLIST_UNBOUND_RACK      = 1u << 2,
    CU_PLIST_OPEN_INSERTS      = 1u << 3
};

typedef struct CuPluginListEntry {
    CuDeviceId id;
    int32_t    kind;              /* CuPluginDeviceKind */
    int32_t    rackOutputActive;  /* 1 iff CU_PDEV_RACK_INSTRUMENT with >=1 active output channel */
} CuPluginListEntry;

typedef struct CuPluginDeviceInfo {
    uint32_t structSize;
    int32_t  kind;                /* CuPluginDeviceKind (RACK regardless of rackOutputActive) */
    int32_t  editorOpen;          /* Cubase "ActionFlags" bit 2 (windowized; distinct from insertEditorShown) */
    int32_t  rackOutputActive;    /* 1 iff RACK and >=1 active output channel exists */
    char     classId[64];         /* UTF-8 class id prefix matching node name up to '-' (at most 32 chars) */
} CuPluginDeviceInfo;

typedef enum CuPluginStateStatus {
    CU_PSTATE_OK        =  0,
    CU_PSTATE_NO_DEVICE = -1,
    CU_PSTATE_TOO_BIG   = -2,
    CU_PSTATE_FAILED    = -3,
    CU_PSTATE_MISMATCH  = -4,
    CU_PSTATE_FAULT     = -5,
    CU_PSTATE_REJECTED  = -6      /* onState sink returned non-zero */
} CuPluginStateStatus;

typedef struct CuPluginStateView {
    uint32_t    structSize;
    uint32_t    hasPresetName;    /* 1 even for an empty readable preset name (presetNameUtf8 = "") */
    const void* compData;
    size_t      compSize;
    const void* ctrlData;
    size_t      ctrlSize;
    const char* presetNameUtf8;   /* NULL only when !hasPresetName */
    uint64_t    instanceToken;    /* opaque IComponent* guard (0 = skip check in writeState) */
    char        classId[64];      /* "" = skip check in writeState */
    double      readMs;
} CuPluginStateView;

typedef struct CuPluginStateMeta {
    uint32_t structSize;
    size_t   compSize;            /* filled even on CU_PSTATE_TOO_BIG */
    size_t   ctrlSize;
    double   readMs;
} CuPluginStateMeta;

typedef struct CuPluginParamInfo {
    uint32_t structSize;
    uint32_t tag;                 /* paramID + paramTagBase() */
    float    normalized;
    char     titleUtf8[512];      /* UTF-8, NUL-terminated; holds any VST3 title (128 UTF-16 units = at most 384 bytes) */
} CuPluginParamInfo;

/* Synchronous callbacks invoked on the caller's UI thread stack (no Cubase/service re-entry). */
typedef int  (*CuPluginStateSinkFn)(void* user, const CuPluginStateView* view); /* 0 = accepted */
typedef void (*CuPluginParamFn)(void* user, uint32_t tag, float normalized);

typedef struct CuPluginEventCallbacks {
    uint32_t structSize;
    void (*onRestartComponent)(void* user, CuDeviceId id, int32_t flags, int inSynthSetFx);
    void (*onLoadPresetBegin)(void* user, CuDeviceId id, int inSynthSetFx);
    void (*onLoadPresetEnd)(void* user, CuDeviceId id);
} CuPluginEventCallbacks;

/* --- Name and parameters by CuDeviceId (Cubays 1.3.0) --------------------------------------- */

/* What the functions from deviceName on answer below 0. */
typedef enum CuPluginParamStatus {
    CU_PPARAM_OK            =  0,
    CU_PPARAM_GONE          = -1, /* the id names no live plug-in (removed, replaced, its track or project is gone) */
    CU_PPARAM_NO_CONTROLLER = -2, /* the plug-in is there but has no VST3 edit controller Cubays can reach */
    CU_PPARAM_NO_PARAM      = -3, /* it has no parameter with this ParamID / index */
    CU_PPARAM_REFUSED       = -4, /* an edit that is not possible here (each edit function says when) */
    CU_PPARAM_FAULT         = -5, /* the plug-in or Cubase faulted in the call; the fault was caught and nothing is known
                                     about the result */
    CU_PPARAM_BAD_ARG       = -6, /* NULL, a structSize that is too small, not your live host table, or not the UI thread */
    CU_PPARAM_UNKNOWN       = -7  /* cannot tell on this plug-in or this Cubase build: never read it as "off" */
} CuPluginParamStatus;

typedef struct CuPluginParamDesc {
    uint32_t structSize;
    uint32_t id;                  /* VST3 ParamID (what every paramId below takes; not the tag of CuPluginParamInfo) */
    int32_t  stepCount;           /* 0 continuous, 1 toggle, n discrete */
    int32_t  flags;               /* Steinberg::Vst::ParameterInfo::ParameterFlags */
    int32_t  unitId;              /* Steinberg::Vst::UnitID, 0 = the root unit */
    int32_t  reserved;            /* 0 */
    double   defaultNormalized;
    char     titleUtf8[512];      /* UTF-8, NUL-terminated; each holds any VST3 text (128 UTF-16 units = at most 384 bytes) */
    char     shortTitleUtf8[512];
    char     unitsUtf8[512];
} CuPluginParamDesc;

typedef struct CuPluginAutomation {
    uint32_t structSize;
    int32_t  readEnabled;         /* R: Read Automation is on */
    int32_t  writeEnabled;        /* W: Write Automation is on: an edit now can write automation */
    int32_t  writeActive;         /* automation is being written right now */
} CuPluginAutomation;

/* --- What the plug-in is set to, in short (Cubays 1.3.0) ------------------------------------- */

enum {
    CU_PPRESET_NONE   = 0,        /* no name */
    CU_PPRESET_PLUGIN = 1,        /* from the plug-in's own state: right also after a choice in its own window (Vital, Serum 2) */
    CU_PPRESET_CUBASE = 2         /* the preset Cubase loaded last; the plug-in's own window may have chosen another one since */
};
enum {
    CU_PPRINT_UNSTABLE = 1u << 0  /* read twice in a row the plug-in gave two numbers (REVerence does): what it writes changes by
                                   * itself, so a number that differs says nothing about it. Set until it gives
                                   * the same number in two calls */
};
typedef struct CuPluginPrint {
    uint32_t structSize;
    int32_t  presetSource;        /* CU_PPRESET_* */
    uint64_t print;               /* the same number for the same state; 0: none (CU_PSTATE_TOO_BIG) */
    uint64_t compSize;            /* bytes of the two halves of the state, also with CU_PSTATE_TOO_BIG */
    uint64_t ctrlSize;
    double   readMs;              /* how long the plug-in took to give them once */
    char     presetNameUtf8[256];
    uint32_t flags;               /* CU_PPRINT_* */
    uint32_t reserved;
} CuPluginPrint;

typedef struct CuPluginsApi {
    uint32_t abiVersion;   /* CU_PLUGINS_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuPluginsApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* 1 if `id` resolves to a live device node in the instance repository; 0 otherwise. */
    int        (*exists)(CuDeviceId id);
    /* Fills `out` for `id`: 1 if `id` is a live VstCtrlEffect (even if kind == CU_PDEV_NONE), 0 if gone/invalid. */
    int        (*describe)(CuDeviceId id, CuPluginDeviceInfo* out);
    /* Count-or-fill enumeration of active-project plug-ins matching `filterFlags`. */
    size_t     (*list)(uint32_t filterFlags, CuPluginListEntry* out, size_t cap);
    /* 1 if `id` has Cubase's "ActionFlags" bit 2 set (windowized plug-in editor open); 0 otherwise. */
    int        (*editorOpen)(CuDeviceId id);
    /* Resolves a live CuInsert handle to its CuDeviceId (0 if gone/unmapped). */
    CuDeviceId (*deviceIdOfInsert)(CuInsert ins);
    /* Binding::Value tag base for VST3 parameters (0x1069 in the symbol map for Cubase 16.0.10.208). */
    uint32_t   (*paramTagBase)(void);
    /* 1 iff the calling thread is currently inside any ASynthSlot::setFx call. Any thread. */
    int        (*inSynthSetFx)(void);

    /* Reads component + controller state + preset name synchronously into `onState`. */
    int        (*readState)(CuDeviceId id, size_t maxBytes, CuPluginStateSinkFn onState,
                            void* user, CuPluginStateMeta* metaOut);
    /* Restores component + controller state + preset name, resyncs Cubase, and reports restored params. */
    int        (*writeState)(CuDeviceId id, const CuPluginStateView* state,
                             CuPluginParamFn onRestoredParam, void* paramUser, double* msOut);
    /* Picks the first (or last when fromEnd != 0) automatable, non-readonly VST3 parameter. 1 if found. */
    int        (*pickAutomatableParam)(CuDeviceId id, int fromEnd, CuPluginParamInfo* out);

    /* Subscribe/unsubscribe to UI-thread plug-in events. Returns token > 0, or 0 on failure. */
    int        (*subscribeEvents)(const CuHost* self, const CuPluginEventCallbacks* cbs, void* user);
    void       (*unsubscribeEvents)(const CuHost* self, int token);

    /* --- Cubays 1.3.0: check each with CU_SVC_HAS_FN (absent on 1.2.x) ---------------------------
     * UI thread only: off it 0 / NULL or CU_PPARAM_BAD_ARG. Everything is read from Cubase and the plug-in at the call,
     * nothing you get is owned or has to be released, and a CuDeviceId is only a number: a stale one answers
     * CU_PPARAM_GONE. They take the id of any plug-in: an instrument, an insert (deviceIdOfInsert), and by "cubays.exp.chain" slot() a
     * module of the channel strip, the EQ or the Pre section of a channel. The edits do not take an insert. */

    /* The instrument of a track: of an instrument, sampler or drum track the plug-in it holds, of a track that shows an
     * output of an F11 rack instrument that instrument. 0: none (also a MIDI track routed to a rack instrument: its
     * routing is not read), or `t` is not a live track of the active project that is active, listed or watched.
     * A replaced instrument has another id, so compare the id you kept with this one to notice it. */
    CuDeviceId (*instrumentOfTrack)(CuTrack t);
    /* The track a plug-in sits on: the first listed (or watched) track with its channel, else any other of the project; for a rack instrument the track of
     * its first active output. NULL: none, or a track Cubays has given no handle yet (activeTrack / trackList give them). */
    CuTrack    (*trackOfDevice)(CuDeviceId id);
    /* The plug-in's name (as insertName gives it), UTF-8, cut to `cap` with the NUL. Returns the bytes written without the
     * NUL (buf NULL or cap <= 0: the bytes there are) or a CuPluginParamStatus. describe() has the class id. */
    int        (*deviceName)(CuDeviceId id, char* buf, int cap);

    /* Number of VST3 parameters, or a CuPluginParamStatus. */
    int        (*paramCount)(CuDeviceId id);
    /* Fills `out` for the parameter at `index` (0 .. paramCount - 1). CU_PPARAM_OK or a status. */
    int        (*paramInfo)(CuDeviceId id, int index, CuPluginParamDesc* out);
    /* A positive number that changes when what you know of the parameters is out of date: the plug-in reported new titles,
     * new ParamIDs or a reload, or the id has another plug-in instance behind it (an undone delete). Read it with the list
     * and compare it before you use a ParamID or a kept value; it does not change when a value does. Or a status. */
    int        (*paramGeneration)(CuDeviceId id);
    /* The value now, normalized 0 .. 1, in *out (untouched unless CU_PPARAM_OK). */
    int        (*paramGet)(CuDeviceId id, uint32_t paramId, double* out);
    /* The plug-in's text for `normalized`, UTF-8; whether it holds the unit is up to the plug-in ("469" with unitsUtf8
     * "Hz", "8.1 dB"). Returns bytes as deviceName does (0: the plug-in gave no text) or a status. */
    int        (*paramToText)(CuDeviceId id, uint32_t paramId, double normalized, char* buf, int cap);
    /* The plug-in's own conversion of a text (UTF-8, at most 127 UTF-16 units) to a normalized value in *out (untouched
     * unless CU_PPARAM_OK). CU_PPARAM_UNKNOWN: the plug-in does not convert it. Many plug-ins convert only some
     * texts and some answer with a wrong value: use the result only when paramToText gives the text back. Nothing changes. */
    int        (*paramFromText)(CuDeviceId id, uint32_t paramId, const char* textUtf8, double* out);
    /* Is the parameter driven by a modulator: 1 yes (*rootOut, may be NULL: the value the user set, paramGet reads the
     * modulated one), 0 no, or a status; CU_PPARAM_UNKNOWN when Cubase's answer cannot be read. */
    int        (*paramModulated)(CuDeviceId id, uint32_t paramId, double* rootOut);
    /* The plug-in's automation switches. CU_PPARAM_OK or a status; CU_PPARAM_UNKNOWN when any of the three cannot be read. */
    int        (*automationState)(CuDeviceId id, CuPluginAutomation* out);

    /* Changes a parameter of an instrument (track or rack), a strip module, the EQ or the Pre section as its own window does:
     * automation write and the window follow. One gesture is begin, perform once or more, end. An insert is refused: use CuHost
     * paramBeginEdit / paramPerformEdit / paramEndEdit for it. CU_PPARAM_REFUSED: not a device of these of the active project,
     * or Cubase is replacing it right now; perform and end without an open gesture of yours; begin and perform in a channel also
     * while the owner holds a control with linked channels. CU_PPARAM_GONE from perform or end also means the instance the
     * gesture began on is gone; the gesture is closed with it. A gesture still open when the mod unloads is ended for it.
     * Success means Cubase and the plug-in took the call: read the value back after end (paramGet and paramHostValue, in a
     * later UI turn too) to know what became of it. Cubase by itself keeps no MixConsole History entry for an instrument
     * parameter.
     *   Strip, EQ and Pre section: only this channel changes, also in a Link Group or with Q-Link on. The edits of one UI turn
     * become one MixConsole History entry about 0.3 s later. Cubase never notes whether the low-cut and the high-cut of the Pre
     * section are on, nor a parameter it does not automate ("inputPhase" it does note): keep the old value of these and set it
     * to put it back.
     *   A value is set and shown at once. When you switch on the first band of an EQ, the sound can follow about half a second
     * later; render() of "cubays.exp.song" waits for it. */
    int        (*paramBeginEdit)(const CuHost* self, CuDeviceId id, uint32_t paramId);      /* OK also when already open */
    int        (*paramPerformEdit)(const CuHost* self, CuDeviceId id, uint32_t paramId, double normalized); /* clamped to 0 .. 1; NaN: BAD_ARG */
    int        (*paramEndEdit)(const CuHost* self, CuDeviceId id, uint32_t paramId);

    /* The value as Cubase holds it, normalized, in *out (single precision: compare with a tolerance); paramGet asks the
     * plug-in. They differ after an edit that did not hold: with Read on and an automation curve, Cubase is back on the
     * curve when the edit ends while the plug-in keeps the new value until playback discards it. CU_PPARAM_OK or a status;
     * CU_PPARAM_UNKNOWN when Cubase has no value of its own for the parameter (*out is untouched unless CU_PPARAM_OK). */
    int        (*paramHostValue)(CuDeviceId id, uint32_t paramId, double* out);

    /* One number for the whole state of an instrument or insert, and the name of its preset: compare the number with the one
     * from before to know whether anything in the plug-in changed, also what its own window did. CU_PSTATE_OK, or a
     * CuPluginStateStatus with *out untouched; CU_PSTATE_TOO_BIG (more than maxBytes, 0 = no limit) fills all but the number.
     * It asks the plug-in for its state, as saving the project does: from under a millisecond to some hundred, on the UI
     * thread. So one plug-in per UI tick (CuCallbacks.onUiTick), not while Cubase plays, and one whose readMs is 10 or more
     * only after a sign that something changed, or every 30 seconds; maxBytes saves the work after the reading, not the
     * plug-in's own. The state is not kept.
     * A number other than the plug-in's last one is checked: the service reads the state a second time in the same call, and
     * CU_PPRINT_UNSTABLE says that the two differ. A plug-in that writes the time into its state can escape that, and restoring
     * a state can change the number as well. */
    int        (*statePrint)(CuDeviceId id, size_t maxBytes, CuPluginPrint* out);

    /* The ParamID behind one of Cubase's own names, in *paramId. The EQ: "band1:on", "band1:type", "band1:freq", "band1:gain",
     * "band1:q", to band4. The Pre section: "inputGain", "inputPhase", "lowCutOn", "lowCutFreq", "lowCutSlope", "highCutOn",
     * "highCutFreq", "highCutSlope", "bypass". Ask for it each time: the number is the plug-in's. CU_PPARAM_UNKNOWN: it has no
     * parameter of this name, as every other plug-in. */
    int        (*paramByName)(CuDeviceId id, const char* name, uint32_t* paramId);
    /* The plug-in's own conversion between normalized (0 .. 1) and its unit in *out: Hz, dB, for a stepped parameter the step. The
     * range is what 0 and 1 give; from a value outside it most plug-ins answer the end. Nothing changes. CU_PPARAM_UNKNOWN: no usable
     * answer. Many plug-ins of other makers convert nothing and give the normalized value back. */
    int        (*paramToPlain)(CuDeviceId id, uint32_t paramId, double normalized, double* out);
    int        (*paramFromPlain)(CuDeviceId id, uint32_t paramId, double plain, double* out);
} CuPluginsApi;

static inline const CuPluginsApi* cuGetPluginsApi(const CuHost* host)
{
    const CuPluginsApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuPluginsApi*)host->service(host, CU_SVC_PLUGINS_NAME, CU_PLUGINS_API_VERSION);
    if (!api || api->abiVersion != CU_PLUGINS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, abiVersion) == 0, "CuPluginsApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, structSize) == 4, "CuPluginsApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, flags) == 8, "CuPluginsApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, reserved) == 12, "CuPluginsApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, exists) == CU_SERVICE_HEADER_SIZE, "CuPluginsApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, describe) == 24, "CuPluginsApi: describe moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, list) == 32, "CuPluginsApi: list moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, editorOpen) == 40, "CuPluginsApi: editorOpen moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, deviceIdOfInsert) == 48, "CuPluginsApi: deviceIdOfInsert moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramTagBase) == 56, "CuPluginsApi: paramTagBase moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, inSynthSetFx) == 64, "CuPluginsApi: inSynthSetFx moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, readState) == 72, "CuPluginsApi: readState moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, writeState) == 80, "CuPluginsApi: writeState moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, pickAutomatableParam) == 88, "CuPluginsApi: pickAutomatableParam moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, subscribeEvents) == 96, "CuPluginsApi: subscribeEvents moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, unsubscribeEvents) == 104, "CuPluginsApi: unsubscribeEvents moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, instrumentOfTrack) == 112, "CuPluginsApi: instrumentOfTrack moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, trackOfDevice) == 120, "CuPluginsApi: trackOfDevice moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, deviceName) == 128, "CuPluginsApi: deviceName moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramCount) == 136, "CuPluginsApi: paramCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramInfo) == 144, "CuPluginsApi: paramInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramGeneration) == 152, "CuPluginsApi: paramGeneration moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramGet) == 160, "CuPluginsApi: paramGet moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramToText) == 168, "CuPluginsApi: paramToText moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramFromText) == 176, "CuPluginsApi: paramFromText moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramModulated) == 184, "CuPluginsApi: paramModulated moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, automationState) == 192, "CuPluginsApi: automationState moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramBeginEdit) == 200, "CuPluginsApi: paramBeginEdit moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramPerformEdit) == 208, "CuPluginsApi: paramPerformEdit moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramEndEdit) == 216, "CuPluginsApi: paramEndEdit moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramHostValue) == 224, "CuPluginsApi: paramHostValue moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, statePrint) == 232, "CuPluginsApi: statePrint moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramByName) == 240, "CuPluginsApi: paramByName moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramToPlain) == 248, "CuPluginsApi: paramToPlain moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginsApi, paramFromPlain) == 256, "CuPluginsApi: paramFromPlain moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginsApi) == 264, "CuPluginsApi: size changed");

/* The data structs: a field never moves; a new field goes after the last one (the size grows, the line below changes). */
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginListEntry, id) == 0, "CuPluginListEntry: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginListEntry, kind) == 8, "CuPluginListEntry: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginListEntry, rackOutputActive) == 12, "CuPluginListEntry: rackOutputActive moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginListEntry) == 16, "CuPluginListEntry: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginDeviceInfo, structSize) == 0, "CuPluginDeviceInfo: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginDeviceInfo, kind) == 4, "CuPluginDeviceInfo: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginDeviceInfo, editorOpen) == 8, "CuPluginDeviceInfo: editorOpen moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginDeviceInfo, rackOutputActive) == 12, "CuPluginDeviceInfo: rackOutputActive moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginDeviceInfo, classId) == 16, "CuPluginDeviceInfo: classId moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginDeviceInfo) == 80, "CuPluginDeviceInfo: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, structSize) == 0, "CuPluginStateView: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, hasPresetName) == 4, "CuPluginStateView: hasPresetName moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, compData) == 8, "CuPluginStateView: compData moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, compSize) == 16, "CuPluginStateView: compSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, ctrlData) == 24, "CuPluginStateView: ctrlData moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, ctrlSize) == 32, "CuPluginStateView: ctrlSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, presetNameUtf8) == 40, "CuPluginStateView: presetNameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, instanceToken) == 48, "CuPluginStateView: instanceToken moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, classId) == 56, "CuPluginStateView: classId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateView, readMs) == 120, "CuPluginStateView: readMs moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginStateView) == 128, "CuPluginStateView: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateMeta, structSize) == 0, "CuPluginStateMeta: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateMeta, compSize) == 8, "CuPluginStateMeta: compSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateMeta, ctrlSize) == 16, "CuPluginStateMeta: ctrlSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginStateMeta, readMs) == 24, "CuPluginStateMeta: readMs moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginStateMeta) == 32, "CuPluginStateMeta: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamInfo, structSize) == 0, "CuPluginParamInfo: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamInfo, tag) == 4, "CuPluginParamInfo: tag moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamInfo, normalized) == 8, "CuPluginParamInfo: normalized moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamInfo, titleUtf8) == 12, "CuPluginParamInfo: titleUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginParamInfo) == 524, "CuPluginParamInfo: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginEventCallbacks, structSize) == 0, "CuPluginEventCallbacks: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginEventCallbacks, onRestartComponent) == 8, "CuPluginEventCallbacks: onRestartComponent moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginEventCallbacks, onLoadPresetBegin) == 16, "CuPluginEventCallbacks: onLoadPresetBegin moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginEventCallbacks, onLoadPresetEnd) == 24, "CuPluginEventCallbacks: onLoadPresetEnd moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginEventCallbacks) == 32, "CuPluginEventCallbacks: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, structSize) == 0, "CuPluginParamDesc: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, id) == 4, "CuPluginParamDesc: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, stepCount) == 8, "CuPluginParamDesc: stepCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, flags) == 12, "CuPluginParamDesc: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, unitId) == 16, "CuPluginParamDesc: unitId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, reserved) == 20, "CuPluginParamDesc: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, defaultNormalized) == 24, "CuPluginParamDesc: defaultNormalized moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, titleUtf8) == 32, "CuPluginParamDesc: titleUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, shortTitleUtf8) == 544, "CuPluginParamDesc: shortTitleUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginParamDesc, unitsUtf8) == 1056, "CuPluginParamDesc: unitsUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginParamDesc) == 1568, "CuPluginParamDesc: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginAutomation, structSize) == 0, "CuPluginAutomation: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginAutomation, readEnabled) == 4, "CuPluginAutomation: readEnabled moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginAutomation, writeEnabled) == 8, "CuPluginAutomation: writeEnabled moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginAutomation, writeActive) == 12, "CuPluginAutomation: writeActive moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginAutomation) == 16, "CuPluginAutomation: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, structSize) == 0, "CuPluginPrint: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, presetSource) == 4, "CuPluginPrint: presetSource moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, print) == 8, "CuPluginPrint: print moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, compSize) == 16, "CuPluginPrint: compSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, ctrlSize) == 24, "CuPluginPrint: ctrlSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, readMs) == 32, "CuPluginPrint: readMs moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, presetNameUtf8) == 40, "CuPluginPrint: presetNameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, flags) == 296, "CuPluginPrint: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuPluginPrint, reserved) == 300, "CuPluginPrint: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginPrint) == 304, "CuPluginPrint: size changed");

#ifdef __cplusplus
}
#endif
