/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Cubays
 *
 * Cubays SDK - shared low-level helpers for mods that touch Cubase internals (layer 3, see cubays.h).
 *
 * Header-only, MSVC x64 / Windows, C++17 or later. Depends on <windows.h>, the standard library and cubays.h only.
 * Everything lives in namespace cubays::native. Call from the UI thread like the rest of layer 3.
 *
 * What is here:
 *   - vcall / isTypeOf / isExactClass          call a virtual function by slot, Cubase's class check
 *   - isReadable / isExecutable                memory checks (advisory: the page can change right after)
 *   - safeCopy / safeRead / safeVtable         reads that return false on a bad pointer instead of crashing
 *   - CodeRanges / hostCode / checkVtableSlot  is slot N of this vtable a real function of Cubase.exe
 *   - readFString / fstringUtf8                text of a Steinberg::FString (narrow or wide) as UTF-16 / UTF-8
 *
 * The __try blocks sit in small functions that hold no C++ objects (MSVC cannot unwind objects inside __try); every
 * function that builds a std::string / std::wstring does it outside them.
 */
#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>

#include <cubays/cubays.h>

namespace cubays::native {

// ---------------------------------------------------------------------------------------------------------------
// Virtual calls
// ---------------------------------------------------------------------------------------------------------------

// FObject::isTypeOf(const char* cls, bool inherits), slot 7 (+0x38) in the Cubase build the mods are pinned to.
inline constexpr size_t kVslotIsTypeOf = 7;

// Calls virtual function `slot` of `obj` (MSVC x64 thiscall: obj first). R is the return type, default void*. No checks:
// `obj` must be a live object with a vtable of at least slot + 1 entries.
template <class R = void*, class... Args>
inline R vcall(void* obj, size_t slot, Args... args)
{
    using Fn = R(__fastcall*)(void*, Args...);
    return (*reinterpret_cast<Fn* const*>(obj))[slot](obj, args...);
}

// Cubase's own class check: true when `obj` is `cls` or derives from it (isTypeOf(cls, true)). False for null.
inline bool isTypeOf(void* obj, const char* cls, size_t slot = kVslotIsTypeOf)
{
    return obj && vcall<uint8_t>(obj, slot, cls, static_cast<uint8_t>(1)) != 0;
}

// True only when `obj` is exactly the class `cls`, not a subclass (isTypeOf(cls, false)). False for null.
inline bool isExactClass(void* obj, const char* cls, size_t slot = kVslotIsTypeOf)
{
    return obj && vcall<uint8_t>(obj, slot, cls, static_cast<uint8_t>(0)) != 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Memory checks
// ---------------------------------------------------------------------------------------------------------------

namespace detail {

inline constexpr DWORD kReadableProtect = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                                          PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
inline constexpr DWORD kExecProtect = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

// Bytes from `p` to the end of its committed, readable, non-guard VirtualQuery region; 0 when `p` is not readable.
inline size_t readableSpan(const void* p)
{
    if (!p) return 0;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(p, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD) || !(mbi.Protect & kReadableProtect)) return 0;
    auto end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return static_cast<size_t>(end - reinterpret_cast<uintptr_t>(p));
}

// Exception filter of the SEH helpers: only memory faults are swallowed, anything else keeps propagating.
inline int memoryFaultFilter(unsigned long code)
{
    return (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_IN_PAGE_ERROR || code == EXCEPTION_GUARD_PAGE)
               ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

} // namespace detail

// True when the `n` bytes at `p` are committed, readable and inside one memory region (a pre-check; the page can still
// go away, use safeCopy when the read must not crash).
inline bool isReadable(const void* p, size_t n)
{
    size_t span = detail::readableSpan(p);
    return span != 0 && n <= span;
}

// True when `p` points into committed executable memory (a code address, not necessarily Cubase's).
inline bool isExecutable(const void* p)
{
    if (!p) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(p, &mbi, sizeof mbi)) return false;
    return mbi.State == MEM_COMMIT && (mbi.Protect & detail::kExecProtect) != 0 && (mbi.Protect & PAGE_GUARD) == 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Fault-safe reads
// ---------------------------------------------------------------------------------------------------------------

// Copies `n` bytes from `src` to `dst`; false (and `dst` partly written) when `src` is null or reading it faults.
inline bool safeCopy(const void* src, void* dst, size_t n)
{
    if (n == 0) return true;
    if (!src) return false;
    __try {
        std::memcpy(dst, src, n);
        return true;
    } __except (detail::memoryFaultFilter(GetExceptionCode())) {
        return false;
    }
}

// Reads a T (trivially copyable) at `base + off` into `out`; false when `base` is null or the read faults.
template <class T>
inline bool safeRead(const void* base, ptrdiff_t off, T& out)
{
    static_assert(std::is_trivially_copyable_v<T>, "safeRead copies bytes");
    return base && safeCopy(static_cast<const char*>(base) + off, &out, sizeof(T));
}

// The vtable pointer of `obj` (its first 8 bytes); nullptr when `obj` is null or unreadable.
inline void* safeVtable(const void* obj)
{
    void* vt = nullptr;
    safeRead(obj, 0, vt);
    return vt;
}

// ---------------------------------------------------------------------------------------------------------------
// Vtable slot check
// ---------------------------------------------------------------------------------------------------------------

// The executable sections of a loaded PE image, as address ranges.
struct CodeRanges {
    static constexpr size_t kMax = 16;
    uintptr_t begin[kMax]{};
    uintptr_t end[kMax]{};
    size_t    count = 0;

    // True when `a` lies inside one of the ranges.
    bool contains(uintptr_t a) const
    {
        for (size_t i = 0; i < count; ++i)
            if (a >= begin[i] && a < end[i]) return true;
        return false;
    }
};

// Reads the executable sections (IMAGE_SCN_MEM_EXECUTE) of the module `mod`; empty when it is not a PE image.
inline CodeRanges codeRangesOf(HMODULE mod)
{
    CodeRanges r;
    if (!mod) return r;
    auto base = reinterpret_cast<uintptr_t>(mod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return r;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return r;
    const auto* sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections && r.count < CodeRanges::kMax; ++i, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        DWORD size = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        r.begin[r.count] = base + sec->VirtualAddress;
        r.end[r.count]   = base + sec->VirtualAddress + size;
        ++r.count;
    }
    return r;
}

// The code of the process executable (Cubase.exe when running inside Cubase); computed once.
inline const CodeRanges& hostCode()
{
    static const CodeRanges ranges = codeRangesOf(GetModuleHandleW(nullptr));
    return ranges;
}

// How many leading 8-byte entries at `vt` are code addresses of `code`: the size of the vtable as far as it can be told
// (the entry after the last virtual function is the next object's RTTI pointer or other data). Stops at the end of the
// readable region and after `limit` entries; 0 for null / unreadable.
inline size_t vtableSlotCount(const void* vt, const CodeRanges& code = hostCode(), size_t limit = 1024)
{
    constexpr size_t kBuf = 1024;
    size_t n = detail::readableSpan(vt) / sizeof(uintptr_t);
    if (n > limit) n = limit;
    if (n > kBuf) n = kBuf;
    if (n == 0) return 0;
    uintptr_t entries[kBuf];
    if (!safeCopy(vt, entries, n * sizeof(uintptr_t))) return 0;
    size_t count = 0;
    while (count < n && code.contains(entries[count])) ++count;
    return count;
}

// Result of checkVtableSlot.
enum class SlotCheck {
    Ok,
    NoVtable,       // vtable pointer is null or unreadable
    OutOfBounds,    // slot is not inside the vtable: entries before it are not all code of the image
    NotExecutable,  // the entry is in the image's code but its page is not executable now (or is a guard page)
    BadCode,        // first byte of the function is unreadable, 0x00 or 0xCC (padding, not a function)
};

// Short fixed text for a SlotCheck, for log lines.
inline const char* slotCheckText(SlotCheck c)
{
    switch (c) {
    case SlotCheck::Ok:            return "ok";
    case SlotCheck::NoVtable:      return "vtable missing or unreadable";
    case SlotCheck::OutOfBounds:   return "slot out of bounds";
    case SlotCheck::NotExecutable: return "function address not executable";
    case SlotCheck::BadCode:       return "does not hold a valid host function";
    }
    return "?";
}

// Use before calling slot `slot` of a vtable found by scan or RTTI: Ok only when the vtable is readable, `slot` is
// inside it (all entries up to it are code of `code`), the entry's page is executable and its first byte is not 0x00 /
// 0xCC. `slotCount` (optional) receives the bounded vtable size.
inline SlotCheck checkVtableSlot(const void* vt, size_t slot, size_t* slotCount = nullptr,
                                 const CodeRanges& code = hostCode())
{
    size_t slots = vtableSlotCount(vt, code);
    if (slotCount) *slotCount = slots;
    if (!vt || detail::readableSpan(vt) == 0) return SlotCheck::NoVtable;
    if (slot >= slots) return SlotCheck::OutOfBounds;
    uintptr_t fn = 0;
    if (!safeRead(vt, static_cast<ptrdiff_t>(slot * sizeof(uintptr_t)), fn)) return SlotCheck::NoVtable;
    if (!isExecutable(reinterpret_cast<const void*>(fn))) return SlotCheck::NotExecutable;
    uint8_t b0 = 0;
    if (!safeCopy(reinterpret_cast<const void*>(fn), &b0, 1) || b0 == 0x00 || b0 == 0xCC) return SlotCheck::BadCode;
    return SlotCheck::Ok;
}

// checkVtableSlot plus a log line through `host` (may be null: no log) when it fails; `what` names the class, e.g.
// "PMidiViewer". True when the slot is usable.
inline bool requireVtableSlot(const CuHost* host, const void* vt, size_t slot, const char* what,
                              CuLogLevel lvl = CU_LOG_ERROR)
{
    size_t slots = 0;
    SlotCheck c = checkVtableSlot(vt, slot, &slots);
    if (c == SlotCheck::Ok) return true;
    if (host && host->log) {
        if (c == SlotCheck::OutOfBounds)
            host->log(host, lvl, "vtable %s slot %zu out of bounds (vtable has %zu slots)", what, slot, slots);
        else
            host->log(host, lvl, "vtable %s slot %zu: %s", what, slot, slotCheckText(c));
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// Steinberg::FString
// ---------------------------------------------------------------------------------------------------------------

// Layout read directly (FString's text8() / text16() would convert in place and reallocate Cubase-owned storage):
// +0x08 buffer, +0x10 flags (bits 0..29 length in characters, bit 30 set = wide). A narrow buffer is in the ANSI code
// page, as Cubase's own text16() assumes.
inline constexpr ptrdiff_t kFStringBuffer   = 0x08;
inline constexpr ptrdiff_t kFStringFlags    = 0x10;
inline constexpr uint32_t  kFStringLenMask  = 0x3FFFFFFFu;
inline constexpr uint32_t  kFStringWideFlag = 0x40000000u;

// Text of the FString at `fs` as UTF-16 into `out`. True for a readable string (an empty one gives an empty `out`);
// false, `out` empty, when `fs` is null / unreadable, the buffer faults, or the string is longer than `maxChars`.
inline bool readFString(const void* fs, std::wstring& out, uint32_t maxChars = 4096)
{
    out.clear();
    const void* buf = nullptr;
    uint32_t flags = 0;
    if (!safeRead(fs, kFStringBuffer, buf) || !safeRead(fs, kFStringFlags, flags)) return false;
    uint32_t len = flags & kFStringLenMask;
    if (!buf || len == 0) return true;
    if (len > maxChars) return false;
    if (flags & kFStringWideFlag) {
        out.resize(len);
        if (!safeCopy(buf, out.data(), len * sizeof(wchar_t))) { out.clear(); return false; }
        return true;
    }
    std::string narrow(len, '\0');
    if (!safeCopy(buf, narrow.data(), len)) return false;
    int n = MultiByteToWideChar(CP_ACP, 0, narrow.data(), static_cast<int>(len), nullptr, 0);
    if (n <= 0) return true;   // nothing convertible: empty text
    out.resize(static_cast<size_t>(n));
    MultiByteToWideChar(CP_ACP, 0, narrow.data(), static_cast<int>(len), out.data(), n);
    return true;
}

// Same as the wide overload, as UTF-8 (the encoding of every string in the Cubays API).
inline bool readFString(const void* fs, std::string& out, uint32_t maxChars = 4096)
{
    out.clear();
    std::wstring w;
    if (!readFString(fs, w, maxChars)) return false;
    if (w.empty()) return true;
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return true;
    out.resize(static_cast<size_t>(n));
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return true;
}

// UTF-8 text of the FString at `fs`, empty when it is empty, unreadable or longer than 4096 characters (use readFString
// when that difference matters).
inline std::string fstringUtf8(const void* fs)
{
    std::string s;
    readFString(fs, s);
    return s;
}

} // namespace cubays::native
