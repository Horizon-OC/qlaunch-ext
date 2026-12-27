/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/// @brief Shrink an RGBA image to exactly the size it is drawn at, averaging the covered pixels.
/// The sampler is nearest, so minifying a picture on the GPU would alias badly.
/// @param pixels RGBA8 pixels.
/// @param width Source width, at least size.
/// @param height Source height, at least size.
/// @param size Width and height of the result.
/// @return malloc'd RGBA8 pixels, or null.
inline uint8_t *BoxScale(const uint8_t *pixels, int width, int height, int size)
{
    if (size <= 0 || width < size || height < size) {
        return nullptr;
    }

    uint8_t *scaled = (uint8_t *)malloc((size_t)size * (size_t)size * 4);

    if (!scaled) {
        return nullptr;
    }

    for (int y = 0; y < size; y++) {
        const int top = y * height / size, bottom = (y + 1) * height / size;

        for (int x = 0; x < size; x++) {
            const int left = x * width / size, right = (x + 1) * width / size;
            unsigned sum[4] = { 0, 0, 0, 0 };

            for (int sy = top; sy < bottom; sy++) {
                for (int sx = left; sx < right; sx++) {
                    const uint8_t *source = pixels + ((size_t)sy * (size_t)width + (size_t)sx) * 4;

                    for (int channel = 0; channel < 4; channel++) {
                        sum[channel] += source[channel];
                    }
                }
            }

            const unsigned area = (unsigned)((bottom - top) * (right - left));

            for (int channel = 0; channel < 4; channel++) {
                scaled[((size_t)y * (size_t)size + (size_t)x) * 4 + channel] = (uint8_t)(sum[channel] / area);
            }
        }
    }

    return scaled;
}
