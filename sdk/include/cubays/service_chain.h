/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Experimental core service "cubays.exp.chain" v1 (Cubays 1.3.0): what the signal of a mixer channel runs through.
 * Finds plug-ins, loads and removes them in the insert slots and the instrument slot of a channel of the active project
 * (also with a kept state: putting the owner's plug-in back), reads and sets its sends and its output routing. The modules of its
 * channel strip, its EQ and its Pre section have slot numbers of their own; their values are those of "cubays.exp.plugins".
 *
 *   const CuChainApi*   cc = cuGetChainApi(host);     // UI thread, e.g. in CubaysModMain; NULL: not on this build
 *   const CuPluginsApi* pl = cuGetPluginsApi(host);
 *   const CuMixerApi*   mx = cuGetMixerApi(host);
 *
 *   // find a plug-in, load it as the instrument of a track, put the old one back with its sound
 *   CuChainPlugin found[8];
 *   int n = cc->find("retrologue", CU_CHAIN_INSTRUMENT, found, 8);   // names are not unique: with n > 1 let the owner choose
 *   if (n < 1) return;
 *   CuDeviceId  ch  = mx->channelOfTrack(track);
 *   CuChainSlot old = { sizeof old };
 *   if (cc->slot(ch, CU_CHAIN_INSTRUMENT_SLOT, &old) != CU_CHAIN_OK) return;       // e.g. an audio track: CU_CHAIN_NO_SLOT
 *   if (old.device && pl->readState(old.device, 64u << 20, keepState, &kept, NULL) != CU_PSTATE_OK) return;   // yours: a copy
 *
 *   CuChainLoad   want = { sizeof want };
 *   CuChainLoaded now  = { sizeof now };
 *   strcpy(want.identity, found[0].identity);
 *   want.replaces = old.device;                       // what the owner agreed to lose; 0: the slot has to be empty
 *   want.flags = CU_CHAIN_CHECK_ONLY;                 // nothing is written: can it be done now?
 *   if (cc->load(host, ch, CU_CHAIN_INSTRUMENT_SLOT, &want, NULL) != CU_CHAIN_OK) return;
 *   want.flags = 0;                                   // blocks Cubase until the plug-in is there: up to 11 s have been seen
 *   int s = cc->load(host, ch, CU_CHAIN_INSTRUMENT_SLOT, &want, &now);
 *   // CU_CHAIN_OK: now.device is in the slot.  Below 0: nothing was changed.  Above 0: changed, but not as asked.
 *
 *   CuChainLoad back = { sizeof back };               // later: put the old one back (an empty slot: remove() instead)
 *   strcpy(back.identity, old.identity);
 *   back.replaces = now.device;
 *   back.state = &kept.view;                          // what keepState copied
 *   back.flags = cuChainLoadFlagsOf(&old);            // on / off and bypass as they were
 *   s = cc->load(host, ch, CU_CHAIN_INSTRUMENT_SLOT, &back, &now);
 *
 * UI thread only (elsewhere every function answers CU_CHAIN_BAD_ARG). Requires a trusted symbol map and every checked
 * Cubase function it uses: NULL otherwise (all-or-nothing). Everything is read from Cubase at the call.
 *
 * Channels are Cubase's runtime device ids, the same numbers as in "cubays.exp.mixer" (channelOfTrack, outputs); the
 * device of a slot is the same number "cubays.exp.plugins" takes. An id ends with its object: every load gives the slot a
 * new device id, also when the same plug-in is loaded again. The same instrument can be in a project more than once, so
 * take the id from the slot, never look for a plug-in by its identity. Do not keep ids or bus numbers for after the project
 * was closed: they can be others when it is opened again.
 *
 * Answers: 0 done; below 0 refused, nothing was changed; above 0 something was changed, but it is not what was asked.
 *
 * Writes: from postToUi, not from inside a mouse event of your view. A write changes this channel only, also when it is in
 * a Link Group or Q-Link is on. Every write is refused while a dialog, a menu or a drop-down list is open; loading, removing
 * and choosing a destination also while Cubase records (ready()). The plug-in's window opens after a load when the
 * window of the plug-in it replaced was open. Automation is not looked at: with Read on, a send that has a curve goes back
 * to it. An instrument loaded on a layer of an instrument stack plays the stack's notes at once, as in Cubase.
 *
 * Histories: loading, replacing or removing an insert, and every change of a send or an output, is an entry in the
 * MixConsole History about 0.3 s after the last change. Loading, replacing or removing an instrument leaves no entry in any
 * history: Undo then takes back an older, unrelated step, so the way back is a load with the kept state. The state and the
 * switches load() sets are never an entry of their own.
 *   What the owner did before stays apart: while Cubase has a change it has not noted yet, a write of an insert, a send or
 *     an output answers CU_CHAIN_BUSY (0.3 s; ask again from postToUi a little later), and what it has noted is not added to.
 *     Your own last write through this service does not count: sends and outputs you set in one UI turn are one entry.
 *   A slot change and a change of values are never one entry. While a load or removal of an insert is not noted yet, Cubase
 *     notes no values: a send set then has no entry (history says NONE) and Undo leaves it. So between a slot change and a
 *     change of values, also one made with another service ("cubays.exp.mixer" first and then this one answers CU_CHAIN_BUSY),
 *     wait until mixHistory() has nothing pending.
 *   What the owner does after does not: Cubase itself puts a change that comes before your entry is there, or within 10 s
 *     to the very same values, into your entry. Undo then takes both back. Compare send() or output() with what you wrote,
 *     and slot() with CuChainLoaded.device, before you offer to undo.
 *   The first of these calls after Cubase has started can answer CU_CHAIN_BUSY once, as what is not noted yet is only known
 *     from Cubase's next idle turn on. A mixHistory() when your mod starts takes that away.
 *
 * Faults: a fault inside Cubase or a plug-in during a write is passed on (sdk/docs/MODS.md, faults), not answered with a status.
 * One exception: a plug-in that faults while it takes its state is caught by "cubays.exp.plugins", as in writeState:
 * CU_CHAIN_STATE_LOST with CuChainLoaded.state = CU_PSTATE_FAULT.
 *   Known issue: after a plug-in has crashed inside a load, Cubase counts that load as still running. Every write here then
 * answers CU_CHAIN_BUSY, and Cubase notes no slot change, until Cubase is started again.
 *
 * Struct sizes: as in the other services. A struct with structSize starts with it: set it to sizeof before the call.
 * CuChainPlugin, CuChainDest, CuMidiPort and CuChainSource are plain values of fixed layout and have none.
 */
#pragma once
#include <cubays/cubays.h>
#include <cubays/service_plugins.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CU_SVC_CHAIN_NAME "cubays.exp.chain"
#define CU_CHAIN_API_VERSION 1

#define CU_CHAIN_INSTRUMENT_SLOT (-1)   /* the slot number of the instrument slot; inserts are 0, 1, 2 .. from the top */
#define CU_CHAIN_SILENCE_DB (-255.0)    /* the send level -oo, read and set */

/* Slot numbers of the channel strip (there with `strip`), for slot(), load(), remove() and the functions from bypass() on.
 * Each is what the place is for; the order in which the signal runs through them is the owner's, strip() tells it. */
#define CU_CHAIN_STRIP_GATE        0x100
#define CU_CHAIN_STRIP_COMPRESSOR  0x101
#define CU_CHAIN_STRIP_EQ          0x102  /* always holds the EQ: load() and remove() answer CU_CHAIN_NO_SLOT */
#define CU_CHAIN_STRIP_TOOLS       0x103
#define CU_CHAIN_STRIP_SATURATOR   0x104
#define CU_CHAIN_STRIP_LIMITER     0x105
#define CU_CHAIN_PRE_SECTION       0x110  /* the Pre section, before everything else; no load() and remove() either */

/* The modulators of a track are in slots too: CU_CHAIN_MODULATOR_SLOT + 0, 1, 2 .. (there with `modulatorSlots`, which tells how
 * many). What each moves, and by how much: "cubays.exp.modulation". */
#define CU_CHAIN_MODULATOR_SLOT    0x200

typedef enum CuChainStatus {
    CU_CHAIN_CANNOT_TELL   =   4, /* it was done, but what is there now could not be read: the project or the channel was closed
                                     meanwhile (a plug-in can let that happen while it loads), or Cubase's answer was not readable */
    CU_CHAIN_STATE_LOST    =   3, /* load: the plug-in is in the slot, but its state was not taken (CuChainLoaded.state) */
    CU_CHAIN_LOAD_FAILED   =   2, /* load: Cubase took the old plug-in out and could not make the new one. The slot is empty
                                     (CuChainLoaded.device says what it holds): load the old plug-in again with its state */
    CU_CHAIN_NOT_HELD      =   1, /* written, but it reads something else now */
    CU_CHAIN_OK            =   0,
    CU_CHAIN_GONE          =  -1, /* no channel with this id is in the project any more */
    CU_CHAIN_OTHER_PROJECT =  -2, /* no project is the active one, or the channel belongs to another one */
    CU_CHAIN_NO_SLOT       =  -3, /* this channel has no such slot, send or output (a MIDI track, a group's instrument slot ..) */
    CU_CHAIN_NO_PLUGIN     =  -4, /* this Cubase has no plug-in with this identity */
    CU_CHAIN_WRONG_KIND    =  -5, /* an instrument for an insert slot, an effect for the instrument slot, for a place of the strip
                                     what is no module of it (stripModules), or a module or a modulator for any other slot */
    CU_CHAIN_PLUGIN_OFF    =  -6, /* the plug-in is switched off in Cubase's Plug-in Manager */
    CU_CHAIN_PLUGIN_LIMIT  =  -7, /* as many as this Cubase allows of the plug-in are loaded (mostly one), or it allows
                                     none. The one that would be replaced does not count */
    CU_CHAIN_SLOT_CHANGED  =  -8, /* the slot does not hold what `replaces` / `device` says: look at it again */
    CU_CHAIN_DIALOG_OPEN   =  -9, /* a dialog of Cubase is open */
    CU_CHAIN_RECORDING     = -10, /* Cubase records, audio or MIDI; playing is no reason */
    CU_CHAIN_BUSY          = -11, /* not now: a menu, a drop-down list or another popup is open (it keeps what it was opened
                                     for), the mouse holds something, a control with linked channels or this one is held, Cubase
                                     is undoing (in the project or the MixConsole), or a plug-in is being loaded, by you, the
                                     owner or Cubase, into any slot; or Cubase has not noted the
                                     owner's last change yet (Histories, above; the instrument slot: anybody's). Ask again a little later */
    CU_CHAIN_FROZEN        = -12, /* the channel is frozen */
    CU_CHAIN_NOT_ALLOWED   = -13, /* the destination is not one Cubase offers here (gone, renamed, or it would make a loop), or
                                     a send is to be on without a destination */
    CU_CHAIN_AMBIGUOUS     = -14, /* more than one destination has this kind and name (CuChainDest) */
    CU_CHAIN_OUT_OF_RANGE  = -15, /* a level outside CU_CHAIN_SILENCE_DB, -120 .. max, or not finite; on / pre not 0 or 1 */
    CU_CHAIN_BAD_ARG       = -16, /* NULL, a structSize that is too small, an identity that is none, a state of another plug-in,
                                     no or unknown bits, not your live host table, not the UI thread */
    CU_CHAIN_UNKNOWN       = -17, /* Cubase's answer could not be read */
    CU_CHAIN_DEACTIVATED   = -18, /* load, remove: the slot's plug-in is deactivated or its track is disabled, or it is not clear
                                     that they are not: the owner has to switch it on first. Also while Constrain Delay
                                     Compensation has the plug-in switched off: the owner has to end the constraint first */
    CU_CHAIN_UNCHANGED     = -19  /* load, remove: Cubase did not do it. The slot holds what it held before */
} CuChainStatus;

/* --- plug-ins ------------------------------------------------------------------------------------------------------ */

/* CuChainPlugin.kind; find takes one or several */
enum {
    CU_CHAIN_EFFECT     = 1u << 0,
    CU_CHAIN_INSTRUMENT = 1u << 1,
    CU_CHAIN_MODULATOR  = 1u << 2     /* an LFO, an Envelope Follower ..; there with `modulatorSlots` */
};

/* CuChainPlugin.flags */
enum {
    CU_CHAIN_PLUGIN_IS_OFF   = 1u << 0,   /* switched off in the Plug-in Manager: cannot be loaded */
    CU_CHAIN_PLUGIN_AT_LIMIT = 1u << 1    /* as many as this Cubase allows are loaded, or it allows none */
};

typedef struct CuChainPlugin {
    int32_t  kind;                /* CU_CHAIN_EFFECT, _INSTRUMENT or _MODULATOR */
    uint32_t flags;               /* CU_CHAIN_PLUGIN_* */
    int32_t  inUse;               /* how many are loaded now, in all open projects; of a strip module 0 */
    uint32_t reserved;            /* 0 */
    char     identity[40];        /* 32 hex digits, the plug-in's VST3 class id as CuPluginDeviceInfo.classId writes it; the
                                     same on every computer and in every session. A strip module has another one than the
                                     insert plug-in of the same name */
    char     nameUtf8[256];       /* NUL-terminated, cut at a character, as all texts here */
    char     makerUtf8[128];
    char     categoryUtf8[128];   /* the plug-in's own words, "Fx|Dynamics", "Instrument|Synth" */
} CuChainPlugin;

/* --- slots --------------------------------------------------------------------------------------------------------- */

/* CuChainSlot.flags */
enum {
    CU_CHAIN_SLOT_ON          = 1u << 0,   /* the plug-in is switched on */
    CU_CHAIN_SLOT_BYPASSED    = 1u << 1,
    CU_CHAIN_SLOT_MISSING     = 1u << 2,   /* the project's plug-in is not on this computer; Cubase keeps its place. It has no
                                              state to read, so it cannot be put back: replacing it loses its
                                              settings for good */
    CU_CHAIN_SLOT_EDITOR_OPEN = 1u << 3,   /* its window is open: the window of what replaces it opens too */

    /* What hangs on this device and is lost with it. load() cannot bring it back, also not with the state: say it before the
     * owner agrees, or refuse. */
    CU_CHAIN_SLOT_AUTOMATED      = 1u << 4,   /* a parameter of it has a curve with points */
    CU_CHAIN_SLOT_EXTRA_OUTPUTS  = 1u << 5,   /* an instrument with more than one output on: the others have channels of their
                                                 own, with a name, inserts, sends and fader values */
    CU_CHAIN_SLOT_SIDECHAINED    = 1u << 6,   /* a send or an output of a channel goes into its side-chain */
    CU_CHAIN_SLOT_QUICK_CONTROLS = 1u << 7,   /* a Quick Control of its track points at it */
    CU_CHAIN_SLOT_MODULATED      = 1u << 8,   /* a modulator is connected to it */

    CU_CHAIN_SLOT_DEACTIVATED    = 1u << 9,   /* load and remove answer CU_CHAIN_DEACTIVATED (or CU_CHAIN_FROZEN: a freeze can
                                                 unload the plug-ins). An empty slot can have this flag too */

    /* Lost too, as those above */
    CU_CHAIN_SLOT_SIDECHAIN_ON   = 1u << 10,  /* the side-chain switch in its window is on */
    CU_CHAIN_SLOT_ROUTED         = 1u << 11,  /* its Pin Connector, or the channels it was told to run with, are not what Cubase
                                                 sets by itself */
    CU_CHAIN_SLOT_MODULATES      = 1u << 12   /* a modulator that is connected to something ("cubays.exp.modulation" makes the
                                                 connections again) */
};
#define CU_CHAIN_SLOT_LOSES (CU_CHAIN_SLOT_MISSING | CU_CHAIN_SLOT_AUTOMATED | CU_CHAIN_SLOT_EXTRA_OUTPUTS | \
                             CU_CHAIN_SLOT_SIDECHAINED | CU_CHAIN_SLOT_QUICK_CONTROLS | CU_CHAIN_SLOT_MODULATED | \
                             CU_CHAIN_SLOT_SIDECHAIN_ON | CU_CHAIN_SLOT_ROUTED | CU_CHAIN_SLOT_MODULATES)

