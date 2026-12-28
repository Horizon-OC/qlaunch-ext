/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#pragma once
#include <switch.h>

/* Maximum atlas dimensions for the baking scratch buffer. Actual GPU
   textures are sized to the used area to reduce memory. */
constexpr int kFontAtlasMaxWidth = 1024;
constexpr int kFontAtlasMaxHeight = 1024;

/* Text buffers: 0 latin, 1 glyphs of the system fonts (Font::DrawClipped and friends), 2 icons. Atlas texture slots are
   engine-allocated at init (see Slot()). */
constexpr int kFontBufLatin = 0;
constexpr int kFontBufSystem = 1;
constexpr int kFontBufIcon = 2;

namespace Font {

    /// @brief Give the engine texture slot for a text buffer.
    /// @param buf Text buffer id (0-2).
    /// @return Texture slot, or < 0 when unavailable.
    int Slot(int buf);
    /// @brief Initialize font atlases and text buffers.
    /// Pack fonts (assets/font.otf, assets/switch_icons.ttf) override embedded ones.
    /// @param packDir Theme pack directory (may be null).
    /// @return True on success.
    bool Init(const char *packDir);

    /// @brief Shut down font rendering.
    void Shutdown();

    /// @brief Whether font rendering is usable.
    /// @return True when initialized.
    bool Ok();

    /// @brief Draw a string at a position.
    /// @param s UTF-8 text.
    /// @param x X position.
    /// @param y Baseline Y position.
    /// @param px Pixel size.
    /// @param r Red 0-1.
    /// @param g Green 0-1.
    /// @param b Blue 0-1.
    /// @param a Alpha 0-1.
    /// @return Advance width drawn.
    float Draw(const char *s, float x, float y, float px,
               float r, float g, float b, float a = 1.0f);

    /// @brief Draw, cutting everything left of clipL and right of clipR.
    float DrawClipped(const char *s, float x, float y, float px,
                      float r, float g, float b, float a, float clipL, float clipR);

    /// @brief Call once per frame before any text: glyphs of earlier frames may make room.
    void NewFrame();

    /// @brief Measure a string without drawing.
    /// @param s UTF-8 text.
    /// @param px Pixel size.
    /// @return Advance width.
    float Measure(const char *s, float px);

    /// @brief Draw a string centered on X with a max width.
    /// @param s UTF-8 text.
    /// @param cx Center X.
    /// @param y Baseline Y position.
    /// @param px Pixel size.
    /// @param maxW Maximum width before squeezing.
    /// @param r Red 0-1.
    /// @param g Green 0-1.
    /// @param b Blue 0-1.
    /// @param a Alpha 0-1.
    void Centered(const char *s, float cx, float y, float px, float maxW,
                  float r, float g, float b, float a = 1.0f);

    /// @brief Decode the next codepoint and advance the cursor.
    /// @param pp Pointer to the UTF-8 cursor (updated).
    /// @return Codepoint, or 0 at end of string.
    unsigned Next(const char **pp);
} /* namespace Font */
