#include "pattern_editor.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include <utility>
#include <vector>

#include <cubays/internals.hpp>

#include "../currentern.h"
#include "layout.h"
#include "touchpoints.h"

namespace currentern::cubase {

namespace {

using cubays::native::vcall;

template <class T>
inline T& at(void* base, size_t off) { return *reinterpret_cast<T*>(static_cast<char*>(base) + off); }
template <class T>
inline const T& at(const void* base, size_t off) { return *reinterpret_cast<const T*>(static_cast<const char*>(base) + off); }

// =======================================================================================================================
// Step cap
// =======================================================================================================================

// --- Static (session-permanent) byte patches (touchpoint rows with a replacement) ---
// 1. Replace imm8 (n - 1U < 0x80) range checks in the 3 setter/command functions with (n >= 1);
//    upper bounds are enforced in our entry hooks (kHardMaxSteps for model setters so Undo/Redo of
//    existing >N patterns always works; max(curSteps, N) for user edits so lowering N blocks new growth).
// 2. Raise SetNrOfStepsCommand::ctor minNrOfSteps sentinel from 0x80 to INT32_MAX to stop redo truncation.
// --- Dynamic imm32 cap patches (rows without one; live-repatched whenever maxPatternSteps changes) ---
constexpr size_t kMaxPatchRows = 64;

std::mutex g_patchMtx;
std::vector<const Touchpoint*> g_staticRows;
std::vector<const Touchpoint*> g_dynRows;
std::vector<int> g_staticHandles;
std::vector<int> g_dynHandles;
int32_t    g_appliedCap = 0;

void loadPatchRows()
{
    if (!g_staticRows.empty() || !g_dynRows.empty()) return;
    const Touchpoint* rows[kMaxPatchRows];
    size_t n = patchRows(true, rows, kMaxPatchRows);
    g_staticRows.assign(rows, rows + n);
    n = patchRows(false, rows, kMaxPatchRows);
    g_dynRows.assign(rows, rows + n);
    g_staticHandles.assign(g_staticRows.size(), 0);
    g_dynHandles.assign(g_dynRows.size(), 0);
}

void revertAllPatchesLocked()
{
    for (size_t i = 0; i < g_dynHandles.size(); ++i) {
        if (g_dynHandles[i] > 0) {
            g_host->unpatchCode(g_host, g_dynHandles[i]);
            g_dynHandles[i] = 0;
        }
    }
    for (size_t i = 0; i < g_staticHandles.size(); ++i) {
        if (g_staticHandles[i] > 0) {
            g_host->unpatchCode(g_host, g_staticHandles[i]);
            g_staticHandles[i] = 0;
        }
    }
    g_appliedCap = 0;
}

bool installInitialDynPatchesLocked(int32_t cap)
{
    uint8_t capBytes[sizeof(int32_t)]{};
    std::memcpy(capBytes, &cap, sizeof capBytes);

    for (size_t i = 0; i < g_dynRows.size(); ++i) {
        const Touchpoint& r = *g_dynRows[i];
        if (r.nbytes != sizeof capBytes) {  // the replacement is the imm32 cap: a row of another length is refused
            g_host->log(g_host, CU_LOG_ERROR, "patchSymbol(%s + 0x%x) refused: row length %zu, cap is %zu bytes",
                        r.expect, static_cast<int32_t>(r.value), static_cast<size_t>(r.nbytes), sizeof capBytes);
            return false;
        }
        int h = g_host->patchSymbol(g_host, r.expect, static_cast<int32_t>(r.value), r.bytes, capBytes, r.nbytes);
        if (h <= 0) {
            g_host->log(g_host, CU_LOG_ERROR, "patchSymbol(%s + 0x%x) failed: rc=%d",
                        r.expect, static_cast<int32_t>(r.value), h);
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
    const size_t n = g_dynHandles.size();
    for (size_t i = 0; i < n; ++i) {
        if (g_dynHandles[i] <= 0) {
            g_host->log(g_host, CU_LOG_ERROR,
                        "repatchDyn(%d) refused: dynamic patch handle[%zu] inactive", newCap, i);
            return false;
        }
    }

    uint8_t capBytes[sizeof(int32_t)]{};  // every handle's row was checked to be this long at install
    std::memcpy(capBytes, &newCap, sizeof capBytes);

    std::vector<CuRepatchItem> items(n);
    for (size_t i = 0; i < n; ++i) {
        items[i].handle = g_dynHandles[i];
        items[i].replacement = capBytes;
    }

    // All-or-nothing transactional update in a single thread freeze; on any failure all 18 sites
    // remain at g_appliedCap and all handles remain intact.
    int rc = g_host->repatchCodeBatch(g_host, items.data(), n);
    if (rc != CU_PATCH_OK) {
        g_host->log(g_host, CU_LOG_ERROR,
                    "repatchCodeBatch(%d -> %d) failed: rc=%d (all %zu sites rolled back to %d)",
                    g_appliedCap, newCap, rc, n, g_appliedCap);
        return false;
    }
    int32_t prevCap = g_appliedCap;
    g_appliedCap = newCap;
    g_host->log(g_host, CU_LOG_INFO,
                "maxPatternSteps cap repatched atomically: %d -> %d (%zu sites, 1 freeze)",
                prevCap, newCap, n);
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
    void* val = callGetValueByTag(static_cast<char*>(ctrl) + off::PatternEditorController::valueContainer,
                                  val::PatternEditorController::nrOfStepsTag); // "nrOfSteps"
    if (!val) return;
    void* model = at<void*>(ctrl, off::PatternEditorController::model);
    int32_t cur = 0;
    if (model) {
        void* pat = callGetActivePattern(model);
        if (pat) cur = at<int32_t>(pat, off::Pattern::nrOfSteps);
    }
    int32_t effMax = effectiveStepLimit(cur, cap);
    vcall<void>(val, vslot::BindingIntValue::setMax, effMax); // Binding::IntValue::setMax (+0x100)
}

void syncLaneCtrlMax(void* ctrl, int32_t cap)
{
    if (!ctrl) return;
    void* val = callGetValueByTag(static_cast<char*>(ctrl) + off::PatternEditorLaneController::valueContainer,
                                  val::PatternEditorLaneController::nrOfStepsTag); // "nrOfSteps"
    if (!val) return;
    void* model = at<void*>(ctrl, off::PatternEditorLaneController::model);
    int32_t laneIdx = at<int32_t>(ctrl, off::PatternEditorLaneController::laneIndex);
    int32_t cur = 0;
    if (model && laneIdx >= 0) {
        void* pat = callGetActivePattern(model);
        if (pat && laneIdx < callGetLaneCount(pat)) {
            cur = callGetLaneNrOfSteps(pat, laneIdx);
        }
    }
    int32_t effMax = effectiveStepLimit(cur, cap);
    vcall<void>(val, vslot::BindingIntValue::setMax, effMax); // Binding::IntValue::setMax (+0x100)
}

void __fastcall hkSetNrOfSteps(void* model, void* pat, int32_t n)
{
    if (!isActive()) { g_origSetNrOfSteps(model, pat, n); return; }
    if (!stepCountInHardRange(n)) return;
    g_origSetNrOfSteps(model, pat, n);
}

void __fastcall hkSetLaneNrOfSteps(void* model, void* pat, int32_t laneIdx, int32_t n)
{
    if (!isActive()) { g_origSetLaneNrOfSteps(model, pat, laneIdx, n); return; }
    if (!stepCountInHardRange(n)) return;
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
                cur = at<int32_t>(pat, off::Pattern::nrOfSteps);
            } else if (laneIdx < callGetLaneCount(pat)) {
                cur = callGetLaneNrOfSteps(pat, laneIdx);
            }
        }
    }
    if (!stepCountAllowed(n, cur, getMaxPatternSteps())) return -1;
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
    int rc = hookRow(g_host, name, detour, orig);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_ERROR, "hookSymbol(%s) failed: rc=%d", name, rc);
        return false;
    }
    return true;
}

// =======================================================================================================================
// Step selection store
// =======================================================================================================================

using SelectStepFn       = void    (__fastcall*)(RbTree* sel, int32_t lane, uint32_t step);
using DeselectStepFn     = void    (__fastcall*)(RbTree* sel, int32_t lane, uint32_t step);
using IsStepSelectedFn   = uint8_t (__fastcall*)(RbTree* sel, int32_t lane, int32_t step);
using HasSelectedInLaneFn= uint8_t (__fastcall*)(RbTree* sel, int32_t lane);
using GetSelectionEndFn  = uint8_t (__fastcall*)(void* pat, RbTree* sel, int32_t* outStartLane, int32_t* outEndStep);
using GetSelectionStartFn= uint8_t (__fastcall*)(void* pat, RbTree* sel, int32_t* outLane, int32_t* outStep, uint8_t preferBottom);
using NudgeSelectionFn   = void    (__fastcall*)(void* pat, RbTree* sel, uint8_t left);
using ShiftSelDownFn     = RbTree* (__fastcall*)(RbTree* outSel, void* pat, RbTree* inSel);

