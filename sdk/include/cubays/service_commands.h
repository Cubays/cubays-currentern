/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.commands" v1 (Cubays 1.3.0): Cubase's own commands, the ones of Edit > Key Commands,
 * and the macros made there: list them, ask whether Cubase would take one now, run one as its key does.
 *
 *   const CuCommandsApi* c = cuGetCommandsApi(host);          // UI thread, e.g. CubaysModMain; NULL on an older core
 *   uint64_t run = 0;
 *   if (c && c->run(host, "Edit", "Duplicate", 0, &run) == CU_CMD_OK) ...   // then ask runState until it is over
 *
 * A command goes by its category and name in English, as Key Commands.xml has them; those texts are the same in every language
 * of Cubase. A command works on what is selected and on the window in front, like its key. All functions are UI-thread-only.
 * sdk/docs/MODS.md, "cubays.exp.commands".
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_COMMANDS_NAME "cubays.exp.commands"
#define CU_COMMANDS_API_VERSION 1u
#define CU_COMMANDS_MOST_FIRST_ROW_MS 600000

typedef enum CuCmdStatus {
    CU_CMD_OK          =  0,
    CU_CMD_BAD_ARG     = -1,         /* also: not the UI thread, or `self` is gone */
    CU_CMD_GONE        = -2,         /* there is no such command, or no such run of this mod */
    CU_CMD_BUSY        = -3,         /* another run is not over, a dialog, a menu or a text field is open, the mouse holds something, Cubase records or undoes: later */
    CU_CMD_NO_PROJECT  = -4,
    CU_CMD_FAULT       = -5,
    CU_CMD_UNAVAILABLE = -6          /* Cubays is shutting down */
} CuCmdStatus;

/* The texts are UTF-8 and end with the call they are given in. */
typedef struct CuCmdInfo {
    uint32_t    structSize;
    int32_t     macro;               /* 1: a macro, made by the user on the Key Commands page */
    const char* category;            /* with `name`: what the other functions take */
    const char* name;
    const char* categoryShown;       /* in the language of Cubase */
    const char* nameShown;
    const char* keys;                /* "Ctrl+Q", several with ", " between them; "": none */
} CuCmdInfo;

/* 0: go on; anything else ends the list. */
typedef int (*CuCmdFn)(void* ctx, const CuCmdInfo* info);

typedef enum CuCmdRunState {
    CU_CMD_RUN_WAITING = 0,          /* not begun; it begins at Cubase's next turn */
    CU_CMD_RUN_INSIDE  = 1,          /* Cubase has it; so it stays as long as a dialog it opened is open */
    CU_CMD_RUN_OVER    = 2
} CuCmdRunState;

typedef enum CuCmdAnswer {
    CU_CMD_ANSWER_NONE    = 0,       /* it is not over */
    CU_CMD_ANSWER_TAKEN   = 1,
    CU_CMD_ANSWER_NOBODY  = 2,       /* nothing in Cubase takes it as things are: another window in front, nothing selected */
    CU_CMD_ANSWER_REFUSED = 3,       /* Cubase does not run it now; nothing was done */
    CU_CMD_ANSWER_BUSY    = 4        /* as CU_CMD_BUSY, found when it was to begin; nothing was done */
} CuCmdAnswer;

typedef struct CuCmdRun {
    uint32_t structSize;
    int32_t  state;                  /* CuCmdRunState */
    int32_t  answer;                 /* CuCmdAnswer */
    int32_t  rows;                   /* how many rows it made in the Edit History, once it is over: runRows */
    char     windowUtf8[128];        /* the title of a window that has opened since it began, for example a dialog it waits for; "": none */
} CuCmdRun;

typedef struct CuCommandsApi {
    uint32_t abiVersion;             /* CU_COMMANDS_API_VERSION */
    uint32_t structSize;             /* guard later functions with CU_SVC_HAS_FN(CuCommandsApi, api, fn) */
    uint32_t flags;                  /* 0 */
    uint32_t reserved;               /* 0 */

    /* Every command, in Cubase's order. Answers how many `fn` was given, or a CuCmdStatus below 0. */
    int (*list)(CuCmdFn fn, void* ctx);
    /* The commands of a macro in their order, those of the macros in it as such; no `keys`. As list. */
    int (*macroSteps)(const char* category, const char* name, CuCmdFn fn, void* ctx);
    /* Whether Cubase would take it now: 1 or 0, or a CuCmdStatus below 0. For a macro Cubase asks its first command. */
    int (*canRun)(const char* category, const char* name);
    /* Runs it, not in this call but at Cubase's next turn, so that no code of the mod waits under a dialog it opens. One run at a
     * time, whichever mod asks. The core refuses nothing: some commands close projects, record, or end Cubase.
     * firstRowMs: 0, or how long at most its first row may take to come after Cubase has given the command back, 600000 at most. The
     * offline processes ("Process") compute first and make their row afterwards, minutes later with much audio. CuCmdStatus. */
    int (*run)(const CuHost* self, const char* category, const char* name, int firstRowMs, uint64_t* runOut);
    /* What became of it. The last run of a mod is remembered. It is over once Cubase has given the command back, has no dialog
     * open and has made no new row in the Edit History for a moment, and firstRowMs have passed or a row has come. */
    int (*runState)(const CuHost* self, uint64_t run, CuCmdRun* out);
    /* The rows it made in the Edit History, the newest first, by the numbers of "cubays.exp.arrange": rowState, rowUndo and
     * rowsUndo take them like those of commit. Writes up to `cap` and answers how many there are, or a CuCmdStatus below 0. */
    int (*runRows)(const CuHost* self, uint64_t run, uint64_t* out, int cap);
    /* The title of the window that is in front among Cubase's own, whatever other program is in front of Cubase: a command goes to
     * it, and Cubase does not take one that is for another window. "": no window, or one without a title. CuCmdStatus. */
    int (*frontWindow)(char* titleUtf8, int cap);
} CuCommandsApi;

/* The service table, or NULL: the core is older, or it does not know the commands of this Cubase build. */
static inline const CuCommandsApi* cuGetCommandsApi(const CuHost* host)
{
    const CuCommandsApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuCommandsApi*)host->service(host, CU_SVC_COMMANDS_NAME, CU_COMMANDS_API_VERSION);
    if (!api || api->abiVersion != CU_COMMANDS_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuCommandsApi, list) == CU_SERVICE_HEADER_SIZE, "CuCommandsApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuCommandsApi, run) == 40, "CuCommandsApi: run moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuCommandsApi) == 72, "CuCommandsApi: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuCmdInfo) == 48, "CuCmdInfo: v1 size changed");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuCmdRun) == 144, "CuCmdRun: v1 size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
