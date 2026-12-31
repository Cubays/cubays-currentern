/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Core service "cubays.internals" (Cubays 1.0.0): checks for mods that touch Cubase internals (layer 3) - is the
 * symbol map trusted for this Cubase build, is an address Cubase code, how many slots a Cubase vtable has, and a
 * memory copy that survives a bad pointer; and the hooks of a start made active on demand. Every function is answered by
 * the core, so a mod needs no image walking or SEH of its own. Pure header-only helpers (vcall, isTypeOf, FString reads)
 * live in cubays/internals.hpp.
 *
 *   const CuInternalsApi* in = cuGetInternalsApi(host);          // in CubaysModMain; NULL on a core before 1.0.0
 *   if (CU_SVC_HAS_FN(CuInternalsApi, in, symbolsTrusted) && !in->symbolsTrusted())
 *       host->log(host, CU_LOG_WARN, "offsets not trusted: %s", in->trustNote());
 *
 * The table lives until Cubase exits: keep the pointer. Every function here may be called from any thread.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_INTERNALS_NAME "cubays.internals"
#define CU_INTERNALS_API_VERSION 1

typedef struct CuInternalsApi {
    uint32_t abiVersion;   /* CU_INTERNALS_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuInternalsApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* 1 when the symbol map is verified for the running Cubase build (its build matches and no signature moved), so
       struct offsets and vtable slot numbers read from it may be used; 0 otherwise. Any thread. */
    int (*symbolsTrusted)(void);
    /* Why the map is not trusted ("" when it is). UTF-8, valid until Cubase exits. Any thread. */
    const char* (*trustNote)(void);
    /* 1 when `addr` lies inside an executable section of the Cubase image (not a plug-in, Windows or a mod). Any
       thread. */
    int (*isCodeAddr)(const void* addr);
    /* Number of consecutive entries at the start of `vtable` that point into Cubase code, at most `maxSlots` (0 = 1024).
       0 when `vtable` is not in the Cubase image's read-only data (where its vtables are) or cannot be read. Slot n
       exists when the result is > n. Any thread. */
    size_t (*vtableSlotCount)(const void* vtable, size_t maxSlots);
    /* Reads `object`'s vtable and its entry `slot`: 1 and *fnOut = that function when the vtable is a Cubase one (see
       vtableSlotCount) and every entry up to `slot` points into Cubase code; else 0 and *fnOut = NULL. Any thread. */
    int (*vtableSlot)(const void* object, uint32_t slot, void** fnOut);
    /* Copies `size` bytes from `src` to `dst`: 1 when all were copied, 0 when reading `src` or writing `dst` faulted
       (`dst` may then be partly written). For Cubase-owned structs that may be gone. Any thread. */
    int (*safeCopy)(const void* src, void* dst, size_t size);
    /* Cubays 1.3.0. The hooks CubaysModMain installs on its own thread are created disabled and become active together, in
       one freeze of Cubase's threads: when it returns 0, or before the core takes a callback from the mod (subscribe,
       settingSubscribe, commandSetHandler, postToUi), patches code or creates a hook for anybody else. This makes the ones installed so
       far active now, for a start that goes on to change something in Cubase its hooks must handle. 0 = all the mod's
       hooks are active (also when none is waiting, and outside a start); -1 = they could not be enabled: none of those
       waiting is active, their `original` works until CubaysModMain returns, and the start counts as failed. Without this
       function every hook is active as soon as `hook` returns. Any thread. */
    int (*enableHooks)(const struct CuHost* self);
} CuInternalsApi;

/* The running core's "cubays.internals" v1, or NULL (a core before 1.0.0, off the UI thread, Cubays shutting down).
   Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuInternalsApi* cuGetInternalsApi(const CuHost* host)
{
    const CuInternalsApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuInternalsApi*)host->service(host, CU_SVC_INTERNALS_NAME, CU_INTERNALS_API_VERSION);
    if (!api || api->abiVersion != CU_INTERNALS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, abiVersion) == 0, "CuInternalsApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, structSize) == 4, "CuInternalsApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, flags) == 8, "CuInternalsApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, reserved) == 12, "CuInternalsApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, symbolsTrusted) == CU_SERVICE_HEADER_SIZE, "CuInternalsApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, trustNote) == 24, "CuInternalsApi: trustNote moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, isCodeAddr) == 32, "CuInternalsApi: isCodeAddr moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, vtableSlotCount) == 40, "CuInternalsApi: vtableSlotCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, vtableSlot) == 48, "CuInternalsApi: vtableSlot moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, safeCopy) == 56, "CuInternalsApi: safeCopy moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuInternalsApi, enableHooks) == 64, "CuInternalsApi: enableHooks moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuInternalsApi) == 72, "CuInternalsApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