SelectStepFn        g_origSelectStep        = nullptr;
DeselectStepFn      g_origDeselectStep      = nullptr;
IsStepSelectedFn    g_origIsStepSelected    = nullptr;
HasSelectedInLaneFn g_origHasSelectedInLane = nullptr;
GetSelectionEndFn   g_origGetSelectionEnd   = nullptr;
GetSelectionStartFn g_origGetSelectionStart = nullptr;
NudgeSelectionFn    g_origNudgeSelection    = nullptr;
ShiftSelDownFn      g_origShiftSelDown      = nullptr;

void __fastcall hkSelectStep(RbTree* sel, int32_t lane, uint32_t step)
{
    if (!isActive()) { g_origSelectStep(sel, lane, step); return; }
    if (!sel || lane < 0 || lane > 0xFFFF || step >= (uint32_t)kMaxSelectionSteps) return;
    int32_t key = encodeKey(lane, (int32_t)step);
    g_origSelectStep(sel, key, step & 0x7Fu);
}

void __fastcall hkDeselectStep(RbTree* sel, int32_t lane, uint32_t step)
{
    if (!isActive()) { g_origDeselectStep(sel, lane, step); return; }
    if (!sel || lane < 0 || lane > 0xFFFF || step >= (uint32_t)kMaxSelectionSteps) return;
    int32_t key = encodeKey(lane, (int32_t)step);
    g_origDeselectStep(sel, key, step & 0x7Fu);
}

uint8_t __fastcall hkIsStepSelected(RbTree* sel, int32_t lane, int32_t step)
{
    if (!isActive()) return g_origIsStepSelected(sel, lane, step);
    return treeIsStepSelected(sel, lane, step) ? 1 : 0;
}

uint8_t __fastcall hkHasSelectedInLane(RbTree* sel, int32_t lane)
{
    if (!isActive()) return g_origHasSelectedInLane(sel, lane);
    return treeHasSelectedInLane(sel, lane) ? 1 : 0;
}

uint8_t __fastcall hkGetSelectionStart(void* pat, RbTree* sel, int32_t* outLane, int32_t* outStep, uint8_t preferBottom)
{
    if (!isActive()) return g_origGetSelectionStart(pat, sel, outLane, outStep, preferBottom);
    if (!pat || !sel || !sel->head || sel->size == 0) return 0;

    auto fnLaneCount   = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getLaneCount);
    auto fnLaneSteps   = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.getLaneNrOfSteps);
    auto fnTieCtor     = reinterpret_cast<void*(__fastcall*)(void*, void*, int32_t)>(g_syms.tieViewCtor);
    auto fnTieIsTied   = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t)>(g_syms.tieViewIsTied);
    auto fnTieInterior = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t)>(g_syms.tieViewIsInterior);

    int32_t laneCount = fnLaneCount(pat);
    bool    found     = false;
    int32_t bestLane  = 0;
    int32_t bestStep  = 0;

    for (RbNode* n = sel->head->left; n != sel->head; n = rbNext(n)) {
        if (n->bits[0] == 0 && n->bits[1] == 0) continue;
        int32_t lane  = decodeLane(n->key);
        int32_t chunk = decodeChunk(n->key);
        if (lane < 0 || lane >= laneCount || chunk < 0) continue;

        int32_t baseStep = chunk << 7;
        if (found && baseStep > bestStep) continue;

        int32_t laneLen = fnLaneSteps(pat, lane);
        if (baseStep >= laneLen) continue;

        alignas(8) uint8_t tieView[off::TieView::size]{};
        fnTieCtor(tieView, pat, lane);

        for (int w = 0; w < 2; ++w) {
            uint64_t mask = n->bits[w];
            while (mask) {
                unsigned long b = 0;
                _BitScanForward64(&b, mask);
                mask &= (mask - 1ull);
                int32_t step = baseStep + (w << 6) + (int32_t)b;
                if (step >= laneLen) break;
                if (found && step > bestStep) break;
                if (fnTieIsTied(tieView, step) && fnTieInterior(tieView, step)) continue;

                if (!found || step < bestStep) {
                    found    = true;
                    bestStep = step;
                    bestLane = lane;
                } else if (step == bestStep) {
                    if (preferBottom == 0) {
                        if (lane < bestLane) bestLane = lane;
                    } else {
                        if (lane > bestLane) bestLane = lane;
                    }
                }
            }
        }
    }

    if (!found) return 0;
    if (outLane) *outLane = bestLane;
    if (outStep) *outStep = bestStep;
    return 1;
}

uint8_t __fastcall hkGetSelectionEnd(void* pat, RbTree* sel, int32_t* outStartLane, int32_t* outEndStep)
{
    if (!isActive()) return g_origGetSelectionEnd(pat, sel, outStartLane, outEndStep);
    if (!pat || !sel || !sel->head || sel->size == 0) return 0;
    // Native populates *outStartLane (and checks non-empty) via getSelectionStart first.
    if (!hkGetSelectionStart(pat, sel, outStartLane, outEndStep, 0)) return 0;

    auto fnLaneCount = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getLaneCount);
    auto fnLaneSteps = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.getLaneNrOfSteps);
    auto fnTieCtor   = reinterpret_cast<void*(__fastcall*)(void*, void*, int32_t)>(g_syms.tieViewCtor);
    auto fnTieIsTied = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t)>(g_syms.tieViewIsTied);
    auto fnTieStart  = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.tieViewGetStart);

    int32_t laneCount = fnLaneCount(pat);
    int32_t maxEnd    = -1;

    for (RbNode* n = sel->head->left; n != sel->head; n = rbNext(n)) {
        if (n->bits[0] == 0 && n->bits[1] == 0) continue;
        int32_t lane  = decodeLane(n->key);
        int32_t chunk = decodeChunk(n->key);
        if (lane < 0 || lane >= laneCount || chunk < 0) continue;

        int32_t baseStep = chunk << 7;
        int32_t laneLen  = fnLaneSteps(pat, lane);
        if (baseStep >= laneLen) continue;

        alignas(8) uint8_t tieView[off::TieView::size]{};
        fnTieCtor(tieView, pat, lane);

        for (int w = 0; w < 2; ++w) {
            uint64_t mask = n->bits[w];
            while (mask) {
                unsigned long b = 0;
                _BitScanForward64(&b, mask);
                mask &= (mask - 1ull);
                int32_t step = baseStep + (w << 6) + (int32_t)b;
                if (step >= laneLen) break;

                int32_t endVal = step;
                if (fnTieIsTied(tieView, step) && fnTieStart(tieView, step) > step) {
                    endVal = step + laneLen; // wrap-around tie tail
                }
                if (endVal > maxEnd) maxEnd = endVal;
            }
        }
    }

    if (maxEnd == -1) return 0;
    if (outEndStep) *outEndStep = maxEnd + 1;
    return 1;
}

void __fastcall hkNudgeSelection(void* pat, RbTree* sel, uint8_t left)
{
    if (!isActive()) { g_origNudgeSelection(pat, sel, left); return; }
    if (!pat || !sel || !sel->head || sel->size == 0) return;

    auto fnLaneCount   = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getLaneCount);
    auto fnGetStepLane = reinterpret_cast<void*(__fastcall*)(void*, int32_t)>(g_syms.getStepLane);
    auto fnLaneGetStep = reinterpret_cast<void*(__fastcall*)(void*, int32_t)>(g_syms.stepLaneGetStep);
    auto fnStepActive  = reinterpret_cast<uint8_t(__fastcall*)(void*)>(g_syms.stepIsActive);
    auto fnSelClear    = reinterpret_cast<void(__fastcall*)(RbTree*)>(g_syms.selClear);

    int32_t delta = nudgeDelta(left);
    int32_t laneCount = fnLaneCount(pat);

    std::vector<std::pair<int32_t, int32_t>> kept;
    kept.reserve(64);

    for (RbNode* n = sel->head->left; n != sel->head; n = rbNext(n)) {
        if (n->bits[0] == 0 && n->bits[1] == 0) continue;
        int32_t lane  = decodeLane(n->key);
        int32_t chunk = decodeChunk(n->key);
        if (lane < 0 || lane >= laneCount || chunk < 0) continue;

        void* stepLane = fnGetStepLane(pat, lane);
        const char* sBeg = at<char*>(stepLane, off::StepLane::steps + off::StdVector::begin);
        const char* sEnd = at<char*>(stepLane, off::StepLane::steps + off::StdVector::end);
        int32_t laneLen = (sBeg && sEnd >= sBeg) ? static_cast<int32_t>((sEnd - sBeg) / off::Step::size) : 0;
        if (laneLen <= 0) continue;

        int32_t baseStep = chunk << 7;
        for (int w = 0; w < 2; ++w) {
            uint64_t mask = n->bits[w];
            while (mask) {
                unsigned long b = 0;
                _BitScanForward64(&b, mask);
                mask &= (mask - 1ull);
                int32_t step = baseStep + (w << 6) + (int32_t)b;
                if (step >= laneLen) break;

                int32_t newStep = nudgedStep(step, delta, laneLen);
                void* st = fnLaneGetStep(stepLane, newStep);
                if (fnStepActive(st)) {
                    kept.emplace_back(lane, newStep);
                }
            }
        }
    }

    fnSelClear(sel);
    for (const auto& kv : kept) {
        hkSelectStep(sel, kv.first, (uint32_t)kv.second);
    }
}

