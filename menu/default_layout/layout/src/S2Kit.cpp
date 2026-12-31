/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Kit.hpp"
#include "MenuHost.hpp"
#include "S2Motion.hpp"
#include "../../../src/third_party/stb_image.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2Kit {

    namespace {

        constexpr int kMaxSprites = 160;
        constexpr int kMaxGlyphs = 4096;

        Sheet *s_sheet = NULL; /* the current one */
        const MenuHostApi *s_host = NULL;
        bool s_dark = false;
        bool s_black = false; /* Basic Black: dark, with its own colours where a palette has them */
        float s_opacity = 1.0f;
        float s_veil = 0.0f;
        struct { float scale, x, y; } s_zoom = { 1.0f, 0.0f, 0.0f };
        struct { float scale, y; } s_stretch = { 1.0f, 0.0f };

        /// @brief Zoom a rectangle; shared edges stay shared.
        void Zoom(int &x, int &y, int &w, int &h)
        {
            if (s_zoom.scale != 1.0f) {
                const int right = Round(s_zoom.x + ((float)(x + w) - s_zoom.x) * s_zoom.scale);
                const int bottom = Round(s_zoom.y + ((float)(y + h) - s_zoom.y) * s_zoom.scale);
                x = Round(s_zoom.x + ((float)x - s_zoom.x) * s_zoom.scale);
                y = Round(s_zoom.y + ((float)y - s_zoom.y) * s_zoom.scale);
                w = right - x;
                h = bottom - y;
            }
            if (s_stretch.scale != 1.0f) {
                const int bottom = Round(s_stretch.y + ((float)(y + h) - s_stretch.y) * s_stretch.scale);
                y = Round(s_stretch.y + ((float)y - s_stretch.y) * s_stretch.scale);
                h = bottom - y;
            }
        }

        u64 GlyphOrder(const Glyph &g)
        {
            return (u64)g.font << 40 | (u64)g.cp << 8 | g.phase;
        }

        char *ReadFile(const char *path, unsigned cap, unsigned &lenOut)
        {
            FILE *f = fopen(path, "rb");
            if (!f) {
                return NULL;
            }
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            fseek(f, 0, SEEK_SET);
            char *buf = (size > 0 && (unsigned long)size <= cap) ? (char *)malloc((size_t)size) : NULL;
            if (buf && fread(buf, 1, (size_t)size, f) != (size_t)size) {
                free(buf);
                buf = NULL;
            }
            fclose(f);
            lenOut = buf ? (unsigned)size : 0;
            return buf;
        }

        bool FloatAt(const JxDoc &d, int t, float &out)
        {
            if (t < 0 || Jx::TokType(d, t) != 4) {
                return false;
            }
            int len = d.toks[t].end - d.toks[t].start;
            char buf[40];
            if (len <= 0 || len >= (int)sizeof(buf)) {
                return false;
            }
            memcpy(buf, d.text + d.toks[t].start, (unsigned)len);
            buf[len] = 0;
            out = strtof(buf, NULL);
            return true;
        }

        Rgb HexAt(const JxDoc &d, int t)
        {
            char hex[12] = { 0 };
            StrAt(d, t, hex, sizeof(hex));
            unsigned v = (unsigned)strtoul(hex[0] == '#' ? hex + 1 : hex, NULL, 16);
            return { (float)((v >> 16) & 255) / 255.0f, (float)((v >> 8) & 255) / 255.0f, (float)(v & 255) / 255.0f };
        }

        int ColorIndex(const char *name)
        {
            for (int i = 0; i < s_sheet->colorCount; i++) {
                if (strcmp(s_sheet->colors[i].name, name) == 0) {
                    return i;
                }
            }
            return 0;
        }

        /// @brief Call fn(name, value token) for every member of an object.
        template <typename Fn>
        void EachMember(const JxDoc &d, int obj, Fn fn)
        {
            if (Jx::TokType(d, obj) != 1) {
                return;
            }
            for (int i = 0, key = obj + 1; i < d.toks[obj].size && key + 1 < d.count; i++) {
                char name[24] = { 0 };
                StrAt(d, key, name, sizeof(name));
                fn(name, key + 1);
                key = Jx::TokAfter(d, key + 1);
            }
        }

        /// @brief Read the picture as one coverage byte per pixel.
        bool LoadImage(const char *path)
        {
            unsigned len = 0;
            char *file = ReadFile(path, 4u * 1024u * 1024u, len);
            int channels = 0;
            Sheet &s = *s_sheet;
            s.coverage = file ? stbi_load_from_memory((const stbi_uc *)file, (int)len, &s.imageW, &s.imageH, &channels, 1) : NULL;
            free(file);
            return s.coverage && s.imageW <= 1536 && s.imageH <= 1536;
        }

        /// @brief Whole numbers of an array, and its last value as it is.
        /// @return False when it does not have `count` numbers.
        bool ReadRow(const JxDoc &d, int arr, int *out, int count, float *last = NULL)
        {
            if (Jx::TokType(d, arr) != 2 || Jx::ArrSize(d, arr) != count + (last ? 1 : 0)) {
                return false;
            }
            for (int i = 0; i < count; i++) {
                out[i] = (int)Jx::Num(d, arr + 1 + i, 0); /* numbers are single tokens */
            }
            return !last || FloatAt(d, arr + 1 + count, *last);
        }

        bool InImage(int x, int y, int w, int h)
        {
            return x >= 0 && y >= 0 && w >= 0 && h >= 0 && x + w <= s_sheet->imageW && y + h <= s_sheet->imageH;
        }

        /// @brief Where each sprite and character is in the picture. Needs the picture's size.
        bool ReadSprites(const JxDoc &d)
        {
            Sheet &s = *s_sheet;
            const int sprites = Jx::ObjGet(d, 0, "sprites"), fonts = Jx::ObjGet(d, 0, "fonts");
            if (Jx::TokType(d, sprites) != 1 || Jx::TokType(d, fonts) != 1) {
                return false;
            }
            s.sprites = (Sprite *)calloc(kMaxSprites, sizeof(Sprite));
            s.glyphs = (Glyph *)calloc(kMaxGlyphs, sizeof(Glyph));
            if (!s.sprites || !s.glyphs) {
                return false;
            }
            bool ok = true;
            EachMember(d, sprites, [&](const char *name, int value) {
                int v[6];
                if (s.spriteCount == kMaxSprites || !ReadRow(d, value, v, 6) || !InImage(v[0], v[1], v[2], v[3])) {
                    ok = false;
                    return;
                }
                Sprite &sp = s.sprites[s.spriteCount++];
                snprintf(sp.name, sizeof(sp.name), "%s", name);
                sp.x = (u16)v[0], sp.y = (u16)v[1], sp.w = (u16)v[2], sp.h = (u16)v[3];
                sp.ox = (s16)v[4], sp.oy = (s16)v[5];
            });
            EachMember(d, fonts, [&](const char *font, int list) {
                const int id = atoi(font);
                int row = list + 1;
                for (int i = 0, n = Jx::ArrSize(d, list); i < n; i++, row = Jx::TokAfter(d, row)) {
                    int v[8];
                    Glyph g = {};
                    if (s.glyphCount == kMaxGlyphs || !ReadRow(d, row, v, 8, &g.adv) || !InImage(v[2], v[3], v[4], v[5])
                        || v[4] > 255 || v[5] > 255) {
                        ok = false;
                        return;
                    }
                    g.font = (u8)id, g.cp = (u32)v[0], g.phase = (u8)v[1];
                    g.x = (u16)v[2], g.y = (u16)v[3], g.w = (u8)v[4], g.h = (u8)v[5];
                    g.ox = (s16)v[6], g.oy = (s16)v[7];
                    s.glyphs[s.glyphCount++] = g;
                }
            });
            qsort(s.glyphs, (size_t)s.glyphCount, sizeof(Glyph), [](const void *a, const void *b) {
                const u64 x = GlyphOrder(*(const Glyph *)a), y = GlyphOrder(*(const Glyph *)b);
                return x < y ? -1 : x > y; /* FindGlyph searches a sorted list */
            });
            /* Keep only what the screen has: the heap is small. */
            if (s.glyphCount > 0) {
                Glyph *less = (Glyph *)realloc(s.glyphs, (size_t)s.glyphCount * sizeof(Glyph));
                s.glyphs = less ? less : s.glyphs;
            }
            return ok;
        }

        bool LoadSprites(const char *path)
        {
            unsigned len = 0;
            char *text = ReadFile(path, 1024u * 1024u, len);
            JxDoc d;
            const bool ok = text && Jx::Parse(d, text, len) && Jx::TokType(d, 0) == 1 && ReadSprites(d);
            free(text);
            return ok;
        }

        /// @brief Palette, alphas, cursor and common sounds.
        void ReadCommon(const JxDoc &d)
        {
            Sheet &s = *s_sheet;
            StrOf(d, 0, "image", s.image, sizeof(s.image));
            StrOf(d, 0, "sprites", s.table, sizeof(s.table));
            EachMember(d, Jx::ObjGet(d, 0, "palette"), [&](const char *name, int value) {
                if (s.colorCount < kMaxColors) {
                    Color &c = s.colors[s.colorCount++];
                    snprintf(c.name, sizeof(c.name), "%s", name);
                    c.light = HexAt(d, Jx::ObjGet(d, value, "light"));
                    c.dark = HexAt(d, Jx::ObjGet(d, value, "dark"));
                    const int black = Jx::ObjGet(d, value, "black");
                    c.black = black >= 0 ? HexAt(d, black) : c.dark;
                }
            });
            EachMember(d, Jx::ObjGet(d, 0, "alphas"), [&](const char *name, int value) {
                if (s.alphaCount < kMaxAlphas) {
                    Alpha &a = s.alphas[s.alphaCount++];
                    snprintf(a.name, sizeof(a.name), "%s", name);
                    a.light = NumOr(d, value, "light", 1.0f);
                    a.dark = NumOr(d, value, "dark", 1.0f);
                }
            });

            const int cursor = Jx::ObjGet(d, 0, "cursor");
            s.turnSeconds = NumOr(d, cursor, "turnFrames", 400.0f) / 60.0f;
            const int stops = Jx::ObjGet(d, cursor, "stops");
            for (int i = 0, n = Jx::ArrSize(d, stops); i < n && s.stopCount < kMaxStops; i++) {
                s.stops[s.stopCount++] = HexAt(d, Jx::ArrAt(d, stops, i));
            }

            const int sounds = Jx::ObjGet(d, 0, "sounds");
            StrOf(d, sounds, "invalid", s.invalidClip, kClipName);
            StrOf(d, sounds, "touch", s.touchClip, kClipName);
            StrOf(d, sounds, "limit", s.limitClip, kClipName);
        }

        bool ReadJson(const char *path, bool (*readScreen)(const JxDoc &d))
        {
            unsigned len = 0;
            char *text = ReadFile(path, 256u * 1024u, len);
            if (!text) {
                return false;
            }
            JxDoc d;
            char format[32] = { 0 };
            bool ok = Jx::Parse(d, text, len) && Jx::TokType(d, 0) == 1;
            if (ok) {
                StrOf(d, 0, "format", format, sizeof(format));
                ok = strcmp(format, "qlaunch-layout") == 0 && (int)NumOr(d, 0, "version", 0.0f) == 1;
            }
            if (ok) {
                ReadCommon(d);
                ok = s_sheet->image[0] && s_sheet->table[0] && s_sheet->colorCount > 0 && s_sheet->stopCount > 0 && readScreen(d);
            }
            free(text);
            return ok;
        }

        /// @brief Upload the picture on first use; the host has no renderer yet while loading.
        /// When memory is short the next call tries again.
        bool EnsureTexture()
        {
            Sheet &s = *s_sheet;
            if (s.uploaded) {
                return true;
            }
            /* Keep the slot after a failure: freed slot numbers are never used again. */
            s.slot = s.slot >= 0 ? s.slot : s_host->gfxTexAlloc();
            s.uploaded = s.slot >= 0 && s_host->gfxTexUploadR8(s.slot, s.coverage, s.imageW, s.imageH) != 0;
            if (s.uploaded) {
                free(s.coverage);
                s.coverage = NULL;
            } else if (!s.failureLogged) {
                s.failureLogged = true;
                char line[120];
                snprintf(line, sizeof(line), "s2: cannot upload %s (%dx%d), will retry", s.image, s.imageW, s.imageH);
                s_host->logText(line);
            }
            return s.uploaded;
        }

        /// @brief Part of a stretched nine-slice; the part must not cross a slice edge.
        void NinePart(const Sprite *sp, int x, int y, int fullW, int fullH, int px, int py, int w, int h, Rgb c)
        {
            const int k = sp->w / 2;
            auto source = [&](int p, int n, int size, int *from, int *count) {
                bool stretch = p >= k && p < size - k;
                *from = p < k ? p : (stretch ? k : p - size + sp->w);
                *count = stretch ? 1 : n;
            };
            int sx, sw, sy, sh;
            source(px, w, fullW, &sx, &sw);
            source(py, h, fullH, &sy, &sh);
            Blit(x + px, y + py, w, h, sp->x + sx, sp->y + sy, sw, sh, c, 1.0f);
        }

    } // namespace

    /* ---- loading ---- */

    bool Load(Sheet &sheet, const char *packDir, const char *screen, bool (*readScreen)(const JxDoc &d))
    {
        Unload(sheet, NULL);
        if (!packDir || !packDir[0]) {
            return false;
        }
        s_sheet = &sheet;
        char path[320];
        snprintf(path, sizeof(path), "%s/assets/layouts/%s.json", packDir, screen);
        if (ReadJson(path, readScreen)) {
            snprintf(path, sizeof(path), "%s/assets/layouts/%s", packDir, sheet.image);
            sheet.ready = LoadImage(path);
            snprintf(path, sizeof(path), "%s/assets/layouts/%s", packDir, sheet.table);
            sheet.ready = sheet.ready && LoadSprites(path);
        }
        return sheet.ready;
    }

    bool ReadLayout(const char *packDir, const char *name, bool (*read)(const JxDoc &d))
    {
        char path[320];
        snprintf(path, sizeof(path), "%s/assets/layouts/%s.json", packDir, name);
        unsigned len = 0;
        char *text = ReadFile(path, 256u * 1024u, len);
        if (!text) {
            return false;
        }
        JxDoc d;
        const bool ok = Jx::Parse(d, text, len) && Jx::TokType(d, 0) == 1 && read(d);
        free(text);
        return ok;
    }

    void Unload(Sheet &sheet, const MenuHostApi *host)
    {
        if (host && sheet.slot >= 0) {
            host->gfxTexFree(sheet.slot);
        }
        free(sheet.sprites);
        free(sheet.glyphs);
        free(sheet.coverage);
        memset(&sheet, 0, sizeof(sheet));
        sheet.slot = -1;
    }

    float NumAt(const JxDoc &d, int t, float fallback)
    {
        float v = fallback;
        return FloatAt(d, t, v) ? v : fallback;
    }

    float NumOr(const JxDoc &d, int obj, const char *key, float fallback)
    {
        return NumAt(d, Jx::ObjGet(d, obj, key), fallback);
    }

    void StrAt(const JxDoc &d, int t, char *out, unsigned cap)
    {
        if (t < 0 || Jx::Str(d, t, out, cap) < 0) {
            out[0] = 0;
        }
    }

    void StrOf(const JxDoc &d, int obj, const char *key, char *out, unsigned cap)
    {
        StrAt(d, Jx::ObjGet(d, obj, key), out, cap);
    }

    int ColorAt(const JxDoc &d, int obj, const char *key)
    {
        char name[24] = { 0 };
        StrAt(d, Jx::ObjGet(d, obj, key), name, sizeof(name));
        return ColorIndex(name);
    }

    /* ---- drawing ---- */

    bool Begin(Sheet &sheet, const MenuHostApi *host)
    {
        s_sheet = &sheet;
        s_host = host;
        s_opacity = 1.0f;
        s_zoom.scale = 1.0f;
        s_stretch.scale = 1.0f;
        if (!sheet.ready || !host || !EnsureTexture()) {
            return false;
        }
        s_dark = host->themeIsDark() != 0;
        s_black = host->themeIsDark() == 2;
        return true;
    }

    void SetOpacity(float opacity)
    {
        s_opacity = opacity;
    }

    void SetZoom(float scale, float centerX, float centerY)
    {
        s_zoom = { scale, centerX, centerY };
    }

    void SetStretch(float scaleY, float centerY)
    {
        s_stretch = { scaleY, centerY };
    }

    void SetVeil(float opacity)
    {
        s_veil = opacity;
    }

    int Round(float v)
    {
        return (int)floorf(v + 0.5f);
    }

    Rgb Col(int index)
    {
        const Color &c = s_sheet->colors[index];
        return s_black ? c.black : s_dark ? c.dark : c.light;
    }

    Rgb Col(const char *name)
    {
        return Col(ColorIndex(name));
    }

    float AlphaLevel(const char *name)
    {
        for (int i = 0; i < s_sheet->alphaCount; i++) {
            if (strcmp(s_sheet->alphas[i].name, name) == 0) {
                return s_dark ? s_sheet->alphas[i].dark : s_sheet->alphas[i].light;
            }
        }
        return 1.0f;
    }

    const Sprite *Find(const char *name)
    {
        for (int i = 0; i < s_sheet->spriteCount; i++) {
            if (strncmp(s_sheet->sprites[i].name, name, sizeof(s_sheet->sprites[i].name)) == 0) {
                return &s_sheet->sprites[i];
            }
        }
        return NULL;
    }

    void Blit(int x, int y, int w, int h, int tx, int ty, int tw, int th, Rgb c, float a)
    {
        Zoom(x, y, w, h);
        if (w <= 0 || h <= 0 || x >= 1280 || x + w <= 0) {
            return;
        }
        float iw = 1.0f / (float)s_sheet->imageW, ih = 1.0f / (float)s_sheet->imageH;
        s_host->gfxPushIcon((float)x * kPx, (float)y * kPx, (float)w * kPx, (float)h * kPx,
                            0.0f, 0.0f, 0.0f, 0.0f, c.r, c.g, c.b, 0.0f, s_sheet->slot,
                            (float)tx * iw, (float)ty * ih, (float)(tx + tw) * iw, (float)(ty + th) * ih, 0.0f, a * s_opacity);
    }

    void Fill(int x, int y, int w, int h, Rgb c, float a)
    {
        const Sprite *sp = Find("white");
        if (sp) {
            Blit(x, y, w, h, sp->x + 1, sp->y + 1, 2, 2, c, a);
        }
    }

    void Picture(int slot, int x, int y, int w, int h, Rgb tint)
    {
        Zoom(x, y, w, h);
        s_host->gfxPushIcon((float)x * kPx, (float)y * kPx, (float)w * kPx, (float)h * kPx,
                            0.0f, 0.0f, 0.0f, 0.0f, tint.r, tint.g, tint.b, 0.0f, slot,
                            0.0f, 0.0f, 1.0f, 1.0f, 0.0f, s_opacity);
    }

    void PictureTurned(int slot, int x, int y, int w, int h, Rgb tint, float degrees, float pivotX, float pivotY)
    {
        Zoom(x, y, w, h);
        int px = Round(pivotX), py = Round(pivotY), none = 0, also = 0;
        Zoom(px, py, none, also);
        const unsigned quad = s_host->gfxPushIcon((float)x * kPx, (float)y * kPx, (float)w * kPx, (float)h * kPx,
                                                  0.0f, 0.0f, 0.0f, 0.0f, tint.r, tint.g, tint.b, 0.0f, slot,
                                                  0.0f, 0.0f, 1.0f, 1.0f, 0.0f, s_opacity);
        if (degrees != 0.0f && quad != 0xFFFFFFFFu) {
            s_host->gfxTurnIcon(quad, degrees, (float)px * kPx, (float)py * kPx);
        }
    }

    float Opacity() { return s_opacity; }

    void Put(const char *name, Rgb c, int dx, int dy, float a)
    {
        const Sprite *sp = Find(name);
        if (sp) {
            Blit(sp->ox + dx, sp->oy + dy, sp->w, sp->h, sp->x, sp->y, sp->w, sp->h, c, a);
        }
    }

    void Nine(const char *name, int x, int y, int w, int h, Rgb c, float a)
    {
        const Sprite *sp = Find(name);
        if (!sp) {
            return;
        }
        int k = sp->w / 2;
        int px[4] = { x, x + k, x + w - k, x + w };
        int py[4] = { y, y + k, y + h - k, y + h };
        int tx[3] = { sp->x, sp->x + k, sp->x + k + 1 };
        int tn[3] = { k, 1, k };
        int ty[3] = { sp->y, sp->y + k, sp->y + k + 1 };
        for (int j = 0; j < 3; j++) {
            for (int i = 0; i < 3; i++) {
                Blit(px[i], py[j], px[i + 1] - px[i], py[j + 1] - py[j], tx[i], ty[j], tn[i], tn[j], c, a);
            }
        }
    }

    void NineSpan(const char *name, int x, int y, int w, int h, int from, int to, Rgb c)
    {
        const Sprite *sp = Find(name);
        if (!sp) {
            return;
        }
        const int k = sp->w / 2;
        const int cols[4] = { 0, k, w - k, w }, rows[4] = { 0, k, h - k, h };
        for (int j = 0; j < 3; j++) {
            for (int i = 0; i < 3; i++) {
                const int left = from > cols[i] ? from : cols[i], right = to < cols[i + 1] ? to : cols[i + 1];
                if (right > left && rows[j + 1] > rows[j]) {
                    NinePart(sp, x, y, w, h, left, rows[j], right - left, rows[j + 1] - rows[j], c);
                }
            }
        }
    }

    void Shadow(const char *name, int radius, int x, int y, int w, int h)
    {
        const Sprite *sp = Find(name);
        if (!sp) {
            return;
        }
        int m = sp->w / 2 - radius;
        Nine(name, x - m, y - m, w + 2 * m, h + 2 * m, { 0.0f, 0.0f, 0.05f }, kShadowScale);
    }


    void CursorLine(const char *name, int x, int y, int w, int h, int depth, bool round)
    {
        const Sprite *sp = Find(name);
        if (!sp || s_sheet->stopCount <= 0) {
            return;
        }
        const int edge = sp->w / 2;
        const int kStep = w > 100 ? 4 : 2; /* small rings turn faster per pixel */
        const float halfW = (float)w * 0.5f, halfH = (float)h * 0.5f;
        const float aspect = (float)w / (float)h; /* the gradient is stretched with the box */
        float turn = s_sheet->turnSeconds > 0.0f ? s_host->appTime() / s_sheet->turnSeconds : 0.0f;
        turn -= floorf(turn);
        auto segment = [&](int px, int py, int sw, int sh) {
            float dx = (float)px + (float)sw * 0.5f - halfW;
            float dy = ((float)py + (float)sh * 0.5f - halfH) * aspect;
            float t = atan2f(dx, -dy) / 6.2831853f - turn;
            t = (t - floorf(t)) * (float)s_sheet->stopCount;
            int i = (int)t;
            float f = t - (float)i;
            const Rgb &p = s_sheet->stops[i % s_sheet->stopCount];
            const Rgb &q = s_sheet->stops[(i + 1) % s_sheet->stopCount];
            NinePart(sp, x, y, w, h, px, py, sw, sh,
                     { p.r + (q.r - p.r) * f, p.g + (q.g - p.g) * f, p.b + (q.b - p.b) * f });
        };
        auto next = [&](int from, int size, int limit) {
            int to = from + kStep;
            if (from < edge && to > edge) {
                to = edge;
            } else if (from < size - edge && to > size - edge) {
                to = size - edge;
            }
            return to < limit ? to : limit;
        };
        if (round) {
            /* A circle has no straight sides for the strips below to follow: its colour would jump at
             * 3 and 9 o'clock. Paint it in small cells instead, each by its own angle, skipping those
             * the line does not cross. */
            for (int cy = 0, down; cy < h; cy = down) {
                down = next(cy, h, h);
                for (int cx = 0, right; cx < w; cx = right) {
                    right = next(cx, w, w);
                    const float off = hypotf((float)(cx + right) * 0.5f - halfW, (float)(cy + down) * 0.5f - halfH);
                    if (off > halfW - 8.0f && off < halfW + 3.0f) {
                        segment(cx, cy, right - cx, down - cy);
                    }
                }
            }
            return;
        }
        for (int k = 0, to; k < w; k = to) {
            to = next(k, w, w);
            segment(k, 0, to - k, depth);
            segment(k, h - depth, to - k, depth);
        }
        for (int k = depth, to; k < h - depth; k = to) {
            to = next(k, h, h - depth);
            segment(0, k, depth, to - k);
            segment(w - depth, k, depth, to - k);
        }
    }

    const Glyph *FindGlyph(int font, unsigned cp, int phase)
    {
        const Glyph key = { cp, (u8)font, 0, 0, 0, 0, 0, 0, 0, 0.0f };
        int low = 0, high = s_sheet->glyphCount;
        while (low < high) {
            const int mid = (low + high) / 2;
            if (GlyphOrder(s_sheet->glyphs[mid]) < GlyphOrder(key)) {
                low = mid + 1;
            } else {
                high = mid;
            }
        }
        /* Phases of one glyph follow each other; fall back to the first. */
        const Glyph *first = NULL;
        for (int i = low; i < s_sheet->glyphCount && s_sheet->glyphs[i].font == font && s_sheet->glyphs[i].cp == cp; i++) {
            if (s_sheet->glyphs[i].phase == phase) {
                return &s_sheet->glyphs[i];
            }
            first = first ? first : &s_sheet->glyphs[i];
        }
        return first;
    }

    float TextWidth(int font, const char *text)
    {
        float w = 0.0f;
        while (*text) {
            const Glyph *g = FindGlyph(font, s_host->fontNext(&text), 0);
            if (!g) {
                return -1.0f;
            }
            w += g->adv * kPx;
        }
        return w;
    }

    void DrawGlyph(int font, unsigned cp, float pen, int baseFb, Rgb c, int clipL, int clipR)
    {
        int unit = (int)floorf(pen + 0.5f);
        int third = ((unit * 2) % 3 + 3) % 3; /* unit / 1.5 in thirds of a pixel */
        const Glyph *g = FindGlyph(font, cp, third);
        if (g) {
            int ix = g->phase == third ? (unit * 2 - third) / 3 : Round((float)unit / kPx);
            int left = ix + g->ox, right = left + g->w;
            int cut = left < clipL ? clipL - left : 0;
            int w = (right > clipR ? clipR : right) - left - cut;
            Blit(left + cut, baseFb + g->oy, w, g->h, g->x + cut, g->y, w, g->h, c, 1.0f);
        }
    }

    void Text(int font, const char *text, float x, int baseFb, Rgb c)
    {
        while (*text) {
            unsigned cp = s_host->fontNext(&text);
            const Glyph *g = FindGlyph(font, cp, 0);
            if (g) {
                DrawGlyph(font, cp, x, baseFb, c);
                x += g->adv * kPx;
            }
        }
    }

    float TextDrop(int size)
    {
        return (float)size * (901.0f / 1024.0f - 0.5f); /* ascender 901, descender 123 */
    }

    namespace {

        /* One character of a text in a UI size: from the layout's picture when it was baked there,
           else from the menu (names and titles in other scripts). */
        struct Char { unsigned cp; char utf8[8]; const Glyph *baked; float advance; };

        Char NextChar(int size, const char *&text)
        {
            Char c = {};
            const char *start = text;
            c.cp = s_host->fontNext(&text);
            const size_t n = (size_t)(text - start);
            memcpy(c.utf8, start, n < sizeof(c.utf8) ? n : sizeof(c.utf8) - 1);
            c.baked = FindGlyph(size, c.cp, 0);
            c.advance = c.baked ? c.baked->adv * kPx : s_host->fontMeasure(c.utf8, (float)size);
            return c;
        }

        float Width(int size, const char *text)
        {
            float w = 0.0f;
            while (*text) {
                w += NextChar(size, text).advance;
            }
            return w;
        }

    } // namespace

    void UiText(int size, const char *text, float x, float baseline, Rgb c)
    {
        while (*text) {
            const Char one = NextChar(size, text);
            if (one.baked) {
                DrawGlyph(size, one.cp, x, Round(baseline / kPx), c);
            } else {
                s_host->fontDraw(one.utf8, x, baseline, (float)size, c.r, c.g, c.b, s_opacity * (1.0f - s_veil));
            }
            x += one.advance;
        }
    }

    float UiWidth(int size, const char *text)
    {
        return ceilf(Width(size, text));
    }

    void ScrollText(int size, const char *text, float x, float baseline, float boxWidth, float offset, float gap, Rgb c)
    {
        const float width = UiWidth(size, text);
        const int clipL = Round(x / kPx), clipR = Round((x + boxWidth) / kPx);
        float pen = 0.0f;
        while (*text) {
            const Char one = NextChar(size, text);
            const float at = pen - offset + (pen + one.advance < offset ? width + gap : 0.0f);
            pen += one.advance;
            if (at + one.advance < 0.0f || at > boxWidth) {
                continue;
            }
            if (one.baked) {
                DrawGlyph(size, one.cp, x + at, Round(baseline / kPx), c, clipL, clipR);
            } else {
                s_host->fontDrawClipped(one.utf8, x + at, baseline, (float)size, c.r, c.g, c.b,
                                        s_opacity * (1.0f - s_veil), x, x + boxWidth);
            }
        }
    }

    void ReadCurve(const JxDoc &d, int obj, const char *name, Curve &out)
    {
        const int list = Jx::ObjGet(d, obj, name);
        out.count = 0;
        for (int i = 0, n = Jx::ArrSize(d, list); i < n && i < kMaxKeys; i++) {
            const int key = Jx::ArrAt(d, list, i);
            float v[3] = { 0.0f, 0.0f, 0.0f };
            for (int k = 0; k < 3; k++) {
                v[k] = NumAt(d, Jx::ArrAt(d, key, k), 0.0f);
            }
            out.keys[out.count++] = { v[0], v[1], v[2] };
        }
    }

    void ReadInOut(const JxDoc &d, int obj, const char *name, InOut &out)
    {
        const int pair = Jx::ObjGet(d, obj, name);
        ReadCurve(d, pair, "in", out.in);
        ReadCurve(d, pair, "out", out.out);
    }

    float Eval(const Curve &c, float frame, float end)
    {
        if (c.count <= 0) {
            return end;
        }
        frame = fmaxf(frame, c.keys[0].frame);
        for (int i = 1; i < c.count; i++) {
            const Key &a = c.keys[i - 1], &b = c.keys[i];
            if (frame < b.frame) {
                const float span = b.frame - a.frame, t = (frame - a.frame) / span, u = t - 1.0f;
                return a.value + t * t * (3.0f - 2.0f * t) * (b.value - a.value) +
                                span * t * u * (u * a.slope + t * b.slope);
            }
        }
        return c.keys[c.count - 1].value;
    }

    float LastFrame(const Curve &c)
    {
        return c.count > 0 ? c.keys[c.count - 1].frame : 0.0f;
    }

    bool Running(const Curve &c, float frame)
    {
        return (float)frame <= LastFrame(c);
    }

    float Clamp01(float v)
    {
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }

    Box Snap(float x, float y, float w, float h)
    {
        const int left = Round(x / kPx), top = Round(y / kPx);
        return { left, top, Round((x + w) / kPx) - left, Round((y + h) / kPx) - top };
    }

    void HLine(float x, float y, float w, Rgb c)
    {
        /* One design unit, kept to the one row its middle falls in so the rule stays crisp. */
        const Box b = Snap(x, 0.0f, w, 0.0f);
        Fill(b.x, (int)floorf((y + 0.5f) / kPx), b.w, 1, c, 1.0f / kPx);
    }

    void VLine(float x, float y, float h, Rgb c)
    {
        const Box b = Snap(0.0f, y, 0.0f, h);
        const float left = (x - 0.5f) / kPx, right = (x + 0.5f) / kPx;
        for (int column = (int)floorf(left); (float)column < right - 0.01f; column++) {
            const float from = left > (float)column ? left : (float)column;
            const float to = right < (float)column + 1.0f ? right : (float)column + 1.0f;
            if (to - from > 0.01f) {
                Fill(column, b.y, 1, b.h, c, to - from);
            }
        }
    }

    void UiLine(int size, const char *text, float x, float centerY, Rgb c)
    {
        UiText(size, text, x, centerY + TextDrop(size), c);
    }

    void CentredLines(int size, const char *text, float x, float y, Rgb c)
    {
        char line[200];
        int count = 1;
        for (const char *p = text; *p; p++) {
            count += *p == '\n';
        }
        const float step = (float)size * kLineHeight;
        float at = y - step * (float)(count - 1) * 0.5f;
        for (const char *p = text; *p; at += step) {
            const char *end = strchr(p, '\n');
            const size_t n = end ? (size_t)(end - p) : strlen(p);
            snprintf(line, sizeof(line), "%.*s", (int)n, p);
            p += n + (end ? 1 : 0);
            const float w = TextWidth(size, line);
            UiLine(size, line, x - (w > 0.0f ? w : 0.0f) * 0.5f, at, c);
        }
    }

    void Spinner(const char *prefix, float x, float y, float frame, int turnFrames, Rgb c)
    {
        const int half = turnFrames >= 2 ? turnFrames / 2 : 1;
        const int step = (int)fmodf(frame, (float)(2 * half));
        char name[20];
        snprintf(name, sizeof(name), "%s_%02d", prefix, step % half);
        const Sprite *sp = Find(name);
        if (sp) {
            const bool turned = step >= half; /* the ring is symmetric */
            Blit(Round(x / kPx) - sp->w / 2, Round(y / kPx) - sp->h / 2, sp->w, sp->h,
                 turned ? sp->x + sp->w : sp->x, turned ? sp->y + sp->h : sp->y,
                 turned ? -sp->w : sp->w, turned ? -sp->h : sp->h, c, 1.0f);
        }
    }

    void UiFit(int size, int narrow, const char *text, float x, float centerY, float width, Rgb c)
    {
        const char *first = text;
        const bool fits = UiWidth(size, text) <= width || !FindGlyph(narrow, s_host->fontNext(&first), 0);
        UiText(fits ? size : narrow, text, x, centerY + TextDrop(size), c);
    }

    float Paragraph(int size, const char *text, float x, float y, float width, Rgb c, bool draw, bool centred)
    {
        const float step = (float)size * kLineHeight;
        char line[320];
        float height = 0.0f, indent = 0.0f;
        bool starts = true; /* at the first line of a paragraph */
        while (*text) {
            /* A paragraph opening with stock's diamond hangs its further lines past it. */
            if (starts) {
                indent = strncmp(text, "\xE2\x97\x86", 3) == 0 ? UiWidth(size, "\xE2\x97\x86") : 0.0f;
            }
            const float room = width - (starts ? 0.0f : indent);
            size_t fit = 0;
            for (size_t n = 0; n < sizeof(line); n++) {
                const char end = text[n];
                if (end != ' ' && end != '\n' && end != '\v' && end != 0) {
                    continue;
                }
                memcpy(line, text, n);
                line[n] = 0;
                if (fit > 0 && UiWidth(size, line) > room) {
                    break;
                }
                fit = n;
                if (end != ' ') {
                    break;
                }
            }
            memcpy(line, text, fit);
            line[fit] = 0;
            if (draw) {
                const float left = centred ? floorf((width - UiWidth(size, line)) * 0.5f) : starts ? 0.0f : indent;
                UiLine(size, line, x + left, y + height + step * 0.5f, c);
            }
            height += step;
            text += fit;
            while (*text == ' ') {
                text++;
            }
            /* '\v' ends a paragraph as stock's gap tag does: a new line, and 0.6 of one more. */
            starts = *text == '\n' || *text == '\v';
            height += *text == '\v' ? step * 0.6f : 0.0f;
            text += starts ? 1 : 0;
        }
        return height;
    }

    static const unsigned kPadHandheld = 0xE121;

    void PlayerLights(float px, float py, Rgb on, Rgb glow, Rgb off)
    {
        if (s_host->padGlyph() == kPadHandheld) {
            return; /* only a wireless controller has a player number */
        }
        const int x = Round(px / kPx), y = Round(py / kPx);
        for (int i = 0; i < 4; i++) {
            char name[20];
            if (i == 0) {
                Put("led_glow0", glow, x, y);
            }
            snprintf(name, sizeof(name), i == 0 ? "led_on%d" : "led_off%d", i);
            Put(name, i == 0 ? on : off, x, y);
        }
    }

    void Controller(float px, float py, Rgb ink)
    {
        const int x = Round(px / kPx), y = Round(py / kPx);
        const Glyph *pad = FindGlyph(FontPad, s_host->padGlyph(), 0);
        if (s_host->padGlyph() == 0xE122) {
            Put("joycons", ink, x, y);
        } else if (pad && s_host->padGlyph() == kPadHandheld) {
            /* No player light: centred on the space the light (x - 56) and the icon (to x + 32) share. */
            Blit(x - 8 - pad->w / 2, y - pad->h / 2, pad->w, pad->h, pad->x, pad->y, pad->w, pad->h, ink, 1.0f);
        } else if (pad) {
            Blit(x - 23 + pad->ox, y + 17 + pad->oy, pad->w, pad->h, pad->x, pad->y, pad->w, pad->h, ink, 1.0f);
        }
    }

    void Hint(float &right, float y, const char *glyph, const char *text, Rgb ink, bool live)
    {
        /* 36 px glyph, 16 gap, text, 43 between hints. */
        const float x = right - UiWidth(FontUi, text);
        UiText(FontUi, text, x, y + TextDrop(FontUi), ink);
        Text(FontBtn, glyph, x - 51.0f, Round(y / kPx) + 9, ink);
        if (live) {
            unsigned button = kLitHint;
            for (const char *c = glyph; *c; c++) {
                button = button * 31u + (unsigned char)*c;
            }
            /* LCmnBtnFooter's L_Overlay: over the contents, margin 20, 86 high, radius 10. */
            const Box over = Snap(x - 71.0f, y - 43.0f, right - x + 91.0f, 86.0f);
            const float lit = Lit(button, over);
            if (lit > 0.0f) {
                Nine("btn_base", over.x, over.y, over.w, over.h, Highlight(), lit);
            }
        }
        right = x - 52.0f - 43.0f;
    }

    namespace {
        Cues s_cues;
        Rgb s_highlight[2]; /* light, dark */

        constexpr int kQueued = 8, kPanPoints = 8, kCentred = 24;
        char s_queue[kQueued][kClipName];
        int s_queued = 0;
        float s_aim = 0.0f, s_touchX = 0.0f; /* -1 to 1 across the screen */
        bool s_hasTouch = false;

        /* The finger that may hold a button: where it landed and what was under it then. */
        constexpr int kLitMost = 4;
        InOut s_light;
        bool s_cursorHidden = false;
        constexpr float kFooterTop = 972.0f; /* design units: the footer's buttons are below */
        bool s_holding = false;
        int s_holder = -1;
        float s_downX = 0.0f, s_downY = 0.0f;
        Frames s_since = 1000; /* frames since it landed or, once let go, since it left */
        unsigned s_lit[kLitMost] = {};
        int s_litCount = 0;
        float s_pan[kPanPoints][2];
        int s_panPoints = 0;
        char s_centred[kCentred][kClipName];
        int s_centredCount = 0;

        /// @brief Stock's curve of a button's place (PosX) to its pan.
        float PanOf(float at)
        {
            for (int i = 1; i < s_panPoints; i++) {
                if (at <= s_pan[i][0] || i == s_panPoints - 1) {
                    const float span = s_pan[i][0] - s_pan[i - 1][0];
                    const float t = span > 0.0f ? Clamp01((at - s_pan[i - 1][0]) / span) : 0.0f;
                    return s_pan[i - 1][1] + (s_pan[i][1] - s_pan[i - 1][1]) * t;
                }
            }
            return 0.0f;
        }
    }

    Rgb Highlight() { return s_highlight[s_dark ? 1 : 0]; }

    void Aim(float x) { s_aim = x / 640.0f - 1.0f; }

    void Finger(const LayoutTouch &t)
    {
        s_touchX = t.x / 960.0f - 1.0f;
        s_hasTouch = true;
        if (t.phase == kLayoutTouchDown && !s_holding) {
            s_holding = true;
            s_holder = t.fingerId;
            s_downX = t.x;
            s_downY = t.y;
            s_since = 0;
            s_litCount = 0;
            s_cursorHidden = s_cursorHidden || t.y < kFooterTop;
        } else if (s_holding && t.fingerId == s_holder
                   && (t.phase == kLayoutTouchUp || fabsf(t.x - s_downX) >= S2Motion::kDragStart
                       || fabsf(t.y - s_downY) >= S2Motion::kDragStart)) {
            s_holding = false;
            s_since = 0;
        }
    }

    bool CursorHidden() { return s_cursorHidden; }
    void ShowCursor() { s_cursorHidden = false; }

    float Lit(unsigned button, const Box &hit)
    {
        bool held = false;
        for (int i = 0; i < s_litCount && !held; i++) {
            held = s_lit[i] == button;
        }
        /* Only as the finger lands: a screen that opens under a resting finger does not light. */
        if (!held && s_holding && s_since <= 1 && s_litCount < kLitMost) {
            const float x = s_downX / 1.5f, y = s_downY / 1.5f;
            if (x >= (float)hit.x && x < (float)(hit.x + hit.w) && y >= (float)hit.y && y < (float)(hit.y + hit.h)) {
                s_lit[s_litCount++] = button;
                held = true;
            }
        }
        if (!held) {
            return 0.0f;
        }
        return Clamp01(Eval(s_holding ? s_light.in : s_light.out, s_holding ? s_since + 1.0f : (float)s_since, 0.0f));
    }

    void FlushCues(const MenuHostApi *host)
    {
        const float pan = PanOf(s_hasTouch ? s_touchX : s_aim);
        for (int i = 0; i < s_queued; i++) {
            bool centred = false;
            for (int k = 0; k < s_centredCount && !centred; k++) {
                centred = strcmp(s_queue[i], s_centred[k]) == 0;
            }
            host->sfxPlayAt(s_queue[i], centred ? 0.0f : pan);
        }
        s_queued = 0;
        s_hasTouch = false;
        s_since += s_since < 1000 ? FrameClock::Step() : 0.0f;
    }

    void ReadCues(const JxDoc &d)
    {
        const int obj = Jx::ObjGet(d, 0, "sounds");
        const auto one = [&](const char *key, char *out) { StrOf(d, obj, key, out, kClipName); };
        const auto two = [&](const char *key, char (&out)[2][kClipName]) {
            const int list = Jx::ObjGet(d, obj, key);
            for (int i = 0; list >= 0 && i < 2 && i < Jx::ArrSize(d, list); i++) {
                StrAt(d, Jx::ArrAt(d, list, i), out[i], kClipName);
            }
        };
        one("touch", s_cues.touch);
        one("untouch", s_cues.untouch);
        const int highlight = Jx::ObjGet(d, 0, "highlight");
        s_highlight[0] = HexAt(d, Jx::ObjGet(d, highlight, "light"));
        s_highlight[1] = HexAt(d, Jx::ObjGet(d, highlight, "dark"));
        ReadInOut(d, Jx::ObjGet(d, 0, "animations"), "touch", s_light);
        one("scrollLimit", s_cues.scrollLimit);
        two("select", s_cues.select);
        two("toggle", s_cues.toggle);
        two("radio", s_cues.radio);
        two("accent", s_cues.accent);
        two("slider", s_cues.slider);
        two("user", s_cues.user);
        two("slot", s_cues.slot);

        const int pan = Jx::ObjGet(d, 0, "pan");
        const int curve = Jx::ObjGet(d, pan, "curve");
        s_panPoints = 0;
        for (int i = 0; curve >= 0 && i < Jx::ArrSize(d, curve) && i < kPanPoints; i++, s_panPoints++) {
            const int point = Jx::ArrAt(d, curve, i);
            s_pan[i][0] = NumAt(d, Jx::ArrAt(d, point, 0), 0.0f);
            s_pan[i][1] = NumAt(d, Jx::ArrAt(d, point, 1), 0.0f);
        }
        const int centred = Jx::ObjGet(d, pan, "centred");
        s_centredCount = 0;
        for (int i = 0; centred >= 0 && i < Jx::ArrSize(d, centred) && i < kCentred; i++) {
            StrAt(d, Jx::ArrAt(d, centred, i), s_centred[s_centredCount++], kClipName);
        }
        one("toggleDecide", s_cues.toggleDecide);
        one("toggleOn", s_cues.toggleOn);
        one("toggleOff", s_cues.toggleOff);
        one("radioCheck", s_cues.radioCheck);
        one("radioUnchanged", s_cues.radioUnchanged);
        one("popupClose", s_cues.popupClose);
        one("popupCloseTouch", s_cues.popupCloseTouch);
        one("sliderStart", s_cues.sliderStart);
        one("sliderFinish", s_cues.sliderFinish);
    }

    const Cues &Cue() { return s_cues; }

    void Play(const char *clip)
    {
        if (clip && clip[0] && s_queued < kQueued) {
            snprintf(s_queue[s_queued++], kClipName, "%s", clip);
        }
    }

} /* namespace S2Kit */
