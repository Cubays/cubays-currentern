#include "paint.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cubays/internals.hpp>

#include "layout.h"
#include "touchpoints.h"

namespace currentern::cubase {

namespace {

using cubays::native::vcall;

using PenCtorFn  = void* (__fastcall*)(void* pen, const uint16_t* rgba16, int32_t width, uint8_t pattern);
using DrawRectFn = void  (__fastcall*)(void* drawSubobject, const int32_t* rect);

} // namespace

// GTK::PortDevice (as Cuantify's ghost paints it): +0x30 PhysicalDevice (virtual base at +8 + vbtable[2]) owns setPen
// (vslot 16); +0x88 the drawing subobject that frameRect takes.
bool paintFrame(CuPaintPort* portHandle, const int32_t* rect, const uint16_t* rgba)
{
    auto* port = reinterpret_cast<uint8_t*>(portHandle);
    __try {
        uint8_t* phys = *reinterpret_cast<uint8_t* const*>(port + off::PortDevice::physical);
        if (!phys) return false;
        uint8_t* vbt = *reinterpret_cast<uint8_t* const*>(phys + off::VirtualBase::vbtable);
        if (!vbt) return false;
        void* dev     = phys + off::VirtualBase::vbtable + *reinterpret_cast<const int32_t*>(vbt + off::VirtualBase::disp);
        void* drawSub = port + off::PortDevice::draw;

        alignas(16) unsigned char pen[off::GtkPen::size] = {};
        reinterpret_cast<PenCtorFn>(g_syms.penCtor)(pen, rgba, 1, 0);
        vcall<void>(dev, vslot::PhysicalDevice::setPen, static_cast<const void*>(pen));
        int32_t frame[4] = { rect[0], rect[1], rect[2], rect[3] };
        reinterpret_cast<DrawRectFn>(g_syms.portFrameRect)(drawSub, frame);
        if (frame[2] - frame[0] > 4 && frame[3] - frame[1] > 4) {
            int32_t inner[4] = { rect[0] + 1, rect[1] + 1, rect[2] - 1, rect[3] - 1 };
            reinterpret_cast<DrawRectFn>(g_syms.portFrameRect)(drawSub, inner);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool copyRect(const int32_t* src, int32_t* out)
{
    __try {
        for (int i = 0; i < 4; ++i) out[i] = src[i];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace currentern::cubase
