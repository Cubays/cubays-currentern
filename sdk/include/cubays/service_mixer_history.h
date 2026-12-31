/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.mixer_history" v1 (Cubays 1.2.0): hooks and
 * helpers around Cubase's MixConsole History tracker (shouldTrack, GDeviceChange bind /
 * Undo / Redo / free / title formatting, commitIdle quiet-tick inspection, and carrier
 * entry creation).
 *
 *   const CuMixerHistoryApi* mh = cuGetMixerHistoryApi(host);   // UI thread, e.g. CubaysModMain
 *   if (CU_SVC_HAS_FN(CuMixerHistoryApi, mh, subscribe)) { ... }
 *
 * All functions and callbacks are UI-thread-only.
 * Requires a trusted symbol map; returns NULL on untrusted builds or if any required
 * Cubase symbol, vtable, or hook is unavailable (all-or-nothing).
 *
 * Struct sizes: a struct you pass in or get back starts with a uint32_t structSize. Set it to
 * sizeof of the struct you were built with. The core reads or writes only the part that lies
 * inside both that size and its own struct, so a struct can grow at its end in a later 1.x
 * release without breaking a built mod (a field your struct lacks reads as zero). In a struct the
 * core fills, a field the running core does not know keeps what you put there (start from {0}),
 * and structSize is not changed. A size below the first version's, and 0, is refused. A struct
 * the core passes to a callback carries its structSize too: check it before you read a field
 * added after 1.2.0 (there is none yet). CuMixerValueKey is a plain value of fixed layout and has
 * no structSize.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_MIXER_HISTORY_NAME "cubays.exp.mixer_history"
#define CU_MIXER_HISTORY_API_VERSION 1

#ifndef CU_DEVICE_ID_DEFINED
#define CU_DEVICE_ID_DEFINED
typedef uint64_t CuDeviceId;
#endif

typedef uint64_t CuMixerChangeId;   /* opaque monotonic handle validated against the live set */
typedef struct CuMixerGateCtx   CuMixerGateCtx;
typedef struct CuMixerCommitCtx CuMixerCommitCtx;

typedef enum CuMixerGateDecision {
    CU_MH_PASS  = 0,
    CU_MH_ALLOW = 1,
    CU_MH_DENY  = 2
} CuMixerGateDecision;

/* CuMixerHistoryCallbacks::flags.
 * CU_MH_FLAG_GATE_VALUES_ONLY: onGate is not called for structural checks (val == NULL), only for value changes.
 * CU_MH_FLAG_FIXUP_CHANNEL_BIND: when any subscriber sets it, the core repairs how Cubase binds a History entry to its
 *   device, before onChangeBound is called: (1) an entry that Cubase binds to a channel again (after Delete Track and
 *   Project Undo) keeps the device it was recorded for; (2) an entry of an F11 rack instrument, which Cubase leaves
 *   without a channel, is bound to the instrument's active output channel. */
enum {
    CU_MH_FLAG_GATE_VALUES_ONLY   = 1u << 0,
    CU_MH_FLAG_FIXUP_CHANNEL_BIND = 1u << 1
};

/* Why pushValueCarrier returned 0 (its *diagOut). "Building" creates the entry, "committing" adds it to Cubase's
 * History; codes 3, 98 and 99 mean Cubase objects may be left half built, so do not call it again in this session. */
typedef enum CuCarrierDiag {
    CU_CAR_OK                   =  0,  /* with a 0 return: not tried (not on the UI thread, Cubays shutting down, devId 0 or suffixUtf8 NULL) */
    CU_CAR_NO_SERVICE           =  1,  /* building: Cubase's History service is not there; nothing was built */
    CU_CAR_ALLOC_FAILED         =  2,  /* building: an allocation failed; nothing was added to the History */
    CU_CAR_NO_CHANNEL           =  3,  /* building: the entry could not be bound to an output channel */
    CU_CAR_EMPTY_ACTION         =  4,  /* committing: the entry held no change, or Cubase dropped it at once; no entry is left */
    CU_CAR_NO_CHANNEL_AT_COMMIT =  5,  /* committing: the entry had lost its channel since building; nothing was added, a later call may succeed */
    CU_CAR_FAULT_CONSTRUCT      = 98,  /* building faulted */
    CU_CAR_FAULT_COMMIT         = 99   /* committing faulted */
} CuCarrierDiag;

typedef struct CuMixerValueKey {
    uint64_t deviceId;
    uint32_t tag;
    int32_t  pad;
} CuMixerValueKey;

