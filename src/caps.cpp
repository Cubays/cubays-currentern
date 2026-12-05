#include "currentern.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace currentern {

namespace {

// --- Static (session-permanent) byte patches ---
// 1. Replace imm8 (n - 1U < 0x80) range checks in the 3 setter/command functions with (n >= 1);
//    upper bounds are enforced in our entry hooks (kHardMaxSteps for model setters so Undo/Redo of
//    existing >N patterns always works; max(curSteps, N) for user edits so lowering N blocks new growth).
// 2. Raise SetNrOfStepsCommand::ctor minNrOfSteps sentinel from 0x80 to INT32_MAX to stop redo truncation.
struct StaticPatchSpec {
    const char* sym;
    int32_t     offset;
    size_t      len;
    uint8_t     expected[16];
    uint8_t     patched[16];
};

constexpr StaticPatchSpec kStaticPatches[] = {
    {
        // PatternEditorModel::setNrOfSteps (+0x29 = 0x34EC099): the expected and the patched bytes are below
        "PatternEditorModel::setNrOfSteps", 0x29, 13,
        { 0x41, 0x8D, 0x40, 0xFF, 0x83, 0xF8, 0x7F, 0x0F, 0x87, 0xEE, 0x01, 0x00, 0x00 },
        { 0x41, 0x83, 0xF8, 0x01, 0x0F, 0x8C, 0xF1, 0x01, 0x00, 0x00, 0x90, 0x90, 0x90 },
    },
    {
        // PatternEditorModel::setLaneNrOfSteps (+0x32 = 0x34EC2E2): the expected and the patched bytes are below
        "PatternEditorModel::setLaneNrOfSteps", 0x32, 13,
        { 0x41, 0x8D, 0x41, 0xFF, 0x83, 0xF8, 0x7F, 0x0F, 0x87, 0x31, 0x01, 0x00, 0x00 },
        { 0x41, 0x83, 0xF9, 0x01, 0x0F, 0x8C, 0x34, 0x01, 0x00, 0x00, 0x90, 0x90, 0x90 },
    },
    {
        // PatternEdits::createSetNrOfStepsCommand (+0x2B = 0x34E19CB): the expected and the patched bytes are below
        "PatternEdits::createSetNrOfStepsCommand", 0x2B, 13,
        { 0x41, 0x8D, 0x40, 0xFF, 0x83, 0xF8, 0x7F, 0x0F, 0x87, 0x79, 0x01, 0x00, 0x00 },
        { 0x41, 0x83, 0xF8, 0x01, 0x0F, 0x8C, 0x7C, 0x01, 0x00, 0x00, 0x90, 0x90, 0x90 },
    },
    {
        // SetNrOfStepsCommand::ctor (+0x63 = 0x34CEDD3): the expected and the patched bytes are below
        "SetNrOfStepsCommand::ctor", 0x63, 4,
        { 0x80, 0x00, 0x00, 0x00 },
        { 0xFF, 0xFF, 0xFF, 0x7F },
    },
};

// --- Dynamic imm32 cap patches (live-repatched whenever maxPatternSteps changes) ---
struct DynCapSpec {
    const char* sym;
    int32_t     offset;
};

constexpr DynCapSpec kDynCapPatches[] = {
    { "PatternEdits::createSetStepResolutionCommand", 0x11E }, // 0x34E259E
    { "Pattern::doubleLength",                        0x1D  }, // 0x34EF48D
    { "Pattern::canDoubleLength",                     0x11  }, // 0x34F1C91
    { "Pattern::canDoubleLength",                     0x89  }, // 0x34F1D09
    { "Pattern::canDoubleLength",                     0xC7  }, // 0x34F1D47
    { "AutoLane::doubleResolution",                   0x26  }, // 0x34EF6C6
    { "StepLane::doubleResolution",                   0x5C  }, // 0x34EF95C
    { "Pattern::doubleResolution",                    0x14  }, // 0x34EFB44
    { "StepLane::canDoubleResolution",                0x26  }, // 0x34F1D96
    { "Pattern::canDoubleResolution",                 0x29  }, // 0x34F1DE9
    { "Pattern::canDoubleResolution",                 0x99  }, // 0x34F1E59
    { "Pattern::canDoubleResolution",                 0xD8  }, // 0x34F1E98
    { "Pattern::canDoubleResolution",                 0x11C }, // 0x34F1EDC
    { "BeatDesigner::importPatternBank",              0xC6  }, // 0x26EEDA6
    { "BeatDesigner::importPatternBank",              0x25C }, // 0x26EEF3C
    { "BeatDesigner::importPatternBank",              0x29D }, // 0x26EEF7D
    { "PatternEditorController::initValues",          0x14E }, // 0x3500B8E
    { "PatternEditorLaneController::initValues",      0xF8  }, // 0x35204D8
};

constexpr size_t kNumStaticPatches = sizeof(kStaticPatches) / sizeof(kStaticPatches[0]);
constexpr size_t kNumDynPatches    = sizeof(kDynCapPatches) / sizeof(kDynCapPatches[0]);

std::mutex g_patchMtx;
int        g_staticHandles[kNumStaticPatches]{};
int        g_dynHandles[kNumDynPatches]{};
int32_t    g_appliedCap = 0;

void revertAllPatchesLocked()
{
    for (size_t i = 0; i < kNumDynPatches; ++i) {
        if (g_dynHandles[i] > 0) {
            g_host->unpatchCode(g_host, g_dynHandles[i]);
            g_dynHandles[i] = 0;
        }
    }
    for (size_t i = 0; i < kNumStaticPatches; ++i) {
        if (g_staticHandles[i] > 0) {
            g_host->unpatchCode(g_host, g_staticHandles[i]);
            g_staticHandles[i] = 0;
        }
    }
    g_appliedCap = 0;
}

bool installInitialDynPatchesLocked(int32_t cap)
{
    const uint8_t orig128[4] = { 0x80, 0x00, 0x00, 0x00 };
    uint8_t capBytes[4]{};
    std::memcpy(capBytes, &cap, 4);

    for (size_t i = 0; i < kNumDynPatches; ++i) {
        int h = g_host->patchSymbol(g_host, kDynCapPatches[i].sym, kDynCapPatches[i].offset,
                                    orig128, capBytes, 4);
        if (h <= 0) {
            g_host->log(g_host, CU_LOG_ERROR, "patchSymbol(%s + 0x%x) failed: rc=%d",
                        kDynCapPatches[i].sym, kDynCapPatches[i].offset, h);
            return false;
        }
        g_dynHandles[i] = h;
    }
    g_appliedCap = cap;
    return true;
}

bool repatchDynLocked(int32_t newCap)
{
    if (newCap == g_appliedCap) return true;
    for (size_t i = 0; i < kNumDynPatches; ++i) {
        if (g_dynHandles[i] <= 0) {
            g_host->log(g_host, CU_LOG_ERROR,
                        "repatchDyn(%d) refused: dynamic patch handle[%zu] inactive", newCap, i);
            return false;
        }
    }

    uint8_t capBytes[4]{};
    std::memcpy(capBytes, &newCap, 4);

    CuRepatchItem items[kNumDynPatches]{};
    for (size_t i = 0; i < kNumDynPatches; ++i) {
        items[i].handle = g_dynHandles[i];
        items[i].replacement = capBytes;
    }

    // All-or-nothing transactional update in a single thread freeze; on any failure all 18 sites
    // remain at g_appliedCap and all handles remain intact.
    int rc = g_host->repatchCodeBatch(g_host, items, kNumDynPatches);
    if (rc != CU_PATCH_OK) {
        g_host->log(g_host, CU_LOG_ERROR,
                    "repatchCodeBatch(%d -> %d) failed: rc=%d (all %zu sites rolled back to %d)",
                    g_appliedCap, newCap, rc, kNumDynPatches, g_appliedCap);
        return false;
    }
    int32_t prevCap = g_appliedCap;
    g_appliedCap = newCap;
    g_host->log(g_host, CU_LOG_INFO,
                "maxPatternSteps cap repatched atomically: %d -> %d (%zu sites, 1 freeze)",
                prevCap, newCap, kNumDynPatches);
    return true;
}

// --- Hook trampolines ---
using SetNrOfStepsFn          = void    (__fastcall*)(void* model, void* pat, int32_t n);
using SetLaneNrOfStepsFn      = void    (__fastcall*)(void* model, void* pat, int32_t laneIdx, int32_t n);
using CreateSetNrOfStepsCmdFn = int32_t (__fastcall*)(void* model, int32_t laneIdx, int32_t n, void* undoCtx);
using CtrlFn                  = void    (__fastcall*)(void* ctrl);

SetNrOfStepsFn          g_origSetNrOfSteps          = nullptr;
SetLaneNrOfStepsFn      g_origSetLaneNrOfSteps      = nullptr;
CreateSetNrOfStepsCmdFn g_origCreateSetNrOfStepsCmd = nullptr;
CtrlFn                  g_origPatCtrlInit           = nullptr;
CtrlFn                  g_origPatCtrlUpdate         = nullptr;
CtrlFn                  g_origPatCtrlDtor           = nullptr;
CtrlFn                  g_origLaneCtrlInit          = nullptr;
CtrlFn                  g_origLaneCtrlUpdate        = nullptr;
CtrlFn                  g_origLaneCtrlDtor          = nullptr;

std::mutex g_ctrlMtx;
std::unordered_set<void*> g_patCtrls;
std::unordered_set<void*> g_laneCtrls;

void* callGetActivePattern(void* model)
{
    if (!model) return nullptr;
    auto fn = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.getActivePattern);
    return fn(model);
}

