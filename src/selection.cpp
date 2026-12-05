#include "currentern.h"

#include <intrin.h>
#include <utility>
#include <vector>

namespace currentern {

namespace {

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

inline RbNode* rbNext(RbNode* n)
{
    if (!n->right->isNil) {
        n = n->right;
        while (!n->left->isNil) n = n->left;
        return n;
    }
    RbNode* p = n->parent;
    while (!p->isNil && n == p->right) {
        n = p;
        p = p->parent;
    }
    return p;
}

inline int32_t encodeKey(int32_t lane, int32_t step)
{
    return lane + ((step >> 7) * 0x10000);
}

inline int32_t decodeLane(int32_t key)
{
    return key & 0xFFFF;
}

inline int32_t decodeChunk(int32_t key)
{
    return key >> 16;
}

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
    if (!sel || !sel->head || sel->size == 0 || lane < 0 || lane > 0xFFFF ||
        step < 0 || step >= kMaxSelectionSteps) {
        return 0;
    }
    int32_t key = encodeKey(lane, step);
    uint32_t bit = (uint32_t)(step & 0x7F);
    RbNode* cur = sel->head->parent;
    while (!cur->isNil) {
        if (key < cur->key) {
            cur = cur->left;
        } else if (cur->key < key) {
            cur = cur->right;
        } else {
            return static_cast<uint8_t>((cur->bits[bit >> 6] >> (bit & 63u)) & 1ull);
        }
    }
    return 0;
}

uint8_t __fastcall hkHasSelectedInLane(RbTree* sel, int32_t lane)
{
    if (!isActive()) return g_origHasSelectedInLane(sel, lane);
    if (!sel || !sel->head || sel->size == 0 || lane < 0 || lane > 0xFFFF) return 0;
    RbNode* maxNode = sel->head->right;
    if (!maxNode || maxNode->isNil) return 0;
    int32_t maxChunk = decodeChunk(maxNode->key);
    if (maxChunk < 0) return 0;

    // Adaptive: probe per-chunk when chunk range is small (fast path: maxChunk == 0 -> 1 lookup),
    // otherwise walk the small tree directly (avoids 128 probes when only 1 high step is selected).
    if ((uint64_t)(maxChunk + 1) <= sel->size) {
        for (int32_t c = 0; c <= maxChunk; ++c) {
            int32_t key = lane + c * 0x10000;
            RbNode* cur = sel->head->parent;
            while (!cur->isNil) {
                if (key < cur->key) {
                    cur = cur->left;
                } else if (cur->key < key) {
                    cur = cur->right;
                } else {
                    if (cur->bits[0] != 0 || cur->bits[1] != 0) return 1;
                    break;
                }
            }
        }
        return 0;
    }

    for (RbNode* n = sel->head->left; n != sel->head; n = rbNext(n)) {
        if (decodeLane(n->key) == lane && (n->bits[0] != 0 || n->bits[1] != 0)) {
            return 1;
        }
    }
    return 0;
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

        alignas(8) uint8_t tieView[16]{};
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

        alignas(8) uint8_t tieView[16]{};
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

    int32_t delta = ((int32_t)((left & 1u) ^ 1u) * 2) - 1; // left==0 -> +1, left==1 -> -1
    int32_t laneCount = fnLaneCount(pat);

    std::vector<std::pair<int32_t, int32_t>> kept;
    kept.reserve(64);

    for (RbNode* n = sel->head->left; n != sel->head; n = rbNext(n)) {
        if (n->bits[0] == 0 && n->bits[1] == 0) continue;
        int32_t lane  = decodeLane(n->key);
        int32_t chunk = decodeChunk(n->key);
        if (lane < 0 || lane >= laneCount || chunk < 0) continue;

        void* stepLane = fnGetStepLane(pat, lane);
        auto* vec = static_cast<char**>(stepLane);
        int32_t laneLen = (vec[0] && vec[1] >= vec[0]) ? static_cast<int32_t>((vec[1] - vec[0]) / 0x50) : 0;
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

                int32_t newStep = (step + delta + laneLen) % laneLen;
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

uint8_t __fastcall selectionIsStepSelected(void* sel, int32_t lane, int32_t step)
{
    return hkIsStepSelected(static_cast<RbTree*>(sel), lane, step);
}

bool initSelection()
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

} // namespace currentern
