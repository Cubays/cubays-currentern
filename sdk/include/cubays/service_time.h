/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.time" v1 (Cubays 1.3.0): works on a stretch of the song with everything that lies in
 * it: puts empty bars in, takes bars out, copies bars to another place, over all tracks or over some. Part of an edit of
 * "cubays.exp.arrange", so it can be one row of Cubase's Edit History together with what you write into the new bars.
 *
 *   const CuArrangeApi* ar = cuGetArrangeApi(host);
 *   const CuTimeApi*    ti = cuGetTimeApi(host);            // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *
 *   // the verse, bars 9 to 24, once more after bar 24; what was there moves back by 16 bars
 *   CuArrPosition from = { sizeof from }, to = { sizeof to };
 *   if (ar->posAtBar(9, 1.0, &from) || ar->posAtBar(25, 1.0, &to)) return;
 *   if (ar->begin(host, 0) == CU_ARR_OK) {
 *       ti->timeCopy(host, from.ppq, to.ppq, to.ppq, CU_TIME_INSERT, NULL, 0);
 *       ar->commit(host, "Repeat the verse", &row);         // refused: ar->lastError says why
 *   }
 *
 * UI thread only (elsewhere every function answers CU_ARR_BAD_ARG). Requires a trusted symbol map, "cubays.exp.arrange",
 * "cubays.exp.automation", "cubays.exp.global" and every checked Cubase function it uses: NULL otherwise (all-or-nothing). To cut, glue or repeat
 * single parts and events: partCut, partsGlue, partRepeat of "cubays.exp.arrange", eventCut, eventsGlue, eventRepeat of
 * "cubays.exp.audio".
 *
 * Positions are quarter notes from the start of the project, as in "cubays.exp.arrange": take them from posAtBar.
 *
 * Which tracks. `tracks` NULL and `count` 0: the whole song, as Cubase's Insert Silence, Delete Time and Global Copy do it:
 * every track, in sight or not, the ones in folders, their automation, and the tempo, signature, marker, chord, transpose,
 * arranger and video tracks, whether they are shown or not. Else the tracks you name (a folder: all in it) with their
 * automation, and nothing besides: the tempo and the signatures stay, and so do markers, chords and sections unless you name
 * their tracks.
 *
 * What moves:
 *   - Parts and events of every kind, automation, chords, markers and arranger sections keep their distance to the bar they were
 *     in. Automation goes along whatever "Automation follows Events" says.
 *   - Tempo (whole song): the points move too. Empty bars get the tempo that holds where they are put in. A ramp that ends at the
 *     place still ends there; Cubase's Insert Silence makes it flat when another ramp begins there. After bars are taken out, the
 *     tempo at their end holds from their start on.
 *   - Time signatures (whole song): every change stays with the music it stood at. New time has the signature that holds before the
 *     place, a copy has those of its source, and behind it all is as before. A signature can only stand at the start of a bar: when one
 *     would come inside a bar, the call is refused (CU_ARR_OUT_OF_RANGE). With whole bars, counted in the signature before the place
 *     (barLengthPpq of posAtBar there), that does not happen.
 *   - Tracks with linear time base: with the whole song they stay with the bars; when you name tracks they move by the seconds the
 *     stretch lasts. With CU_TIME_OVER what is there already keeps its seconds when the copy brings another tempo.
 *   - Track versions (whole song): those that are not active move along; timeCopy copies the active one only. When you name tracks,
 *     only their active version is touched.
 *
 * A copy of the whole song brings its tempo, so everything in it is as long as in the source. When you name tracks the tempo stays as it is
 * at the new place: audio that does not follow the tempo keeps its seconds, and what reaches over the end of the copy is cut there.
 *
 * What lies across a border: a part or an audio event is cut there (partCut and eventCut say what a cut does to it), a cycle marker
 * and an arranger section get longer or shorter instead. What is cut or copied has new ids; all else keeps its id.
 *
 * What does not move: with the whole song a track that is locked or frozen, as in Cubase, though its automation does. Name such a track,
 * or a folder it is in, and the call is refused (CU_ARR_LOCKED; lastError names the track). The tempo or the signature track cannot be
 * named (CU_ARR_WRONG_KIND). The locators, the cursor and the order of the arranger chains stay too.
 * A single part or event that is locked goes by its lock attributes (Lock in the Info Line), as in Cubase: timeInsert refuses
 * (CU_ARR_LOCKED) when one with Position would have to move or one with Other would be cut; timeRemove leaves one with Other as it is
 * and moves the rest.
 *
 * The project gets longer when a copy, a part or an audio event would lie behind its end, never shorter.
 *
 * v1 is experimental: it may change in an incompatible way under a new name or version. Ask for it with cuGetTimeApi and do
 * without it on NULL.
 */
#pragma once
#include <cubays/service_arrange.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_TIME_NAME "cubays.exp.time"
#define CU_TIME_API_VERSION 1u

/* timeCopy: what happens to what is at the new place. */
typedef enum CuTimeHow {
    CU_TIME_INSERT = 0,            /* it moves back by the length of the copy (Cubase: Paste Time) */
    CU_TIME_OVER   = 1             /* it stays, the copy lies on top. Tempo, signatures and automation there are replaced, and behind
                                      the copy they are as before */
} CuTimeHow;

#define CU_TIME_TRACKS_MAX 1000    /* tracks in one call */

/* Every function answers CU_ARR_OK or a CuArrStatus, as the editing functions of "cubays.exp.arrange". */
typedef struct CuTimeApi {
    uint32_t abiVersion;   /* CU_TIME_API_VERSION */
    uint32_t structSize;   /* guard each function with CU_SVC_HAS_FN(CuTimeApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* ---- within an edit: call begin of "cubays.exp.arrange" first ---- */
    /* Puts `lengthPpq` of empty time in at `atPpq`: everything that starts there or later moves back by that much. */
    int (*timeInsert)(const CuHost* self, double atPpq, double lengthPpq, const CuTrack* tracks, int count);
    /* Takes [fromPpq, toPpq) out with all that is in it; everything behind it moves up. */
    int (*timeRemove)(const CuHost* self, double fromPpq, double toPpq, const CuTrack* tracks, int count);
    /* Copies [fromPpq, toPpq) to `atPpq`, which may lie anywhere in the project, also inside the stretch itself. `how`: CuTimeHow.
     * Parts that are shared copies stay shared copies of the same ones. */
    int (*timeCopy)(const CuHost* self, double fromPpq, double toPpq, double atPpq, int how, const CuTrack* tracks, int count);
} CuTimeApi;

/* The running core's "cubays.exp.time" v1, or NULL. Call on the UI thread, e.g. in CubaysModMain. */
static inline const CuTimeApi* cuGetTimeApi(const CuHost* host)
{
    const CuTimeApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuTimeApi*)host->service(host, CU_SVC_TIME_NAME, CU_TIME_API_VERSION);
    if (!api || api->abiVersion != CU_TIME_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuTimeApi, timeInsert) == CU_SERVICE_HEADER_SIZE, "CuTimeApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuTimeApi, timeRemove) == 24, "CuTimeApi: timeRemove moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuTimeApi, timeCopy) == 32, "CuTimeApi: timeCopy moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuTimeApi) == 40, "CuTimeApi: size changed (append a function and add its line)");

#ifdef __cplusplus
}
#endif
