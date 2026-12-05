#include "currentern.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace currentern {

namespace {

using StepsDrawFn = uint8_t (__fastcall*)(void* ctx);
using PropDrawFn  = uint8_t (__fastcall*)(void* ctx, const int32_t* clipRect);

StepsDrawFn g_origStepsDraw = nullptr;
PropDrawFn  g_origPropDraw  = nullptr;

// Resolve virtual-base IDrawDevice pointer from Cubase's draw wrapper object.
inline void* resolveDrawDevice(uint8_t* drawWrap)
{
    uint8_t* sub = drawWrap + 8;
    const uint8_t* vbtable = *reinterpret_cast<const uint8_t* const*>(sub);
    int32_t disp = *reinterpret_cast<const int32_t*>(vbtable + 8);
    return sub + disp;
}

inline void setDeviceBrush(uint8_t* drawWrap, const void* brushData)
{
    void* dev = resolveDrawDevice(drawWrap);
    auto fn = reinterpret_cast<void(__fastcall*)(void*, const void*)>(
        (*reinterpret_cast<void***>(dev))[0x98 / 8]);
    fn(dev, brushData);
}

inline void setDevicePen(uint8_t* drawWrap, const void* penData)
{
    void* dev = resolveDrawDevice(drawWrap);
    auto fn = reinterpret_cast<void(__fastcall*)(void*, const void*)>(
        (*reinterpret_cast<void***>(dev))[0x80 / 8]);
    fn(dev, penData);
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
    if (!st || *reinterpret_cast<const int32_t*>(st + 0x38) < 2) return -1;

    alignas(8) uint8_t tv[16]{};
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
// StepsViewRenderer::draw (RVA 0x352E340) — O(visible steps) start
// ---------------------------------------------------------------------------
uint8_t __fastcall hkStepsViewDraw(void* ctxVoid)
{
    if (!isActive() || diagDisabled(kDiagDisableStepsPaintOpt)) {
        return g_origStepsDraw(ctxVoid);
    }

    auto* ctx = static_cast<uint8_t*>(ctxVoid);
    void* uiModel = *reinterpret_cast<void**>(ctx + 0x08);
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

    uint8_t* view = *reinterpret_cast<uint8_t**>(ctx + 0x00);
    uint8_t* midiInProv = *reinterpret_cast<uint8_t**>(view + 0x60);
    uint8_t hasMidiIn = midiInProv ? vcall<uint8_t>(midiInProv, 0) : 0;

    const int32_t* clipRect = *reinterpret_cast<const int32_t**>(ctx + 0xA8);
    void* pattern           = *reinterpret_cast<void**>(ctx + 0xB0);
    void* drawDev           = ctx + 0x98;
    uint8_t* drawWrap       = *reinterpret_cast<uint8_t**>(ctx + 0x40);
    void* geomModel         = *reinterpret_cast<void**>(view + 0xB0);
    if (!geomModel) geomModel = *reinterpret_cast<void**>(view + 0x50);

    int32_t rowCount = fnVisCount(uiModel);
    for (int32_t rowIdx = 0; rowIdx < rowCount; ++rowIdx) {
        int32_t yTop = 0, yBot = 0;
        fnGetYBounds(view, rowIdx, uiModel, &yTop, &yBot);
        if (clipRect[1] >= yBot || yTop >= clipRect[3]) {
            rowCount = fnVisCount(uiModel);
            continue;
        }

        int32_t laneIdx = fnRowToLane(uiModel, rowIdx);
        *reinterpret_cast<int32_t*>(ctx + 0x190) = laneIdx;
        int32_t laneRes = fnLaneRes(pattern, laneIdx);
        uint8_t isTriplet = fnIsTriplet(laneRes);
        *reinterpret_cast<uint8_t*>(ctx + 0x194) = isTriplet;

        int32_t playheadStep = -1;
        if (*reinterpret_cast<uint8_t*>(view + 0xA0) != 0 &&
            *reinterpret_cast<uint8_t*>(view + 0xA1) != 0) {
            int32_t* phBeg = *reinterpret_cast<int32_t**>(view + 0x78);
            int32_t* phEnd = *reinterpret_cast<int32_t**>(view + 0x80);
            int32_t  phCnt = (phBeg && phEnd >= phBeg) ? static_cast<int32_t>(phEnd - phBeg) : 0;
            playheadStep = (laneIdx >= 0 && laneIdx < phCnt) ? phBeg[laneIdx] : 0;
        }
        *reinterpret_cast<int32_t*>(ctx + 0x198) = playheadStep;

        int32_t midiInStep = -1;
        if (hasMidiIn) {
            void* prov = *reinterpret_cast<void**>(view + 0x60);
            midiInStep = vcall<int32_t>(prov, 1, laneIdx);
        }
        *reinterpret_cast<int32_t*>(ctx + 0x19C) = midiInStep;

        int32_t laneNrOfSteps = fnLaneSteps(pattern, laneIdx);
        *reinterpret_cast<int32_t*>(ctx + 0x1A0) = laneNrOfSteps;

        // Build lane fill brush
        alignas(16) uint8_t colorObj[32]{};
        alignas(16) uint8_t laneBrush[40]{};
        void* colorProv = *reinterpret_cast<void**>(view + 0xA8);
        uint8_t* colorRet = vcall<uint8_t*>(colorProv, 2, colorObj, laneIdx); // +0x10
        fnUBrushColor(laneBrush, colorRet + 0x10, 0);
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
                    *reinterpret_cast<uint16_t*>(ctx + 0xCE) = bgAlpha;
                    *reinterpret_cast<uint16_t*>(ctx + 0xE6) = bgAlpha;

                    alignas(16) uint8_t bgBrush[24]{};
                    fnMakeBrush(bgBrush, ctx + (beatParity ? 0xC8 : 0xE0), 0);
                    setDeviceBrush(drawWrap, bgBrush);
                    fnFillRect(drawDev, stepRect, 2);

                    if (isActive) {
                        double vel = *reinterpret_cast<const double*>(stepPtr + 0x08);
                        uint16_t fgAlpha = static_cast<uint16_t>(
                            static_cast<int32_t>(static_cast<double>(static_cast<float>(vel * 0.6 + 0.4)) * 65535.0));
                        *reinterpret_cast<uint16_t*>(laneBrush + 0x16) = fgAlpha;
                        setDeviceBrush(drawWrap, laneBrush + 0x10);
                        fnFillRect(drawDev, stepRect, 2);
                    }

                    uint8_t isSelected = 0;
                    void* previewMdl = *reinterpret_cast<void**>(view + 0xB0);
                    void* mainMdl    = *reinterpret_cast<void**>(view + 0x50);
                    if (!previewMdl && mainMdl &&
                        selectionIsStepSelected(static_cast<uint8_t*>(mainMdl) + 0x110, laneIdx, stepIdx)) {
                        isSelected = 1;
                        if (!isActive) {
                            alignas(16) uint8_t penObj[0xB0]{};
                            fnUPenCtor(penObj, ctx + 0xF8, 2, 0);
                            setDevicePen(drawWrap, penObj + 0x10);
                            int32_t r2[4] = { stepRect[0], stepRect[1], stepRect[2], stepRect[3] };
                            if (midiInStep == stepIdx) fnInsetUnif(r2, 2);
                            fnStrokeRect(drawDev, r2, 2);
                            fnUPenDtor(penObj);
                        } else {
                            alignas(16) uint8_t selBrush[40]{};
                            fnUBrushTheme(selBrush, 0, 0);
                            *reinterpret_cast<uint16_t*>(selBrush + 0x16) = 0xB332;
                            setDeviceBrush(drawWrap, selBrush + 0x10);
                            int32_t r2[4] = { stepRect[0], stepRect[1], stepRect[2], stepRect[3] };
                            fnInsetUnif(r2, 2);
                            fnFillRect(drawDev, r2, 2);
                            fnUBrushDtor(selBrush);
                        }
                    }

                    if (fnWrapRight(pattern, laneIdx, stepIdx)) {
                        fnDrawWrapR(ctx + 0x10, stepRect);
                    } else if (fnWrapLeft(pattern, laneIdx, stepIdx)) {
                        fnDrawWrapL(ctx + 0x10, stepRect);
                    }

                    if (*reinterpret_cast<const int32_t*>(stepPtr + 0x38) > 1) {
                        // drawTieDividers takes UBrush by value and destroys it internally.
                        alignas(16) uint8_t brushCopy[40]{};
                        fnCopyBase(brushCopy, laneBrush);
                        std::memcpy(brushCopy + 0x10, laneBrush + 0x10, 10);
                        *reinterpret_cast<void**>(brushCopy) = g_syms.ubrushVftable;
                        fnDrawTieDiv(ctx, brushCopy, rowIdx, stepIdx, isSelected);
                    }

                    double prob = *reinterpret_cast<const double*>(stepPtr + 0x20);
                    if (prob < 1.0) {
                        fnDrawProb(ctx, stepRect, isActive);
                    }

                    double offset = *reinterpret_cast<const double*>(stepPtr + 0x18);
                    if (offset != 0.0 && *reinterpret_cast<const uint8_t*>(view + 0x49) == 0) {
                        fnDrawOffset(ctx, stepRect, beatParity, isActive, offset);
                    }

                    if (*reinterpret_cast<const int32_t*>(stepPtr + 0x28) > 1) {
                        fnDrawRepeats(ctx, stepRect, beatParity, isActive);
                    }

                    if (isPlayhd) {
                        fnDrawPlayhd(ctx, stepRect, beatParity, isActive);
                    }

                    if (*reinterpret_cast<const uint8_t*>(view + 0x48) != 0 && isSelected) {
                        uint8_t* propWrap = fnActiveSProp(uiModel);
                        void* propObj = propWrap ? *reinterpret_cast<void**>(propWrap + 0x08) : nullptr;
                        if (propObj) {
                            alignas(8) void* fstr[3]{};
                            vcall<void>(propObj, 3, fstr, pattern, rowIdx, stepIdx); // +0x18

                            alignas(16) uint8_t lblBrush[40]{};
                            fnUBrushTheme(lblBrush, 1, 0);
                            *reinterpret_cast<uint16_t*>(lblBrush + 0x16) = 0x3333;
                            setDeviceBrush(drawWrap, lblBrush + 0x10);

                            void* fm = *reinterpret_cast<void**>(g_syms.gFontManager);
                            void* fontRes = vcall<void*>(fm, 29, 5); // +0xE8
                            alignas(16) uint8_t fontBuf[0x60]{};
                            fnUFontCtor(fontBuf, fontRes);
                            uint64_t colorVal = 0;
                            fnMakeColor(&colorVal, 3);
                            *reinterpret_cast<uint64_t*>(fontBuf + 0x1C) = colorVal;
                            fnSetFont(drawDev, fontBuf + 0x10);

                            int32_t lblRect[4] = { stepRect[0], stepRect[3] - 15, stepRect[2], stepRect[3] };
                            fnFillRect(drawDev, lblRect, 2);

                            const void* txt = vcall<const void*>(fstr, 3); // +0x18
                            int32_t textW = fnMeasureText(fontBuf + 0x10, txt);
                            if (textW <= stepRect[2] - stepRect[0]) {
                                const void* txt2 = vcall<const void*>(fstr, 3);
                                fnDrawText(drawDev, txt2, lblRect, 0, 0);
                            }

                            fnDestroyFont(fontBuf + 0x10);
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
// PropertyViewRenderer::draw (RVA 0x3531970) — O(visible steps) start + fixed early break
// ---------------------------------------------------------------------------
uint8_t __fastcall hkPropertyViewDraw(void* ctxVoid, const int32_t* clipRect)
{
    if (!isActive() || diagDisabled(kDiagDisablePropPaintOpt)) {
        return g_origPropDraw(ctxVoid, clipRect);
    }

    auto* ctx  = static_cast<uint8_t*>(ctxVoid);
    auto* view = *reinterpret_cast<uint8_t**>(ctx + 0x00);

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

    void* uiModel = *reinterpret_cast<void**>(view + 0x40);
    uint8_t* propWrap = fnActiveProp(uiModel);
    void* propIface = *reinterpret_cast<void**>(propWrap + 0x08);
    *reinterpret_cast<void**>(ctx + 0xA0) = propIface;

    int32_t selectedLane = fnSelLane(uiModel);
    *reinterpret_cast<int32_t*>(ctx + 0xB0) = selectedLane;

    uint8_t isLaneSpecific = vcall<uint8_t>(propIface, 1); // +0x08
    *reinterpret_cast<uint8_t*>(ctx + 0xBC) = isLaneSpecific;

    if (isLaneSpecific) {
        if (fnVisCount(uiModel) == 0 || selectedLane < 0) return 0;
        int32_t boundLane = vcall<int32_t>(propIface, 2); // +0x10
        if (boundLane != -1 && boundLane != selectedLane) return 0;
    }

    uint8_t isAutoOrCC = vcall<uint8_t>(propIface, 13); // +0x68
    uint8_t isStepProp = (isAutoOrCC == 0) ? 1 : 0;
    *reinterpret_cast<uint8_t*>(ctx + 0xBD) = isStepProp;

    void* pattern = *reinterpret_cast<void**>(ctx + 0xA8);
    int32_t totalSteps = vcall<int32_t>(propIface, 8, pattern, selectedLane); // +0x40
    *reinterpret_cast<int32_t*>(ctx + 0xB8) = totalSteps;

    int32_t stepRes = vcall<int32_t>(propIface, 9, pattern, selectedLane); // +0x48
    uint8_t isTriplet = fnIsTriplet(stepRes);

    int32_t playheadStep = -1;
    if (*reinterpret_cast<uint8_t*>(view + 0x80) != 0 &&
        *reinterpret_cast<uint8_t*>(view + 0x81) != 0) {
        if (!isLaneSpecific) {
            playheadStep = fnGetGlobalPh(view + 0x58);
        } else {
            playheadStep = fnGetLanePh(view + 0x58, selectedLane);
        }
    }
    *reinterpret_cast<int32_t*>(ctx + 0xC0) = playheadStep;

    uint8_t* drawWrap = *reinterpret_cast<uint8_t**>(ctx + 0x38);
    void*    drawDev  = ctx + 0x90;

    // Bipolar center line (e.g. Step Offset property)
    if (*reinterpret_cast<const uint8_t*>(static_cast<const uint8_t*>(propIface) + 0x1C) != 0) {
        alignas(16) uint8_t penBuf[0x30]{};
        fnMakePen(penBuf, view + 0xF8, 1, 0);
        setDevicePen(drawWrap, penBuf);
        fnDestroyPen(penBuf + 0x10);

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

    *reinterpret_cast<int32_t*>(ctx + 0xC4) = 0;
    if (totalSteps <= 0) return 1;

    void* model = *reinterpret_cast<void**>(view + 0x38);
    int32_t* curStepRect = reinterpret_cast<int32_t*>(ctx + 0xCC);

    auto drawOneStep = [&](int32_t stepIdx) -> bool {
        *reinterpret_cast<int32_t*>(ctx + 0xC4) = stepIdx;

        int32_t laneIdx = -1;
        if (vcall<uint8_t>(propIface, 13) == 0) {
            if (*reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(model) + 4) == 1) {
                void* activePat = fnActivePat(model);
                laneIdx = fnFindActive(activePat, stepIdx);
                if (laneIdx < 0) laneIdx = fnSelLane(uiModel);
            } else {
                laneIdx = fnSelLane(uiModel);
            }
        } else if (isLaneSpecific) {
            laneIdx = vcall<int32_t>(propIface, 2); // +0x10
        }
        *reinterpret_cast<int32_t*>(ctx + 0xB4) = laneIdx;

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
            *reinterpret_cast<uint8_t*>(ctx + 0xC9) = beatParity;

            uint8_t isActive = vcall<uint8_t>(propIface, 11, pattern, laneIdx, stepIdx); // +0x58
            *reinterpret_cast<uint8_t*>(ctx + 0xC8) = isActive;

            fnInsetEdges(curStepRect, 1, 1, 1, 0);

            alignas(16) uint8_t bgBrush[24]{};
            fnMakeBrush(bgBrush, view + (beatParity ? 0xB0 : 0xC8), 0);
            setDeviceBrush(drawWrap, bgBrush);
            fnFillRect(drawDev, curStepRect, 2);

            if (isActive) {
                alignas(16) uint8_t colorObj[32]{};
                alignas(16) uint8_t fgBrush[40]{};
                void* colorProv = *reinterpret_cast<void**>(view + 0x98);
                vcall<void*>(colorProv, 3, colorObj, laneIdx, isLaneSpecific); // +0x18
                fnUBrushColor(fgBrush, colorObj + 0x10, 0);
                double normVal = vcall<double>(propIface, 12, pattern, laneIdx, stepIdx); // +0x60
                uint16_t fgAlpha = static_cast<uint16_t>(
                    static_cast<int32_t>(static_cast<double>(static_cast<float>(normVal * 0.6 + 0.4)) * 65535.0));
                *reinterpret_cast<uint16_t*>(fgBrush + 0x16) = fgAlpha;
                setDeviceBrush(drawWrap, fgBrush + 0x10);
                fnFillRect(drawDev, curStepRect, 2);
                fnUBrushDtor(fgBrush);
                fnUColorDtor(colorObj);
            }

            if (isStepProp) {
                if (fnWrapRight(pattern, laneIdx, stepIdx)) {
                    fnDrawWrapR(ctx + 0x08, curStepRect);
                } else if (fnWrapLeft(pattern, laneIdx, stepIdx)) {
                    fnDrawWrapL(ctx + 0x08, curStepRect);
                }
            }

            bool phMatch = (playheadStep >= 0 && playheadStep == stepIdx) ||
                           (isStepProp && fnAtPlayhead(pattern, laneIdx, stepIdx, playheadStep));
            if (phMatch) {
                const uint8_t* colBase = isActive
                    ? (view + 0xD0)
                    : (view + (beatParity ? 0xE8 : 0x100));
                alignas(16) uint8_t penBuf[0x30]{};
                fnMakePen(penBuf, colBase + 0x10, 1, 0);
                *reinterpret_cast<int32_t*>(penBuf + 0x08) = 2;
                setDevicePen(drawWrap, penBuf);
                int32_t pr[4] = { curStepRect[0], curStepRect[1], curStepRect[2], curStepRect[3] };
                fnInsetUnif(pr, 1);
                fnStrokeRect(drawDev, pr, 2);
                fnDestroyPen(penBuf + 0x10);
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
        if (*reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(model) + 4) == 1) {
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

bool initPaintOpt()
{
    if (!hookSym("StepsViewRenderer::draw",    (void*)&hkStepsViewDraw,    (void**)&g_origStepsDraw)) return false;
    if (!hookSym("PropertyViewRenderer::draw", (void*)&hkPropertyViewDraw, (void**)&g_origPropDraw))  return false;

    g_host->log(g_host, CU_LOG_INFO, "paint optimizations initialized (StepsView + PropertyView O(1) start)");
    return true;
}

} // namespace currentern