typedef struct CuMixerChangeInfo {
    uint32_t structSize;
    int32_t  type;          /* 1 = value change */
    uint64_t deviceId;
    uint32_t tag;
    int32_t  isPlugInParam; /* 1 iff tag >= VstParam.tagBase */
    int32_t  hasChannel;
    int32_t  undoStateIdx;
    int32_t  redoStateIdx;
    int32_t  reserved;      /* 0; keeps the size at 40 without tail padding, so a later field goes at 40 */
} CuMixerChangeInfo;

typedef struct CuMixerTrackerState {
    uint32_t  structSize;
    int32_t   hasPendingStructural;
    uint64_t  pendingCount;
    uint64_t  stagedCount;
    double    lastChangeSec;
    double    lastCommitSec;
    double    quietPeriodSec;
    int32_t   hasHostClock; /* 1 iff Cubase transport clock was read */
    double    hostClockSec;
    uintptr_t projectToken; /* opaque ProjectData token (0 = no active project / not idle) */
} CuMixerTrackerState;

typedef struct CuMixerGateArgs {
    uint32_t structSize;
    uint64_t deviceId;
    int32_t  hasValue;
    int32_t  isAutomatable;
    uint32_t tag;
    int32_t  isPlugInParam;    /* 1 iff tag >= VstParam.tagBase */
    int32_t  deviceKind;       /* CuPluginDeviceKind */
    int32_t  rackOutputActive;
    int32_t  inSynthSetFx;     /* 1 iff dev's parent ASynthSlot is inside setFx on this thread */
    int32_t  origResult;       /* stock/downstream shouldTrack result (always called first) */
} CuMixerGateArgs;

typedef struct CuMixerKeyStatus {
    uint32_t structSize;    /* set to sizeof(CuMixerKeyStatus) before probeKey */
    int32_t  alive;
    int32_t  isEditing;
} CuMixerKeyStatus;

typedef struct CuMixerHistoryCallbacks {
    uint32_t structSize;
    uint32_t flags;         /* CU_MH_FLAG_* */
    int  (*onGate)(void* user, const CuMixerGateArgs* args, CuMixerGateCtx* ctx);
    void (*onChangeBound)(void* user, CuMixerChangeId change, const CuMixerChangeInfo* info, int inCommit);
    void (*onCommitIdlePre)(void* user, const CuMixerTrackerState* st, CuMixerCommitCtx* ctx);
    void (*onCommitIdlePost)(void* user, const CuMixerTrackerState* st);
    void (*onUndoRedo)(void* user, CuMixerChangeId change, const CuMixerChangeInfo* info, int dir); /* 1=undo, 2=redo */
    void (*onChangeFreed)(void* user, CuMixerChangeId change);
    void (*onFormatName)(void* user, CuMixerChangeId change, int inCommit);
} CuMixerHistoryCallbacks;

