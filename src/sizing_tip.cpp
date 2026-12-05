#include "currentern.h"

#include <cstring>

namespace currentern {

namespace {

// PSizingStringFeedback (0x28 bytes): +0x10 the MEvent being sized.
constexpr size_t kFeedbackEvent = 0x10;
constexpr int    kVslotGetString = 2;
constexpr int    kTextCap        = 512; // chars: the native "position (label: length)" text plus the extra line

using GetStringFn = uint64_t (__fastcall*)(void* self, void* view, const int32_t* pt, void* out);
using FStringAssignFn = void (__fastcall*)(void* fstr, const char16_t* src, int32_t len, uint8_t nulTerminated);

GetStringFn g_origGetString = nullptr;

bool isZh()
{
    if (!g_host || !CU_HOST_HAS_FN(g_host, uiLanguage)) return false;
    const char* l = g_host->uiLanguage();
    return l && std::strcmp(l, "zh") == 0;
}

// Appends the decimal number to dst[at..], returns the new length.
int appendNumber(char16_t* dst, int at, int32_t v)
{
    char16_t digits[12];
    int n = 0;
    if (v < 0) v = 0;
    do { digits[n++] = static_cast<char16_t>(u'0' + v % 10); v /= 10; } while (v > 0 && n < 11);
    while (n > 0) dst[at++] = digits[--n];
    return at;
}

int appendText(char16_t* dst, int at, const char16_t* s)
{
    while (*s) dst[at++] = *s++;
    return at;
}

// The extra line for what the drag would do, or 0 chars when there is nothing to say. Compact on purpose: it sits in
// the cursor text, which has one colour and no icons.
int buildLine(const DragImpact& d, char16_t* dst)
{
    bool zh = isZh();
    int n = 0;
    if (d.duplicate) {
        if (d.others <= 0) return 0;
        n = appendText(dst, n, zh ? u"复制出新 Pattern，其他事件不变"
                                  : u"New pattern copy, others unchanged");
    } else {
        if (!d.changes || d.others <= 0) return 0;
        if (zh) {
            n = appendText(dst, n, u"另外 ");
            n = appendNumber(dst, n, d.others);
            n = appendText(dst, n, u" 个事件也会变");
        } else {
            n = appendText(dst, n, u"Also changes ");
            n = appendNumber(dst, n, d.others);
            n = appendText(dst, n, d.others == 1 ? u" other event" : u" other events");
        }
    }
    dst[n] = 0;
    return n;
}

// FString: +0x08 buffer, +0x10 flags (bits 0..29 length, bit 30 wide). Copies the text of a wide one; -1 when it is not
// one, does not fit, or reading faulted.
int sehReadWide(const void* fs, char16_t* dst, int cap)
{
    __try {
        uint32_t flags = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(fs) + 0x10);
        const char16_t* buf = *reinterpret_cast<const char16_t* const*>(static_cast<const char*>(fs) + 0x08);
        int len = static_cast<int>(flags & 0x3FFFFFFFu);
        if ((flags & 0x40000000u) == 0 || !buf || len < 0 || len > cap) return -1;
        std::memcpy(dst, buf, static_cast<size_t>(len) * sizeof(char16_t));
        return len;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool sehAssign(void* fs, const char16_t* text, int len)
{
    __try {
        reinterpret_cast<FStringAssignFn>(g_syms.fstringAssign)(fs, text, len, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* sehFeedbackEvent(void* self)
{
    __try {
        return *reinterpret_cast<void**>(static_cast<char*>(self) + kFeedbackEvent);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// Runs on every mouse move of a Project window edge drag (Cubase rebuilds the text each time the snapped position
// changes): Alt not held or any doubt and the native text goes out untouched.
uint64_t __fastcall hkGetString(void* self, void* view, const int32_t* pt, void* out)
{
    uint64_t r = g_origGetString(self, view, pt, out);
    // The size drag loop calls this on every update of the feedback, with the events already at this iteration's size: the
    // highlight (follows_event.cpp) is brought up to date here, while the drag runs. The feedback (phase 2) only runs when
    // the mouse point changes, so a modifier change without a horizontal move takes effect on the next move.
    if (self && isActive() && !isExiting()) dragMoveTick();
    if ((r & 0xFF) == 0 || !self || !out || !isActive() || isExiting()) return r;

    DragImpact impact;
    if (!previewDragImpact(sehFeedbackEvent(self), &impact)) return r;

    char16_t line[96];
    int lineLen = buildLine(impact, line);
    if (lineLen <= 0) return r;

    char16_t text[kTextCap + 1];
    int nativeLen = sehReadWide(out, text, kTextCap - lineLen - 1);
    if (nativeLen < 0) return r;
    text[nativeLen] = u'\n';
    std::memcpy(text + nativeLen + 1, line, static_cast<size_t>(lineLen) * sizeof(char16_t));
    int total = nativeLen + 1 + lineLen;
    text[total] = 0;
    sehAssign(out, text, total);
    return r;
}

} // namespace

bool initSizingTip()
{
    if (!g_syms.sizingGetString || !g_syms.fstringAssign) {
        g_host->log(g_host, CU_LOG_WARN, "sizing tip: symbols unresolved, drag tip off");
        return false;
    }
    if (!CU_HOST_HAS_FN(g_host, vtable)) return false;
    void** vt = static_cast<void**>(g_host->vtable(".?AVPSizingStringFeedback@Steinberg@@", 0));
    if (!vt || vt[kVslotGetString] != g_syms.sizingGetString) {
        g_host->log(g_host, CU_LOG_WARN, "sizing tip: PSizingStringFeedback vtable slot %d is not getString, drag tip off",
                    kVslotGetString);
        return false;
    }
    if (!initDragImpact()) return false;
    int rc = g_host->hookSymbol(g_host, "PSizingStringFeedback::getString",
                                (void*)&hkGetString, (void**)&g_origGetString);
    if (rc != 0) {
        g_host->log(g_host, CU_LOG_WARN, "hookSymbol(PSizingStringFeedback::getString) failed: rc=%d, drag tip and highlight off", rc);
        return false;
    }
    g_host->log(g_host, CU_LOG_INFO, "sizing tip initialized (PSizingStringFeedback::getString, PSizeEventManipulator::manipulate)");
    return true;
}

} // namespace currentern
