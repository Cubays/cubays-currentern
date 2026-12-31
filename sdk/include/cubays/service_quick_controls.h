/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.quick_controls" v1 (Cubays 1.3.0): the eight Quick Controls of a track and of a plug-in by
 * device id, on any track of the active project, instruments too; and which parameter of a plug-in the user moves by hand.
 *
 *   const CuQuickControlsApi* q = cuGetQuickControlsApi(host);   // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   CuQuickControl all[CU_QC_SLOTS];
 *   int n = q->list(channel, all, CU_QC_SLOTS);                  // 8, or below 0
 *   CuModulationTarget cutoff = { synth, CU_MODULATION_PARAMETER, cutoffId };
 *   int r = q->point(host, channel, 2, &cutoff, 0);              // the third one; CU_CHAIN_OK, or why not
 *
 * Or the functions of the host table? insertQc* and trackQc* take the handles of the tracks a mod watches, tell of changes, make a
 * gesture on a slot and run Cubase's own learn: right for what follows a window. Both make the same calls into Cubase.
 *
 * UI thread only (elsewhere every function answers CU_CHAIN_BAD_ARG). Requires a trusted symbol map and "cubays.exp.chain": NULL
 * otherwise. Everything is read from Cubase at the call. Device ids are as in "cubays.exp.chain", targets as in
 * "cubays.exp.modulation"; answers are a CuChainStatus, a CuModulationStatus or a CuQuickControlStatus.
 *
 * Cubase keeps no undo of what a Quick Control points to, in neither history: note what there was and point it there again.
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_modulation.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_QUICK_CONTROLS_NAME "cubays.exp.quick_controls"
#define CU_QUICK_CONTROLS_API_VERSION 1

typedef enum CuQuickControlStatus {
    CU_QUICK_CONTROL_NO_LEARN = -50      /* learnPoll: none runs. It was not started, or the plug-in or the project is gone */
} CuQuickControlStatus;

/* Plain values of fixed layout: no structSize. */
typedef struct CuQuickControl {
    CuModulationTarget target;           /* kind 0: it points to nothing, all else is 0. device 0: to something without an id */
    char               nameUtf8[96];     /* of what it points to, as Cubase shows it */
    char               valueUtf8[48];    /* likewise its value */
} CuQuickControl;

typedef struct CuQuickControlsApi {
    uint32_t abiVersion;   /* CU_QUICK_CONTROLS_API_VERSION */
    uint32_t structSize;   /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuQuickControlsApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* `device` is a channel, for those of its track, or a plug-in, for its own. Returns how many there are (8) and writes at most
     * `cap` (out NULL: only count). CU_CHAIN_NO_SLOT: it has none (a MIDI track, the EQ ..). */
    int (*list)(CuDeviceId device, CuQuickControl* out, int cap);

    /* Lets number 0 .. 7 point to a value, or to nothing with `target` NULL. That of a track takes every kind of target of the same
     * track (CU_MODULATION_OTHER_TRACK), CU_MODULATION_OTHER as list() gave it; that of a plug-in only its own parameters
     * (CU_MODULATION_NOT_POSSIBLE). It changes no value. flags: CU_CHAIN_CHECK_ONLY or 0. */
    int (*point)(const CuHost* self, CuDeviceId device, int32_t number, const CuModulationTarget* target, uint32_t flags);

    /* Listens to the controls of a plug-in until learnStop, and points nothing anywhere: learnPoll answers 1, the ParamID and
     * in *before (may be NULL) the value it had at learnStart, 0 .. 1, for a control that was taken in the plug-in's window since; 0
     * when none was. The value now: "cubays.exp.plugins", and it goes on changing while the user holds the control. One gesture is one control: what a macro knob moves
     * along is left out, and a control held on or taken again counts anew only after 20 s, or after another one. A plug-in that
     * moves a control without telling the host of the gesture is not heard. Each mod has its own, any number of plug-ins at a time. */
    int (*learnStart)(const CuHost* self, CuDeviceId plugin);
    int (*learnPoll)(const CuHost* self, CuDeviceId plugin, uint32_t* paramId, double* before);
    int (*learnStop)(const CuHost* self, CuDeviceId plugin);
} CuQuickControlsApi;

static inline const CuQuickControlsApi* cuGetQuickControlsApi(const CuHost* host)
{
    const CuQuickControlsApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuQuickControlsApi*)host->service(host, CU_SVC_QUICK_CONTROLS_NAME, CU_QUICK_CONTROLS_API_VERSION);
    if (!api || api->abiVersion != CU_QUICK_CONTROLS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuQuickControlsApi, list) == CU_SERVICE_HEADER_SIZE, "CuQuickControlsApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuQuickControlsApi, point) == 24, "CuQuickControlsApi: point moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuQuickControlsApi, learnStart) == 32, "CuQuickControlsApi: learnStart moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuQuickControlsApi, learnPoll) == 40, "CuQuickControlsApi: learnPoll moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuQuickControlsApi, learnStop) == 48, "CuQuickControlsApi: learnStop moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuQuickControlsApi) == 56, "CuQuickControlsApi: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuQuickControl, nameUtf8) == 16, "CuQuickControl: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuQuickControl, valueUtf8) == 112, "CuQuickControl: valueUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuQuickControl) == 160, "CuQuickControl: size changed");

#ifdef __cplusplus
}
#endif
