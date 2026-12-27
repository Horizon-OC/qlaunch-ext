/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#pragma once

#include <math.h>
#include <stdint.h>

/// @brief Clip an RGBA image to a rounded rectangle by scaling its alpha.
/// Rounding lives in the picture itself, so it blends over any background.
/// @param pixels RGBA8 pixels.
/// @param width Width.
/// @param height Height.
/// @param inset Transparent margin around the shape, in pixels.
/// @param radius Corner radius in pixels.
inline void MaskCorners(uint8_t *pixels, int width, int height, float inset, float radius)
{
    float left = inset + radius, right = (float)width - inset - radius;
    float top = inset + radius, bottom = (float)height - inset - radius;

    for (int y = 0; y < height; y++) {
        float cy = (float)y + 0.5f;
        float dy = cy < top ? top - cy : (cy > bottom ? cy - bottom : 0.0f);

        for (int x = 0; x < width; x++) {
            float cx = (float)x + 0.5f;
            float dx = cx < left ? left - cx : (cx > right ? cx - right : 0.0f);
            float coverage = radius - sqrtf(dx * dx + dy * dy) + 0.5f;

            if (coverage < 1.0f) {
                uint8_t *alpha = &pixels[((size_t)y * (size_t)width + (size_t)x) * 4 + 3];
                *alpha = coverage <= 0.0f ? 0 : (uint8_t)((float)*alpha * coverage + 0.5f);
            }
        }
    }
}