int32_t callGetLaneCount(void* pat)
{
    auto fn = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getLaneCount);
    return fn(pat);
}

int32_t callGetLaneNrOfSteps(void* pat, int32_t laneIdx)
{
    auto fn = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.getLaneNrOfSteps);
    return fn(pat, laneIdx);
}

void* callGetValueByTag(void* container, int32_t tag)
{
    auto fn = reinterpret_cast<void*(__fastcall*)(void*, int32_t)>(g_syms.getValueByTag);
    return fn(container, tag);
}

void syncPatCtrlMax(void* ctrl, int32_t cap)
{
    if (!ctrl) return;
    void* val = callGetValueByTag(static_cast<char*>(ctrl) + 0x78, 5); // "nrOfSteps"
    if (!val) return;
    void* model = *reinterpret_cast<void**>(static_cast<char*>(ctrl) + 0x40);
    int32_t cur = 0;
    if (model) {
        void* pat = callGetActivePattern(model);
        if (pat) cur = *reinterpret_cast<int32_t*>(static_cast<char*>(pat) + 0x90);
    }
    int32_t effMax = std::min(kHardMaxSteps, std::max(cur, cap));
    vcall<void>(val, 32, effMax); // Binding::IntValue::setMax (+0x100)
}

void syncLaneCtrlMax(void* ctrl, int32_t cap)
{
    if (!ctrl) return;
    void* val = callGetValueByTag(static_cast<char*>(ctrl) + 0x58, 3); // "nrOfSteps"
    if (!val) return;
    void* model = *reinterpret_cast<void**>(static_cast<char*>(ctrl) + 0x30);
    int32_t laneIdx = *reinterpret_cast<int32_t*>(static_cast<char*>(ctrl) + 0x48);
    int32_t cur = 0;
    if (model && laneIdx >= 0) {
        void* pat = callGetActivePattern(model);
        if (pat && laneIdx < callGetLaneCount(pat)) {
            cur = callGetLaneNrOfSteps(pat, laneIdx);
        }
    }
    int32_t effMax = std::min(kHardMaxSteps, std::max(cur, cap));
    vcall<void>(val, 32, effMax); // Binding::IntValue::setMax (+0x100)
}