typedef struct CuChainSlot {
    uint32_t   structSize;
    int32_t    slot;
    uint32_t   flags;             /* CU_CHAIN_SLOT_*; for an empty slot 0 or CU_CHAIN_SLOT_DEACTIVATED */
    uint32_t   reserved;          /* 0 */
    CuDeviceId device;            /* for "cubays.exp.plugins"; 0: the slot is empty, and the texts are "" */
    char       identity[40];      /* as CuChainPlugin.identity; "" for the Pre section, which is no plug-in */
    char       nameUtf8[256];
} CuChainSlot;

/* CuChainLoad.flags; CU_CHAIN_CHECK_ONLY is also for remove, CuChainSendEdit.flags and setOutput */
enum {
    CU_CHAIN_CHECK_ONLY    = 1u << 0,  /* make every check and answer what the write would be refused for; write nothing */
    CU_CHAIN_LOAD_OFF      = 1u << 1,  /* leave the plug-in switched off */
    CU_CHAIN_LOAD_BYPASSED = 1u << 2
};

typedef struct CuChainLoad {
    uint32_t   structSize;
    uint32_t   flags;
    CuDeviceId replaces;          /* the device the slot holds now and that is to go; 0: the slot has to be empty. Cubase does
                                     not ask, so the owner has to know what is lost */
    char       identity[40];      /* CuChainPlugin.identity */
    const CuPluginStateView* state;   /* NULL: the plug-in starts as Cubase starts it. Else what readState gave for a plug-in
                                     of the same identity, in this session or an earlier one; instanceToken is not looked at */
} CuChainLoad;

