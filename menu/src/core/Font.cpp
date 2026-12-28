/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "Font.hpp"
#include "Gfx.hpp"
#include "Log.hpp"
#include "Packs.hpp"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define STBTT_assert(x)
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

namespace Font {

    struct Atlas {
        int first;
        int count;
        int slot; /* Allocated by engine */
        stbtt_bakedchar g[512];
        float px;
        int w;
        int h;
        bool ok;
    };

    /* Everything the baked atlases do not hold (kanji, kana, Hangul, ...) is drawn from the
       system's shared fonts, one glyph at a time, into cells of the second atlas. They are
       rasterised at their size on screen, with the size meaning the em, as stock text does. */
    constexpr int kCacheW = 1024, kCacheH = 512, kCell = 40;
    constexpr int kCellsPerRow = kCacheW / kCell, kCells = kCellsPerRow * (kCacheH / kCell);
    constexpr int kMaxSharedPx = kCell - 4;
    constexpr PlSharedFontType kSharedFonts[] = {
        PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified, PlSharedFontType_ExtChineseSimplified,
        PlSharedFontType_ChineseTraditional, PlSharedFontType_KO, PlSharedFontType_NintendoExt,
    };
    constexpr int kSharedCount = (int)(sizeof(kSharedFonts) / sizeof(kSharedFonts[0]));

    struct Cached {
        unsigned cp;
        unsigned short px; /* 0: the cell is free */
        short ox, oy, w, h;
        unsigned frame;    /* last drawn */
    };

    /// @brief All mutable font atlas state, single global.
    struct FontState {
        Atlas atlases[3];
        bool isInitialized;
        const uint8_t *latinData;
        unsigned latinSize;
        const uint8_t *iconData;
        unsigned iconSize;
        uint8_t *latinOwned;
        uint8_t *iconOwned;
        stbtt_fontinfo shared[kSharedCount];
        int sharedCount;
        bool plOpen;
        Cached cells[kCells];
        unsigned frame;
    };

    static FontState s_state = {};
    static constexpr unsigned kFontFileMax = 8 * 1024 * 1024;

        /// @brief Load a pack font file (pack-only, no embedded fallback).
        /// @param packDir Theme pack directory (may be null).
        /// @param fileName Pack asset name (for example "font.otf").
        /// @param sizeOut Output byte size (zero on failure).
        /// @return Owned bytes, or null when missing.
        static uint8_t *ResolveFontFile(const char *packDir, const char *fileName,
                                        unsigned *sizeOut)
        {
            *sizeOut = 0;

            if (!packDir || !packDir[0] || !fileName || !fileName[0]) {
                return nullptr;
            }

            unsigned packSize = 0;
            unsigned char *packData = Packs::ReadAsset(packDir, fileName, kFontFileMax, &packSize);

            if (!packData || packSize == 0) {
                free(packData);
                Log::Line("[menu] missing pack asset '%s/assets/%s'", packDir ? packDir : "?",
                           fileName ? fileName : "?");
                return nullptr;
            }

            *sizeOut = packSize;
            Log::Line("[menu] pack font '%s'", fileName);
            return packData;
        }

        struct AtlasSize {
            int w;
            int h;
        };

        /// @brief Bake one glyph range, dynamically allocating the smallest
        ///        scratch atlas that fits at the highest available quality.
        /// @param atlas Atlas receiving the bake.
        /// @param file Font file bytes.
        /// @param heights Pixel heights to try (descending quality).
        /// @param heightCount Height count.
        /// @param sizes Candidate atlas dimensions to try (ascending area).
        /// @param sizeCount Candidate count.
        /// @return True when baked and uploaded.
        static bool BakeAndUpload(Atlas *atlas, const uint8_t *file, const float *heights, int heightCount,
                                  const AtlasSize *sizes, int sizeCount)
        {
            for (int si = 0; si < sizeCount; si++) {
                int w = sizes[si].w;
                int h = sizes[si].h;
                if (w > kFontAtlasMaxWidth || h > kFontAtlasMaxHeight)
                    continue;

                for (int hi = 0; hi < heightCount; hi++) {
                    size_t bytes = (size_t)w * (size_t)h;
                    uint8_t *bitmap = (uint8_t *)malloc(bytes);
                    if (!bitmap)
                        return false;
                    memset(bitmap, 0, bytes);

                    int rows = stbtt_BakeFontBitmap(file, 0, heights[hi], bitmap, w, h,
                                                    atlas->first, atlas->count, atlas->g);

                    if (rows > 0 && rows <= h) {
                        atlas->px = heights[hi];
                        atlas->w = w;
                        atlas->h = h;
                        atlas->ok = Gfx::TexUpload(atlas->slot, bitmap, w, h, Gfx::TexFormat::R8);
                        free(bitmap);
                        if (atlas->ok) {
                            Log::Line("[menu] Bake atlas range 0x%X: %dx%d @ %.0fpx (%d rows)",
                                      (unsigned)atlas->first, w, h, heights[hi], rows);
                        }
                        return atlas->ok;
                    }
                    free(bitmap);
                }
            }
            atlas->px = 0.0f;
            atlas->w = 0;
            atlas->h = 0;
            return false;
        }