void __fastcall hkSetNrOfSteps(void* model, void* pat, int32_t n)
{
    if (!isActive()) { g_origSetNrOfSteps(model, pat, n); return; }
    if (n < 1 || n > kHardMaxSteps) return;
    g_origSetNrOfSteps(model, pat, n);
}

void __fastcall hkSetLaneNrOfSteps(void* model, void* pat, int32_t laneIdx, int32_t n)
{
    if (!isActive()) { g_origSetLaneNrOfSteps(model, pat, laneIdx, n); return; }
    if (n < 1 || n > kHardMaxSteps) return;
    g_origSetLaneNrOfSteps(model, pat, laneIdx, n);
}

int32_t __fastcall hkCreateSetNrOfStepsCmd(void* model, int32_t laneIdx, int32_t n, void* undoCtx)
{
    if (!isActive()) return g_origCreateSetNrOfStepsCmd(model, laneIdx, n, undoCtx);
    int32_t cur = 0;
    if (model) {
        void* pat = callGetActivePattern(model);
        if (pat) {
            if (laneIdx < 0) {
                cur = *reinterpret_cast<int32_t*>(static_cast<char*>(pat) + 0x90);
            } else if (laneIdx < callGetLaneCount(pat)) {
                cur = callGetLaneNrOfSteps(pat, laneIdx);
            }
        }
    }
    int32_t limit = std::min(kHardMaxSteps, std::max(cur, getMaxPatternSteps()));
    if (n < 1 || n > limit) return -1;
    return g_origCreateSetNrOfStepsCmd(model, laneIdx, n, undoCtx);
}