/* What becomes of this write in the MixConsole History */
typedef enum CuChainHistoryKind {
    CU_CHAIN_HISTORY_NONE  = 0,   /* no entry: nothing changed, an instrument (always), or Cubase does not note it */
    CU_CHAIN_HISTORY_ENTRY = 1    /* Cubase makes an entry of it, there about 0.3 s after the last change (mixHistory) */
} CuChainHistoryKind;

typedef struct CuChainLoaded {
    uint32_t   structSize;
    int32_t    history;           /* CuChainHistoryKind */
    CuDeviceId device;            /* what is in the slot now, also after a refusal; 0: nothing */
    int32_t    state;             /* CuPluginStateStatus of writing CuChainLoad.state; CU_PSTATE_OK without one */
    int32_t    editorOpened;      /* 1: the plug-in's window is open now */
    double     ms;                /* how long Cubase was busy */
} CuChainLoaded;

/* --- destinations -------------------------------------------------------------------------------------------------- */

typedef enum CuChainDestKind {
    CU_CHAIN_DEST_NONE      = 0,  /* "No Bus" */
    CU_CHAIN_DEST_OUTPUT    = 1,  /* an output bus, "Stereo Out" */
    CU_CHAIN_DEST_GROUP     = 2,
    CU_CHAIN_DEST_FX        = 3,  /* an FX channel */
    CU_CHAIN_DEST_SIDECHAIN = 4,  /* the side-chain input of a plug-in */
    CU_CHAIN_DEST_OTHER     = 5   /* read only: something this service does not set */
} CuChainDestKind;