        /// @brief Open the system's fonts and make the empty glyph cache. Without them such text stays '?'.
        static void InitShared()
        {
            memset(s_state.cells, 0, sizeof(s_state.cells));
            s_state.sharedCount = 0;
            s_state.plOpen = R_SUCCEEDED(plInitialize(PlServiceType_User));
            for (int i = 0; s_state.plOpen && i < kSharedCount; i++) {
                PlFontData font = {};
                if (R_FAILED(plGetSharedFontByType(&font, kSharedFonts[i])) || !font.address) {
                    continue;
                }
                const unsigned char *data = (const unsigned char *)font.address;
                if (stbtt_InitFont(&s_state.shared[s_state.sharedCount], data, stbtt_GetFontOffsetForIndex(data, 0))) {
                    s_state.sharedCount++;
                }
            }
            uint8_t *empty = s_state.sharedCount ? (uint8_t *)calloc(kCacheW, kCacheH) : nullptr;
            Atlas &a = s_state.atlases[1];
            a.w = kCacheW;
            a.h = kCacheH;
            a.ok = empty && Gfx::TexUpload(a.slot, empty, kCacheW, kCacheH, Gfx::TexFormat::R8);
            free(empty);
            Log::Line("[menu] system fonts: %d, glyph cache %s", s_state.sharedCount, a.ok ? "ready" : "unavailable");
        }

        /// @brief The first system font with a character, or null.
        static const stbtt_fontinfo *SharedWith(unsigned cp, int *glyph)
        {
            for (int i = 0; i < s_state.sharedCount; i++) {
                *glyph = stbtt_FindGlyphIndex(&s_state.shared[i], (int)cp);
                if (*glyph) {
                    return &s_state.shared[i];
                }
            }
            return nullptr;
        }

        /// @brief The cell of a character, rasterised now if needed.
        /// @return Null when every cell is in use this frame.
        static const Cached *CellOf(const stbtt_fontinfo *font, int glyph, unsigned cp, int px, int *index)
        {
            int free_ = -1;
            for (int i = 0; i < kCells; i++) {
                Cached &c = s_state.cells[i];
                if (c.px == px && c.cp == cp) {
                    c.frame = s_state.frame;
                    *index = i;
                    return &c;
                }
                if (c.px == 0 ? free_ < 0 || s_state.cells[free_].px != 0
                              : c.frame != s_state.frame && (free_ < 0 || (s_state.cells[free_].px != 0
                                                                           && c.frame < s_state.cells[free_].frame))) {
                    free_ = i;
                }
            }
            if (free_ < 0) {
                return nullptr;
            }
            const float scale = stbtt_ScaleForMappingEmToPixels(font, (float)px);
            int x0, y0, x1, y1;
            stbtt_GetGlyphBitmapBox(font, glyph, scale, scale, &x0, &y0, &x1, &y1);
            uint8_t pixels[kCell * kCell] = {};
            const int w = x1 - x0 < kCell - 1 ? x1 - x0 : kCell - 1, h = y1 - y0 < kCell - 1 ? y1 - y0 : kCell - 1;
            if (w > 0 && h > 0) {
                stbtt_MakeGlyphBitmap(font, pixels, w, h, kCell, scale, scale, glyph);
            }
            const int cx = free_ % kCellsPerRow * kCell, cy = free_ / kCellsPerRow * kCell;
            if (!Gfx::TexUpdate(s_state.atlases[1].slot, cx, cy, kCell, kCell, pixels)) {
                return nullptr;
            }
            Cached &c = s_state.cells[free_];
            c = { cp, (unsigned short)px, (short)x0, (short)y0, (short)(w > 0 ? w : 0), (short)(h > 0 ? h : 0),
                  s_state.frame };
            *index = free_;
            return &c;
        }

