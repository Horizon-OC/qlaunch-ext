/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Document.hpp"
#include "S2DateTime.hpp"
#include "S2Bluetooth.hpp"
#include "S2Network.hpp"
#include "S2DataMng.hpp"
#include "S2Disconnect.hpp"
#include "S2Calibrate.hpp"
#include "S2List.hpp"
#include "S2Motion.hpp"
#include <math.h>
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include "../../../src/third_party/stb_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2Document {

    using namespace S2Kit;

    namespace {

        constexpr int kMaxDocs = 20;
        constexpr int kMaxRows = 8;
        constexpr unsigned kTextCap = 128u * 1024u; /* the agreement in Japanese is about half of it */
        constexpr unsigned kImageCap = 512u * 1024u;
        constexpr int kMaxLines = 2400;
        constexpr unsigned kRefresh = 60;           /* controllers come and go */
        constexpr float kScrollStep = 18.0f;        /* per frame while a direction is held */

        enum Kind { KindText, KindList, KindImage, KindDate, KindPair, KindNet, KindNetTest, KindData, KindDisconnect, KindCalibrate };

        struct Row {
            char label[48], title[32], key[16];
            char missing[24];  /* shown for a value the console does not give */
            char absent[24];   /* shown when there is no such thing; empty: the row is left out */
            bool shade;
        };
        struct Doc {
            char name[12];
            Kind kind;
            char title[48], titleKey[16], key[16];
            float width, gap;
            int size;
            float rowHeight, inset;
            int labelSize, captionSize, valueSize;
            Row rows[kMaxRows];
            int rowCount;
            S2Kit::InOut page; /* as it comes and goes */
            int mode;          /* of a calibration */
            float shift;       /* how far it slides meanwhile */
        };

        Doc s_docs[kMaxDocs];
        int s_docCount = 0;

        const Doc *s_doc = NULL;
        const MenuHostApi *s_host = NULL;
        Area s_area = {};
        char s_title[64] = { 0 };

        char *s_text = NULL;
        struct Line { u32 start; u16 length; };
        Line *s_lines = NULL;
        int s_lineCount = 0;

        struct Value { bool shown, present; char text[32]; } s_values[kMaxRows];
        unsigned s_age = 0;

        int s_slot = -1; /* kept: freed slot numbers are never used again */
        int s_imageW = 0, s_imageH = 0;

        float s_scroll = 0.0f, s_height = 0.0f;
        S2List::Drag s_drag; /* a finger on the page */
        float s_dx = 0.0f;
        S2Motion::Motion s_motion = {};
        unsigned s_changeFrame = 0;
        bool s_leaving = false, s_left = false;

        /* ---- loading ---- */

        /// @return Bytes of the UTF-8 character at p.
        int CharLength(const char *p)
        {
            const unsigned char c = (unsigned char)*p;
            int n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4;
            for (int i = 1; i < n; i++) {
                if (!p[i]) {
                    return i;
                }
            }
            return n;
        }

        /// @brief Characters a line may break after without a space: the CJK ranges, from U+2E80.
        bool Breaks(const char *p)
        {
            const unsigned char a = (unsigned char)p[0];
            return (a >= 0xE3 && a <= 0xE9) || (a == 0xE2 && (unsigned char)p[1] >= 0xBA) || (a == 0xEF && (unsigned char)p[1] >= 0xBC);
        }

        void AddLine(const char *from, const char *to)
        {
            while (to > from && (to[-1] == ' ' || to[-1] == '\r')) {
                to--;
            }
            if (s_lineCount < kMaxLines) {
                const size_t n = (size_t)(to - from);
                s_lines[s_lineCount++] = { (u32)(from - s_text), (u16)(n > 0xFFFF ? 0xFFFF : n) };
            }
        }

        /// @brief Break the text into lines once, a word or a CJK character at a time.
        void Wrap(int size, float width)
        {
            const char *line = s_text, *p = s_text;
            float used = 0.0f;
            char word[200];
            s_lineCount = 0;
            while (*p) {
                if (*p == '\n') {
                    AddLine(line, p);
                    line = ++p;
                    used = 0.0f;
                    continue;
                }
                size_t n = 0;
                if (*p == ' ') {
                    n = 1;
                } else if (Breaks(p)) {
                    n = (size_t)CharLength(p);
                } else {
                    while (p[n] && p[n] != ' ' && p[n] != '\n' && !Breaks(p + n) && n + 4 < sizeof(word)) {
                        n += (size_t)CharLength(p + n);
                    }
                }
                memcpy(word, p, n);
                word[n] = 0;
                const float w = *p == ' ' ? (float)size * 0.25f : UiWidth(size, word);
                if (*p != ' ' && used + w > width && p > line) {
                    AddLine(line, p);
                    line = p;
                    used = 0.0f;
                }
                used += w;
                p += n;
            }
            if (p > line) {
                AddLine(line, p);
            }
        }

        bool LoadText(const Doc &doc)
        {
            s_text = (char *)malloc(kTextCap);
            s_lines = (Line *)malloc(sizeof(Line) * kMaxLines);
            if (!s_text || !s_lines || s_host->settingText(doc.key, s_text, kTextCap) <= 0) {
                return false;
            }
            Wrap(doc.size, doc.width);
            s_height = 2.0f * doc.gap + (float)s_lineCount * (float)doc.size * kLineHeight;
            return true;
        }

        bool LoadImage(const Doc &doc)
        {
            char *file = (char *)malloc(kImageCap);
            const int len = file ? s_host->settingText(doc.key, file, kImageCap) : -1;
            int channels = 0;
            unsigned char *pixels = len > 0 ? stbi_load_from_memory((const stbi_uc *)file, len, &s_imageW, &s_imageH, &channels, 4) : NULL;
            free(file);
            s_slot = s_slot >= 0 || !pixels ? s_slot : s_host->gfxTexAlloc();
            const bool ok = pixels && s_slot >= 0 && s_host->gfxTexUploadRgba(s_slot, pixels, s_imageW, s_imageH) != 0;
            stbi_image_free(pixels);
            s_height = 2.0f * doc.gap + (float)s_imageH * kPx;
            return ok;
        }

        void ReadList(const Doc &doc)
        {
            bool any = false;
            int shown = 0;
            for (int i = 0; i < doc.rowCount; i++) {
                const Row &row = doc.rows[i];
                Value &value = s_values[i];
                value.text[0] = 0;
                const int len = s_host->settingText(row.key, value.text, sizeof(value.text));
                value.present = len >= 0;
                /* A row with its own text for "not there" stands in when no row before it is. */
                value.shown = value.present || (row.absent[0] && !any);
                any |= value.present && row.label[0] && i >= 2; /* from the third row on: controllers */
                shown += value.shown;
            }
            s_height = 2.0f * doc.gap + (float)shown * doc.rowHeight;
        }

        float MaxScroll() { return s_height > s_area.h ? s_height - s_area.h : 0.0f; }

        void Scroll(float by)
        {
            s_scroll += by;
            s_scroll = s_scroll < 0.0f ? 0.0f : s_scroll > MaxScroll() ? MaxScroll() : s_scroll;
        }

        bool Network() { return s_doc && (s_doc->kind == KindNet || s_doc->kind == KindNetTest); }

        /* ---- drawing ---- */

        void DrawText(const Doc &doc, const Ink &ink, float opacity)
        {
            const float step = (float)doc.size * kLineHeight;
            const float left = 960.0f - doc.width * 0.5f + s_dx, top = s_area.y + doc.gap - s_scroll;
            char line[600];
            for (int i = 0; i < s_lineCount; i++) {
                const float y = top + (float)i * step;
                if (y + step <= s_area.y || y >= s_area.y + s_area.h) {
                    continue;
                }
                const size_t n = s_lines[i].length < sizeof(line) - 1 ? s_lines[i].length : sizeof(line) - 1;
                memcpy(line, s_text + s_lines[i].start, n);
                line[n] = 0;
                /* The menu's own font lies above the header and footer, so a line that needs it
                   fades out before it reaches them. */
                float shown = 1.0f;
                if (TextWidth(doc.size, line) < 0.0f) {
                    const float above = y - s_area.y, below = s_area.y + s_area.h - (y + step);
                    shown = Clamp01((above < below ? above : below) / step);
                }
                if (shown > 0.0f) {
                    SetOpacity(opacity * shown);
                    UiLine(doc.size, line, left, y + step * 0.5f, ink.text);
                    SetOpacity(opacity);
                }
            }
        }

        /// @brief LSetTextInfoSerial: the name on the left, what the number is and the number on the right.
        void DrawList(const Doc &doc, const Ink &ink)
        {
            const float left = 960.0f - doc.width * 0.5f + s_dx, right = left + doc.width - doc.inset;
            const float caption = (float)doc.captionSize * kLineHeight, value = (float)doc.valueSize * kLineHeight;
            float y = s_area.y + doc.gap - s_scroll;
            for (int i = 0; i < doc.rowCount; i++) {
                const Row &row = doc.rows[i];
                if (!s_values[i].shown) {
                    continue;
                }
                if (y + doc.rowHeight > s_area.y && y < s_area.y + s_area.h) {
                    if (!row.shade) {
                        const Box b = Snap(left, y, doc.width, doc.rowHeight);
                        Nine("card", b.x, b.y, b.w, b.h, ink.plate);
                    }
                    const float center = y + doc.rowHeight * 0.5f, top = center - (caption + value) * 0.5f;
                    UiLine(doc.labelSize, row.label, left + doc.inset, center, ink.text);
                    if (!s_values[i].present) {
                        UiLine(doc.valueSize, row.absent, right - UiWidth(doc.valueSize, row.absent), center, ink.sub);
                    } else {
                        const char *text = s_values[i].text[0] ? s_values[i].text : row.missing;
                        UiLine(doc.captionSize, row.title, right - UiWidth(doc.captionSize, row.title), top + caption * 0.5f, ink.sub);
                        UiLine(doc.valueSize, text, right - UiWidth(doc.valueSize, text), top + caption + value * 0.5f, ink.text);
                    }
                }
                y += doc.rowHeight;
            }
        }

    } // namespace

    void Read(const JxDoc &d, int list)
    {
        s_docCount = 0;
        for (int i = 0, n = Jx::ArrSize(d, list); i < n && s_docCount < kMaxDocs; i++) {
            const int obj = Jx::ArrAt(d, list, i);
            Doc &doc = s_docs[s_docCount++];
            memset(&doc, 0, sizeof(doc));
            char kind[12];
            StrOf(d, obj, "name", doc.name, sizeof(doc.name));
            StrOf(d, obj, "kind", kind, sizeof(kind));
            doc.kind = strcmp(kind, "list") == 0 ? KindList : strcmp(kind, "image") == 0 ? KindImage
                     : strcmp(kind, "date") == 0 ? KindDate : strcmp(kind, "btpair") == 0 ? KindPair
                     : strcmp(kind, "net") == 0 ? KindNet : strcmp(kind, "nettest") == 0 ? KindNetTest
                     : strcmp(kind, "data") == 0 ? KindData : strcmp(kind, "disconnect") == 0 ? KindDisconnect
                     : strcmp(kind, "calibration") == 0 ? KindCalibrate : KindText;
            if (doc.kind == KindDate) {
                S2DateTime::Read(d, obj);
            } else if (doc.kind == KindPair) {
                S2Bluetooth::Read(d, obj);
            } else if (doc.kind == KindDisconnect) {
                S2Disconnect::Read(d, obj);
            } else if (doc.kind == KindCalibrate) {
                doc.mode = S2Calibrate::Read(d, obj);
            }
            StrOf(d, obj, "title", doc.title, sizeof(doc.title));
            StrOf(d, obj, "titleKey", doc.titleKey, sizeof(doc.titleKey));
            StrOf(d, obj, "key", doc.key, sizeof(doc.key));
            ReadInOut(d, obj, "page", doc.page);
            doc.shift = NumOr(d, obj, "shift", 0.0f);
            doc.width = NumOr(d, obj, "width", 1216.0f);
            doc.gap = NumOr(d, obj, "gap", 64.0f);
            doc.size = (int)NumOr(d, obj, "size", 32.0f);
            doc.rowHeight = NumOr(d, obj, "rowHeight", 112.0f);
            doc.inset = NumOr(d, obj, "inset", 30.0f);
            doc.labelSize = (int)NumOr(d, obj, "labelSize", 32.0f);
            doc.captionSize = (int)NumOr(d, obj, "captionSize", 25.0f);
            doc.valueSize = (int)NumOr(d, obj, "valueSize", 28.0f);
            const int rows = Jx::ObjGet(d, obj, "rows");
            for (int k = 0, m = Jx::ArrSize(d, rows); k < m && doc.rowCount < kMaxRows; k++) {
                const int entry = Jx::ArrAt(d, rows, k);
                Row &row = doc.rows[doc.rowCount++];
                StrOf(d, entry, "label", row.label, sizeof(row.label));
                StrOf(d, entry, "title", row.title, sizeof(row.title));
                StrOf(d, entry, "key", row.key, sizeof(row.key));
                StrOf(d, entry, "missing", row.missing, sizeof(row.missing));
                StrOf(d, entry, "absent", row.absent, sizeof(row.absent));
                row.shade = NumOr(d, entry, "shade", 0.0f) != 0.0f;
            }
        }
    }

    void SetStyle(const Style &style)
    {
        S2DateTime::SetStyle(style);
        S2Bluetooth::SetStyle(style);
        S2Network::SetStyle(style);
        S2DataMng::SetStyle(style);
    }

    bool Left()
    {
        return s_doc && (s_doc->kind == KindDate ? S2DateTime::Left()
                         : s_left || (s_doc->kind == KindCalibrate && S2Calibrate::Left())
                         || (s_doc->kind == KindDisconnect && S2Disconnect::Left()));
    }

    bool Open(const MenuHostApi *host, const char *name, Area area)
    {
        Close();
        s_host = host;
        const Doc *doc = NULL;
        for (int i = 0; i < s_docCount; i++) {
            doc = strcmp(s_docs[i].name, name) == 0 ? &s_docs[i] : doc;
        }
        if (!doc) {
            return false;
        }
        s_area = area;
        s_scroll = 0.0f;
        s_age = 0;
        s_drag.Reset();
        s_motion = {};
        s_changeFrame = 0;
        s_leaving = s_left = false;
        snprintf(s_title, sizeof(s_title), "%s", doc->title);
        if (doc->titleKey[0]) {
            char title[sizeof(s_title)] = { 0 };
            if (host->settingText(doc->titleKey, title, sizeof(title)) > 0) {
                memcpy(s_title, title, sizeof(s_title));
                s_title[sizeof(s_title) - 1] = 0;
            }
        }
        bool ok = true;
        s_height = 0.0f;
        if (doc->kind == KindDate) {
            S2DateTime::Open(host, area);
        } else if (doc->kind == KindPair) {
            S2Bluetooth::OpenPair(host, area);
        } else if (doc->kind == KindNet || doc->kind == KindNetTest) {
            S2Network::Open(host, area, doc->kind == KindNetTest, doc->page, doc->shift);
        } else if (doc->kind == KindDisconnect) {
            S2Disconnect::Open(host);
        } else if (doc->kind == KindCalibrate) {
            ok = S2Calibrate::Open(host, doc->mode);
        } else if (doc->kind == KindData) {
            S2DataMng::Open(host, area, doc->name, doc->page);
        } else if (doc->kind == KindText) {
            ok = LoadText(*doc);
        } else if (doc->kind == KindImage) {
            ok = LoadImage(*doc);
        } else {
            ReadList(*doc);
        }
        s_doc = doc;
        if (!ok) {
            Close();
        }
        return ok;
    }

    void Close()
    {
        if (s_doc && s_doc->kind == KindPair) {
            S2Bluetooth::ClosePair(s_host);
        }
        if (Network()) {
            S2Network::Close();
        }
        if (s_doc && s_doc->kind == KindData) {
            S2DataMng::Close();
        }
        if (s_doc && s_doc->kind == KindCalibrate) {
            S2Calibrate::Close(s_host);
        }
        free(s_text);
        free(s_lines);
        s_text = NULL;
        s_lines = NULL;
        s_lineCount = 0;
        s_doc = NULL;
    }

    void Unload(const MenuHostApi *host)
    {
        Close();
        S2DateTime::Unload();
        if (host) {
            S2DataMng::Unload(host);
            S2Calibrate::Unload(host);
        }
        if (host && s_slot >= 0) {
            host->gfxTexFree(s_slot);
        }
        s_slot = -1;
        s_docCount = 0;
    }

    bool DrawHeader(float x, float y, S2Kit::Rgb ink)
    {
        return s_doc && s_doc->kind == KindData && S2DataMng::DrawHeader(x, y, ink);
    }

    const char *Title()
    {
        return s_doc && s_doc->kind == KindDate   ? S2DateTime::Title()
               : s_doc && s_doc->kind == KindData ? S2DataMng::Title()
               : Network()                        ? S2Network::Title()
                                                  : s_title;
    }

    bool Back()
    {
        if (!s_doc) {
            return false;
        }
        if (s_doc->kind == KindDate) {
            return S2DateTime::Back();
        }
        if (s_doc->kind == KindCalibrate && !s_leaving && S2Calibrate::Back(s_host)) {
            return true;
        }
        if (Network() && !s_leaving && S2Network::Back()) {
            return true;
        }
        if (s_doc->kind == KindData && !s_leaving && S2DataMng::Back()) {
            return true;
        }
        if (!s_leaving) {
            if (s_doc->kind == KindPair) {
                S2Bluetooth::ClosePair(s_host);
            }
            s_leaving = true;
            s_changeFrame = 0;
            s_motion.frames = 0;
        }
        return true;
    }

    bool Takes() { return s_doc && (s_doc->kind == KindDate || (Network() && S2Network::Takes()) || (s_doc->kind == KindPair && S2Bluetooth::PairTakes())
                                  || (s_doc->kind == KindData && S2DataMng::Takes())); }

    bool Answer(const MenuHostApi *host, const char *button)
    {
        return s_doc && s_doc->kind == KindCalibrate && S2Calibrate::Answer(host, button);
    }

    const char *Key(int index, unsigned long long &button, const char *&glyph)
    {
        return s_doc && !s_leaving && s_doc->kind == KindCalibrate ? S2Calibrate::Key(index, button, glyph) : NULL;
    }

    bool Searches()
    {
        return !s_leaving && ((s_doc && s_doc->kind == KindPair && S2Bluetooth::PairSearches())
                              || (Network() && S2Network::Searches()));
    }

    void DrawOver(const Ink &ink)
    {
        if (Network() && !s_leaving) {
        }
    }

    void Draw(const MenuHostApi *host, const Ink &ink, float opacity)
    {
        s_host = host;
        if (!s_doc) {
            return;
        }
        if (s_doc->kind == KindPair && S2Bluetooth::TakeDone()) {
            Back();
        }
        if (s_doc->kind == KindDate) {
            S2DateTime::Draw(host, ink, opacity);
            return;
        }
        /* The page comes or goes. */
        S2Motion::Step(s_motion, s_scroll);
        const float frame = (float)++s_changeFrame;
        const float page = Clamp01(s_leaving ? Eval(s_doc->page.out, frame, 0.0f) : Eval(s_doc->page.in, frame, 1.0f));
        if (s_leaving && frame >= LastFrame(s_doc->page.out)) {
            s_left = true;
            return;
        }
        s_dx = s_doc->shift * (1.0f - page);
        const float base = opacity;
        opacity = base * page;
        SetOpacity(opacity);
        if (s_doc->kind == KindPair) {
            S2Bluetooth::DrawPair(host, ink, opacity, s_dx);
        } else if (Network()) {
            S2Network::Draw(host, ink, opacity, s_dx);
        } else if (s_doc->kind == KindData) {
            S2DataMng::Draw(host, ink, opacity, s_dx);
        } else if (s_doc->kind == KindDisconnect) {
            S2Disconnect::Draw(host, ink, s_dx);
        } else if (s_doc->kind == KindCalibrate) {
            S2Calibrate::Draw(host, ink, s_dx);
        } else if (s_doc->kind == KindText) {
            DrawText(*s_doc, ink, opacity);
        } else if (s_doc->kind == KindList) {
            if (++s_age >= kRefresh) {
                s_age = 0;
                ReadList(*s_doc);
                Scroll(0.0f);
            }
            DrawList(*s_doc, ink);
        } else if (s_slot >= 0) {
            /* As stock: one pixel of the picture to one of the screen, in the middle. */
            const int x = 640 - s_imageW / 2 + Round(s_dx / kPx);
            const float spare = s_area.h - (float)s_imageH * kPx;
            const int y = Round((s_area.y + (spare > 0.0f ? spare * 0.5f : s_doc->gap - s_scroll)) / kPx);
            Fill(x, y, s_imageW, s_imageH, { 1.0f, 1.0f, 1.0f }); /* its marks are dark: keep them readable */
            Picture(s_slot, x, y, s_imageW, s_imageH);
        }
        if (s_height > s_area.h) {
            const float track = 820.0f, bar = track * s_area.h / s_height;
            const float y = s_area.y + (s_area.h - track) * 0.5f + (track - bar) * Clamp01(s_scroll / MaxScroll());
            const Box b = Snap(1878.0f, y, 6.0f, bar);
            Fill(b.x, b.y, b.w, b.h, ink.rule);
        }
        SetOpacity(base);
    }

    void Input(const MenuHostApi *host, const Pad &pad)
    {
        s_host = host;
        if (s_doc && s_doc->kind == KindDate) {
            S2DateTime::Input(host, pad);
            return;
        }
        if (s_leaving) {
            return;
        }
        if (s_doc && s_doc->kind == KindPair) {
            S2Bluetooth::InputPair(host, pad);
            return;
        }
        if (Network()) {
            S2Network::Input(host, pad);
            return;
        }
        if (s_doc && s_doc->kind == KindData) {
            S2DataMng::Input(host, pad);
            return;
        }
        if (s_doc && s_doc->kind == KindDisconnect) {
            S2Disconnect::Input(host, pad);
            return;
        }
        if (s_doc && s_doc->kind == KindCalibrate) {
            S2Calibrate::Input(host, pad);
            return;
        }
        const unsigned long long held = pad.held;
        const LayoutTouch *touches = pad.touches;
        const int count = pad.touchCount;
        if (held & HidNpadButton_AnyUp) {
            Scroll(-kScrollStep);
        } else if (held & HidNpadButton_AnyDown) {
            Scroll(kScrollStep);
        }
        s_drag.Begin(touches, count, s_motion);
        s_drag.Follow(touches, count, s_scroll, s_motion, MaxScroll());
    }

} /* namespace S2Document */
