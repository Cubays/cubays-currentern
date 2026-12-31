/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.view" v1 (Cubays 1.3.0): selects tracks, MIDI parts and notes of the active project,
 * brings a track, a range of time or the editor of a part in sight, and tells what the owner points at.
 *
 *   const CuViewApi* v = cuGetViewApi(host);   // UI thread, e.g. CubaysModMain
 *   if (CU_SVC_HAS_FN(CuViewApi, v, selectTracks)) { ... }
 *
 * Nothing here changes the project or is in one of Cubase's histories. What the owner had selected is his: keep it with
 * keepSelection before, and put it back when your work with it is done.
 *
 * Selecting never arms a track, also with "Enable Record on Selected Audio Track" or "... MIDI Track" on (Cubase would, and
 * would disarm the ones that lose the selection): the record enable of every track stays as it is, except with
 * selectTracksAsClicked while Cubase does not record. No window comes to the front, and the keyboard stays where it is.
 *
 * Tracks are those of the host's trackList, ids of parts and notes those of cubays.exp.arrange. All functions are
 * UI-thread-only and return a CuViewStatus, the ones that list something a count. sdk/docs/MODS.md, "cubays.exp.view".
 *
 * A function can be NULL while the others are there: ask CU_SVC_HAS_FN for each of them.
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_arrange.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_VIEW_NAME "cubays.exp.view"
#define CU_VIEW_API_VERSION 1u

/* A later 1.x core may add codes: above 0 it is done, below 0 it is not. */
typedef enum CuViewStatus {
    CU_VIEW_NONE            =   2,   /* selectedRange, editorRange: there is none */
    CU_VIEW_NOT_SEEN        =   1,   /* done, but the owner cannot see it: the project window is minimised, or a track is hidden or
                                        in a closed folder */
    CU_VIEW_OK              =   0,
    CU_VIEW_NO_PROJECT      =  -1,
    CU_VIEW_PROJECT_CHANGED =  -2,   /* what was kept belongs to a project that is not active any more */
    CU_VIEW_GONE            =  -3,   /* a track, part or note is not in the active project; nothing was done */
    CU_VIEW_BUSY            =  -4,   /* a dialog or a menu is open, the mouse holds something, an undo runs: ask again later */
    CU_VIEW_TYPING          =  -5,   /* the owner types, and it would take the keyboard from him: a text field of Cubase in the project window is
                                        open (not selectTracks(AsClicked), showRange, scrollTo), or for showEditor what he types in, as a terminal, is
                                        in the Lower Zone. Nothing was done; ask again when he is done */
    CU_VIEW_KEEPS           =  -6,   /* showEditor: the part is selected, but the editor in the Lower Zone keeps what it shows: "Editor
                                        Content Follows Event Selection" is off */
    CU_VIEW_OUT_OF_RANGE    =  -7,
    CU_VIEW_BAD_ARG         =  -8,   /* also: not the UI thread */
    CU_VIEW_UNKNOWN         =  -9    /* Cubase did not do it, or did not say */
} CuViewStatus;

/* A stretch of time in quarter notes from the start of the project. */
typedef struct CuViewRange {
    uint32_t structSize;
    uint32_t reserved;               /* 0 */
    double   startPpq;
    double   endPpq;
} CuViewRange;

