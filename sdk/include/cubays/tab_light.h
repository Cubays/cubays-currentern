/* SPDX-License-Identifier: MIT
 * Status light palette shared by canvases and the Cubays strip. No host calls.
 */
#pragma once
#include <cubays/cubays.h>

typedef enum CuTabLight {
    CU_LIGHT_NONE, CU_LIGHT_IDLE, CU_LIGHT_WORKING, CU_LIGHT_WAITING, CU_LIGHT_APPROVAL, CU_LIGHT_FAILED
} CuTabLight;

/* Both the strip and panel use the same phase. Only the working light moves. */
static inline CuColor cuTabLightColor(int32_t light, uint64_t ms, CuColor surface, CuColor accent, CuColor bypass, CuColor warning)
{
    if (light == CU_LIGHT_WAITING) return bypass;
    if (light == CU_LIGHT_APPROVAL) return warning;
    if (light == CU_LIGHT_FAILED) return 0xFFF26363u;
    if (light == CU_LIGHT_WORKING) {
        float t = (float)(ms % 2000) / 1000.f;
        if (t > 1.f) t = 2.f - t;
        return cuOverlay(surface, accent, .55f + .45f * t * t * (3.f - 2.f * t));
    }
    return 0xFF969899u;
}
