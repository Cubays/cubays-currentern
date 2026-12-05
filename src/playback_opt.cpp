#include "currentern.h"

#include <algorithm>
#include <cmath>

namespace currentern {

namespace {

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

inline void clampNegativeOnset(int32_t kind, StepPlayInfo& info, double& actual)
{
    if (actual < 0.0) {
        if (kind == 0) {
            info.stepDur += actual;
            info.tieDur  += actual;
            info.onsetInLoop = 0.0;
        }
        actual = 0.0;
    }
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

    if (N <= 0 || loopLen <= 0.0 || sliceS < 0.0 || sliceS >= sliceE) {
        g_origStepLoop(ctx, pattern);
        return;
    }

    auto fnEmitStep    = reinterpret_cast<void(__fastcall*)(PlaybackLoopCtx*, int32_t, StepPlayInfo*, double, int32_t)>(g_syms.emitStep);
    auto fnLaneGetStep = reinterpret_cast<uint8_t*(__fastcall*)(void*, int32_t)>(g_syms.stepLaneGetStep);
    auto fnAutoGetStep = reinterpret_cast<uint8_t*(__fastcall*)(void*, int32_t)>(g_syms.autoCCLaneGetStep);

    int32_t loopIdx = static_cast<int32_t>(static_cast<uint32_t>(sliceS / loopLen));
    int32_t dir     = (ctx->playDirection == 2) ? (loopIdx & 1) : ctx->playDirection;
    double  loopBase = static_cast<double>(loopIdx) * loopLen;

    // Effective step duration derived directly from loopLen / N so Fit-to-Pattern-Length stays exact.
    const double effStepDur = loopLen / static_cast<double>(N);
    int32_t f  = static_cast<int32_t>(std::floor((sliceS - loopBase) / effStepDur));
    // Margin of 3 steps covers max combined swing (+1) + lane/step offsets (+1) + untied step repeats (+1).
    int32_t s0 = std::clamp(f - 3, 0, N - 1);

    // If s0 > 0 on a StepLane, check whether s0 sits inside a tie whose head h < s0 in the current loop.
    // A tied step with repeats >= 2 can emit repeat notes well after its head step.
    if (ctx->kind == 0 && s0 > 0 && ctx->stepLane) {
        int32_t storageS0 = (dir == 1) ? (N - 1 - s0) : s0;
        const uint8_t* st = fnLaneGetStep(ctx->stepLane, storageS0);
        if (st) {
            int32_t tieLen = *reinterpret_cast<const int32_t*>(st + 0x38);
            if (tieLen >= 2) {
                int32_t tieIdx = *reinterpret_cast<const int32_t*>(st + 0x3C);
                int32_t head = (dir == 1)
                    ? (s0 - (tieLen - 1 - tieIdx))
                    : (s0 - tieIdx);
                if (head >= 0 && head < s0) {
                    StepPlayInfo hInfo{};
                    double hActual = computeActualTime(ctx, pattern, head, dir, loopBase, hInfo);
                    if (loopIdx == 0 && head == 0) {
                        clampNegativeOnset(0, hInfo, hActual);
                    }
                    if (hActual < sliceE) {
                        double hUnswung = computeUnswungTime(ctx, pattern, head, loopBase);
                        if (hUnswung < evLen) {
                            int32_t hStorage = (dir == 1) ? (N - 1 - head) : head;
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

        int32_t storageIdx = (dir == 1) ? (N - 1 - step) : step;
        if (ctx->kind == 0) {
            fnEmitStep(ctx, storageIdx, &info, actual, dir);
        } else if (ctx->kind == 1) {
            if (sliceS <= actual) {
                const uint8_t* st = fnAutoGetStep(ctx->autoLane, storageIdx);
                auto fnEmitAuto = reinterpret_cast<void(__fastcall*)(void*, uint8_t, double, double)>(
                    (*reinterpret_cast<void***>(ctx->eventCreator))[0x10 / 8]);
                fnEmitAuto(ctx->eventCreator, st[0], actual, *reinterpret_cast<const double*>(st + 8));
            }
        } else if (ctx->kind == 2) {
            if (sliceS <= actual) {
                const uint8_t* st = fnAutoGetStep(ctx->ccLane, storageIdx);
                auto fnEmitCC = reinterpret_cast<void(__fastcall*)(void*, uint8_t, double, int32_t, double)>(
                    (*reinterpret_cast<void***>(ctx->eventCreator))[0x18 / 8]);
                fnEmitCC(ctx->eventCreator, st[0], actual, ctx->pitchOrCC, *reinterpret_cast<const double*>(st + 8));
            }
        }

        ++step;
        if (step >= N) {
            ++loopIdx;
            step = 0;
            loopBase = static_cast<double>(loopIdx) * loopLen;
            if (ctx->playDirection == 2) {
                dir = loopIdx & 1;
            }
        }

        actual = computeActualTime(ctx, pattern, step, dir, loopBase, info);
    }
}

} // namespace

bool initPlaybackOpt()
{
    int rc = g_host->hookSymbol(g_host, "PatternPlayback::stepLoop",
                                (void*)&hkPatternPlaybackStepLoop, (void**)&g_origStepLoop);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_ERROR, "hookSymbol(PatternPlayback::stepLoop) failed: rc=%d", rc);
        return false;
    }
    g_host->log(g_host, CU_LOG_INFO, "playback optimization initialized (PatternPlayback::stepLoop O(1) start)");
    return true;
}

} // namespace currentern
