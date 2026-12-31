/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.project" v1 (Cubays 1.3.0): which project is active, which file it
 * has, and whether a preview a mod made still belongs to that file. Read-only.
 *
 *   const CuProjectApi* p = cuGetProjectApi(host);   // UI thread, e.g. CubaysModMain
 *   if (CU_SVC_HAS_FN(CuProjectApi, p, activeFile)) { ... }
 *
 * Two layers. activation / key / name / activeFile say what Cubase has active now and prove nothing about the file.
 * snapshot / matches add a proof about the file itself, possible only while the core sees Cubase's own writes.
 * Files on local drives only for now. A match says which file is active, not that a mod may write it.
 *
 * Limit: Cubase does not tell the core whether a project was opened or is new. A new project whose planned file was
 * already in its folder when the core first saw it is taken for the project in that file: activeFile, snapshot and
 * matches can answer OK although the project was never written there.
 *
 * All functions are UI-thread-only and answer for the moment of the call. They return a CuProjectResult and
 * write their out arguments only where the function says so. sdk/docs/MODS.md, "cubays.exp.project".
 *
 * Struct sizes: CuProjectSnapshot starts with a uint32_t structSize. Set it to sizeof of the struct you were
 * built with. The core reads or writes only the part that lies inside both that size and its own struct, so
 * the struct can grow at its end in a later 1.x release without breaking a built mod. A size below the first
 * version's, and 0, is refused.
 */
#pragma once
#include <cubays/cubays.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_PROJECT_NAME "cubays.exp.project"
#define CU_PROJECT_API_VERSION 1u

/* A later 1.x core may add codes: treat one you do not know as "no answer". */
typedef enum CuProjectResult {
    CU_PROJECT_OK          =   0,
    CU_PROJECT_BAD_ARG     =  -1,
    CU_PROJECT_UNAVAILABLE =  -2,  /* cannot be told: the path cannot be read, the file may be another project's, or
                                      (snapshot / matches) no proof is possible */
    CU_PROJECT_NO_PROJECT  =  -3,
    CU_PROJECT_UNSAVED     =  -4,  /* the project was never saved: no file yet */
    CU_PROJECT_BUSY        =  -5,  /* Cubase is saving, or CU_EVENT_PROJECT_CHANGED for a switch is still to come: ask again later */
    CU_PROJECT_STALE       =  -6,  /* the snapshot no longer holds: make the preview again */
    CU_PROJECT_DIFFERENT   =  -7,  /* the snapshot holds, but the path names another file */
    CU_PROJECT_SHORT       =  -8,  /* the buffer is too small; nothing was written to it */
    CU_PROJECT_THREAD      =  -9,  /* not the UI thread */
    CU_PROJECT_FILE_GONE   = -10   /* the project was saved, but its file was renamed or deleted outside Cubase */
} CuProjectResult;

/* Filled by snapshot(). Keep it in memory only, for this mod and this session. */
typedef struct CuProjectSnapshot {
    uint32_t structSize;
    uint32_t reserved;      /* 0 */
    uint64_t activation;    /* as activation() */
    uint64_t revision;      /* the core's number for the file state it saw; meaningless to a mod */
} CuProjectSnapshot;

