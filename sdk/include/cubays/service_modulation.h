/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.modulation" v1 (Cubays 1.3.0): what the modulators of a track move, and by how much. A
 * connection leads from an output of a modulator to a parameter of a plug-in, or to the volume, the pan or the level of a send, of
 * the same track. The modulators themselves (an LFO, an Envelope Follower ..) are loaded, removed, bypassed and given a side-chain
 * with "cubays.exp.chain" (CU_CHAIN_MODULATOR_SLOT); their own values are parameters for "cubays.exp.plugins".
 *
 *   const CuChainApi*      cc = cuGetChainApi(host);
 *   const CuModulationApi* mo = cuGetModulationApi(host);   // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   CuModulation want = { 0 };
 *   want.modulator = lfo;                                   // CuChainSlot.device of a modulator slot
 *   want.target.kind = CU_MODULATION_VOLUME;
 *   want.target.device = channel;
 *   want.depth = -0.5;
 *   want.on = 1;
 *   int r = mo->connect(host, &want, 0, NULL);              // CU_CHAIN_OK, or why not
 *
 * Or the functions of the host table? modulationList, modulationConnect, modulationSet and modulationRemove take the handles of the
 * tracks a mod watches and the parameters of inserts and instruments, and tell of changes (CU_EVENT_MODULATIONS_CHANGED): right for
 * what follows a window. This service takes device ids on any track, the values of the channel too, and makes a connection with its
 * depth in one step of the MixConsole History: a new mod that writes takes this one. Both go through the same calls into Cubase.
 *
 * UI thread only (elsewhere every function answers CU_CHAIN_BAD_ARG). Requires a trusted symbol map, "cubays.exp.chain" and
 * Cubase's modulators: NULL otherwise. Everything is read from Cubase at the call. Device ids are as in "cubays.exp.chain".
 *
 * Answers are a CuChainStatus or a CuModulationStatus: 0 done, below 0 refused and nothing changed, above 0 changed, but not as
 * asked. When a write is refused, and what it leaves in the MixConsole History, is as for a load in "cubays.exp.chain"; Cubase makes
 * the entry about 3 s after the write. Take a write back by writing what there was, not with Cubase's Undo.
 *
 * What cannot be reached here or as a parameter: the drawn curve of a Shaper and the script of a ModScripter. They are only in the
 * plug-in's state.
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_chain.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_MODULATION_NAME "cubays.exp.modulation"
#define CU_MODULATION_API_VERSION 1

typedef enum CuModulationStatus {
    CU_MODULATION_EXISTS        = -40,   /* connect: this output moves the target already: set() changes it */
    CU_MODULATION_NONE          = -41,   /* set, cut: there is no such connection */
    CU_MODULATION_OTHER_TRACK   = -42,   /* the target is on another track than the modulator */
    CU_MODULATION_NOT_POSSIBLE  = -43    /* Cubase does not let this value be modulated, or there is none */
} CuModulationStatus;

typedef enum CuModulationTargetKind {
    CU_MODULATION_PARAMETER  = 1,   /* device: a plug-in or another modulator, number: the VST3 ParamID */
    CU_MODULATION_VOLUME     = 2,   /* device: the channel */
    CU_MODULATION_PAN        = 3,   /* likewise */
    CU_MODULATION_SEND_LEVEL = 4,   /* likewise, number: 0, 1, 2 .., the send */
    CU_MODULATION_OTHER      = 5    /* another value of the channel, its mute, a cue send ..: only as list() gave it, to change, cut or
                                       make that connection again; number is Cubase's own */
} CuModulationTargetKind;

/* Plain values of fixed layout: no structSize. */
typedef struct CuModulationTarget {
    CuDeviceId device;
    int32_t    kind;             /* CuModulationTargetKind */
    uint32_t   number;           /* 0 where the kind has none */
} CuModulationTarget;

typedef struct CuModulation {
    CuDeviceId         modulator;
    int32_t            output;       /* 0, 1 .. below outputCount() */
    int32_t            polarity;     /* CU_MOD_BIPOLAR: to both sides of the value; CU_MOD_UNIPOLAR: to one */
    CuModulationTarget target;
    double             depth;        /* -1 .. 1, of the whole range of the value; Cubase shows it in percent */
    int32_t            on;           /* 0: the connection is there and switched off */
    uint32_t           reserved;     /* 0 */
} CuModulation;

typedef struct CuModulationApi {
    uint32_t abiVersion;   /* CU_MODULATION_API_VERSION */
    uint32_t structSize;   /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuModulationApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* How many outputs the modulator has: one for every kind Cubase 16 comes with. */
    int (*outputCount)(CuDeviceId modulator);
    /* What the modulator moves. Returns how many connections there are and writes at most `cap` (out NULL: only count). */
    int (*list)(CuDeviceId modulator, CuModulation* out, int cap);

    /* Makes a connection with everything `want` says, changes depth, polarity and on of one, or takes one away (of `which` only
     * modulator, output and target are looked at). flags: CU_CHAIN_CHECK_ONLY or 0. `out` may be NULL: `written` and `differs` are 1
     * or 0, `refused` stays 0. Asked for what is there already, set() writes nothing. A modulator can have a parameter of another
     * modulator as its target, not one of its own. */
    int (*connect)(const CuHost* self, const CuModulation* want, uint32_t flags, CuChainResult* out);
    int (*set)(const CuHost* self, const CuModulation* want, uint32_t flags, CuChainResult* out);
    int (*cut)(const CuHost* self, const CuModulation* which, uint32_t flags, CuChainResult* out);

    /* The owner's own setting of a value that is moved now, in *out: a parameter and CU_MODULATION_OTHER 0 .. 1, the volume and the level of a send in dB
     * (CU_CHAIN_SILENCE_DB), the pan -100 .. 100. 1: it is modulated. 0: it is not, *out is not written, and what the other
     * services read is his setting. */
    int (*rootValue)(const CuModulationTarget* target, double* out);
} CuModulationApi;

static inline const CuModulationApi* cuGetModulationApi(const CuHost* host)
{
    const CuModulationApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuModulationApi*)host->service(host, CU_SVC_MODULATION_NAME, CU_MODULATION_API_VERSION);
    if (!api || api->abiVersion != CU_MODULATION_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, abiVersion) == 0, "CuModulationApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, structSize) == 4, "CuModulationApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, flags) == 8, "CuModulationApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, reserved) == 12, "CuModulationApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, outputCount) == CU_SERVICE_HEADER_SIZE, "CuModulationApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, list) == 24, "CuModulationApi: list moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, connect) == 32, "CuModulationApi: connect moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, set) == 40, "CuModulationApi: set moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, cut) == 48, "CuModulationApi: cut moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationApi, rootValue) == 56, "CuModulationApi: rootValue moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuModulationApi) == 64, "CuModulationApi: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationTarget, device) == 0, "CuModulationTarget: device moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationTarget, kind) == 8, "CuModulationTarget: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulationTarget, number) == 12, "CuModulationTarget: number moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuModulationTarget) == 16, "CuModulationTarget: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulation, modulator) == 0, "CuModulation: modulator moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulation, output) == 8, "CuModulation: output moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulation, polarity) == 12, "CuModulation: polarity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulation, target) == 16, "CuModulation: target moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulation, depth) == 32, "CuModulation: depth moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulation, on) == 40, "CuModulation: on moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuModulation, reserved) == 44, "CuModulation: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuModulation) == 48, "CuModulation: size changed");

#ifdef __cplusplus
}
#endif