/* A destination of a send or an output. The kind and the name find it again; `bus` and `channel` only choose between
 * several with the same kind and name, and only while the project stays open: put 0 in both in what you keep longer. */
typedef struct CuChainDest {
    int32_t    kind;              /* CuChainDestKind */
    int32_t    bus;               /* Cubase's number of it; 0: not known */
    CuDeviceId channel;           /* its mixer channel; 0: it has none (a side-chain, "No Bus") or not known */
    char       nameUtf8[256];     /* the owner's name for it, whole; "" for CU_CHAIN_DEST_NONE */
} CuChainDest;

/* --- sends and output ---------------------------------------------------------------------------------------------- */

/* The values of a send; the output has CU_CHAIN_DESTINATION only */
enum {
    CU_CHAIN_DESTINATION = 1u << 0,
    CU_CHAIN_LEVEL       = 1u << 1,
    CU_CHAIN_PRE         = 1u << 2,
    CU_CHAIN_ON          = 1u << 3
};

typedef struct CuChainSend {
    uint32_t    structSize;
    int32_t     number;           /* 0, 1, 2 .. from the top */
    int32_t     on;
    int32_t     pre;              /* 1 before the channel's fader, 0 after it */
    double      levelDb;          /* CU_CHAIN_SILENCE_DB for -oo; rounded to 0.0001 dB */
    double      maxDb;            /* the most setSend takes: +12.04 or +6.02, by Preferences */
    char        levelUtf8[32];    /* as Cubase shows it */
    CuChainDest destination;
} CuChainSend;

typedef struct CuChainSendEdit {
    uint32_t structSize;
    uint32_t which;               /* CU_CHAIN_DESTINATION | ...: the fields below to write; the others are not looked at */
    const CuChainDest* destination;
    double   levelDb;             /* from -120 to CuChainSend.maxDb, or CU_CHAIN_SILENCE_DB */
    int32_t  pre;
    int32_t  on;                  /* choosing a destination does not switch a send on; "No Bus" switches it off */
    uint32_t flags;               /* CU_CHAIN_CHECK_ONLY */
    uint32_t reserved;            /* 0 */
} CuChainSendEdit;