void __fastcall hkPatCtrlInit(void* ctrl)
{
    g_origPatCtrlInit(ctrl);
    if (!isActive() || isExiting()) return;
    {
        std::lock_guard<std::mutex> lk(g_ctrlMtx);
        g_patCtrls.insert(ctrl);
    }
    syncPatCtrlMax(ctrl, getMaxPatternSteps());
}

void __fastcall hkPatCtrlUpdate(void* ctrl)
{
    if (!isActive() || isExiting()) {
        g_origPatCtrlUpdate(ctrl);
        return;
    }
    {
        std::lock_guard<std::mutex> lk(g_ctrlMtx);
        g_patCtrls.insert(ctrl);
    }
    // Sync max BEFORE update writes the pattern's current step count into the IntValue box,
    // so patterns already > N are never clamped on display when N is lowered.
    syncPatCtrlMax(ctrl, getMaxPatternSteps());
    g_origPatCtrlUpdate(ctrl);
}

void __fastcall hkPatCtrlDtor(void* ctrl)
{
    if (isActive()) {
        std::lock_guard<std::mutex> lk(g_ctrlMtx);
        g_patCtrls.erase(ctrl);
    }
    g_origPatCtrlDtor(ctrl);
}

void __fastcall hkLaneCtrlInit(void* ctrl)
{
    g_origLaneCtrlInit(ctrl);
    if (!isActive() || isExiting()) return;
    {
        std::lock_guard<std::mutex> lk(g_ctrlMtx);
        g_laneCtrls.insert(ctrl);
    }
    syncLaneCtrlMax(ctrl, getMaxPatternSteps());
}

void __fastcall hkLaneCtrlUpdate(void* ctrl)
{
    if (!isActive() || isExiting()) {
        g_origLaneCtrlUpdate(ctrl);
        return;
    }
    {
        std::lock_guard<std::mutex> lk(g_ctrlMtx);
        g_laneCtrls.insert(ctrl);
    }
    syncLaneCtrlMax(ctrl, getMaxPatternSteps());
    g_origLaneCtrlUpdate(ctrl);
}

void __fastcall hkLaneCtrlDtor(void* ctrl)
{
    if (isActive()) {
        std::lock_guard<std::mutex> lk(g_ctrlMtx);
        g_laneCtrls.erase(ctrl);
    }
    g_origLaneCtrlDtor(ctrl);
}