typedef struct CuViewApi {
    uint32_t abiVersion;             /* CU_VIEW_API_VERSION */
    uint32_t structSize;             /* guard each function with CU_SVC_HAS_FN(CuViewApi, api, fn) */
    uint32_t flags;                  /* 0 */
    uint32_t reserved;               /* 0 */

    /* --- what is selected. Each returns how many there are and writes at most `cap` (out NULL: only count). --- */
    int (*selectedTracks)(CuTrack* out, int cap);
    int (*selectedParts)(CuArrPartId* out, int cap);                        /* MIDI parts, in the order of their tracks */
    int (*selectedNotes)(CuArrPartId part, CuArrNoteId* out, int cap);

    /* Keeps the whole selection: tracks, everything on them that is selected (also audio events), and notes. `kept` gets a
     * number for putSelectionBack, > 0. The core keeps the last 8 of a mod, for as long as the project stays active. */
    int (*keepSelection)(const CuHost* self, uint64_t* kept);
    /* Selects what was selected then, and nothing else. What is not in the project any more is left out. Does not scroll. The number
     * stays good. */
    int (*putSelectionBack)(const CuHost* self, uint64_t kept);

    /* --- select. Each replaces what was selected; count 0: nothing is. Inspector, MixConsole and Lower Zone follow.
     * With "Track Selection Follows Event Selection" on, selecting parts selects their tracks, as when the owner does it.
     * Cubase's views follow before the call returns: do not call these inside a notification of Cubase. --- */
    int (*selectTracks)(const CuHost* self, const CuTrack* tracks, int count);
    /* Also scrolls to the first of them, and opens a closed folder it is in. Audio events are not selected any more either. */
    int (*selectParts)(const CuHost* self, const CuArrPartId* parts, int count);
    /* The notes of one part; an editor that shows it follows. In other parts no note stays selected. */
    int (*selectNotes)(const CuHost* self, CuArrPartId part, const CuArrNoteId* notes, int count);

    /* --- show --- */
    int (*visibleRange)(CuViewRange* out);                                  /* what the project window shows */
    /* Scrolls to the track when it is not wholly in sight. */
    int (*showTrack)(const CuHost* self, CuTrack track);
    /* Zooms the project window to this stretch with a little room on both sides. Cubase's "Undo Zoom" takes it back. While it plays,
     * Autoscroll moves on from there. */
    int (*showRange)(const CuHost* self, double startPpq, double endPpq);
    /* Selects the part and opens the Lower Zone with the editor Cubase has for it, never a window of its own. */
    int (*showEditor)(const CuHost* self, CuArrPartId part);
    /* As selectTracks, and the record enable follows as it does when the owner clicks the track: with "Enable Record on Selected
     * Audio Track" or "... MIDI Track" on, Cubase arms what gets the selection and disarms what loses it. While Cubase records it
     * arms nothing, as selectTracks: the track being recorded stays armed. */
    int (*selectTracksAsClicked)(const CuHost* self, const CuTrack* tracks, int count);
    /* Scrolls along the time so that startPpq is at the left edge of the project window. The zoom stays exactly as it is, and there
     * is no step for "Undo Zoom". While it plays, Autoscroll moves on from there. Near the end of the project Cubase stops at the
     * end of the scroll bar: startPpq is then not at the left edge, and the answer is CU_VIEW_OK all the same. */
    int (*scrollTo)(const CuHost* self, double startPpq);

    /* --- what the owner points at besides; selected audio events: selectedList of "cubays.exp.audio" ---
     * A range is told for as long as it is on his screen, which is what Cubase's own Cut and Copy would take: with a tool that
     * selects objects it is gone, and the Range Selection tool brings it back. An undo leaves it where it is, but for the undo of a move of it.
     * It goes along to the tracks he selects, also when he comes back from another project; with none selected it is on no track
     * and not told. */

    /* The range of the Range Selection tool in the project window. `tracks` gets at most `cap` of the tracks it covers, from the top
     * (NULL: none), `count` how many there are. Only a lane or the automation of a track in it: that track. A folder or an
     * instrument stack in it: also every track inside, as Cubase's own Delete Range takes them. */
    int (*selectedRange)(CuViewRange* out, CuTrack* tracks, int cap, int* count);
    /* The same in the Key Editor, in the Lower Zone or in a window. `parts` gets at most `cap` of the parts that an edit in it
     * changes, the active one first (which others: "Part Editing Mode" in its toolbar), and `count` how many there are, both
     * also when there is no range; 0: no Key Editor is open. Of several editors one is told, before all one with a range. The
     * Drum, Score, List and In-Place Editor are not looked at. */
    int (*editorRange)(CuViewRange* out, CuArrPartId* parts, int cap, int* count);
    /* For a mod that is in a Key Editor already, with a hook or a popup: the parts that an edit in this one changes, the active one
     * first. `view`: its event display. Writes up to `cap` ids and returns how many there are; 0: it is no open Key Editor of the
     * active project. Or a CuViewStatus below 0. */
    int (*editorParts)(CuView view, CuArrPartId* parts, int cap);
} CuViewApi;

/* The service table, or NULL: the core is older, or nothing of it works on this Cubase build. */
static inline const CuViewApi* cuGetViewApi(const CuHost* host)
{
    const CuViewApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuViewApi*)host->service(host, CU_SVC_VIEW_NAME, CU_VIEW_API_VERSION);
    if (!api || api->abiVersion != CU_VIEW_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewRange, structSize) == 0, "CuViewRange: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewRange, reserved) == 4, "CuViewRange: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewRange, startPpq) == 8, "CuViewRange: startPpq moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewRange, endPpq) == 16, "CuViewRange: endPpq moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuViewRange) == 24, "CuViewRange: size changed");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, abiVersion) == 0, "CuViewApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, structSize) == 4, "CuViewApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, flags) == 8, "CuViewApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, reserved) == 12, "CuViewApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectedTracks) == CU_SERVICE_HEADER_SIZE, "CuViewApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectedParts) == 24, "CuViewApi: selectedParts moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectedNotes) == 32, "CuViewApi: selectedNotes moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, keepSelection) == 40, "CuViewApi: keepSelection moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, putSelectionBack) == 48, "CuViewApi: putSelectionBack moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectTracks) == 56, "CuViewApi: selectTracks moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectParts) == 64, "CuViewApi: selectParts moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectNotes) == 72, "CuViewApi: selectNotes moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, visibleRange) == 80, "CuViewApi: visibleRange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, showTrack) == 88, "CuViewApi: showTrack moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, showRange) == 96, "CuViewApi: showRange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, showEditor) == 104, "CuViewApi: showEditor moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectTracksAsClicked) == 112, "CuViewApi: selectTracksAsClicked moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, scrollTo) == 120, "CuViewApi: scrollTo moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, selectedRange) == 128, "CuViewApi: selectedRange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, editorRange) == 136, "CuViewApi: editorRange moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuViewApi, editorParts) == 144, "CuViewApi: editorParts moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuViewApi) == 152, "CuViewApi: v1 size changed");

#ifdef __cplusplus
} /* extern "C" */
#endif