typedef struct CuChainResult {
    uint32_t structSize;
    uint32_t refused;             /* the first value that made the call refuse; 0 when none did */
    uint32_t written;             /* the values that were written; a value that was as asked already is not written */
    uint32_t differs;             /* the asked values that read something else after the write */
    int32_t  history;             /* CuChainHistoryKind */
    uint32_t reserved;            /* 0 */
} CuChainResult;

/* Where the MixConsole History of the active project stands */
typedef struct CuChainHistory {
    uint32_t structSize;
    int32_t  pending;             /* 1: Cubase has changes it will make an entry of in a moment, whoever made them */
    uint64_t undoEntry;           /* the entry the next Undo takes back, 0 for none. Only to compare, within one session: */
    uint64_t redoEntry;           /*   another number is another entry; the same one can hold a later change of the owner too */
    char     undoTitleUtf8[256];  /* what the next Undo takes back, in Cubase's language; "" for none */
    char     redoTitleUtf8[256];
} CuChainHistory;

/* --- order of the inserts ------------------------------------------------------------------------------------------ */

typedef struct CuChainMoved {
    uint32_t structSize;
    int32_t  history;             /* CuChainHistoryKind */
    int32_t  slot;                /* moveSlot: where the plug-in is now, also after a refusal; -1: not in an insert slot.
                                     orderSlots: the first slot that does not hold what was asked; -1: every one does */
    int32_t  crossedFader;        /* how many plug-ins were before the channel's fader and are behind it now, or the other way */
} CuChainMoved;

/* --- where a MIDI or instrument track plays ------------------------------------------------------------------------- */

#define CU_MIDI_ANY_CHANNEL 0           /* else 1 .. 16 */
#define CU_MIDI_LEAVE       (-1)        /* setMidiOut: leave the channel as it is */

/* CuMidiOut.flags */
enum {
    CU_MIDI_OUT_FIXED = 1u << 0,        /* an instrument track: it plays its own instrument, only the channel can be set */
    CU_MIDI_OUT_NONE  = 1u << 1         /* "Not Connected" */
};

/* A MIDI output, or an instrument in the rack: they are in one list. The name finds it again; `id` only chooses between several
 * of the same name, and only in this session: put 0 in what you keep longer. id 0 and no name: "Not Connected". */
typedef struct CuMidiPort {
    uint32_t id;
    uint32_t reserved;                  /* 0 */
    char     nameUtf8[256];
} CuMidiPort;

typedef struct CuMidiOut {
    uint32_t   structSize;
    uint32_t   flags;                   /* CU_MIDI_OUT_* */
    int32_t    channel;                 /* 1 .. 16, or CU_MIDI_ANY_CHANNEL: every note on the channel it has itself */
    uint32_t   reserved;                /* 0 */
    CuMidiPort port;                    /* empty with CU_MIDI_OUT_FIXED or _NONE */
} CuMidiOut;

/* --- side-chain ---------------------------------------------------------------------------------------------------- */

/* One way into the side-chain of a plug-in */
typedef struct CuChainSource {
    CuDeviceId channel;
    int32_t    number;            /* 0, 1, 2 ..: this send of the channel; -1: its output; -2, -3 ..: its direct routing 1, 2 ..
                                     (told only: this service does not set them) */
    int32_t    input;             /* which of sideChain()'s inputs */
    int32_t    on;                /* 0: a send that is switched off */
    uint32_t   reserved;          /* 0 */
} CuChainSource;