typedef struct CuMixerHistoryApi {
    uint32_t abiVersion;   /* CU_MIXER_HISTORY_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuMixerHistoryApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* Subscribe/unsubscribe to UI-thread MixConsole History callbacks. Returns token > 0, or 0 on failure. */
    int      (*subscribe)(const CuHost* self, const CuMixerHistoryCallbacks* cbs, void* user);
    void     (*unsubscribe)(const CuHost* self, int token);

    /* Reads Cubase's transport clock in seconds. 1 on success, 0 if unavailable. */
    int      (*hostClockSec)(double* outSec);
    /* Reads current tracker ProjectData state (valid in both Pre and Post; 0 if unavailable). */
    int      (*trackerState)(CuMixerTrackerState* out);
    /* Lazily reads the gated Binding::Value's normalized float inside onGate. 1 on success. */
    int      (*readGateValueNormalized)(CuMixerGateCtx* ctx, float* outNorm);
    /* Reads plain fields of a live GDeviceChange by handle. 0 if unknown/freed. */
    int      (*changeInfo)(CuMixerChangeId change, CuMixerChangeInfo* out);
    /* Resets the active project's merge window timestamp (pd+lastCommitSec = -1e12). 1 on success. */
    int      (*resetMergeWindow)(void);

    /* Valid only inside onCommitIdlePre(ctx): count-or-fill key listing & pruning helpers. */
    size_t   (*listPendingKeys)(CuMixerCommitCtx* ctx, CuMixerValueKey* out, size_t cap);
    size_t   (*listStagedKeys)(CuMixerCommitCtx* ctx, CuMixerValueKey* out, size_t cap);
    int      (*probeKey)(const CuMixerValueKey* key, CuMixerKeyStatus* out);
    int      (*erasePendingKey)(CuMixerCommitCtx* ctx, const CuMixerValueKey* key);
    int      (*eraseStagedKey)(CuMixerCommitCtx* ctx, const CuMixerValueKey* key);
    int      (*flushStaged)(CuMixerCommitCtx* ctx, const CuMixerValueKey* firstLiveKey);

    /* Adds an entry to Cubase's MixConsole History that carries no value change: it names parameter `paramTag` of
     * plug-in `devId` and stores `paramValue` as both its Undo and its Redo value, so Undoing or Redoing it changes
     * nothing; it exists so that onUndoRedo reports it and the mod can act on it. Its title is "<device> / <suffixUtf8>":
     * the device part is Cubase's own title for the entry with the parameter part cut off (`anchorTitleUtf8` = the
     * parameter's title, to find where that part starts; NULL or "" cuts at the first " / "). Returns the entry's
     * change id (the id the callbacks report; the History owns the entry, there is nothing to release) or 0, with
     * *diagOut saying why (a CuCarrierDiag; CU_CAR_OK when it was not tried: not on the UI thread, Cubays shutting
     * down, devId 0 or suffixUtf8 NULL; diagOut may be NULL). The final title is also copied to titleOutUtf8 as
     * UTF-8, cut at a code point boundary to titleOutCap bytes with the NUL (NULL / 0 = not wanted). */
    CuMixerChangeId (*pushValueCarrier)(CuDeviceId devId, uint32_t paramTag, float paramValue,
                                        const char* anchorTitleUtf8, const char* suffixUtf8,
                                        char* titleOutUtf8, size_t titleOutCap, int* diagOut);
    /* Renames a live entry (a change id from a callback or pushValueCarrier) to "<device> / <suffixUtf8>", where
     * <device> is the part of its current title before the first " / ". 1 on success, 0 if the id is unknown or freed. */
    int      (*retitleChange)(CuMixerChangeId change, const char* suffixUtf8);

    /* Call it right after a write of yours to mixer or plug-in values: the row of that write stays by itself, and a move of
     * the user on the same value starts a row of its own, also within the 10 seconds in which Cubase would join them (then
     * your row would carry his value, and when he moves back to where the value was before you, it would vanish).
     * resetMergeWindow alone cannot do it: Cubase makes the row some 0.3 seconds after your write and starts the 10 seconds
     * then. Before the write, resetMergeWindow keeps your value out of the user's last row. What he moves within those 0.3
     * seconds still comes in your row. And while he holds any control of the mixer or a plug-in, Cubase makes no row at all:
     * your value waits, and when he lets go it comes in one row with his; keepApart does not part those two. Among the
     * pending keys (listPendingKeys, in onCommitIdlePre) are the ones he holds; your own value is there too until Cubase
     * commits it. 1 on success, 0 if unavailable (also before Cubase's first idle with this service). */
    int      (*keepApart)(void);
} CuMixerHistoryApi;

static inline const CuMixerHistoryApi* cuGetMixerHistoryApi(const CuHost* host)
{
    const CuMixerHistoryApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuMixerHistoryApi*)host->service(host, CU_SVC_MIXER_HISTORY_NAME, CU_MIXER_HISTORY_API_VERSION);
    if (!api || api->abiVersion != CU_MIXER_HISTORY_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, abiVersion) == 0, "CuMixerHistoryApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, structSize) == 4, "CuMixerHistoryApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, flags) == 8, "CuMixerHistoryApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, reserved) == 12, "CuMixerHistoryApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, subscribe) == CU_SERVICE_HEADER_SIZE, "CuMixerHistoryApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, unsubscribe) == 24, "CuMixerHistoryApi: unsubscribe moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, hostClockSec) == 32, "CuMixerHistoryApi: hostClockSec moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, trackerState) == 40, "CuMixerHistoryApi: trackerState moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, readGateValueNormalized) == 48, "CuMixerHistoryApi: readGateValueNormalized moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, changeInfo) == 56, "CuMixerHistoryApi: changeInfo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, resetMergeWindow) == 64, "CuMixerHistoryApi: resetMergeWindow moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, listPendingKeys) == 72, "CuMixerHistoryApi: listPendingKeys moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, listStagedKeys) == 80, "CuMixerHistoryApi: listStagedKeys moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, probeKey) == 88, "CuMixerHistoryApi: probeKey moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, erasePendingKey) == 96, "CuMixerHistoryApi: erasePendingKey moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, eraseStagedKey) == 104, "CuMixerHistoryApi: eraseStagedKey moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, flushStaged) == 112, "CuMixerHistoryApi: flushStaged moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, pushValueCarrier) == 120, "CuMixerHistoryApi: pushValueCarrier moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, retitleChange) == 128, "CuMixerHistoryApi: retitleChange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryApi, keepApart) == 136, "CuMixerHistoryApi: keepApart moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerHistoryApi) == 144, "CuMixerHistoryApi: size changed");

