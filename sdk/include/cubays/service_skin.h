/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Core service "cubays.exp.skin" v1 (experimental, Cubays 1.2.0): enable/disable bound controller values,
 * inspect the Win32 HWND of an attached skin view's window, and close popup/panel windows safely.
 * UI thread only; requires a verified symbol map.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_SKIN_NAME    "cubays.exp.skin"
#define CU_SKIN_API_VERSION 1

typedef enum CuSkinResult {
    CU_SKIN_OK      =  0,
    CU_SKIN_BAD_ARG = -1,
    CU_SKIN_THREAD  = -2,
    CU_SKIN_STALE   = -3,   /* CuController not live or tag unknown */
    CU_SKIN_FAILED  = -4,
} CuSkinResult;

typedef struct CuSkinApi {
    uint32_t abiVersion;   /* CU_SKIN_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuSkinApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* Validates CuController against live core controllers; accepts Value/IntValue/IntDefValue/StringValue.
       Returns CU_SKIN_OK (0) or negative CuSkinResult. */
    int   (*valueSetActive)(CuController c, int tag, int active);
    /* Returns 1 active, 0 inactive, or negative CuSkinResult on error. */
    int   (*valueIsActive)(CuController c, int tag);
    /* CuView (UView*) must be live/attached (before destroyed). Returns the Win32 HWND of its exact UPanel /
       UPopupWindow window as void*, or NULL if the view's window is neither, or is unrealized / invalid, or off UI
       thread. */
    void* (*viewWindowHwnd)(CuView view);
    /* Closes only exact UPanel / UPopupWindow (never Cubase's main project window).
       Returns 1 closed, 0 no closable popup/panel window, or negative CuSkinResult on error. */
    int   (*viewCloseWindow)(CuView view);
} CuSkinApi;

static inline const CuSkinApi* cuGetSkinApi(const CuHost* host)
{
    const CuSkinApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuSkinApi*)host->service(host, CU_SVC_SKIN_NAME, CU_SKIN_API_VERSION);
    if (!api || api->abiVersion != CU_SKIN_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, abiVersion) == 0, "CuSkinApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, structSize) == 4, "CuSkinApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, flags) == 8, "CuSkinApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, reserved) == 12, "CuSkinApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, valueSetActive) == CU_SERVICE_HEADER_SIZE, "CuSkinApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, valueIsActive) == 24, "CuSkinApi: valueIsActive moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, viewWindowHwnd) == 32, "CuSkinApi: viewWindowHwnd moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSkinApi, viewCloseWindow) == 40, "CuSkinApi: viewCloseWindow moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSkinApi) == 48, "CuSkinApi: size changed");

#ifdef __cplusplus
}
#endif