typedef struct CuChainApi {
    uint32_t abiVersion;   /* CU_CHAIN_API_VERSION */
    uint32_t structSize;   /* guard a function added after 1.3.0 with CU_SVC_HAS_FN(CuChainApi, api, fn) */
    uint32_t flags;        /* 0 */
    uint32_t reserved;     /* 0 */

    /* Whether a plug-in can be loaded or removed and a destination chosen now: CU_CHAIN_OK, _OTHER_PROJECT (none is active),
     * _DIALOG_OPEN, _RECORDING or _BUSY. For one certain write use CU_CHAIN_CHECK_ONLY, which includes this. */
    int (*ready)(void);

    /* The installed plug-ins of `kinds` whose name or maker holds every word of `textUtf8`, whatever the case; "" or NULL:
     * all. In the order: this very name, names that begin with the text, the others, each by name. Returns how many there
     * are and writes at most `cap` of them (out NULL: only count); below 0: CuChainStatus. */
    int (*find)(const char* textUtf8, uint32_t kinds, CuChainPlugin* out, int cap);
    /* The plug-in with this identity; CU_CHAIN_NO_PLUGIN when it is not installed. */
    int (*plugin)(const char* identity, CuChainPlugin* out);

    /* How many insert slots the channel has (0 for a MIDI channel). *hasInstrument (may be NULL): 1 when it has an instrument
     * slot, which only an instrument track has. */
    int (*slotCount)(CuDeviceId channel, int32_t* hasInstrument);
    /* What the slot holds now. An empty slot is CU_CHAIN_OK with device 0. */
    int (*slot)(CuDeviceId channel, int32_t slot, CuChainSlot* out);

    /* Loads a plug-in into a slot. Cubase takes the old plug-in out before it makes the new one, so everything that can be
     * known is checked before: identity, kind, limit, slot, `replaces`, the state's class id. Blocks until the plug-in is
     * there; a first load in a session can take long, so say so and never repeat it.
     *
     * With `state` this is the whole of putting a plug-in back: load, write the state to the new device, keep that write out
     * of the MixConsole History, set on / off and bypass. One call, because each piece has a trap (the device id is a new
     * one, the state's instance guard has to go, Cubase would note the restored values as an edit). 
     *
     * Not brought back. CuChainSlot.flags says before the load whether there is any of it (CU_CHAIN_SLOT_LOSES): automation,
     * Quick Control assignments of the track, modulators, the further outputs of an instrument with their channels, sends and
     * outputs of other channels into the plug-in's side-chain, its side-chain switch and the bus it listens to, the Pin
     * Connector and the input and output arrangement. No flag says it: the plug-in's own Quick Control layout, the other
     * setting of its A/B switch, the size and place of its window, and that Constrain Delay Compensation had it switched off. */
    int (*load)(const CuHost* self, CuDeviceId channel, int32_t slot, const CuChainLoad* want, CuChainLoaded* out);
    /* Empties a slot. device: what it holds now (CuChainSlot.device); flags: CU_CHAIN_CHECK_ONLY or 0. `out` may be NULL. */
    int (*remove)(const CuHost* self, CuDeviceId channel, int32_t slot, CuDeviceId device, uint32_t flags, CuChainLoaded* out);

    /* The sends of the channel: how many (0 for an output channel and a MIDI channel), and one of them. */
    int (*sendCount)(CuDeviceId channel);
    int (*send)(CuDeviceId channel, int32_t number, CuChainSend* out);
    /* Sets one value or several of one send. Every asked value is checked first; when one is refused nothing is written.
     * To put a send back give all four values it had. `out` may be NULL. */
    int (*setSend)(const CuHost* self, CuDeviceId channel, int32_t number, const CuChainSendEdit* want, CuChainResult* out);

    /* Where the channel's output goes; CU_CHAIN_NO_SLOT for a MIDI channel and an output channel. */
    int (*output)(CuDeviceId channel, CuChainDest* out);
    int (*setOutput)(const CuHost* self, CuDeviceId channel, const CuChainDest* want, uint32_t flags, CuChainResult* out);

    /* The destinations Cubase offers now, in the order of its menu, "No Bus" included: for send `number` of the channel, or
     * with number -1 for its output. Returns how many there are and writes at most `cap` of them (out NULL: only count);
     * below 0: CuChainStatus. CU_CHAIN_BUSY while a menu or a drop-down list is open, for asking makes the menu anew. */
    int (*destinations)(CuDeviceId channel, int32_t number, CuChainDest* out, int cap);

    /* To see what became of a write: read it before, and again when `pending` is 0. `self` has to be your live host table. */
    int (*mixHistory)(const CuHost* self, CuChainHistory* out);

    /* From here on each function can be NULL while the others are there: ask CU_SVC_HAS_FN(CuChainApi, api, moveSlot). */

    /* Moves the plug-in `device` from insert slot `from` to slot `to` of the same channel, as dragging does: the same plug-in
     * with the same device id, so its sound, switches, automation, Quick Controls, modulators and side-chain stay (nothing of
     * CU_CHAIN_SLOT_LOSES is lost). Also its automation Read and Write stay, which dragging switches off. An open window of it closes and opens again. An empty `to` just takes it. Else what
     * stands from `to` on moves down as far as the next empty slot, or up when there is none below; the slot it came
     * from counts as empty. CU_CHAIN_SLOT_CHANGED: `from` does not hold `device`. flags: CU_CHAIN_CHECK_ONLY or 0. `out` may be
     * NULL.
     *   One MixConsole History entry, "Plug-in moved" in Cubase's language; the moves of one UI turn are one entry. To take a move
     * back use orderSlots with the order there was, never Cubase's Undo: that loads every insert of the channel anew, and what went
     * into their side-chains, their Quick Controls and Read and Write are gone then, also after its Redo. */
    int (*moveSlot)(const CuHost* self, CuDeviceId channel, int32_t from, int32_t to, CuDeviceId device, uint32_t flags, CuChainMoved* out);
    /* Brings all inserts of the channel into an order, with as few moves as it takes, else as moveSlot: devices[i] is to be in slot i, 0
     * for an empty one; slots from `count` on are to be empty. CU_CHAIN_SLOT_CHANGED: these are not the plug-ins the channel
     * has now, each once. */
    int (*orderSlots)(const CuHost* self, CuDeviceId channel, const CuDeviceId* devices, int32_t count, uint32_t flags, CuChainMoved* out);

    /* Where a MIDI or instrument track plays; CU_CHAIN_NO_SLOT for any other track (also a drum or sampler track). */
    int (*midiOut)(CuTrack track, CuMidiOut* out);
    /* What the output list of a MIDI track offers now, in its order, "Not Connected" included; 0 for an instrument track. Returns how
     * many there are and writes at most `cap` (out NULL: only count); below 0: CuChainStatus, CU_CHAIN_BUSY as destinations. */
    int (*midiPorts)(CuTrack track, CuMidiPort* out, int cap);
    /* Sets the output (`port` NULL: leave it), the channel (CU_MIDI_LEAVE: leave it) or both, of this track only. Notes that
     * sound there stop. `now` (may be NULL): what it is afterwards, also after a refusal. In none of Cubase's histories, also when the
     * owner does it: keep what midiOut said, and set that to put it back.
     *   CU_CHAIN_WRONG_KIND: an output for an instrument track. CU_CHAIN_NOT_ALLOWED, _AMBIGUOUS: no such port, or several.
     * CU_CHAIN_BUSY also while the owner holds the keys with which Cubase changes all selected tracks. */
    int (*setMidiOut)(const CuHost* self, CuTrack track, const CuMidiPort* port, int32_t channel, uint32_t flags, CuMidiOut* now);

    /* The places of the channel strip (CU_CHAIN_STRIP_*) in the order the signal takes. Returns how many there are and writes at
     * most `cap` (slots NULL: only count); 0: the channel has no strip (a MIDI channel). Whether they come before or after the
     * inserts is not told. */
    int (*strip)(CuDeviceId channel, int32_t* slots, int cap);
    /* The modules that fit a place of the strip, by name; find() does not have them. Returns how many and writes at most `cap`;
     * CU_CHAIN_NO_SLOT: not a place that is loaded (the EQ, the Pre section, an insert slot). */
    int (*stripModules)(int32_t slot, CuChainPlugin* out, int cap);

    /* The bypass of what a slot holds, an insert, a strip module, the EQ or the Pre section, in *on. Of the Pre section it also
     * takes the input gain and the phase out of the sound. An empty slot is CU_CHAIN_OK and 0. */
    int (*bypass)(CuDeviceId channel, int32_t slot, int32_t* on);
    /* Sets it, on 0 or 1, for this channel only. device: what the slot holds (CuChainSlot.device), else CU_CHAIN_SLOT_CHANGED.
     * flags: CU_CHAIN_CHECK_ONLY or 0. `out` may be NULL; `written` and `differs` are 1 or 0 here, `refused` stays 0. */
    int (*setBypass)(const CuHost* self, CuDeviceId channel, int32_t slot, CuDeviceId device, int32_t on, uint32_t flags,
                     CuChainResult* out);

    /* The side-chain inputs of what a slot holds, as the destinations setSend() and setOutput() of OTHER channels take. Returns
     * how many there are and writes at most `cap` (out NULL: only count), 0 without any. *on (may be NULL): the side-chain
     * switch, -1: the plug-in has none. Cubase offers the inputs as a destination only while the switch is on. */
    int (*sideChain)(CuDeviceId channel, int32_t slot, CuChainDest* out, int cap, int32_t* on);
    /* What goes into them now, from every channel. Returns how many and writes at most `cap`. To add one: setSideChain() on,
     * then setSend() with a destination of sideChain() and the send on. To take one away: setSend() with "No Bus".
     * Taking the plug-in out of the slot, or replacing it, empties these sends: keep sideChain()'s *on, this list and every send()
     * before it, and set them again afterwards. */
    int (*sideChainSources)(CuDeviceId channel, int32_t slot, CuChainSource* out, int cap);
    /* The side-chain switch, on 0 or 1. The rest is as for setBypass; CU_CHAIN_NOT_ALLOWED: the plug-in has no side-chain.
     * Switching it off leaves the sends pointing at it, so take the sources away before. */
    int (*setSideChain)(const CuHost* self, CuDeviceId channel, int32_t slot, CuDeviceId device, int32_t on, uint32_t flags,
                        CuChainResult* out);

    /* How many modulator slots the channel has, 0 for one without (a MIDI channel). find() with CU_CHAIN_MODULATOR gives what fits;
     * slot(), load(), remove() and the functions from bypass() on take them as an insert slot. Take a modulator back with load() and
     * its state: Cubase's own Undo of a removal asks the owner, and brings it back without its connections. */
    int (*modulatorSlots)(CuDeviceId channel);
} CuChainApi;