RbTree* __fastcall hkShiftSelectionDown(RbTree* outSel, void* pat, RbTree* inSel)
{
    if (!isActive()) return g_origShiftSelDown(outSel, pat, inSel);
    auto fnNew = reinterpret_cast<void*(__fastcall*)(size_t)>(g_syms.cubaseNew);
    auto* head = static_cast<RbNode*>(fnNew(sizeof(RbNode)));
    head->left   = head;
    head->parent = head;
    head->right  = head;
    head->color  = 1;
    head->isNil  = 1;
    head->key    = 0;
    head->bits[0] = 0;
    head->bits[1] = 0;
    outSel->head = head;
    outSel->size = 0;

    if (!pat || !inSel || !inSel->head || inSel->size == 0) return outSel;

    auto fnLaneCount = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getLaneCount);
    auto fnLaneSteps = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.getLaneNrOfSteps);
    int32_t laneCount = fnLaneCount(pat);

    for (RbNode* n = inSel->head->left; n != inSel->head; n = rbNext(n)) {
        if (n->bits[0] == 0 && n->bits[1] == 0) continue;
        int32_t lane  = decodeLane(n->key);
        int32_t chunk = decodeChunk(n->key);
        if (lane < 0 || lane + 1 >= laneCount || chunk < 0) continue;

        int32_t laneLen  = fnLaneSteps(pat, lane);
        int32_t baseStep = chunk << 7;
        for (int w = 0; w < 2; ++w) {
            uint64_t mask = n->bits[w];
            while (mask) {
                unsigned long b = 0;
                _BitScanForward64(&b, mask);
                mask &= (mask - 1ull);
                int32_t step = baseStep + (w << 6) + (int32_t)b;
                if (step >= laneLen) break;
                hkSelectStep(outSel, lane + 1, (uint32_t)step);
            }
        }
    }
    return outSel;
}

uint8_t selectionIsStepSelected(void* sel, int32_t lane, int32_t step)
{
    return hkIsStepSelected(static_cast<RbTree*>(sel), lane, step);
}

// =======================================================================================================================
// Tie guard
// =======================================================================================================================

using ResizeLaneFn = void (__fastcall*)(void* pat, int32_t lane, int32_t newLen);
ResizeLaneFn g_origResizeLane = nullptr;
LaneResizeFn g_laneResize = nullptr;

// Every resize through Pattern::resizeLaneRepairTies goes through here: PatternEditorModel::setNrOfSteps /
// setLaneNrOfSteps (the Pattern Editor's step count boxes), its other native callers, and Currentern's own truncate.
void __fastcall hkResizeLane(void* pat, int32_t lane, int32_t newLen)
{
    if (!isActive() || diagDisabled(kDiagDisableTieGuard)) { g_origResizeLane(pat, lane, newLen); return; }
    g_laneResize(static_cast<CuPattern*>(pat), lane, newLen, true);
    g_origResizeLane(pat, lane, newLen);
    g_laneResize(static_cast<CuPattern*>(pat), lane, newLen, false);
}

// =======================================================================================================================
// Fast paint
// =======================================================================================================================

using StepsDrawFn = uint8_t (__fastcall*)(void* ctx);
using PropDrawFn  = uint8_t (__fastcall*)(void* ctx, const int32_t* clipRect);

StepsDrawFn g_origStepsDraw = nullptr;
PropDrawFn  g_origPropDraw  = nullptr;

// Resolve virtual-base IDrawDevice pointer from Cubase's draw wrapper object.
inline void* resolveDrawDevice(uint8_t* drawWrap)
{
    uint8_t* sub = drawWrap + off::DrawWrapper::device;
    const uint8_t* vbtable = *reinterpret_cast<const uint8_t* const*>(sub);
    int32_t disp = *reinterpret_cast<const int32_t*>(vbtable + off::VirtualBase::disp);
    return sub + disp;
}

inline void setDeviceBrush(uint8_t* drawWrap, const void* brushData)
{
    void* dev = resolveDrawDevice(drawWrap);
    vcall<void>(dev, vslot::PhysicalDevice::setBrush, brushData);
}

inline void setDevicePen(uint8_t* drawWrap, const void* penData)
{
    void* dev = resolveDrawDevice(drawWrap);
    vcall<void>(dev, vslot::PhysicalDevice::setPen, penData);
}

// Compute the drawable head step < s0 if step s0 lies inside a tie that began before s0.
// Returns -1 when no earlier head covers s0.
int32_t findCoveringTieHead(void* pat, int32_t laneIdx, int32_t s0)
{
    if (s0 <= 0 || !pat || laneIdx < 0) return -1;
    auto fnGetStep   = reinterpret_cast<uint8_t*(__fastcall*)(void*, int32_t, int32_t)>(g_syms.getStep);
    auto fnTieCtor   = reinterpret_cast<void*(__fastcall*)(void*, void*, int32_t)>(g_syms.tieViewCtor);
    auto fnTieStart  = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.tieViewGetStart);
    auto fnTieEnd    = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.tieViewGetEnd);

    uint8_t* st = fnGetStep(pat, laneIdx, s0);
    if (!st || at<int32_t>(st, off::Step::tieLength) < 2) return -1;

    alignas(8) uint8_t tv[off::TieView::size]{};
    fnTieCtor(tv, pat, laneIdx);
    int32_t tStart = fnTieStart(tv, s0);
    int32_t tEnd   = fnTieEnd(tv, s0);

    if (tStart < tEnd) {
        return (tStart < s0) ? tStart : -1;
    }
    if (tStart > tEnd) {
        // Wrap-around tie: left half [0..tEnd] is drawn at step 0; right half [tStart..N-1] at tStart.
        if (s0 <= tEnd)   return 0;
        if (s0 >= tStart) return (tStart < s0) ? tStart : -1;
    }
    return -1;
}

