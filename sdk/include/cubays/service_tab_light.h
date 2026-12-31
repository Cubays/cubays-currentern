/* SPDX-License-Identifier: MIT
 * Cubays 1.3.0, experimental. A light in the Cubays strip, not Cubase's native tab bar.
 * The mod owns its tab. Set on the UI thread, only on transitions. Unload clears the light.
 */
#pragma once
#include <cubays/tab_light.h>

#define CU_SVC_TAB_LIGHT_NAME "cubays.exp.tab_light"
#define CU_TAB_LIGHT_API_VERSION 1
typedef struct CuTabLightApi {
    uint32_t abiVersion, structSize, flags, reserved;
    /* 0 = set, -1 = invalid, -2 = wrong thread, -3 = stale, -4 = not your tab. */
    int (*set)(const CuHost* self, const char* tabId, int32_t light);
} CuTabLightApi;

static inline const CuTabLightApi* cuGetTabLightApi(const CuHost* host)
{
    const CuTabLightApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuTabLightApi*)host->service(host, CU_SVC_TAB_LIGHT_NAME, CU_TAB_LIGHT_API_VERSION);
    if (!api || api->abiVersion != CU_TAB_LIGHT_API_VERSION || api->structSize < sizeof(CuTabLightApi)) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuTabLightApi, set) == CU_SERVICE_HEADER_SIZE, "CuTabLightApi header");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuTabLightApi) == 24, "CuTabLightApi size");