static inline const CuChainApi* cuGetChainApi(const CuHost* host)
{
    const CuChainApi* api;
    if (!CU_HOST_HAS_FN(host, service)) return NULL;
    api = (const CuChainApi*)host->service(host, CU_SVC_CHAIN_NAME, CU_CHAIN_API_VERSION);
    if (!api || api->abiVersion != CU_CHAIN_API_VERSION || api->structSize < CU_SERVICE_HEADER_SIZE) return NULL;
    return api;
}

/* The CuChainLoad.flags that bring a plug-in back as it was in `slot`. */
static inline uint32_t cuChainLoadFlagsOf(const CuChainSlot* slot)
{
    return ((slot->flags & CU_CHAIN_SLOT_ON) ? 0u : (uint32_t)CU_CHAIN_LOAD_OFF)
         | ((slot->flags & CU_CHAIN_SLOT_BYPASSED) ? (uint32_t)CU_CHAIN_LOAD_BYPASSED : 0u);
}

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, abiVersion) == 0, "CuChainApi: abiVersion moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, structSize) == 4, "CuChainApi: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, flags) == 8, "CuChainApi: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, reserved) == 12, "CuChainApi: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, ready) == CU_SERVICE_HEADER_SIZE, "CuChainApi: header is not 16 bytes");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, find) == 24, "CuChainApi: find moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, plugin) == 32, "CuChainApi: plugin moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, slotCount) == 40, "CuChainApi: slotCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, slot) == 48, "CuChainApi: slot moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, load) == 56, "CuChainApi: load moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, remove) == 64, "CuChainApi: remove moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, sendCount) == 72, "CuChainApi: sendCount moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, send) == 80, "CuChainApi: send moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, setSend) == 88, "CuChainApi: setSend moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, output) == 96, "CuChainApi: output moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, setOutput) == 104, "CuChainApi: setOutput moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, destinations) == 112, "CuChainApi: destinations moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, mixHistory) == 120, "CuChainApi: mixHistory moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, moveSlot) == 128, "CuChainApi: moveSlot moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, orderSlots) == 136, "CuChainApi: orderSlots moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, midiOut) == 144, "CuChainApi: midiOut moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, midiPorts) == 152, "CuChainApi: midiPorts moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, setMidiOut) == 160, "CuChainApi: setMidiOut moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, strip) == 168, "CuChainApi: strip moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, stripModules) == 176, "CuChainApi: stripModules moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, bypass) == 184, "CuChainApi: bypass moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, setBypass) == 192, "CuChainApi: setBypass moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, sideChain) == 200, "CuChainApi: sideChain moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, sideChainSources) == 208, "CuChainApi: sideChainSources moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, setSideChain) == 216, "CuChainApi: setSideChain moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainApi, modulatorSlots) == 224, "CuChainApi: modulatorSlots moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainApi) == 232, "CuChainApi: size changed");