// ---------------------------------------------------------------------------
// StepsViewRenderer::draw (RVA 0x3534F50) — O(visible steps) start
// ---------------------------------------------------------------------------
uint8_t __fastcall hkStepsViewDraw(void* ctxVoid)
{
    if (!isActive() || diagDisabled(kDiagDisableStepsPaintOpt)) {
        return g_origStepsDraw(ctxVoid);
    }
    namespace R = off::StepsViewRenderer;
    namespace V = off::StepsView;

    auto* ctx = static_cast<uint8_t*>(ctxVoid);
    void* uiModel = at<void*>(ctx, R::uiModel);
    if (!uiModel) return 0;

    auto fnVisCount    = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.uiVisibleLaneCount);
    auto fnInitColors  = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.stepsInitColors);
    auto fnGetYBounds  = reinterpret_cast<void(__fastcall*)(void*, int32_t, void*, int32_t*, int32_t*)>(g_syms.geomGetLaneYBounds);
    auto fnRowToLane   = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.uiRowToLane);
    auto fnLaneRes     = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.getLaneStepResolution);
    auto fnIsTriplet   = reinterpret_cast<uint8_t(__fastcall*)(int32_t)>(g_syms.isTripletResolution);
    auto fnLaneSteps   = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.getLaneNrOfSteps);
    auto fnLaneMetrics = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, void*, int32_t*, double*)>(g_syms.geomGetLaneMetrics);
    auto fnGetStepRect = reinterpret_cast<int32_t*(__fastcall*)(void*, int32_t*, int32_t, int32_t)>(g_syms.stepsGetStepRect);
    auto fnIntersects  = reinterpret_cast<uint8_t(__fastcall*)(const int32_t*, const int32_t*)>(g_syms.urectIntersects);
    auto fnIsEmpty     = reinterpret_cast<uint8_t(__fastcall*)(const int32_t*)>(g_syms.urectIsEmpty);
    auto fnInsetUnif   = reinterpret_cast<void(__fastcall*)(int32_t*, int32_t)>(g_syms.urectInsetUniform);
    auto fnGetStep     = reinterpret_cast<uint8_t*(__fastcall*)(void*, int32_t, int32_t)>(g_syms.getStep);
    auto fnIsActive    = reinterpret_cast<uint8_t(__fastcall*)(const void*)>(g_syms.stepIsActive);
    auto fnAtPlayhead  = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t, int32_t)>(g_syms.geomIsStepAtPlayhead);
    auto fnIsDrawable  = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.geomIsDrawableStepHead);
    auto fnIsMuted     = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t)>(g_syms.uiIsLaneMutedOrDim);
    auto fnMakeBrush   = reinterpret_cast<void(__fastcall*)(void*, const void*, uint8_t)>(g_syms.ddMakeBrush);
    auto fnFillRect    = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, int32_t)>(g_syms.ddFillRect);
    auto fnStrokeRect  = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, int32_t)>(g_syms.ddStrokeRect);
    auto fnUBrushColor = reinterpret_cast<void(__fastcall*)(void*, const void*, uint8_t)>(g_syms.ubrushCtorColor);
    auto fnUBrushTheme = reinterpret_cast<void(__fastcall*)(void*, int32_t, uint8_t)>(g_syms.ubrushCtorTheme);
    auto fnUBrushDtor  = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.ubrushDtor);
    auto fnUPenCtor    = reinterpret_cast<void(__fastcall*)(void*, const void*, int32_t, uint8_t)>(g_syms.upenCtor);
    auto fnUPenDtor    = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.upenDtor);
    auto fnUColorDtor  = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.ucolorDtor);
    auto fnWrapRight   = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.geomIsWrapTieRight);
    auto fnWrapLeft    = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.geomIsWrapTieLeft);
    auto fnDrawWrapR   = reinterpret_cast<void(__fastcall*)(void*, const int32_t*)>(g_syms.geomDrawWrapRightTri);
    auto fnDrawWrapL   = reinterpret_cast<void(__fastcall*)(void*, const int32_t*)>(g_syms.geomDrawWrapLeftTri);
    auto fnCopyBase    = reinterpret_cast<void(__fastcall*)(void*, const void*)>(g_syms.fobjCopyBase);
    auto fnDrawTieDiv  = reinterpret_cast<void(__fastcall*)(void*, void*, int32_t, int32_t, uint8_t)>(g_syms.stepsDrawTieDividers);
    auto fnDrawProb    = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, uint8_t)>(g_syms.stepsDrawProbability);
    auto fnDrawOffset  = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, uint8_t, uint8_t, double)>(g_syms.stepsDrawOffset);
    auto fnDrawRepeats = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, uint8_t, uint8_t)>(g_syms.stepsDrawRepeats);
    auto fnDrawPlayhd  = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, uint8_t, uint8_t)>(g_syms.stepsDrawPlayhead);
    auto fnDrawMidiIn  = reinterpret_cast<void(__fastcall*)(void*, int32_t, int32_t, uint8_t, uint8_t)>(g_syms.stepsDrawMidiStepInput);
    auto fnActiveSProp = reinterpret_cast<uint8_t*(__fastcall*)(void*)>(g_syms.uiGetActiveStepProp);
    auto fnUFontCtor   = reinterpret_cast<void(__fastcall*)(void*, void*)>(g_syms.ufontCtor);
    auto fnMakeColor   = reinterpret_cast<void(__fastcall*)(uint64_t*, int32_t)>(g_syms.ddMakeColor);
    auto fnSetFont     = reinterpret_cast<void(__fastcall*)(void*, const void*)>(g_syms.ddSetFont);
    auto fnMeasureText = reinterpret_cast<int32_t(__fastcall*)(const void*, const void*)>(g_syms.ddMeasureText);
    auto fnDrawText    = reinterpret_cast<void(__fastcall*)(void*, const void*, const int32_t*, int32_t, uint8_t)>(g_syms.ddDrawText);
    auto fnDestroyFont = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.ddDestroyFont);
    auto fnFStrDtor    = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.fstringDtor);

    if (fnVisCount(uiModel) == 0) return 1;

    fnInitColors(ctx);

    uint8_t* view = at<uint8_t*>(ctx, R::view);
    uint8_t* midiInProv = at<uint8_t*>(view, V::midiInput);
    uint8_t hasMidiIn = midiInProv ? vcall<uint8_t>(midiInProv, vslot::MidiStepInput::active) : 0;

    const int32_t* clipRect = at<const int32_t*>(ctx, R::clipRect);
    void* pattern           = at<void*>(ctx, R::pattern);
    void* drawDev           = ctx + R::drawDevice;
    uint8_t* drawWrap       = at<uint8_t*>(ctx, R::drawWrapper);
    void* geomModel         = at<void*>(view, V::previewModel);
    if (!geomModel) geomModel = at<void*>(view, V::model);

    int32_t rowCount = fnVisCount(uiModel);
    for (int32_t rowIdx = 0; rowIdx < rowCount; ++rowIdx) {
        int32_t yTop = 0, yBot = 0;
        fnGetYBounds(view, rowIdx, uiModel, &yTop, &yBot);
        if (clipRect[1] >= yBot || yTop >= clipRect[3]) {
            rowCount = fnVisCount(uiModel);
            continue;
        }

        int32_t laneIdx = fnRowToLane(uiModel, rowIdx);
        at<int32_t>(ctx, R::laneIndex) = laneIdx;
        int32_t laneRes = fnLaneRes(pattern, laneIdx);
        uint8_t isTriplet = fnIsTriplet(laneRes);
        at<uint8_t>(ctx, R::isTriplet) = isTriplet;

        int32_t playheadStep = -1;
        if (at<uint8_t>(view, V::playheadVisible) != 0 &&
            at<uint8_t>(view, V::playheadRunning) != 0) {
            int32_t* phBeg = at<int32_t*>(view, V::playheadSteps + off::StdVector::begin);
            int32_t* phEnd = at<int32_t*>(view, V::playheadSteps + off::StdVector::end);
            int32_t  phCnt = (phBeg && phEnd >= phBeg) ? static_cast<int32_t>(phEnd - phBeg) : 0;
            playheadStep = (laneIdx >= 0 && laneIdx < phCnt) ? phBeg[laneIdx] : 0;
        }
        at<int32_t>(ctx, R::playheadStep) = playheadStep;

        int32_t midiInStep = -1;
        if (hasMidiIn) {
            void* prov = at<void*>(view, V::midiInput);
            midiInStep = vcall<int32_t>(prov, vslot::MidiStepInput::laneStep, laneIdx);
        }
        at<int32_t>(ctx, R::midiInStep) = midiInStep;

        int32_t laneNrOfSteps = fnLaneSteps(pattern, laneIdx);
        at<int32_t>(ctx, R::laneNrOfSteps) = laneNrOfSteps;

        // Build lane fill brush
        alignas(16) uint8_t colorObj[off::UColor::stackBuffer]{};
        alignas(16) uint8_t laneBrush[off::UBrush::size]{};
        void* colorProv = at<void*>(view, V::laneColors);
        uint8_t* colorRet = vcall<uint8_t*>(colorProv, vslot::LaneColors::laneColor, static_cast<void*>(colorObj), laneIdx);
        fnUBrushColor(laneBrush, colorRet + off::UColor::gtk, 0);
        fnUColorDtor(colorObj);

        auto drawOneStep = [&](int32_t stepIdx, int32_t stepRect[4]) {
            uint8_t* stepPtr = fnGetStep(pattern, laneIdx, stepIdx);
            uint8_t isActive = fnIsActive(stepPtr);
            uint8_t isPlayhd = fnAtPlayhead(pattern, laneIdx, stepIdx, playheadStep);

            if (!fnIsEmpty(stepRect)) {
                if (fnIsDrawable(pattern, laneIdx, stepIdx)) {
                    fnInsetUnif(stepRect, 1);
                    int32_t beatDiv = 4 - (isTriplet ? 1 : 0);
                    uint8_t beatParity = static_cast<uint8_t>(~(stepIdx / beatDiv) & 1);
                    uint8_t isMuted = fnIsMuted(uiModel, laneIdx);
                    uint16_t bgAlpha = (!isMuted || isActive)
                        ? static_cast<uint16_t>(26214)
                        : static_cast<uint16_t>(65535);
                    at<uint16_t>(ctx, R::beatColorOdd + off::Rgba16::alpha) = bgAlpha;
                    at<uint16_t>(ctx, R::beatColorEven + off::Rgba16::alpha) = bgAlpha;

                    alignas(16) uint8_t bgBrush[off::GtkBrush::size]{};
                    fnMakeBrush(bgBrush, ctx + (beatParity ? R::beatColorOdd : R::beatColorEven), 0);
                    setDeviceBrush(drawWrap, bgBrush);
                    fnFillRect(drawDev, stepRect, 2);

                    if (isActive) {
                        double vel = at<double>(stepPtr, off::Step::value);
                        uint16_t fgAlpha = static_cast<uint16_t>(
                            static_cast<int32_t>(static_cast<double>(static_cast<float>(vel * 0.6 + 0.4)) * 65535.0));
                        at<uint16_t>(laneBrush, off::UBrush::gtk + off::Rgba16::alpha) = fgAlpha;
                        setDeviceBrush(drawWrap, laneBrush + off::UBrush::gtk);
                        fnFillRect(drawDev, stepRect, 2);
                    }

                    uint8_t isSelected = 0;
                    void* previewMdl = at<void*>(view, V::previewModel);
                    void* mainMdl    = at<void*>(view, V::model);
                    if (!previewMdl && mainMdl &&
                        selectionIsStepSelected(static_cast<uint8_t*>(mainMdl) + off::PatternEditorModel::selection, laneIdx, stepIdx)) {
                        isSelected = 1;
                        if (!isActive) {
                            alignas(16) uint8_t penObj[off::UPen::size]{};
                            fnUPenCtor(penObj, ctx + R::selectColor, 2, 0);
                            setDevicePen(drawWrap, penObj + off::UPen::gtk);
                            int32_t r2[4] = { stepRect[0], stepRect[1], stepRect[2], stepRect[3] };
                            if (midiInStep == stepIdx) fnInsetUnif(r2, 2);
                            fnStrokeRect(drawDev, r2, 2);
                            fnUPenDtor(penObj);
                        } else {
                            alignas(16) uint8_t selBrush[off::UBrush::size]{};
                            fnUBrushTheme(selBrush, val::StepsViewRenderer::selectThemeBrush, 0);
                            at<uint16_t>(selBrush, off::UBrush::gtk + off::Rgba16::alpha) = val::StepsViewRenderer::selectAlpha;
                            setDeviceBrush(drawWrap, selBrush + off::UBrush::gtk);
                            int32_t r2[4] = { stepRect[0], stepRect[1], stepRect[2], stepRect[3] };
                            fnInsetUnif(r2, 2);
                            fnFillRect(drawDev, r2, 2);
                            fnUBrushDtor(selBrush);
                        }
                    }

                    if (fnWrapRight(pattern, laneIdx, stepIdx)) {
                        fnDrawWrapR(ctx + R::geom, stepRect);
                    } else if (fnWrapLeft(pattern, laneIdx, stepIdx)) {
                        fnDrawWrapL(ctx + R::geom, stepRect);
                    }

                    if (at<int32_t>(stepPtr, off::Step::tieLength) > 1) {
                        // drawTieDividers takes UBrush by value and destroys it internally.
                        alignas(16) uint8_t brushCopy[off::UBrush::size]{};
                        fnCopyBase(brushCopy, laneBrush);
                        std::memcpy(brushCopy + off::UBrush::gtk, laneBrush + off::UBrush::gtk, off::GtkBrush::dataSize);
                        *reinterpret_cast<void**>(brushCopy) = g_syms.ubrushVftable;
                        fnDrawTieDiv(ctx, brushCopy, rowIdx, stepIdx, isSelected);
                    }

                    double prob = at<double>(stepPtr, off::Step::probability);
                    if (prob < 1.0) {
                        fnDrawProb(ctx, stepRect, isActive);
                    }

                    double offset = at<double>(stepPtr, off::Step::offset);
                    if (offset != 0.0 && at<uint8_t>(view, V::hideOffsets) == 0) {
                        fnDrawOffset(ctx, stepRect, beatParity, isActive, offset);
                    }

                    if (at<int32_t>(stepPtr, off::Step::repeats) > 1) {
                        fnDrawRepeats(ctx, stepRect, beatParity, isActive);
                    }

                    if (isPlayhd) {
                        fnDrawPlayhd(ctx, stepRect, beatParity, isActive);
                    }

                    if (at<uint8_t>(view, V::showLabels) != 0 && isSelected) {
                        uint8_t* propWrap = fnActiveSProp(uiModel);
                        void* propObj = propWrap ? at<void*>(propWrap, off::PropertyRef::prop) : nullptr;
                        if (propObj) {
                            alignas(8) void* fstr[off::FString::sizeSmall / sizeof(void*)]{};
                            vcall<void>(propObj, vslot::StepProperty::valueText, static_cast<void*>(fstr), pattern, rowIdx, stepIdx); // +0x18

                            alignas(16) uint8_t lblBrush[off::UBrush::size]{};
                            fnUBrushTheme(lblBrush, val::StepsViewRenderer::labelThemeBrush, 0);
                            at<uint16_t>(lblBrush, off::UBrush::gtk + off::Rgba16::alpha) = val::StepsViewRenderer::labelAlpha;
                            setDeviceBrush(drawWrap, lblBrush + off::UBrush::gtk);

                            void* fm = *reinterpret_cast<void**>(g_syms.gFontManager);
                            void* fontRes = vcall<void*>(fm, vslot::FontManager::font, val::StepsViewRenderer::labelFont); // +0xE8
                            alignas(16) uint8_t fontBuf[off::UFont::size]{};
                            fnUFontCtor(fontBuf, fontRes);
                            uint64_t colorVal = 0;
                            fnMakeColor(&colorVal, val::StepsViewRenderer::labelTextColor);
                            at<uint64_t>(fontBuf, off::UFont::color) = colorVal;
                            fnSetFont(drawDev, fontBuf + off::UFont::gtk);

                            int32_t lblRect[4] = { stepRect[0], stepRect[3] - 15, stepRect[2], stepRect[3] };
                            fnFillRect(drawDev, lblRect, 2);

                            const void* txt = vcall<const void*>(static_cast<void*>(fstr), vslot::FString::text16); // +0x18
                            int32_t textW = fnMeasureText(fontBuf + off::UFont::gtk, txt);
                            if (textW <= stepRect[2] - stepRect[0]) {
                                const void* txt2 = vcall<const void*>(static_cast<void*>(fstr), vslot::FString::text16);
                                fnDrawText(drawDev, txt2, lblRect, 0, 0);
                            }

                            fnDestroyFont(fontBuf + off::UFont::gtk);
                            fnUColorDtor(fontBuf);
                            fnUBrushDtor(lblBrush);
                            fnFStrDtor(fstr);
                        }
                    }
                }
            }

            if (midiInStep == stepIdx) {
                fnDrawMidiIn(ctx, rowIdx, stepIdx, isActive, isPlayhd);
            }
        };

        if (laneNrOfSteps > 0) {
            int32_t s0 = 0;
            if (clipRect[0] > 0) {
                int32_t mSteps = 0;
                double  mWidth = 0.0;
                if (fnLaneMetrics(view, laneIdx, geomModel, &mSteps, &mWidth) && mSteps > 0 && mWidth > 0.0) {
                    int32_t est = static_cast<int32_t>(std::floor((static_cast<double>(clipRect[0]) / mWidth) * static_cast<double>(mSteps))) - 2;
                    s0 = std::clamp(est, 0, laneNrOfSteps - 1);
                    while (s0 > 0) {
                        int32_t probe[4]{};
                        fnGetStepRect(view, probe, rowIdx, s0);
                        if (probe[0] <= clipRect[0]) break;
                        s0 = std::max(0, s0 - 4);
                    }
                }
            }

            // Handle any tie that starts before s0 and extends across clipRect[0].
            if (s0 > 0) {
                int32_t coverHead = findCoveringTieHead(pattern, laneIdx, s0);
                if (coverHead >= 0 && coverHead < s0) {
                    int32_t stepRect[4]{};
                    fnGetStepRect(view, stepRect, rowIdx, coverHead);
                    if (stepRect[0] <= clipRect[2] && fnIntersects(clipRect, stepRect)) {
                        drawOneStep(coverHead, stepRect);
                    }
                }
                // Preserve MIDI step-input highlight if cursor sits on a tie interior < s0.
                if (midiInStep >= 0 && midiInStep < s0 && midiInStep != coverHead) {
                    int32_t mr[4]{};
                    fnGetStepRect(view, mr, rowIdx, midiInStep);
                    if (mr[0] <= clipRect[2] && fnIntersects(clipRect, mr)) {
                        uint8_t* st = fnGetStep(pattern, laneIdx, midiInStep);
                        fnDrawMidiIn(ctx, rowIdx, midiInStep, fnIsActive(st),
                                     fnAtPlayhead(pattern, laneIdx, midiInStep, playheadStep));
                    }
                }
            }

            for (int32_t stepIdx = s0; stepIdx < laneNrOfSteps; ++stepIdx) {
                int32_t stepRect[4]{};
                fnGetStepRect(view, stepRect, rowIdx, stepIdx);
                if (clipRect[2] < stepRect[0]) break;
                if (fnIntersects(clipRect, stepRect)) {
                    drawOneStep(stepIdx, stepRect);
                }
            }
        }

        fnUBrushDtor(laneBrush);
        rowCount = fnVisCount(uiModel);
    }

    return 1;
}