        /// @brief Queue one quad, cut to the columns between clipL and clipR.
        static void Quad(int buf, float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1,
                         float r, float g, float b, float a, float clipL, float clipR)
        {
            if (x1 <= x0 || y1 <= y0 || x1 <= clipL || x0 >= clipR) {
                return;
            }
            const float perUnit = (s1 - s0) / (x1 - x0);
            if (x0 < clipL) {
                s0 += (clipL - x0) * perUnit;
                x0 = clipL;
            }
            if (x1 > clipR) {
                s1 -= (x1 - clipR) * perUnit;
                x1 = clipR;
            }
            Gfx::PushText(buf, x0, y0, x1, y1, s0, t0, s1, t1, r, g, b, a);
        }

        /// @brief Draw or measure a character of the system fonts.
        /// @return Its advance.
        static float SharedGlyph(unsigned cp, float pen, float y, float px, bool dry,
                                 float r, float g, float b, float alpha, float clipL, float clipR)
        {
            int glyph = 0;
            const stbtt_fontinfo *font = SharedWith(cp, &glyph);
            if (!font) {
                font = SharedWith('?', &glyph);
            }
            const float unit = Gfx::SC(1.0f); /* framebuffer pixels per design unit */
            if (!font || unit <= 0.0f) {
                return 0.0f;
            }
            int advance = 0, bearing = 0;
            stbtt_GetGlyphHMetrics(font, glyph, &advance, &bearing);
            const float width = (float)advance * stbtt_ScaleForMappingEmToPixels(font, px);
            int fbPx = (int)(px * unit + 0.5f);
            fbPx = fbPx > kMaxSharedPx ? kMaxSharedPx : fbPx;
            if (dry || fbPx < 1 || !s_state.atlases[1].ok) {
                return width;
            }
            int index = 0;
            const Cached *c = CellOf(font, glyph, cp, fbPx, &index);
            if (c && c->w && c->h) {
                /* On whole framebuffer pixels, one texel to each. */
                const float left = (float)(int)(Gfx::X(pen) + 0.5f) + c->ox, top = (float)(int)(Gfx::Y(y) + 0.5f) + c->oy;
                const float x0 = (left - Gfx::X(0.0f)) / unit, y0 = (top - Gfx::Y(0.0f)) / unit;
                const float u = (float)(index % kCellsPerRow * kCell), v = (float)(index / kCellsPerRow * kCell);
                Quad(1, x0, y0, x0 + c->w / unit, y0 + c->h / unit, u / kCacheW, v / kCacheH, (u + c->w) / kCacheW,
                     (v + c->h) / kCacheH, r, g, b, alpha, clipL, clipR);
            }
            return width;
        }

        void NewFrame()
        {
            s_state.frame++;
        }

        /// @brief Shut down font rendering.
        void Shutdown()
        {
            if (!s_state.isInitialized)
                return;
            s_state.isInitialized = false;

            if (s_state.plOpen) {
                plExit();
                s_state.plOpen = false;
            }
            s_state.sharedCount = 0;

            /* TODO: Dynamically load the atlases? */
            for (int i = 0; i < 3; i++) {
                s_state.atlases[i].ok = false;
                Gfx::TexFree(s_state.atlases[i].slot);
                s_state.atlases[i].slot = -1;
            }

            free(s_state.latinOwned);
            free(s_state.iconOwned);
            s_state.latinOwned = nullptr;
            s_state.iconOwned = nullptr;
            s_state.latinData = nullptr;
            s_state.iconData = nullptr;
        }

        /// @brief Give the engine texture slot for a text buffer.
        /// @param buf Text buffer id (0-2).
        /// @return Texture slot, or < 0 when unavailable.
        int Slot(int buf)
        {
            if (buf < 0 || buf > 2 || !s_state.atlases[buf].ok)
                return -1;
            return s_state.atlases[buf].slot;
        }