/* The plain values: their layout never changes. */
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, kind) == 0, "CuChainPlugin: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, flags) == 4, "CuChainPlugin: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, inUse) == 8, "CuChainPlugin: inUse moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, reserved) == 12, "CuChainPlugin: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, identity) == 16, "CuChainPlugin: identity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, nameUtf8) == 56, "CuChainPlugin: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, makerUtf8) == 312, "CuChainPlugin: makerUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainPlugin, categoryUtf8) == 440, "CuChainPlugin: categoryUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainPlugin) == 568, "CuChainPlugin: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainDest, kind) == 0, "CuChainDest: kind moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainDest, bus) == 4, "CuChainDest: bus moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainDest, channel) == 8, "CuChainDest: channel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainDest, nameUtf8) == 16, "CuChainDest: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainDest) == 272, "CuChainDest: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuMidiPort, id) == 0, "CuMidiPort: id moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMidiPort, reserved) == 4, "CuMidiPort: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuMidiPort, nameUtf8) == 8, "CuMidiPort: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuMidiPort) == 264, "CuMidiPort: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSource, channel) == 0, "CuChainSource: channel moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSource, number) == 8, "CuChainSource: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSource, input) == 12, "CuChainSource: input moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSource, on) == 16, "CuChainSource: on moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSource, reserved) == 20, "CuChainSource: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainSource) == 24, "CuChainSource: size changed");

/* The data structs: a field never moves; a new field goes after the last one (the size grows, the line below changes). */
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSlot, structSize) == 0, "CuChainSlot: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSlot, slot) == 4, "CuChainSlot: slot moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSlot, flags) == 8, "CuChainSlot: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSlot, reserved) == 12, "CuChainSlot: reserved moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSlot, device) == 16, "CuChainSlot: device moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSlot, identity) == 24, "CuChainSlot: identity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSlot, nameUtf8) == 64, "CuChainSlot: nameUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainSlot) == 320, "CuChainSlot: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoad, structSize) == 0, "CuChainLoad: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoad, flags) == 4, "CuChainLoad: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoad, replaces) == 8, "CuChainLoad: replaces moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoad, identity) == 16, "CuChainLoad: identity moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoad, state) == 56, "CuChainLoad: state moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainLoad) == 64, "CuChainLoad: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoaded, structSize) == 0, "CuChainLoaded: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoaded, history) == 4, "CuChainLoaded: history moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoaded, device) == 8, "CuChainLoaded: device moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoaded, state) == 16, "CuChainLoaded: state moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoaded, editorOpened) == 20, "CuChainLoaded: editorOpened moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainLoaded, ms) == 24, "CuChainLoaded: ms moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainLoaded) == 32, "CuChainLoaded: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, structSize) == 0, "CuChainSend: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, number) == 4, "CuChainSend: number moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, on) == 8, "CuChainSend: on moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, pre) == 12, "CuChainSend: pre moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, levelDb) == 16, "CuChainSend: levelDb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, maxDb) == 24, "CuChainSend: maxDb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, levelUtf8) == 32, "CuChainSend: levelUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSend, destination) == 64, "CuChainSend: destination moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainSend) == 336, "CuChainSend: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, structSize) == 0, "CuChainSendEdit: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, which) == 4, "CuChainSendEdit: which moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, destination) == 8, "CuChainSendEdit: destination moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, levelDb) == 16, "CuChainSendEdit: levelDb moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, pre) == 24, "CuChainSendEdit: pre moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, on) == 28, "CuChainSendEdit: on moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, flags) == 32, "CuChainSendEdit: flags moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainSendEdit, reserved) == 36, "CuChainSendEdit: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainSendEdit) == 40, "CuChainSendEdit: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainResult, structSize) == 0, "CuChainResult: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainResult, refused) == 4, "CuChainResult: refused moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainResult, written) == 8, "CuChainResult: written moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainResult, differs) == 12, "CuChainResult: differs moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainResult, history) == 16, "CuChainResult: history moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainResult, reserved) == 20, "CuChainResult: reserved moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainResult) == 24, "CuChainResult: size changed");

CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainHistory, structSize) == 0, "CuChainHistory: structSize moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainHistory, pending) == 4, "CuChainHistory: pending moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainHistory, undoEntry) == 8, "CuChainHistory: undoEntry moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainHistory, redoEntry) == 16, "CuChainHistory: redoEntry moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainHistory, undoTitleUtf8) == 24, "CuChainHistory: undoTitleUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(offsetof(CuChainHistory, redoTitleUtf8) == 280, "CuChainHistory: redoTitleUtf8 moved");
CU_SERVICE_LAYOUT_CHECK(sizeof(CuChainHistory) == 536, "CuChainHistory: size changed");

#ifdef __cplusplus
}
#endif