// ---------------------------------------------------------------------------
// PropertyViewRenderer::draw (RVA 0x3538580) — O(visible steps) start + fixed early break
// ---------------------------------------------------------------------------
uint8_t __fastcall hkPropertyViewDraw(void* ctxVoid, const int32_t* clipRect)
{
    if (!isActive() || diagDisabled(kDiagDisablePropPaintOpt)) {
        return g_origPropDraw(ctxVoid, clipRect);
    }
    namespace R = off::PropertyViewRenderer;
    namespace V = off::PropertyView;
    namespace P = vslot::StepProperty;

    auto* ctx  = static_cast<uint8_t*>(ctxVoid);
    auto* view = at<uint8_t*>(ctx, R::view);

    auto fnActiveProp    = reinterpret_cast<uint8_t*(__fastcall*)(void*)>(g_syms.uiGetActiveProp);
    auto fnSelLane       = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.uiGetSelectedLane);
    auto fnVisCount      = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.uiVisibleLaneCount);
    auto fnIsTriplet     = reinterpret_cast<uint8_t(__fastcall*)(int32_t)>(g_syms.isTripletResolution);
    auto fnGetGlobalPh   = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.playheadGetGlobalStep);
    auto fnGetLanePh     = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.playheadGetLaneStep);
    auto fnMakePen       = reinterpret_cast<void(__fastcall*)(void*, const void*, int32_t, uint8_t)>(g_syms.ddMakePen);
    auto fnDestroyPen    = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.upenDestroySimple);
    auto fnGetBounds     = reinterpret_cast<const int32_t*(__fastcall*)(void*)>(g_syms.uviewGetBounds);
    auto fnMoveTo        = reinterpret_cast<void(__fastcall*)(void*, const int32_t*)>(g_syms.ddMoveTo);
    auto fnLineTo        = reinterpret_cast<void(__fastcall*)(void*, const int32_t*)>(g_syms.ddLineTo);
    auto fnRectSimple    = reinterpret_cast<int32_t*(__fastcall*)(void*, int32_t*, int32_t, uint8_t)>(g_syms.propGetStepRectSimple);
    auto fnRectTied      = reinterpret_cast<int32_t*(__fastcall*)(void*, int32_t*, int32_t, uint8_t)>(g_syms.propGetStepRectTied);
    auto fnActivePat     = reinterpret_cast<void*(__fastcall*)(void*)>(g_syms.getActivePattern);
    auto fnFindActive    = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.findActiveLaneAtStep);
    auto fnIsEmpty       = reinterpret_cast<uint8_t(__fastcall*)(const int32_t*)>(g_syms.urectIsEmpty);
    auto fnIntersects    = reinterpret_cast<uint8_t(__fastcall*)(const int32_t*, const int32_t*)>(g_syms.urectIntersects);
    auto fnIsDrawable    = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.geomIsDrawableStepHead);
    auto fnInsetEdges    = reinterpret_cast<void(__fastcall*)(int32_t*, int32_t, int32_t, int32_t, int32_t)>(g_syms.urectInsetEdges);
    auto fnInsetUnif     = reinterpret_cast<void(__fastcall*)(int32_t*, int32_t)>(g_syms.urectInsetUniform);
    auto fnMakeBrush     = reinterpret_cast<void(__fastcall*)(void*, const void*, uint8_t)>(g_syms.ddMakeBrush);
    auto fnFillRect      = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, int32_t)>(g_syms.ddFillRect);
    auto fnStrokeRect    = reinterpret_cast<void(__fastcall*)(void*, const int32_t*, int32_t)>(g_syms.ddStrokeRect);
    auto fnUBrushColor   = reinterpret_cast<void(__fastcall*)(void*, const void*, uint8_t)>(g_syms.ubrushCtorColor);
    auto fnUBrushDtor    = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.ubrushDtor);
    auto fnUColorDtor    = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.ucolorDtor);
    auto fnWrapRight     = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.geomIsWrapTieRight);
    auto fnWrapLeft      = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t)>(g_syms.geomIsWrapTieLeft);
    auto fnDrawWrapR     = reinterpret_cast<void(__fastcall*)(void*, const int32_t*)>(g_syms.geomDrawWrapRightTri);
    auto fnDrawWrapL     = reinterpret_cast<void(__fastcall*)(void*, const int32_t*)>(g_syms.geomDrawWrapLeftTri);
    auto fnAtPlayhead    = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, int32_t, int32_t)>(g_syms.geomIsStepAtPlayhead);
    auto fnDrawLabel     = reinterpret_cast<void(__fastcall*)(void*)>(g_syms.propDrawLabelString);
    auto fnLaneMetrics   = reinterpret_cast<uint8_t(__fastcall*)(void*, int32_t, void*, int32_t*, double*)>(g_syms.geomGetLaneMetrics);
    auto fnLaneCount     = reinterpret_cast<int32_t(__fastcall*)(void*)>(g_syms.getLaneCount);
    auto fnLaneSteps     = reinterpret_cast<int32_t(__fastcall*)(void*, int32_t)>(g_syms.getLaneNrOfSteps);

    void* uiModel = at<void*>(view, V::uiModel);
    uint8_t* propWrap = fnActiveProp(uiModel);
    void* propIface = at<void*>(propWrap, off::PropertyRef::prop);
    at<void*>(ctx, R::property) = propIface;

    int32_t selectedLane = fnSelLane(uiModel);
    at<int32_t>(ctx, R::selectedLane) = selectedLane;

    uint8_t isLaneSpecific = vcall<uint8_t>(propIface, P::laneSpecific); // +0x08
    at<uint8_t>(ctx, R::laneSpecific) = isLaneSpecific;

    if (isLaneSpecific) {
        if (fnVisCount(uiModel) == 0 || selectedLane < 0) return 0;
        int32_t boundLane = vcall<int32_t>(propIface, P::boundLane); // +0x10
        if (boundLane != -1 && boundLane != selectedLane) return 0;
    }

    uint8_t isAutoOrCC = vcall<uint8_t>(propIface, P::isAutoOrCC); // +0x68
    uint8_t isStepProp = (isAutoOrCC == 0) ? 1 : 0;
    at<uint8_t>(ctx, R::stepProperty) = isStepProp;

    void* pattern = at<void*>(ctx, R::pattern);
    int32_t totalSteps = vcall<int32_t>(propIface, P::totalSteps, pattern, selectedLane); // +0x40
    at<int32_t>(ctx, R::totalSteps) = totalSteps;

    int32_t stepRes = vcall<int32_t>(propIface, P::resolution, pattern, selectedLane); // +0x48
    uint8_t isTriplet = fnIsTriplet(stepRes);

    int32_t playheadStep = -1;
    if (at<uint8_t>(view, V::playheadVisible) != 0 &&
        at<uint8_t>(view, V::playheadRunning) != 0) {
        if (!isLaneSpecific) {
            playheadStep = fnGetGlobalPh(view + V::playhead);
        } else {
            playheadStep = fnGetLanePh(view + V::playhead, selectedLane);
        }
    }
    at<int32_t>(ctx, R::playheadStep) = playheadStep;

    uint8_t* drawWrap = at<uint8_t*>(ctx, R::drawWrapper);
    void*    drawDev  = ctx + R::drawDevice;

    // Bipolar center line (e.g. Step Offset property)
    if (at<uint8_t>(static_cast<const void*>(propIface), off::StepProperty::bipolar) != 0) {
        alignas(16) uint8_t penBuf[off::GtkPen::sizeSmall]{};
        fnMakePen(penBuf, view + V::centerLine, 1, 0);
        setDevicePen(drawWrap, penBuf);
        fnDestroyPen(penBuf + off::GtkPen::handle);

        const int32_t* bounds = fnGetBounds(view);
        int32_t midY = static_cast<int32_t>(std::round(
            static_cast<double>(bounds[3] - bounds[1]) * 0.5 + static_cast<double>(bounds[1])));
        int32_t pt[2] = { 0, midY };
        fnMoveTo(drawDev, pt);
        int32_t lastRect[4]{};
        fnRectSimple(view, lastRect, totalSteps - 1, 0);
        pt[0] = lastRect[2];
        pt[1] = midY;
        fnLineTo(drawDev, pt);
    }

    at<int32_t>(ctx, R::stepIndex) = 0;
    if (totalSteps <= 0) return 1;

    void* model = at<void*>(view, V::model);
    int32_t* curStepRect = reinterpret_cast<int32_t*>(ctx + R::stepRect);

    auto drawOneStep = [&](int32_t stepIdx) -> bool {
        at<int32_t>(ctx, R::stepIndex) = stepIdx;

        int32_t laneIdx = -1;
        if (vcall<uint8_t>(propIface, P::isAutoOrCC) == 0) {
            if (at<int32_t>(static_cast<const void*>(model), off::PatternEditorModel::melodicMode) == 1) {
                void* activePat = fnActivePat(model);
                laneIdx = fnFindActive(activePat, stepIdx);
                if (laneIdx < 0) laneIdx = fnSelLane(uiModel);
            } else {
                laneIdx = fnSelLane(uiModel);
            }
        } else if (isLaneSpecific) {
            laneIdx = vcall<int32_t>(propIface, P::boundLane); // +0x10
        }
        at<int32_t>(ctx, R::laneIndex) = laneIdx;

        int32_t tmpRect[4]{};
        if (!isStepProp) {
            fnRectSimple(view, tmpRect, stepIdx, 0);
        } else {
            fnRectTied(view, tmpRect, stepIdx, 0);
        }
        std::memcpy(curStepRect, tmpRect, sizeof(tmpRect));

        if (fnIsEmpty(curStepRect)) return true;
        // Fixed early break (native nested this inside intersects(), making it dead code).
        if (clipRect[2] < curStepRect[0]) return false;
        if (!fnIntersects(clipRect, curStepRect)) return true;

        if (!isStepProp || fnIsDrawable(pattern, laneIdx, stepIdx)) {
            int32_t beatDiv = static_cast<int32_t>((isTriplet ^ 1u) + 3u);
            uint8_t beatParity = static_cast<uint8_t>(~(stepIdx / beatDiv) & 1);
            at<uint8_t>(ctx, R::beatParity) = beatParity;

            uint8_t isActive = vcall<uint8_t>(propIface, P::isActive, pattern, laneIdx, stepIdx); // +0x58
            at<uint8_t>(ctx, R::stepActive) = isActive;

            fnInsetEdges(curStepRect, 1, 1, 1, 0);

            alignas(16) uint8_t bgBrush[off::GtkBrush::size]{};
            fnMakeBrush(bgBrush, view + (beatParity ? V::beatColorOdd : V::beatColorEven), 0);
            setDeviceBrush(drawWrap, bgBrush);
            fnFillRect(drawDev, curStepRect, 2);

            if (isActive) {
                alignas(16) uint8_t colorObj[off::UColor::stackBuffer]{};
                alignas(16) uint8_t fgBrush[off::UBrush::size]{};
                void* colorProv = at<void*>(view, V::colors);
                vcall<void*>(colorProv, vslot::PropertyColors::laneColor, static_cast<void*>(colorObj), laneIdx, isLaneSpecific); // +0x18
                fnUBrushColor(fgBrush, colorObj + off::UColor::gtk, 0);
                double normVal = vcall<double>(propIface, P::normValue, pattern, laneIdx, stepIdx); // +0x60
                uint16_t fgAlpha = static_cast<uint16_t>(
                    static_cast<int32_t>(static_cast<double>(static_cast<float>(normVal * 0.6 + 0.4)) * 65535.0));
                at<uint16_t>(fgBrush, off::UBrush::gtk + off::Rgba16::alpha) = fgAlpha;
                setDeviceBrush(drawWrap, fgBrush + off::UBrush::gtk);
                fnFillRect(drawDev, curStepRect, 2);
                fnUBrushDtor(fgBrush);
                fnUColorDtor(colorObj);
            }

            if (isStepProp) {
                if (fnWrapRight(pattern, laneIdx, stepIdx)) {
                    fnDrawWrapR(ctx + R::geom, curStepRect);
                } else if (fnWrapLeft(pattern, laneIdx, stepIdx)) {
                    fnDrawWrapL(ctx + R::geom, curStepRect);
                }
            }

            bool phMatch = (playheadStep >= 0 && playheadStep == stepIdx) ||
                           (isStepProp && fnAtPlayhead(pattern, laneIdx, stepIdx, playheadStep));
            if (phMatch) {
                const uint8_t* colBase = isActive
                    ? (view + V::playheadActive)
                    : (view + (beatParity ? V::playheadOdd : V::playheadEven));
                alignas(16) uint8_t penBuf[off::GtkPen::sizeSmall]{};
                fnMakePen(penBuf, colBase + off::UColor::gtk, 1, 0);
                at<int32_t>(penBuf, off::GtkPen::width) = 2;
                setDevicePen(drawWrap, penBuf);
                int32_t pr[4] = { curStepRect[0], curStepRect[1], curStepRect[2], curStepRect[3] };
                fnInsetUnif(pr, 1);
                fnStrokeRect(drawDev, pr, 2);
                fnDestroyPen(penBuf + off::GtkPen::handle);
            }

            fnDrawLabel(ctx);
        }
        return true;
    };

    // O(1) starting step estimate from clipRect[0]
    int32_t s0 = 0;
    if (clipRect[0] > 0) {
        int32_t metricsLane = isLaneSpecific ? selectedLane : -1;
        int32_t mSteps = 0;
        double  mWidth = 0.0;
        if (fnLaneMetrics(view, metricsLane, model, &mSteps, &mWidth) && mSteps > 0 && mWidth > 0.0) {
            int32_t est = static_cast<int32_t>(std::floor((static_cast<double>(clipRect[0]) / mWidth) * static_cast<double>(mSteps))) - 2;
            s0 = std::clamp(est, 0, totalSteps - 1);
            while (s0 > 0) {
                int32_t probe[4]{};
                fnRectSimple(view, probe, s0, 0);
                if (!fnIsEmpty(probe) && probe[0] <= clipRect[0]) break;
                s0 = std::max(0, s0 - 4);
            }
        }
    }

    // Handle any covering tie head(s) < s0 that span across clipRect[0].
    if (s0 > 0 && isStepProp) {
        if (at<int32_t>(static_cast<const void*>(model), off::PatternEditorModel::melodicMode) == 1) {
            // Melodic mode: check all lanes at s0 so polyphonic overlapping ties are never missed.
            int32_t nLanes = fnLaneCount(pattern);
            std::vector<int32_t> heads;
            for (int32_t l = 0; l < nLanes; ++l) {
                if (s0 >= fnLaneSteps(pattern, l)) continue;
                int32_t h = findCoveringTieHead(pattern, l, s0);
                if (h >= 0 && h < s0) heads.push_back(h);
            }
            if (!heads.empty()) {
                std::sort(heads.begin(), heads.end());
                heads.erase(std::unique(heads.begin(), heads.end()), heads.end());
                for (int32_t h : heads) drawOneStep(h);
            }
        } else if (selectedLane >= 0 && s0 < fnLaneSteps(pattern, selectedLane)) {
            int32_t coverHead = findCoveringTieHead(pattern, selectedLane, s0);
            if (coverHead >= 0 && coverHead < s0) {
                drawOneStep(coverHead);
            }
        }
    }

    for (int32_t stepIdx = s0; stepIdx < totalSteps; ++stepIdx) {
        if (!drawOneStep(stepIdx)) break;
    }

    return 1;
}