/* The data structs: a field never moves; a new field goes after the last one (the size grows, the line below changes). */
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerValueKey, deviceId) == 0, "CuMixerValueKey: deviceId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerValueKey, tag) == 8, "CuMixerValueKey: tag moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerValueKey, pad) == 12, "CuMixerValueKey: pad moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerValueKey) == 16, "CuMixerValueKey: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, structSize) == 0, "CuMixerChangeInfo: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, type) == 4, "CuMixerChangeInfo: type moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, deviceId) == 8, "CuMixerChangeInfo: deviceId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, tag) == 16, "CuMixerChangeInfo: tag moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, isPlugInParam) == 20, "CuMixerChangeInfo: isPlugInParam moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, hasChannel) == 24, "CuMixerChangeInfo: hasChannel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, undoStateIdx) == 28, "CuMixerChangeInfo: undoStateIdx moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, redoStateIdx) == 32, "CuMixerChangeInfo: redoStateIdx moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerChangeInfo, reserved) == 36, "CuMixerChangeInfo: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerChangeInfo) == 40, "CuMixerChangeInfo: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, structSize) == 0, "CuMixerTrackerState: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, hasPendingStructural) == 4, "CuMixerTrackerState: hasPendingStructural moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, pendingCount) == 8, "CuMixerTrackerState: pendingCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, stagedCount) == 16, "CuMixerTrackerState: stagedCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, lastChangeSec) == 24, "CuMixerTrackerState: lastChangeSec moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, lastCommitSec) == 32, "CuMixerTrackerState: lastCommitSec moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, quietPeriodSec) == 40, "CuMixerTrackerState: quietPeriodSec moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, hasHostClock) == 48, "CuMixerTrackerState: hasHostClock moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, hostClockSec) == 56, "CuMixerTrackerState: hostClockSec moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerTrackerState, projectToken) == 64, "CuMixerTrackerState: projectToken moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerTrackerState) == 72, "CuMixerTrackerState: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, structSize) == 0, "CuMixerGateArgs: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, deviceId) == 8, "CuMixerGateArgs: deviceId moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, hasValue) == 16, "CuMixerGateArgs: hasValue moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, isAutomatable) == 20, "CuMixerGateArgs: isAutomatable moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, tag) == 24, "CuMixerGateArgs: tag moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, isPlugInParam) == 28, "CuMixerGateArgs: isPlugInParam moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, deviceKind) == 32, "CuMixerGateArgs: deviceKind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, rackOutputActive) == 36, "CuMixerGateArgs: rackOutputActive moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, inSynthSetFx) == 40, "CuMixerGateArgs: inSynthSetFx moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerGateArgs, origResult) == 44, "CuMixerGateArgs: origResult moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerGateArgs) == 48, "CuMixerGateArgs: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerKeyStatus, structSize) == 0, "CuMixerKeyStatus: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerKeyStatus, alive) == 4, "CuMixerKeyStatus: alive moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerKeyStatus, isEditing) == 8, "CuMixerKeyStatus: isEditing moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerKeyStatus) == 12, "CuMixerKeyStatus: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, structSize) == 0, "CuMixerHistoryCallbacks: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, flags) == 4, "CuMixerHistoryCallbacks: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, onGate) == 8, "CuMixerHistoryCallbacks: onGate moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, onChangeBound) == 16, "CuMixerHistoryCallbacks: onChangeBound moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, onCommitIdlePre) == 24, "CuMixerHistoryCallbacks: onCommitIdlePre moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, onCommitIdlePost) == 32, "CuMixerHistoryCallbacks: onCommitIdlePost moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, onUndoRedo) == 40, "CuMixerHistoryCallbacks: onUndoRedo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, onChangeFreed) == 48, "CuMixerHistoryCallbacks: onChangeFreed moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMixerHistoryCallbacks, onFormatName) == 56, "CuMixerHistoryCallbacks: onFormatName moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMixerHistoryCallbacks) == 64, "CuMixerHistoryCallbacks: size changed");

#ifdef __cplusplus
}
#endif