typedef struct CuProjectApi {
    uint32_t abiVersion;    /* CU_PROJECT_API_VERSION */
    uint32_t structSize;    /* guard each function with CU_SVC_HAS_FN(CuProjectApi, api, fn) */
    uint32_t flags;         /* 0 */
    uint32_t reserved;      /* 0 */

    /* The number of the current activation (> 0). It goes up every time a project becomes active: opened, switched
     * to, reopened by File > Revert. It is NOT a key of the project (that is key()): a project that becomes active again
     * has a new number, and numbers start again with Cubase. Compare two only for equal / not equal: "is this still the
     * activation I read from". *out is written on OK only. OK, NO_PROJECT, BUSY, UNAVAILABLE, BAD_ARG, THREAD. */
    int (*activation)(uint64_t* out);

    /* The full path of the active project's file as Cubase has it, UTF-8, on a local drive (exFAT and a file with
     * several links included). OK does not prove that the file is still there: it may have been renamed or deleted
     * outside Cubase; for a new project see the limit at the top. *required gets the bytes needed with the NUL on OK and
     * SHORT; (NULL, 0, &required) asks for the size. OK, SHORT, NO_PROJECT, UNSAVED, BUSY, UNAVAILABLE, BAD_ARG, THREAD.
     * UNAVAILABLE also: a network drive (a later version may answer there: do not take OK for "local"), a project opened
     * from an auto save (.bak), a file at the planned path that the core did not see this project write, a file that
     * another open project was saved over (until this one is saved again), and a file that was missing when its project
     * became active again. */
    int (*activeFile)(char* utf8, uint32_t cap, uint32_t* required);

    /* Remembers the active project's file for `self`. Set out->structSize first. UNAVAILABLE where no proof is
     * possible: where activeFile has no path, a file system that gives no file IDs, a path through a link or a
     * short name, a cloud file (OneDrive), a file with several hard links, or a core that does not see Cubase's saves. A
     * new project can get OK for a file that was there before it: see the limit at the top. `self`: your live CuHost. */
    int (*snapshot)(const CuHost* self, CuProjectSnapshot* out);

    /* OK when `snap` (from this mod's last snapshot) still holds and the absolute UTF-8 path `file` on a local
     * drive is the active project's file. STALE after a save of the project, a project switch, or a change of the
     * file that the core sees; an auto save (.bak), Back up Project (the project stays active), Save as Template and
     * a save of another open project leave it valid. DIFFERENT: another file. Otherwise the codes of snapshot(), with the same limit for a new
     * project whose planned file was already there. */
    int (*matches)(const CuHost* self, const CuProjectSnapshot* snap, const char* file);

    /* The number of the active project (> 0), also of one that was never saved: the same for as long as it stays open,
     * whatever is active in between and whatever file it is saved to (first save, Save As, Save New Version, Back up
     * Project), and never given to another project while Cubase runs. A project that is closed and opened again gets a new
     * number, and so does File > Revert, which opens the file again as a new project and closes the old one; when the file
     * cannot be opened, the old project stays with its number. Numbers start again with Cubase: do not store one. Compare
     * two only for equal / not equal. *out is written on OK only. OK, NO_PROJECT, BUSY (only for a switch still to be
     * announced, not while Cubase saves), UNAVAILABLE (Cubase would not tell the core when the project ends, the project is
     * closing and has left Cubase's list, project reads are off, or Cubays is stopping), BAD_ARG, THREAD. */
    int (*key)(uint64_t* out);

    /* The active project's name as its window title shows it, UTF-8: a saved project's file name without folder and
     * extension (one that is not of Cubase's own type, such as .bak, is kept), a never-saved one's title such as
     * "Untitled1" (in Cubase's language). For display only: two projects can have the same name, and it changes with a save
     * under another name. It says nothing about the file: a project whose file is gone or on a network drive has a name
     * too. A file that is still being opened is not the active project yet: read the name again at
     * CU_EVENT_PROJECT_CHANGED. Buffer and *required as in activeFile. OK, SHORT, NO_PROJECT, BUSY (also while Cubase saves
     * and in all of Back up Project after the copy is written, when Cubase can name the copy; a core that does not see
     * Cubase's saves answers OK there, for a moment with the copy's name), UNAVAILABLE (the name cannot be read, has no UTF-8
     * form or is longer than 1023 characters, project reads are off, or Cubays is stopping), BAD_ARG, THREAD. */
    int (*name)(char* utf8, uint32_t cap, uint32_t* required);
} CuProjectApi;

static inline const CuProjectApi* cuGetProjectApi(const CuHost* host)
{
    const CuProjectApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuProjectApi*)host->service(host, CU_SVC_PROJECT_NAME, CU_PROJECT_API_VERSION);
    if (!api || api->abiVersion != CU_PROJECT_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(sizeof(CuProjectSnapshot) == 24, "CuProjectSnapshot: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectSnapshot, structSize) == 0, "CuProjectSnapshot: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectSnapshot, reserved) == 4, "CuProjectSnapshot: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectSnapshot, activation) == 8, "CuProjectSnapshot: activation moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectSnapshot, revision) == 16, "CuProjectSnapshot: revision moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, abiVersion) == 0, "CuProjectApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, structSize) == 4, "CuProjectApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, flags) == 8, "CuProjectApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, reserved) == 12, "CuProjectApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, activation) == CU_SERVICE_HEADER_SIZE, "CuProjectApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, activeFile) == 24, "CuProjectApi: activeFile moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, snapshot) == 32, "CuProjectApi: snapshot moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, matches) == 40, "CuProjectApi: matches moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, key) == 48, "CuProjectApi: key moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuProjectApi, name) == 56, "CuProjectApi: name moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuProjectApi) == 64, "CuProjectApi: v1 size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
