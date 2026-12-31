/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#include "S2Popup.hpp"
#include "MenuHost.hpp"
#include <math.h>
#include <stdio.h>
#include <switch.h>

namespace S2Popup {

    using namespace S2Kit;

    namespace {

        struct Look {
            float w, row, max, top, bottom, outset, gap, middle, textX, pad;
            int textSize;
            int ink, plate, focus, line, accent, rim, target, dot;
            InOut fade, ring;
        } s;

        enum Phase { Closed, Opened, Closing };
        Phase s_phase = Closed;
        Owner s_owner = OwnerSettings;
        unsigned s_frame = 0, s_ringFrame = 1000;
        char s_texts[kMaxEntries][48];
        int s_count = 0, s_cursor = 0, s_chosen = -1;
        bool s_commands = false;
        float s_x = 0.0f, s_y = 0.0f, s_w = 480.0f, s_scroll = 0.0f;
        const char *s_cursorClip = "", *s_limitClip = "";

        float Height()
        {
            const float list = (float)s_count * s.row, room = s.bottom - s.top - 2.0f * s.pad;
            const float most = s.max < room ? s.max : room;
            return list < most ? list : most;
        }

        /// @brief Keep the entry under the cursor inside a list that is too long.
        void Scroll()
        {
            const float top = (float)s_cursor * s.row, h = Height(), most = (float)s_count * s.row - h;
            s_scroll = s_scroll > top ? top : s_scroll;
            s_scroll = s_scroll < top + s.row - h ? top + s.row - h : s_scroll;
            s_scroll = s_scroll < 0.0f ? 0.0f : s_scroll > most ? most : s_scroll;
        }

        /* A command's own cue is its caller's. */
        void Chosen()
        {
            if (!s_commands) {
                Play(s_cursor == s_chosen ? Cue().radioUnchanged : Cue().radioCheck);
            }
        }

        void Close()
        {
            s_phase = Closing;
            s_frame = 0;
            s_ringFrame = 0;
        }

    } // namespace

    void Read(const JxDoc &d)
    {
        const int obj = Jx::ObjGet(d, 0, "popup");
        s.w = NumOr(d, obj, "w", 480.0f);
        s.row = NumOr(d, obj, "rowHeight", 94.0f);
        s.textSize = (int)NumOr(d, obj, "textSize", 32.0f);
        s.textX = NumOr(d, obj, "textX", 32.0f);
        s.pad = NumOr(d, obj, "pad", 23.0f);
        s.max = NumOr(d, obj, "maxHeight", 822.0f);
        s.top = NumOr(d, obj, "top", 108.0f);
        s.bottom = NumOr(d, obj, "bottom", 956.0f);
        s.outset = NumOr(d, obj, "rightOutset", -8.0f);
        s.gap = NumOr(d, obj, "menuGap", 14.0f);
        s.middle = NumOr(d, obj, "menuMiddle", 532.0f);
        s.ink = ColorAt(d, obj, "color");
        s.plate = ColorAt(d, obj, "plateColor");
        s.focus = ColorAt(d, obj, "focusColor");
        s.line = ColorAt(d, obj, "lineColor");
        s.accent = ColorAt(d, obj, "accentColor");
        s.rim = ColorAt(d, obj, "rimColor");
        s.target = ColorAt(d, obj, "targetColor");
        s.dot = ColorAt(d, obj, "dotColor");
        const int animations = Jx::ObjGet(d, 0, "animations");
        ReadInOut(d, animations, "popup", s.fade);
        ReadInOut(d, animations, "popupTarget", s.ring);
        Reset();
    }

    void SetSounds(const char *cursor, const char *limit)
    {
        s_cursorClip = cursor;
        s_limitClip = limit;
    }

    void Open(Owner owner, const Request &r)
    {
        s_owner = owner;
        s_count = r.count < kMaxEntries ? r.count : kMaxEntries;
        s_cursor = r.cursor >= 0 && r.cursor < s_count ? r.cursor : 0;
        s_chosen = r.chosen;
        s_commands = r.commands;
        /* As wide as its longest entry, with room for a value's radio mark. */
        s_w = s.w;
        for (int i = 0; i < s_count; i++) {
            snprintf(s_texts[i], sizeof(s_texts[i]), "%s", r.texts[i]);
            const float wide = UiWidth(s.textSize, s_texts[i]) + 2.0f * s.textX + (r.commands ? 0.0f : 80.0f);
            s_w = wide > s_w ? wide : s_w;
        }
        const float h = Height(), anchor = r.top + r.height * 0.5f;
        float right = r.right + s.outset, y = 0.0f;
        if (r.commands) {
            /* Commands stay clear of their button: under one in the upper half, over any other. */
            y = anchor <= s.middle ? r.top + r.height + s.gap + s.pad : r.top - s.gap - s.pad - h;
        } else {
            /* Values: the chosen one lies on the button. Near an edge the list moves by whole entries. */
            y = anchor - ((float)s_cursor + 0.5f) * s.row;
            const float least = s.top + s.pad, most = s.bottom - s.pad;
            if (y < least) {
                y += ceilf((least - y) / s.row) * s.row;
            }
            if (y + h > most) {
                y -= ceilf((y + h - most) / s.row) * s.row;
            }
            y = y < least ? least : y;
        }
        s_x = right - s_w;
        s_y = y;
        s_scroll = 0.0f;
        Scroll();
        s_phase = Opened;
        s_frame = 0;
    }

