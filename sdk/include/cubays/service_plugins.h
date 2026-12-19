/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.plugins" v1 (Cubays 1.2.0): plug-in discovery,
 * state snapshot/restore, editor-open status, and load/restart events for track instruments,
 * F11 rack instruments, and insert effects keyed by Cubase's runtime device id (CuDeviceId).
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
 * (there is none yet). CuPluginListEntry is a plain value of fixed layout and has no structSize.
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
    CU_PDEV_INSERT           = 3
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
CU_SERVICE_LAYOUT_CHECK(sizeof(CuPluginsApi) == 112, "CuPluginsApi: size changed");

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

#ifdef __cplusplus
}
#endif