// =======================================================================================================================
// Fast playback
// =======================================================================================================================

using StepLoopFn = void (__fastcall*)(PlaybackLoopCtx* ctx, void* pattern);
StepLoopFn g_origStepLoop = nullptr;

inline double computeActualTime(PlaybackLoopCtx* ctx, void* pattern, int32_t step, int32_t dir,
                                double loopBase, StepPlayInfo& info)
{
    auto fnGetStepInfo   = reinterpret_cast<StepPlayInfo*(__fastcall*)(void*, StepPlayInfo*, int32_t, int32_t, int32_t)>(g_syms.getStepInfoForPlayback);
    auto fnGetAutoActual = reinterpret_cast<double(__fastcall*)(void*, int32_t, int32_t, int32_t)>(g_syms.getAutoActualPos);
    auto fnGetCCActual   = reinterpret_cast<double(__fastcall*)(void*, int32_t)>(g_syms.getCCActualPos);

    if (ctx->kind == 0) {
        fnGetStepInfo(pattern, &info, ctx->laneIdx, step, dir);
        return info.onsetInLoop + loopBase;
    }
    if (ctx->kind == 1) {
        info.onsetInLoop = fnGetAutoActual(pattern, step, dir, ctx->boundStepLaneIdx);
        return info.onsetInLoop + loopBase;
    }
    if (ctx->kind == 2) {
        info.onsetInLoop = fnGetCCActual(pattern, step);
        return info.onsetInLoop + loopBase;
    }
    info.onsetInLoop = 0.0;
    return loopBase;
}