    void Reset()
    {
        s_phase = Closed;
        s_ringFrame = 1000;
    }

    bool IsOpen(Owner owner) { return s_phase == Opened && s_owner == owner; }
    bool Busy(Owner owner) { return s_phase != Closed && s_owner == owner; }

    int Input(unsigned long long down, unsigned long long moves, bool tapped, float x, float y)
    {
        if (s_phase != Opened) {
            return Nothing;
        }
        if (tapped) {
            const float h = Height();
            const int i = (int)floorf((y - s_y + s_scroll) / s.row);
            if (x >= s_x && x < s_x + s_w && y >= s_y && y < s_y + h && i >= 0 && i < s_count) {
                s_cursor = i;
                Chosen();
                Close();
                return i;
            }
            if (x < s_x - s.pad || x >= s_x + s_w + s.pad || y < s_y - s.pad || y >= s_y + h + s.pad) {
                Play(Cue().popupCloseTouch);
                Close();
                return Cancelled;
            }
            return Nothing;
        }
        if (down & HidNpadButton_A) {
            Chosen();
            Close();
            return s_cursor;
        }
        if (down & HidNpadButton_B) {
            Play(Cue().popupClose);
            Close();
            return Cancelled;
        }
        if (moves & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
            const int to = s_cursor + (moves & HidNpadButton_AnyUp ? -1 : 1);
            if (to >= 0 && to < s_count) {
                s_cursor = to;
                Scroll();
                const bool held = !(down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown));
                Play(s_commands ? s_cursorClip : Cue().radio[held]);
            } else if (down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
                Play(s_limitClip);
            }
        }
        return Nothing;
    }

    void Tick()
    {
        s_frame++;
        s_ringFrame++;
        if (s_phase == Closing && !Running(s.fade.out, s_frame)) {
            s_phase = Closed;
        }
    }

    void Draw()
    {
        if (s_phase == Closed) {
            return;
        }
        SetOpacity(Clamp01(s_phase == Opened ? Eval(s.fade.in, (float)s_frame, 1.0f) : Eval(s.fade.out, (float)s_frame, 0.0f)));
        const float h = Height();
        const Box plate = Snap(s_x - s.pad, s_y - s.pad, s_w + 2.0f * s.pad, h + 2.0f * s.pad);
        Shadow("pop_sh", 16, plate.x, plate.y, plate.w, plate.h);
        Nine("pop", plate.x, plate.y, plate.w, plate.h, Col(s.plate));
        Nine("pop_rim", plate.x, plate.y, plate.w, plate.h, Col(s.rim));
        for (int i = 0; i < s_count; i++) {
            const float y = s_y + (float)i * s.row - s_scroll;
            if (y < s_y - 0.5f || y + s.row > s_y + h + 0.5f) {
                continue;
            }
            if (i == s_cursor && !CursorHidden()) {
                const Box item = Snap(s_x, y, s_w, s.row);
                Nine("btn_base", item.x, item.y, item.w, item.h, Col(s.focus));
            }
            const float middle = y + s.row * 0.5f, radio = s_x + s_w - 23.0f - 24.0f;
            const bool chosen = !s_commands && i == s_chosen;
            UiLine(s.textSize, s_texts[i], s_x + s.textX, middle, Col(chosen ? s.accent : s.ink));
            if (s_commands) {
                continue;
            }
            const auto mark = [&](const char *name, Rgb c) {
                if (const Sprite *sp = Find(name)) {
                    Blit(Round(radio / kPx - sp->w * 0.5f), Round(middle / kPx - sp->h * 0.5f), sp->w, sp->h, sp->x, sp->y,
                         sp->w, sp->h, c, 1.0f);
                }
            };
            if (chosen) {
                mark("radio_on", Col(s.accent));
                mark("radio_dot", Col(s.dot));
            } else {
                mark("radio", Col(s.line));
            }
        }
        /* The entry's L_Overlay lies over all of it. */
        for (int i = 0; i < s_count; i++) {
            const float y = s_y + (float)i * s.row - s_scroll;
            if (y < s_y - 0.5f || y + s.row > s_y + h + 0.5f) {
                continue;
            }
            const Box entry = Snap(s_x, y, s_w, s.row);
            const float lit = Lit(kLitEntry + (unsigned)i, entry);
            if (lit > 0.0f) {
                Nine("btn_base", entry.x, entry.y, entry.w, entry.h, Highlight(), lit);
            }
        }
        if (s_phase == Opened && !CursorHidden()) {
            const Box f = Snap(s_x, s_y + (float)s_cursor * s.row - s_scroll, s_w, s.row);
            Aim((float)f.x + (float)f.w * 0.5f);
            Shadow("btn_line_sh", 11, f.x - 4, f.y - 4, f.w + 8, f.h + 8);
            CursorLine("btn_line", f.x - 4, f.y - 4, f.w + 8, f.h + 8, 11);
        }
        SetOpacity(1.0f);
    }

    float Ring(Owner owner)
    {
        if (s_owner != owner) {
            return 0.0f;
        }
        return s_phase == Opened ? 1.0f : Clamp01(Eval(s.ring.out, (float)s_ringFrame, 0.0f));
    }

    void DrawRing(const Box &b, float opacity)
    {
        if (opacity > 0.0f) {
            SetOpacity(opacity);
            Nine("btn_line", b.x - 4, b.y - 4, b.w + 8, b.h + 8, Col(s.target));
        }
    }

} /* namespace S2Popup */