        /// @brief Initialize font atlases and text buffers.
        /// Pack fonts override the embedded ones when present.
        /// @param packDir Theme pack directory (may be null).
        /// @return True on success.
        bool Init(const char *packDir) {
            static const float big[] = { 64.0f, 56.0f, 48.0f, 40.0f };
            static const float sml[] = { 48.0f, 40.0f, 32.0f };
            /* Atlas size candidates, ascending area. Smaller textures reduce
               GPU/unified-memory pressure. */
            static const AtlasSize textSizes[] = {
                { 512, 256 }, { 512, 384 }, { 512, 512 },
                { 1024, 256 }, { 1024, 384 }, { 1024, 512 }, { 1024, 768 }, { 1024, 1024 },
            };
            static const AtlasSize iconSizes[] = {
                { 512, 512 }, { 1024, 256 }, { 1024, 384 }, { 1024, 512 },
                { 1024, 768 }, { 1024, 1024 },
            };

            s_state.atlases[0].first = 32;
            s_state.atlases[0].count = 224;
            s_state.atlases[0].slot = Gfx::TexAlloc();
            s_state.atlases[0].ok = false;
            s_state.atlases[0].w = 0;
            s_state.atlases[0].h = 0;

            s_state.atlases[1].first = 0;
            s_state.atlases[1].count = 0;
            s_state.atlases[1].slot = Gfx::TexAlloc();
            s_state.atlases[1].ok = false;
            s_state.atlases[1].w = 0;
            s_state.atlases[1].h = 0;

            s_state.atlases[2].first = 0xE000;
            s_state.atlases[2].count = 512;
            s_state.atlases[2].slot = Gfx::TexAlloc();
            s_state.atlases[2].ok = false;
            s_state.atlases[2].w = 0;
            s_state.atlases[2].h = 0;

            if (s_state.atlases[0].slot < 0 || s_state.atlases[1].slot < 0 || s_state.atlases[2].slot < 0) {
                for (int i = 0; i < 3; i++) { Gfx::TexFree(s_state.atlases[i].slot); s_state.atlases[i].slot = -1; }
                return false;
            }

            s_state.latinOwned = ResolveFontFile(packDir, "font.otf", &s_state.latinSize);
            s_state.iconOwned = ResolveFontFile(packDir, "switch_icons.ttf", &s_state.iconSize);
            s_state.latinData = s_state.latinOwned;
            s_state.iconData = s_state.iconOwned;

            if (!s_state.latinData || !s_state.iconData) {
                free(s_state.latinOwned);
                free(s_state.iconOwned);
                s_state.latinOwned = nullptr;
                s_state.iconOwned = nullptr;
                s_state.latinData = nullptr;
                s_state.iconData = nullptr;
                for (int i = 0; i < 3; i++) { Gfx::TexFree(s_state.atlases[i].slot); s_state.atlases[i].slot = -1; }
                return false;
            }

            if (!BakeAndUpload(&s_state.atlases[0], s_state.latinData, big, 4,
                               textSizes, (int)(sizeof(textSizes) / sizeof(textSizes[0])))) {
                free(s_state.latinOwned); free(s_state.iconOwned);
                s_state.latinOwned = nullptr; s_state.iconOwned = nullptr;
                s_state.latinData = nullptr; s_state.iconData = nullptr;
                for (int i = 0; i < 3; i++) { Gfx::TexFree(s_state.atlases[i].slot); s_state.atlases[i].slot = -1; }
                return false;
            }
            Log::Line("[menu] Latin atlas: %dx%d @ %.0fpx", s_state.atlases[0].w, s_state.atlases[0].h, s_state.atlases[0].px);

            InitShared();

            if (!BakeAndUpload(&s_state.atlases[2], s_state.iconData, sml, 3,
                               iconSizes, (int)(sizeof(iconSizes) / sizeof(iconSizes[0])))) {
                free(s_state.latinOwned); free(s_state.iconOwned);
                s_state.latinOwned = nullptr; s_state.iconOwned = nullptr;
                s_state.latinData = nullptr; s_state.iconData = nullptr;
                for (int i = 0; i < 3; i++) { Gfx::TexFree(s_state.atlases[i].slot); s_state.atlases[i].slot = -1; }
                return false;
            }
            Log::Line("[menu] Icon atlas: %dx%d @ %.0fpx", s_state.atlases[2].w, s_state.atlases[2].h, s_state.atlases[2].px);

            /* The atlases hold everything drawing needs. Keeping the files (2MB+)
               resident would eat into the 60MB menu heap. */
            free(s_state.latinOwned);
            free(s_state.iconOwned);
            s_state.latinOwned = nullptr;
            s_state.iconOwned = nullptr;
            s_state.latinData = nullptr;
            s_state.iconData = nullptr;

            s_state.isInitialized = true;
            return true;
        }