bool hookSym(const char* name, void* detour, void** orig)
{
    int rc = g_host->hookSymbol(g_host, name, detour, orig);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_ERROR, "hookSymbol(%s) failed: rc=%d", name, rc);
        return false;
    }
    return true;
}

} // namespace

bool initCaps()
{
    {
        std::lock_guard<std::mutex> lk(g_patchMtx);
        for (size_t i = 0; i < kNumStaticPatches; ++i) {
            int h = g_host->patchSymbol(g_host, kStaticPatches[i].sym, kStaticPatches[i].offset,
                                        kStaticPatches[i].expected, kStaticPatches[i].patched,
                                        kStaticPatches[i].len);
            if (h <= 0) {
                g_host->log(g_host, CU_LOG_ERROR, "static patchSymbol(%s + 0x%x) failed: rc=%d",
                            kStaticPatches[i].sym, kStaticPatches[i].offset, h);
                revertAllPatchesLocked();
                return false;
            }
            g_staticHandles[i] = h;
        }
        if (!installInitialDynPatchesLocked(getMaxPatternSteps())) {
            revertAllPatchesLocked();
            return false;
        }
    }

    if (!hookSym("PatternEditorModel::setNrOfSteps",         (void*)&hkSetNrOfSteps,          (void**)&g_origSetNrOfSteps))          return false;
    if (!hookSym("PatternEditorModel::setLaneNrOfSteps",     (void*)&hkSetLaneNrOfSteps,      (void**)&g_origSetLaneNrOfSteps))      return false;
    if (!hookSym("PatternEdits::createSetNrOfStepsCommand",  (void*)&hkCreateSetNrOfStepsCmd, (void**)&g_origCreateSetNrOfStepsCmd)) return false;
    if (!hookSym("PatternEditorController::initValues",      (void*)&hkPatCtrlInit,           (void**)&g_origPatCtrlInit))           return false;
    if (!hookSym("PatternEditorController::update",          (void*)&hkPatCtrlUpdate,         (void**)&g_origPatCtrlUpdate))         return false;
    if (!hookSym("PatternEditorController::dtorImpl",        (void*)&hkPatCtrlDtor,           (void**)&g_origPatCtrlDtor))           return false;
    if (!hookSym("PatternEditorLaneController::initValues",  (void*)&hkLaneCtrlInit,          (void**)&g_origLaneCtrlInit))          return false;
    if (!hookSym("PatternEditorLaneController::update",      (void*)&hkLaneCtrlUpdate,        (void**)&g_origLaneCtrlUpdate))        return false;
    if (!hookSym("PatternEditorLaneController::dtorImpl",    (void*)&hkLaneCtrlDtor,          (void**)&g_origLaneCtrlDtor))          return false;

    g_host->log(g_host, CU_LOG_INFO, "caps initialized (%zu static + %zu dynamic patches, cap=%d)",
                kNumStaticPatches, kNumDynPatches, getMaxPatternSteps());
    return true;
}

void revertCapsPatches()
{
    std::lock_guard<std::mutex> lk(g_patchMtx);
    revertAllPatchesLocked();
}

bool onMaxPatternStepsChanged(int32_t newCap)
{
    {
        std::lock_guard<std::mutex> lk(g_patchMtx);
        if (!repatchDynLocked(newCap)) return false;
    }

    std::vector<void*> patSnapshot;
    std::vector<void*> laneSnapshot;
    {
        std::lock_guard<std::mutex> lk(g_ctrlMtx);
        patSnapshot.assign(g_patCtrls.begin(), g_patCtrls.end());
        laneSnapshot.assign(g_laneCtrls.begin(), g_laneCtrls.end());
    }
    for (void* c : patSnapshot)  syncPatCtrlMax(c, newCap);
    for (void* c : laneSnapshot) syncLaneCtrlMax(c, newCap);
    return true;
}

} // namespace currentern