inline double computeUnswungTime(PlaybackLoopCtx* ctx, void* pattern, int32_t step, double loopBase)
{
    auto fnStepUnswung = reinterpret_cast<double(__fastcall*)(void*, int32_t, int32_t)>(g_syms.getStepUnswungPos);
    auto fnAutoUnswung = reinterpret_cast<double(__fastcall*)(void*, int32_t, int32_t)>(g_syms.getAutoUnswungPos);
    auto fnCCUnswung   = reinterpret_cast<double(__fastcall*)(void*, int32_t)>(g_syms.getCCUnswungPos);

    if (ctx->kind == 0) return fnStepUnswung(pattern, ctx->laneIdx, step) + loopBase;
    if (ctx->kind == 1) return fnAutoUnswung(pattern, step, ctx->boundStepLaneIdx) + loopBase;
    if (ctx->kind == 2) return fnCCUnswung(pattern, step) + loopBase;
    return loopBase;
}

void __fastcall hkPatternPlaybackStepLoop(PlaybackLoopCtx* ctx, void* pattern)
{
    if (!isActive() || diagDisabled(kDiagDisablePlaybackOpt) || !ctx || !pattern) {
        g_origStepLoop(ctx, pattern);
        return;
    }

    const int32_t N       = ctx->laneNrOfSteps;
    const double  loopLen = ctx->laneLoopLenPPQ;
    const double  sliceS  = ctx->sliceStartPPQ;
    const double  sliceE  = ctx->sliceEndPPQ;
    const double  evLen   = ctx->eventLenPPQ;

    if (!loopStartApplicable(N, loopLen, sliceS, sliceE)) {
        g_origStepLoop(ctx, pattern);
        return;
    }

    auto fnEmitStep    = reinterpret_cast<void(__fastcall*)(PlaybackLoopCtx*, int32_t, StepPlayInfo*, double, int32_t)>(g_syms.emitStep);
    auto fnLaneGetStep = reinterpret_cast<uint8_t*(__fastcall*)(void*, int32_t)>(g_syms.stepLaneGetStep);
    auto fnAutoGetStep = reinterpret_cast<uint8_t*(__fastcall*)(void*, int32_t)>(g_syms.autoCCLaneGetStep);

    LoopPos pos = computeLoopStart(N, loopLen, sliceS, ctx->playDirection);
    int32_t& loopIdx = pos.loopIdx;
    int32_t& dir     = pos.dir;
    double&  loopBase = pos.loopBase;
    const int32_t s0 = pos.step;

    // If s0 > 0 on a StepLane, check whether s0 sits inside a tie whose head h < s0 in the current loop.
    // A tied step with repeats >= 2 can emit repeat notes well after its head step.
    if (ctx->kind == 0 && s0 > 0 && ctx->stepLane) {
        int32_t storageS0 = storageIndex(s0, N, dir);
        const uint8_t* st = fnLaneGetStep(ctx->stepLane, storageS0);
        if (st) {
            int32_t tieLen = at<int32_t>(st, off::Step::tieLength);
            if (tieLen >= 2) {
                int32_t tieIdx = at<int32_t>(st, off::Step::tieIndex);
                int32_t head = tieHeadStep(s0, tieLen, tieIdx, dir);
                if (head >= 0 && head < s0) {
                    StepPlayInfo hInfo{};
                    double hActual = computeActualTime(ctx, pattern, head, dir, loopBase, hInfo);
                    if (loopIdx == 0 && head == 0) {
                        clampNegativeOnset(0, hInfo, hActual);
                    }
                    if (hActual < sliceE) {
                        double hUnswung = computeUnswungTime(ctx, pattern, head, loopBase);
                        if (hUnswung < evLen) {
                            int32_t hStorage = storageIndex(head, N, dir);
                            fnEmitStep(ctx, hStorage, &hInfo, hActual, dir);
                        }
                    }
                }
            }
        }
    }

    int32_t step = s0;
    StepPlayInfo info{};
    double actual = computeActualTime(ctx, pattern, step, dir, loopBase, info);
    if (loopIdx == 0 && step == 0) {
        clampNegativeOnset(ctx->kind, info, actual);
    }

    while (actual < sliceE) {
        double unswung = computeUnswungTime(ctx, pattern, step, loopBase);
        if (evLen <= unswung) return;

        int32_t storageIdx = storageIndex(step, N, dir);
        if (ctx->kind == 0) {
            fnEmitStep(ctx, storageIdx, &info, actual, dir);
        } else if (ctx->kind == 1) {
            if (sliceS <= actual) {
                const uint8_t* st = fnAutoGetStep(ctx->autoLane, storageIdx);
                vcall<void>(ctx->eventCreator, vslot::EventCreator::emitAuto, at<uint8_t>(st, off::LaneEntry::state), actual,
                            at<double>(st, off::LaneEntry::value));
            }
        } else if (ctx->kind == 2) {
            if (sliceS <= actual) {
                const uint8_t* st = fnAutoGetStep(ctx->ccLane, storageIdx);
                vcall<void>(ctx->eventCreator, vslot::EventCreator::emitCC, at<uint8_t>(st, off::LaneEntry::state), actual,
                            ctx->pitchOrCC, at<double>(st, off::LaneEntry::value));
            }
        }

        pos.step = step;
        advanceLoopStep(pos, N, loopLen, ctx->playDirection);
        step = pos.step;

        actual = computeActualTime(ctx, pattern, step, dir, loopBase, info);
    }
}

} // namespace

