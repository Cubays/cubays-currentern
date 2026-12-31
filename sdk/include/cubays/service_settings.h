/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Core service "cubays.exp.settings" v1 (experimental, Cubays 1.3.0): what a mod's entries on the Settings > Mods page
 * need beyond the settings functions of CuHost.
 *
 * A choice whose options are only known while the mod runs (files, devices). mod.json declares it with "liveOptions":
 *
 *   { "key": "sample", "type": "choice", "liveOptions": true, "label": { "en": "Sample" }, "empty": { "en": "None yet." } }
 *
 *   const CuSettingsApi* st = cuGetSettingsApi(host);        // UI thread, e.g. CubaysModMain; NULL on an older core
 *   CuSettingOption o[] = { { "kick.wav", "Kick" }, { "snare.wav", "Snare" } };
 *   if (st) st->setOptions(host, "sample", o, 2);            // again whenever the list changes
 *
 * The choice itself works as every other: settingGet, settingSet, settingSubscribe. sdk/docs/MODS.md, "Settings page".
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_SETTINGS_NAME    "cubays.exp.settings"
#define CU_SETTINGS_API_VERSION 1

typedef enum CuSettingsResult {
    CU_SETTINGS_OK          =  0,
    CU_SETTINGS_BAD_ARG     = -1,   /* also: no value or label, a value twice, too many */
    CU_SETTINGS_THREAD      = -2,   /* not on the UI thread */
    CU_SETTINGS_STALE       = -3,   /* `self` is gone */
    CU_SETTINGS_UNKNOWN_KEY = -4,   /* the mod's mod.json has no choice with "liveOptions" under this key */
} CuSettingsResult;

#define CU_SETTINGS_MAX_OPTIONS 256
#define CU_SETTINGS_MAX_TEXT    512  /* bytes of a value; a longer label is cut to 256 */

typedef struct CuSettingOption {
    const char* value;      /* UTF-8, what settingGet returns once it is chosen; compared exactly */
    const char* label;      /* UTF-8, what the page shows, as it is in every language */
} CuSettingOption;

typedef struct CuSettingsApi {
    uint32_t abiVersion;   /* CU_SETTINGS_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuSettingsApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* Replaces the options of a choice; everything is copied, an open page shows them at once. count 0 = none (options
       may be NULL): the page shows the declaration's "empty" text. The stored value stays as it is, also when it is no
       longer among them: the page then shows the first one, choosing another is up to the mod (settingSet). */
    int (*setOptions)(const CuHost* self, const char* key, const CuSettingOption* options, int32_t count);
} CuSettingsApi;

static inline const CuSettingsApi* cuGetSettingsApi(const CuHost* host)
{
    const CuSettingsApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuSettingsApi*)host->service(host, CU_SVC_SETTINGS_NAME, CU_SETTINGS_API_VERSION);
    if (!api || api->abiVersion != CU_SETTINGS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSettingOption, value) == 0, "CuSettingOption: value moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSettingOption, label) == 8, "CuSettingOption: label moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSettingOption) == 16, "CuSettingOption: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuSettingsApi, abiVersion) == 0, "CuSettingsApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSettingsApi, structSize) == 4, "CuSettingsApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSettingsApi, flags) == 8, "CuSettingsApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSettingsApi, reserved) == 12, "CuSettingsApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuSettingsApi, setOptions) == CU_SERVICE_HEADER_SIZE, "CuSettingsApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuSettingsApi) == 24, "CuSettingsApi: size changed");

#ifdef __cplusplus
}
#endif