        /// @brief Whether font rendering is usable.
        /// @return True when initialized.
        bool Ok() {
            return s_state.isInitialized;
        }

        /// @brief Decode the next codepoint and advance the cursor.
        /// @param pp Pointer to the UTF-8 cursor (updated).
        /// @return Codepoint, or 0 at end of string.
        unsigned Next(const char **pp)
    {
        const uint8_t *p = (const uint8_t *)*pp;
        uint8_t c = *p;
        if (c < 0x80) {
            *pp = (const char *)(p + 1);
            return c;
        }
        unsigned cp;
        int need;
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; need = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; need = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; need = 3; }
        else { *pp = (const char *)(p + 1); return 0xFFFD; }
        for (int i = 0; i < need; i++) {
            uint8_t d = p[1 + i];
            if ((d & 0xC0) != 0x80) {
                *pp = (const char *)(p + 1);
                return 0xFFFD;
            }
            cp = (cp << 6) | (d & 0x3F);
        }
        *pp = (const char *)(p + 1 + need);
        return cp;
    }

        /// @brief Walk a string, optionally emitting text quads.
        /// @param s UTF-8 text.
        /// @param x Start X.
        /// @param y Baseline Y.
        /// @param px Pixel size.
        /// @param dry True to measure without drawing.
        /// @param r Red 0-1.
        /// @param g Green 0-1.
        /// @param b Blue 0-1.
        /// @param a Alpha 0-1.
        /// @param clipL Nothing is drawn left of this.
        /// @param clipR Nor right of this.
        /// @return End pen position.
        static float Pen(const char *s, float x, float y, float px, bool dry,
                        float r, float g, float b, float alpha, float clipL = -4096.0f, float clipR = 4096.0f)
    {
        if (!s || !s_state.isInitialized)
            return x;
        float pen = x;
        while (*s) {
            const unsigned cp = Next(&s);
            if (pen > 1920.0f - 16.0f)
                break;
            const int buf = cp >= 0xE000u && cp < 0xE200u ? kFontBufIcon : kFontBufLatin;
            const Atlas &a = s_state.atlases[buf];
            const bool baked = a.ok && cp >= (unsigned)a.first && cp < (unsigned)(a.first + a.count);
            if (!baked) {
                if (cp >= 32u)
                    pen += SharedGlyph(cp, pen, y, px, dry, r, g, b, alpha, clipL, clipR);
                continue;
            }
            const float scale = px / a.px;
            const float before = pen;
            float xpos = pen;
            float ypos = y;
            stbtt_aligned_quad q;
            stbtt_GetBakedQuad(a.g, a.w, a.h, (int)(cp - (unsigned)a.first), &xpos, &ypos, &q, 1);
            const float x0 = before + (q.x0 - before) * scale;
            const float x1 = before + (q.x1 - before) * scale;
            const float y0 = y + (q.y0 - y) * scale;
            const float y1 = y + (q.y1 - y) * scale;
            pen = before + (xpos - before) * scale;
            if (!dry)
                Quad(buf, x0, y0, x1, y1, q.s0, q.t0, q.s1, q.t1, r, g, b, alpha, clipL, clipR);
        }
        return pen;
    }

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
                float r, float g, float b, float a)
    {
        return Pen(s, x, y, px, false, r, g, b, a);
    }

        float DrawClipped(const char *s, float x, float y, float px,
                float r, float g, float b, float a, float clipL, float clipR)
    {
        return Pen(s, x, y, px, false, r, g, b, a, clipL, clipR);
    }

        /// @brief Measure a string without drawing.
        /// @param s UTF-8 text.
        /// @param px Pixel size.
        /// @return Advance width.
        float Measure(const char *s, float px)
    {
        return Pen(s, 0.0f, 0.0f, px, true, 0.0f, 0.0f, 0.0f, 1.0f);
    }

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
                    float r, float g, float b, float a)
    {
        float w = Measure(s, px);
        while (w > maxW && px > 14.0f) {
            px -= 2.0f;
            w = Measure(s, px);
        }
        Draw(s, cx - w * 0.5f, y, px, r, g, b, a);
    }
} /* namespace Font */