// =======================================================================================================================
// Install
// =======================================================================================================================

bool installStepCap(int32_t cap)
{
    {
        std::lock_guard<std::mutex> lk(g_patchMtx);
        loadPatchRows();
        for (size_t i = 0; i < g_staticRows.size(); ++i) {
            const Touchpoint& r = *g_staticRows[i];
            int h = g_host->patchSymbol(g_host, r.expect, static_cast<int32_t>(r.value), r.bytes, r.patched, r.nbytes);
            if (h <= 0) {
                g_host->log(g_host, CU_LOG_ERROR, "static patchSymbol(%s + 0x%x) failed: rc=%d",
                            r.expect, static_cast<int32_t>(r.value), h);
                revertAllPatchesLocked();
                return false;
            }
            g_staticHandles[i] = h;
        }
        if (!installInitialDynPatchesLocked(cap)) {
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
                g_staticRows.size(), g_dynRows.size(), cap);
    return true;
}

void revertStepCap()
{
    std::lock_guard<std::mutex> lk(g_patchMtx);
    revertAllPatchesLocked();
}

bool setStepCap(int32_t newCap)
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

bool installSelectionStore()
{
    if (!hookSym("StepSelection::selectStep",         (void*)&hkSelectStep,         (void**)&g_origSelectStep))        return false;
    if (!hookSym("StepSelection::deselectStep",       (void*)&hkDeselectStep,       (void**)&g_origDeselectStep))      return false;
    if (!hookSym("StepSelection::isStepSelected",     (void*)&hkIsStepSelected,     (void**)&g_origIsStepSelected))    return false;
    if (!hookSym("StepSelection::hasSelectedInLane",  (void*)&hkHasSelectedInLane,  (void**)&g_origHasSelectedInLane)) return false;
    if (!hookSym("StepSelection::getSelectionEnd",    (void*)&hkGetSelectionEnd,    (void**)&g_origGetSelectionEnd))   return false;
    if (!hookSym("StepSelection::getSelectionStart",  (void*)&hkGetSelectionStart,  (void**)&g_origGetSelectionStart)) return false;
    if (!hookSym("StepSelection::nudgeSelection",     (void*)&hkNudgeSelection,     (void**)&g_origNudgeSelection))    return false;
    if (!hookSym("StepSelection::shiftSelectionDown", (void*)&hkShiftSelectionDown, (void**)&g_origShiftSelDown))      return false;

    g_host->log(g_host, CU_LOG_INFO, "selection initialized (8 multi-key chunked StepSelection hooks)");
    return true;
}

bool installTieGuard(LaneResizeFn fn)
{
    g_laneResize = fn;
    if (!fn) return false;
    int rc = hookRow(g_host, "Pattern::resizeLaneRepairTies", (void*)&hkResizeLane, (void**)&g_origResizeLane);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_ERROR, "hookSymbol(Pattern::resizeLaneRepairTies) failed: rc=%d", rc);
        return false;
    }
    return true;
}

bool installFastPaint()
{
    if (!hookSym("StepsViewRenderer::draw",    (void*)&hkStepsViewDraw,    (void**)&g_origStepsDraw)) return false;
    if (!hookSym("PropertyViewRenderer::draw", (void*)&hkPropertyViewDraw, (void**)&g_origPropDraw))  return false;

    g_host->log(g_host, CU_LOG_INFO, "paint optimizations initialized (StepsView + PropertyView O(1) start)");
    return true;
}

bool installFastPlayback()
{
    int rc = hookRow(g_host, "PatternPlayback::stepLoop", (void*)&hkPatternPlaybackStepLoop, (void**)&g_origStepLoop);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_ERROR, "hookSymbol(PatternPlayback::stepLoop) failed: rc=%d", rc);
        return false;
    }
    g_host->log(g_host, CU_LOG_INFO, "playback optimization initialized (PatternPlayback::stepLoop O(1) start)");
    return true;
}

} // namespace currentern::cubase
