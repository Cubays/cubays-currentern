#include "currentern.h"

#include <cstring>

#include "cubase/event_resize.h"

namespace currentern {

namespace {

constexpr int kTextCap = 512; // chars: the native "position (label: length)" text plus the extra line

bool isZh()
{
    if (!g_host || !CU_HOST_HAS_FN(g_host, uiLanguage)) return false;
    const char* l = g_host->uiLanguage();
    return l && std::strcmp(l, "zh") == 0;
}

} // namespace

// Runs on every mouse move of a Project window edge drag (Cubase rebuilds the text each time the snapped position
// changes): Alt not held or any doubt and the native text goes out untouched.
void onTipText(cubase::CuSizeFeedback* self, uint64_t r, cubase::CuText* out)
{
    // The size drag loop calls this on every update of the feedback, with the events already at this iteration's size: the
    // highlight (follows_event.cpp) is brought up to date here, while the drag runs. The feedback (phase 2) only runs when
    // the mouse point changes, so a modifier change without a horizontal move takes effect on the next move.
    if (self && isActive() && !isExiting()) dragMoveTick();
    if ((r & 0xFF) == 0 || !self || !out || !isActive() || isExiting()) return;

    DragImpact impact;
    if (!previewDragImpact(cubase::feedbackEvent(self), &impact)) return;

    char16_t line[96];
    int lineLen = buildTipLine(impact, isZh(), line);
    if (lineLen <= 0) return;

    char16_t text[kTextCap + 1];
    int nativeLen = cubase::readWideText(out, text, kTextCap - lineLen - 1);
    if (nativeLen < 0) return;
    text[nativeLen] = u'\n';
    std::memcpy(text + nativeLen + 1, line, static_cast<size_t>(lineLen) * sizeof(char16_t));
    int total = nativeLen + 1 + lineLen;
    text[total] = 0;
    cubase::assignText(out, text, total);
}

bool initSizingTip()
{
    if (!initDragImpact()) return false;
    if (cubase::installResizeHook(cubase::ResizeHook::TipText, CU_LOG_WARN, ", drag tip and highlight off") != 0) return false;
    g_host->log(g_host, CU_LOG_INFO, "sizing tip initialized (PSizingStringFeedback::getString, PSizeEventManipulator::manipulate)");
    return true;
}

} // namespace currentern
