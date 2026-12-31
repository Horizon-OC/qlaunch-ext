/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2DateTime.hpp"
#include "S2Cursor.hpp"
#include "S2Dialog.hpp"
#include "S2Motion.hpp"
#include "S2List.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2DateTime {

    using namespace S2Kit;
    using namespace S2Motion;

    namespace {

        constexpr int kMaxZones = 100;
        constexpr int kRowSize = 40, kAsideSize = 25, kHeaderSize = 28;
        constexpr float kRow = 128.0f, kHeader = 100.0f;
        constexpr int kFirstYear = 2000, kLastYear = 2060;
        constexpr float kListPad = 32.0f; /* over and under the list */
        constexpr unsigned kRefresh = 60;

        struct Zone { char keys[128]; char label[64]; };
        Zone *s_zones = NULL;
        int s_zoneCount = 0;
        float s_width = 1000.0f, s_listWidth = 1280.0f;
        int s_digitSize = 60;

        enum View { ViewMain, ViewZones, ViewSpin };
        View s_view = ViewMain;

        const MenuHostApi *s_host = NULL;
        S2Document::Area s_area = {};

        /* The first view. */
        enum { RowSync, RowZone, RowNow };
        int s_row = 0;
        bool s_sync = false;
        char s_zoneName[64];
        char s_date[48];
        unsigned s_age = 0;

        /* The list. */
        int s_choice = 0, s_current = -1;
        float s_scroll = 0.0f;
        char s_times[kMaxZones][16]; /* read when first in view */

        /* The spinner: what a column holds, left to right, and after them the button. */
        enum Field { Year, Month, Day, Hour, Minute, AmPm, kFields };
        int s_value[kFields];
        Field s_order[kFields];
        float s_columnX[kFields];
        int s_column = 0; /* kFields: the button */
        bool s_half = false; /* a.m./p.m.: only where the month is written first */
        float s_sepX[2] = {}, s_colonX = 0.0f, s_okX = 0.0f;

        /* The digit roll and the flash of an arrow, per column. */
        struct Roll { InOut alpha, scale, shift; } s_rollUp = {}, s_rollDown = {}; /* in: coming, out: going */
        struct Turned { unsigned frame; int by; bool repeat; char old[8]; } s_turned[kFields];
        float s_arrowFrames = 5.0f, s_arrowRepeatFrames = 8.0f, s_arrowLight = 0.14f;

        /* The cursor. A button is its row, zone or column of the view it is in. */
        S2Document::Style s_style = {};
        S2Cursor s_cursor;
        bool s_acting = false; /* the pressed button acts when its highlight has ended */

        /* Changes of view. */
        InOut s_page = {}, s_sub = {}; /* the first view and the others */
        float s_shift = 0.0f;          /* how far the first view slides as it goes */
        float s_switchFrames = 0.0f;
        enum Change { Idle, Leave, Enter };
        Change s_change = Enter;
        unsigned s_changeFrame = 0, s_toggleFrame = 0;
        View s_next = ViewMain;
        bool s_closing = false, s_left = false;
        float s_base = 1.0f, s_opacity = 1.0f, s_dx = 0.0f; /* what is drawn with */

        /* The finger. */
        S2List::Drag s_drag;   /* a finger on the list */
        S2List::Glide s_glide; /* a held direction over it */
        Motion s_motion = {};

        /* ---- values ---- */

        /// @return Index of the group that names a location, or -1.
        int ZoneOf(const char *location)
        {
            const size_t n = strlen(location);
            for (int i = 0; n && i < s_zoneCount; i++) {
                for (const char *p = s_zones[i].keys; p; p = strchr(p, ',')) {
                    p += *p == ',';
                    if (strncmp(p, location, n) == 0 && (p[n] == 0 || p[n] == ',')) {
                        return i;
                    }
                }
            }
            return -1;
        }

        /// @brief The order the region writes a date in.
        void Order()
        {
            char region[48] = { 0 };
            s_host->settingText("region", region, sizeof(region));
            const bool monthFirst = strcmp(region, "The Americas") == 0;
            const bool dayFirst = strncmp(region, "Europe", 6) == 0 || strncmp(region, "Australia", 9) == 0;
            /* LCmnDateTime, its "Type" by the order of the date. */
            const Field date[3] = { monthFirst ? Month : dayFirst ? Day : Year,
                                    monthFirst ? Day : Month,
                                    monthFirst || dayFirst ? Year : Day };
            static const float kColumns[3][6] = {
                { 348.0f, 608.0f, 835.0f, 1070.0f, 1286.0f, 0.0f },   /* year first */
                { 314.0f, 521.0f, 766.0f, 1070.0f, 1286.0f, 0.0f },   /* day first */
                { 202.0f, 409.0f, 654.0f, 938.0f, 1154.0f, 1364.0f }, /* month first, with a.m./p.m. */
            };
            static const float kMarks[3][4] = { /* the two between the date, the colon, the button */
                { 494.0f, 720.0f, 1178.0f, 1560.0f }, { 418.0f, 624.0f, 1178.0f, 1560.0f }, { 306.0f, 512.0f, 1046.0f, 1672.0f },
            };
            const int type = monthFirst ? 2 : dayFirst ? 1 : 0;
            for (int i = 0; i < 3; i++) {
                s_order[i] = date[i];
            }
            s_order[3] = Hour;
            s_order[4] = Minute;
            s_order[5] = AmPm;
            for (int i = 0; i < kFields; i++) {
                s_columnX[i] = kColumns[type][i];
            }
            s_sepX[0] = kMarks[type][0];
            s_sepX[1] = kMarks[type][1];
            s_colonX = kMarks[type][2];
            s_okX = kMarks[type][3];
            s_half = monthFirst;
        }

        void ReadMain()
        {
            int sync = 0;
            s_sync = s_host->settingGet("netClock", &sync) != 0 && sync != 0;
            char location[64] = { 0 };
            s_zoneName[0] = 0;
            if (s_host->settingText("timeZone", location, sizeof(location)) > 0) {
                const int zone = ZoneOf(location);
                snprintf(s_zoneName, sizeof(s_zoneName), "%s", zone >= 0 ? s_zones[zone].label : location);
            }
            if (s_host->settingText("dateTime", s_date, sizeof(s_date)) < 0) {
                s_date[0] = 0;
            }
            if (s_sync && s_row == RowNow) {
                s_row = RowZone;
            }
        }

        int DaysIn(int year, int month)
        {
            static const int kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
            const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
            return month == 2 && leap ? 29 : kDays[(month - 1) % 12];
        }

        void OpenSpin()
        {
            char text[48] = { 0 };
            int year = kFirstYear, month = 1, day = 1, hour = 0, minute = 0;
            if (s_host->settingText("clock", text, sizeof(text)) > 0) {
                sscanf(text, "%d %d %d %d %d", &year, &month, &day, &hour, &minute);
            }
            s_value[Year] = year < kFirstYear ? kFirstYear : year > kLastYear ? kLastYear : year;
            s_value[Month] = month;
            s_value[Day] = day;
            Order();
            s_value[Hour] = s_half ? hour % 12 : hour; /* of twelve, 0 is written 12 */
            s_value[Minute] = minute;
            s_value[AmPm] = s_half && hour >= 12;
            for (Turned &t : s_turned) {
                t = { 1000, 0, false, "" };
            }
            s_column = 0;
        }

        int &Focused() { return s_view == ViewZones ? s_choice : s_view == ViewSpin ? s_column : s_row; }

        void ResetCursor()
        {
            s_cursor.Reset();
            s_acting = false;
        }

        void Go(View view)
        {
            s_next = view;
            s_change = Leave;
            s_changeFrame = 0;
            s_motion.frames = 0;
        }

        void Focus(int id)
        {
            if (id != Focused()) {
                s_cursor.Left(Focused());
                Focused() = id;
            }
        }

        void Light() { s_cursor.Light(Focused()); }

        /// @brief The cue of the cursor arriving on a button, by the stock button it is.
        const char *ButtonCue(int id, bool repeat)
        {
            if (s_view == ViewZones) {
                return Cue().radio[repeat];
            }
            if (s_view == ViewMain) {
                return id == RowSync ? Cue().toggle[repeat] : Cue().select[repeat];
            }
            if (id == kFields) {
                return Cue().accent[repeat];
            }
            return repeat ? s_style.repeatClip : s_style.cursorClip;
        }

        void Limit(int x, int y)
        {
            s_cursor.Limit(x, y);
            Play("Cmn_Btn_Cursor_Limit");
        }

        void Text(Field field, char *out, size_t cap)
        {
            if (field == AmPm) {
                snprintf(out, cap, "%s", s_value[AmPm] ? "p.m." : "a.m.");
            } else if (field == Hour && s_half) {
                snprintf(out, cap, "%d", s_value[Hour] ? s_value[Hour] : 12);
            } else {
                snprintf(out, cap, field == Minute ? "%02d" : "%d", s_value[field]);
            }
        }

        void Step(int column, int by, bool repeat = false)
        {
            const Field field = s_order[column];
            Turned &turned = s_turned[column];
            Text(field, turned.old, sizeof(turned.old));
            turned.frame = 0;
            turned.by = by;
            turned.repeat = repeat;
            const int low = field == Year ? kFirstYear : field == Month || field == Day ? 1 : 0;
            const int high = field == Year ? kLastYear : field == Month ? 12 : field == Day ? DaysIn(s_value[Year], s_value[Month])
                           : field == Hour ? (s_half ? 11 : 23) : field == Minute ? 59 : 1;
            int value = s_value[field] + by;
            value = value > high ? low : value < low ? high : value;
            s_value[field] = value;
            const int days = DaysIn(s_value[Year], s_value[Month]);
            s_value[Day] = s_value[Day] > days ? days : s_value[Day];
            Play(Cue().slot[repeat]);
        }

        void Apply()
        {
            char text[48];
            snprintf(text, sizeof(text), "%d %d %d %d %d", s_value[Year], s_value[Month], s_value[Day],
                     s_value[Hour] + (s_half ? 12 * s_value[AmPm] : 0), s_value[Minute]);
            if (s_host->settingSetText("clock", text) != 0) {
                ReadMain();
                Go(ViewMain);
            } else {
                S2Dialog::Open(s_host, "SetDateTimeInvalidTime");
            }
        }

        float ListTop() { return s_area.y + kListPad; }
        float MaxScroll()
        {
            const float max = (float)s_zoneCount * kRow + 2.0f * kListPad - s_area.h;
            return max > 0.0f ? max : 0.0f;
        }
        float Within(float scroll) { return scroll < 0.0f ? 0.0f : scroll > MaxScroll() ? MaxScroll() : scroll; }

        /// @brief Where the list goes with the cursor on the chosen row, from where it is heading.
        float FollowTo(float at, bool touch = false)
        {
            if (s_choice <= 0) {
                return 0.0f;
            }
            if (s_choice >= s_zoneCount - 1) {
                return MaxScroll();
            }
            return S2List::Follow(at, kListPad + (float)s_choice * kRow, kRow, s_area.h, MaxScroll(), touch);
        }

        void Scroll(const Follow &how)
        {
            const float at = s_motion.frame < s_motion.frames ? s_motion.to : s_scroll;
            const float to = FollowTo(at, &how == &kTouch);
            if (to != at) {
                Start(s_motion, s_scroll, to, how.frames, how.ease);
            }
        }

        void OpenZones()
        {
            char location[64] = { 0 };
            s_host->settingText("timeZone", location, sizeof(location));
            s_current = ZoneOf(location);
            s_choice = s_current >= 0 ? s_current : 0;
            memset(s_times, 0, sizeof(s_times));
            s_age = 0;
            s_scroll = Within(kListPad + (float)s_choice * kRow - (s_area.h - kRow) * 0.5f);
            s_motion = {};
        }

        void ChooseZone(int zone)
        {
            if (zone != s_current) {
                char first[64] = { 0 };
                snprintf(first, sizeof(first), "%.*s", (int)strcspn(s_zones[zone].keys, ","), s_zones[zone].keys);
                if (s_host->settingSetText("timeZone", first) == 0) {
                    Play("Cmn_Btn_Decide_Invalid");
                    return;
                }
            }
            Light();
            Play(zone == s_current ? Cue().radioUnchanged : Cue().radioCheck);
            ReadMain();
            s_current = zone;
            Go(ViewMain);
        }

        /* ---- drawing ---- */

        float Left() { return 960.0f - s_width * 0.5f + s_dx; }
        float ListLeft() { return 960.0f - s_listWidth * 0.5f + s_dx; }

        /// @brief What lies under a button's contents.
        void Base(const Box &b, int id, Rgb fill) { s_cursor.Base(s_style, b, id, Focused(), fill, s_opacity); }

        /// @brief What lies over them: the highlight of a press or a touch, and the cursor.
        void Cursor(const Box &b, int id)
        {
            s_cursor.Over(s_style, b, id, Focused(), s_opacity, s_drag.touching);
        }

        void Mark(const char *name, float cx, float cy, Rgb c)
        {
            const Sprite *sp = Find(name);
            if (sp) {
                Blit(Round(cx / kPx - sp->w * 0.5f), Round(cy / kPx - sp->h * 0.5f), sp->w, sp->h,
                     sp->x, sp->y, sp->w, sp->h, c, 1.0f);
            }
        }

        void Right(int size, const char *text, float right, float cy, Rgb c)
        {
            UiLine(size, text, right - UiWidth(size, text), cy, c);
        }

        void Middle(int size, const char *text, float cx, float cy, Rgb c)
        {
            UiLine(size, text, cx - UiWidth(size, text) * 0.5f, cy, c);
        }

        /// @brief Top of a row of the first view, in design units.
        float RowTop(int row)
        {
            const float top = s_area.y + 48.0f;
            /* The note about the switch lies between it and the rest. */
            return row == RowSync ? top : row == RowZone ? top + kRow + 88.0f : top + 2.0f * kRow + 88.0f;
        }

        void Button(int row, const char *text, const char *value, const S2Document::Ink &ink)
        {
            const float y = RowTop(row);
            const Box b = Snap(Left(), y, s_width, kRow);
            Base(b, row, ink.focus);
            UiLine(kRowSize, text, Left() + 36.0f, y + kRow * 0.5f, ink.text);
            if (value) {
                Right(kRowSize, value, Left() + s_width - 36.0f, y + kRow * 0.5f, ink.accent);
            }
            Cursor(b, row);
        }

        void Toggle(float x, float cy)
        {
            const float t = Clamp01(s_sync ? Eval(s_style.toggle->in, (float)s_toggleFrame, 1.0f)
                                           : Eval(s_style.toggle->out, (float)s_toggleFrame, 0.0f));
            const Rgb off = Col("ToggleOff"), on = Col("FgAccent");
            Mark("toggle_base", x + 35.0f, cy, { off.r + (on.r - off.r) * t, off.g + (on.g - off.g) * t, off.b + (on.b - off.b) * t });
            Mark("toggle_knob", x + 18.0f + 34.0f * t, cy, Col("Knob"));
        }

        /// @brief The date under the switch: a button when it can be set, a text when the network sets it.
        void Now(bool sync, float part, const S2Document::Ink &ink)
        {
            if (part <= 0.0f) {
                return;
            }
            const float opacity = s_opacity;
            s_opacity *= part;
            SetOpacity(s_opacity);
            if (sync) {
                const float y = RowTop(RowNow);
                UiLine(kHeaderSize, "Current Date and Time", Left() + 36.0f, y + kHeader * 0.5f, ink.sub);
                UiLine(kRowSize, s_date, Left() + 36.0f, y + kHeader, ink.text);
            } else {
                Button(RowNow, "Current Date and Time", s_date, ink);
            }
            s_opacity = opacity;
            SetOpacity(s_opacity);
        }

        void DrawMain(const S2Document::Ink &ink)
        {
            const float left = Left();
            const Box sync = Snap(left, RowTop(RowSync), s_width, kRow);
            Base(sync, RowSync, ink.focus);
            UiLine(kRowSize, "Synchronize Clock Using the Internet", left + 36.0f, RowTop(RowSync) + kRow * 0.5f, ink.text);
            Toggle(left + s_width - 14.0f - 70.0f, RowTop(RowSync) + kRow * 0.5f);
            Cursor(sync, RowSync);
            UiLine(kAsideSize, "Keeps date and time correct using the internet.", left + 12.0f, RowTop(RowSync) + kRow + 36.0f, ink.sub);
            HLine(left, RowTop(RowZone) - 16.0f, s_width, ink.rule);
            Button(RowZone, "Time Zone", s_zoneName, ink);
            /* As stock: what was there fades out, then the other fades in. */
            const float turned = s_switchFrames > 0.0f ? (float)s_toggleFrame / s_switchFrames : 2.0f;
            if (turned < 1.0f) {
                Now(!s_sync, 1.0f - turned, ink);
            } else {
                Now(s_sync, Clamp01(turned - 1.0f), ink);
            }
        }

        void DrawZones(const S2Document::Ink &ink)
        {
            const float left = ListLeft();
            for (int i = 0; i < s_zoneCount; i++) {
                const float y = ListTop() + (float)i * kRow - s_scroll;
                if (y + kRow <= s_area.y || y >= s_area.y + s_area.h) {
                    continue;
                }
                const float cy = y + kRow * 0.5f;
                Base(Snap(left, y, s_listWidth, kRow), i, ink.focus);
                if (i == s_current) {
                    Mark("radio_on", left + 56.0f, cy, ink.accent);
                    Mark("radio_dot", left + 56.0f, cy, Col("Knob"));
                } else {
                    Mark("radio", left + 56.0f, cy, ink.sub);
                }
                UiLine(kRowSize, s_zones[i].label, left + 104.0f, cy, ink.text);
                if (!s_times[i][0]) {
                    char key[80];
                    snprintf(key, sizeof(key), "zoneTime:%.*s", (int)strcspn(s_zones[i].keys, ","), s_zones[i].keys);
                    if (s_host->settingText(key, s_times[i], sizeof(s_times[i])) < 0) {
                        snprintf(s_times[i], sizeof(s_times[i]), "-");
                    }
                }
                Right(kRowSize, s_times[i], left + s_listWidth - 36.0f, cy, ink.sub);
                HLine(left + 4.0f, y + kRow - 1.0f, s_listWidth - 8.0f, ink.rule);
            }
            /* After the rows: a cursor covers its neighbours' lines. */
            for (int i = 0; i < s_zoneCount; i++) {
                const float y = ListTop() + (float)i * kRow - s_scroll;
                if (y + kRow > s_area.y && y < s_area.y + s_area.h) {
                    Cursor(Snap(left, y, s_listWidth, kRow), i);
                }
            }
            const float max = MaxScroll();
            if (max > 0.0f) {
                const float track = 820.0f, bar = track * s_area.h / (s_area.h + max);
                const Box b = Snap(1878.0f, s_area.y + (s_area.h - track) * 0.5f + (track - bar) * s_scroll / max, 6.0f, bar);
                Fill(b.x, b.y, b.w, b.h, ink.rule);
            }
        }

        /* Places of the spinner, from the layout: centre line, arrows and unit under it. */
        constexpr float kSpinY = 510.0f, kArrow = 128.0f, kArrowButton = 76.0f, kUnit = 182.0f, kDigit = 100.0f;

        float ColumnWidth(int column) { return s_order[column] == Year ? 200.0f : 148.0f; }

        /// @brief A column's value. A digit that changed rolls: the old one goes as the new one comes.
        void Value(int column, const char *text, float x, Rgb c)
        {
            const Turned &turned = s_turned[column];
            const Roll &roll = turned.by > 0 ? s_rollUp : s_rollDown;
            const float frame = (float)turned.frame;
            if (frame >= LastFrame(roll.shift.in)) {
                Middle(s_digitSize, text, x, kSpinY, c);
                return;
            }
            /* By digit; as a whole for a.m./p.m. and where the number of digits changes, so that each
               of the two keeps its own centre. */
            const bool word = s_order[column] == AmPm || strlen(text) != strlen(turned.old);
            const int n = word ? 1 : (int)strlen(text);
            float pen = x - UiWidth(s_digitSize, text) * 0.5f;
            for (int i = 0; i < n; i++) {
                char now[8] = { 0 }, was[8] = { 0 };
                snprintf(now, sizeof(now), word ? "%s" : "%.1s", text + i);
                snprintf(was, sizeof(was), word ? "%s" : "%.1s", turned.old + i);
                if (strcmp(now, was) == 0) {
                    UiLine(s_digitSize, now, pen, kSpinY, c);
                } else {
                    const InOut *parts[2] = { &roll.alpha, &roll.scale };
                    for (int side = 0; side < 2; side++) { /* 0: going, 1: coming */
                        const char *digit = side ? now : was;
                        const float a = Clamp01(Eval(side ? parts[0]->in : parts[0]->out, frame, side ? 1.0f : 0.0f));
                        const float y = kSpinY - Eval(side ? roll.shift.in : roll.shift.out, frame, 0.0f);
                        /* The one going is centred on the place of the one coming. */
                        const float at = side ? pen : pen + (UiWidth(s_digitSize, now) - UiWidth(s_digitSize, was)) * 0.5f;
                        if (a > 0.0f) {
                            SetOpacity(s_opacity * a);
                            SetStretch(Eval(side ? parts[1]->in : parts[1]->out, frame, 1.0f), y / kPx);
                            UiLine(s_digitSize, digit, at, y, c);
                            SetStretch(1.0f);
                        }
                    }
                    SetOpacity(s_opacity);
                }
                pen += UiWidth(s_digitSize, now);
            }
        }

        void Arrow(int column, int by, const S2Document::Ink &ink)
        {
            const Turned &turned = s_turned[column];
            const float x = s_columnX[column] + s_dx, y = kSpinY - (float)by * kArrow;
            Mark(by > 0 ? "spin_up" : "spin_down", x, y, column == s_column ? ink.accent : ink.sub);
            /* LCmnBtnSlotArw: its two L_Overlay are 76 square, over the arrow. */
            const Box b = Snap(x - kArrowButton * 0.5f, y - kArrowButton * 0.5f, kArrowButton, kArrowButton);
            float light = Lit(kLitArrow + (unsigned)(column * 2 + (by > 0 ? 0 : 1)), b);
            if (turned.by == by && (float)turned.frame < (turned.repeat ? s_arrowRepeatFrames : s_arrowFrames)) {
                light = light > s_arrowLight ? light : s_arrowLight;
            }
            if (light > 0.0f) {
                SetOpacity(s_opacity * light);
                Nine("btn_base", b.x, b.y, b.w, b.h, Highlight());
                SetOpacity(s_opacity);
            }
        }

        void DrawSpin(const S2Document::Ink &ink)
        {
            static const char *const kUnits[kFields] = { "Year", "Month", "Day", "Hour", "Minute", "a.m./p.m." };
            for (int i = 0; i < kFields; i++) {
                const Field field = s_order[i];
                if (field == AmPm && !s_half) {
                    continue;
                }
                const float x = s_columnX[i] + s_dx, w = ColumnWidth(i);
                char text[8];
                Text(field, text, sizeof(text));
                const Box column = Snap(x - w * 0.5f, kSpinY - 80.0f, w, 160.0f);
                Base(column, i, ink.focus);
                Value(i, text, x, ink.text);
                Arrow(i, 1, ink);
                Arrow(i, -1, ink);
                Middle(kHeaderSize, kUnits[field], x, kSpinY + kUnit, ink.sub);
                Cursor(column, i);
            }
            Middle(s_digitSize, "/", s_sepX[0] + s_dx, kSpinY, ink.sub);
            Middle(s_digitSize, "/", s_sepX[1] + s_dx, kSpinY, ink.sub);
            Middle(s_digitSize, ":", s_colonX + s_dx, kSpinY, ink.sub);
            const Box ok = Snap(s_okX + s_dx - 80.0f, kSpinY - 48.0f, 160.0f, 96.0f);
            Nine("btn_base", ok.x, ok.y, ok.w, ok.h, ink.plate);
            Base(ok, kFields, ink.focus);
            Middle(kRowSize, "OK", s_okX + s_dx, kSpinY, ink.text);
            Cursor(ok, kFields);
        }

        /* ---- input ---- */

        /// @return The button under a point, or -1.
        int ButtonAt(float x, float y)
        {
            if (s_view == ViewMain) {
                for (int row = 0; row <= (s_sync ? RowZone : RowNow); row++) {
                    if (x >= Left() && x < Left() + s_width && y >= RowTop(row) && y < RowTop(row) + kRow) {
                        return row;
                    }
                }
            } else if (s_view == ViewZones) {
                const int i = (int)floorf((y - ListTop() + s_scroll) / kRow);
                if (x >= ListLeft() && x < ListLeft() + s_listWidth && y >= s_area.y && y < s_area.y + s_area.h
                    && i >= 0 && i < s_zoneCount) {
                    return i;
                }
            } else {
                if (fabsf(x - s_okX) <= 80.0f && fabsf(y - kSpinY) <= 48.0f) {
                    return kFields;
                }
                for (int i = 0; i < kFields; i++) {
                    if ((s_order[i] != AmPm || s_half) && fabsf(x - s_columnX[i]) <= ColumnWidth(i) * 0.5f
                        && fabsf(y - kSpinY) <= 80.0f) {
                        return i;
                    }
                }
            }
            return -1;
        }

        /// @brief Follow the finger: it lights the button below it; a drag scrolls the list and is not a tap.
        void Track(const LayoutTouch *touches, int count)
        {
            if (const LayoutTouch *down = s_drag.Begin(touches, count, s_motion)) {
                s_glide.Stop();
                s_cursor.touched = ButtonAt(down->x, down->y);
                if (s_cursor.touched >= 0) {
                    Play(Cue().touch);
                }
                s_cursor.touchFrame = 0;
            }
            const bool lifted = s_drag.Follow(touches, count, s_scroll, s_motion, MaxScroll(), s_view == ViewZones);
            if (s_drag.dragged) {
                if (s_cursor.touched >= 0) {
                    Play(Cue().untouch);
                }
                s_cursor.touched = -1;
            }
            if (lifted) {
                s_cursor.touchFrame = 0;
            }
        }

        /// @brief What the focused button does when pressed.
        void Decide()
        {
            if (s_view == ViewZones) {
                ChooseZone(s_choice);
            } else if (s_view == ViewMain && s_row == RowSync) {
                Light();
                if (s_host->settingSet("netClock", !s_sync) != 0) {
                    Play(Cue().toggleDecide);
                    Play(s_sync ? Cue().toggleOff : Cue().toggleOn);
                    ReadMain();
                    s_toggleFrame = 0;
                } else {
                    Play("Cmn_Btn_Decide_Invalid");
                }
            } else if (s_view == ViewSpin && s_column < kFields) {
                Focus(s_column + 1 == AmPm && !s_half ? kFields : s_column + 1);
                Play(ButtonCue(Focused(), false));
            } else if (s_view != ViewMain || s_row == RowZone || !s_sync) {
                Light();
                Play(s_style.decideClip);
                s_acting = true;
            }
        }

        /// @brief A button that was pressed, after its highlight.
        void Act()
        {
            if (s_view == ViewSpin) {
                Apply();
            } else if (s_row == RowZone) {
                Go(ViewZones);
            } else {
                Go(ViewSpin);
            }
        }

        void Tap(float x, float y)
        {
            const int id = ButtonAt(x, y);
            if (id >= 0) {
                Focus(id);
                if (s_view == ViewZones) {
                    Scroll(kTouch);
                } else if (s_view == ViewSpin && id < kFields) {
                    return;
                }
                Decide();
            } else if (s_view == ViewSpin) {
                for (int i = 0; i < kFields; i++) {
                    const float off = y - kSpinY;
                    if ((s_order[i] != AmPm || s_half) && fabsf(x - s_columnX[i]) <= ColumnWidth(i) * 0.5f
                        && fabsf(fabsf(off) - kArrow) <= 48.0f) {
                        Focus(i);
                        Step(i, off < 0.0f ? 1 : -1);
                    }
                }
            }
        }

        /// @brief Move the cursor through the buttons of the view, first to last.
        void Move(int by, int last, bool horizontal, bool repeat)
        {
            int to = Focused() + by;
            if (s_view == ViewSpin && to == AmPm && !s_half) {
                to += by;
            }
            if (to < 0 || to > last) {
                if (!repeat) {
                    Limit(horizontal ? by : 0, horizontal ? 0 : by);
                }
                return;
            }
            Focus(to);
            if (s_view == ViewZones) {
                Scroll(repeat ? kRepeat : kPress);
            }
            Play(ButtonCue(to, repeat));
        }

        void Buttons(const S2Document::Pad &pad)
        {
            const unsigned long long moves = pad.moves;
            const bool up = moves & HidNpadButton_AnyUp, down = moves & HidNpadButton_AnyDown;
            const bool left = moves & HidNpadButton_AnyLeft, right = moves & HidNpadButton_AnyRight;
            const bool repeat = !(pad.down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight));
            if (s_view == ViewZones && !(pad.down & HidNpadButton_A)) {
                /* A held direction glides over the list; see S2List. */
                int moved = -1, limit = 0;
                const bool glides = s_glide.Run(
                    s_choice, pad.down, pad.held, pad.moves, s_scroll, s_motion, s_area.h, MaxScroll(),
                    [](int from, int by) { return from + by >= 0 && from + by < s_zoneCount ? from + by : -1; },
                    [](int i) { return S2List::Span{ kListPad + (float)i * kRow, kRow }; }, moved, limit);
                if (moved >= 0) {
                    Focus(moved);
                    Play(ButtonCue(moved, true));
                } else if (limit != 0) {
                    Limit(0, limit);
                    Play("Cmn_Btn_Cursor_Limit");
                }
                if (glides) {
                    return;
                }
            }
            if (pad.down & HidNpadButton_A) {
                Decide();
            } else if (s_view != ViewSpin) {
                if (up || down) {
                    Move(up ? -1 : 1, s_view == ViewZones ? s_zoneCount - 1 : s_sync ? RowZone : RowNow, false, repeat);
                }
            } else if (left || right) {
                Move(left ? -1 : 1, kFields, true, repeat);
            } else if (s_column < kFields && (up || down)) {
                Step(s_column, up ? 1 : -1, repeat);
            }
        }

        /// @brief One frame of everything that moves.
        void Advance()
        {
            s_cursor.Tick();
            s_changeFrame++;
            s_toggleFrame++;
            for (Turned &t : s_turned) {
                t.frame++;
            }
            S2Motion::Step(s_motion, s_scroll);
            if (s_acting && !Running(*s_style.decide, s_cursor.decideFrame)) {
                s_acting = false;
                Act();
            }
            const InOut &curves = s_view == ViewMain ? s_page : s_sub;
            if (s_change == Leave && (float)s_changeFrame >= LastFrame(curves.out)) {
                if (s_closing) {
                    s_left = true;
                } else {
                    if (s_next == ViewZones) {
                        OpenZones();
                    } else if (s_next == ViewSpin) {
                        OpenSpin();
                    }
                    s_view = s_next;
                    ResetCursor();
                    s_change = Enter;
                    s_changeFrame = 0;
                }
            } else if (s_change == Enter && (float)s_changeFrame >= LastFrame(curves.in)) {
                s_change = Idle;
            }
        }

    } // namespace

    void Read(const JxDoc &d, int obj)
    {
        Unload();
        s_width = NumOr(d, obj, "width", 1000.0f);
        s_listWidth = NumOr(d, obj, "listWidth", 1280.0f);
        s_digitSize = (int)NumOr(d, obj, "digitSize", 60.0f);
        ReadInOut(d, obj, "page", s_page);
        ReadInOut(d, obj, "subPage", s_sub);
        s_shift = NumOr(d, obj, "shift", 10.0f);
        s_switchFrames = NumOr(d, obj, "switchFrames", 10.0f);
        const struct { const char *name; Roll &roll; } rolls[] = { { "countUp", s_rollUp }, { "countDown", s_rollDown } };
        for (const auto &r : rolls) {
            const int o = Jx::ObjGet(d, obj, r.name);
            ReadInOut(d, o, "alpha", r.roll.alpha);
            ReadInOut(d, o, "scale", r.roll.scale);
            ReadInOut(d, o, "shift", r.roll.shift);
        }
        s_arrowFrames = NumOr(d, obj, "arrowFrames", 5.0f);
        s_arrowRepeatFrames = NumOr(d, obj, "arrowRepeatFrames", 8.0f);
        s_arrowLight = NumOr(d, obj, "arrowLight", 0.14f);
        const int list = Jx::ObjGet(d, obj, "zones");
        const int n = Jx::ArrSize(d, list);
        s_zones = n > 0 ? (Zone *)calloc((size_t)(n < kMaxZones ? n : kMaxZones), sizeof(Zone)) : NULL;
        for (int i = 0; s_zones && i < n && i < kMaxZones; i++) {
            const int entry = Jx::ArrAt(d, list, i);
            StrAt(d, Jx::ArrAt(d, entry, 0), s_zones[i].keys, sizeof(s_zones[i].keys));
            StrAt(d, Jx::ArrAt(d, entry, 1), s_zones[i].label, sizeof(s_zones[i].label));
            s_zoneCount++;
        }
    }

    void Unload()
    {
        free(s_zones);
        s_zones = NULL;
        s_zoneCount = 0;
    }

    const char *ZoneLabel(const char *location)
    {
        const int zone = ZoneOf(location);
        return zone >= 0 ? s_zones[zone].label : location;
    }

    void Open(const MenuHostApi *host, S2Document::Area area)
    {
        s_host = host;
        s_area = area;
        s_view = ViewMain;
        s_row = RowSync;
        s_age = 0;
        s_drag.Reset();
        s_glide.Stop();
        s_motion = {};
        ResetCursor();
        s_change = Enter;
        s_changeFrame = 0;
        s_closing = s_left = false;
        s_toggleFrame = 1000;
        ReadMain();
        /* Turning the switch on syncs; so does looking at the page while it is on. */
        if (s_sync) {
            host->settingSet("netClock", 1);
        }
    }

    const char *Title()
    {
        return s_view == ViewZones ? "Time Zone" : s_view == ViewSpin ? "Current Date and Time" : "Date and Time";
    }

    void SetStyle(const S2Document::Style &style) { s_style = style; }

    bool Back()
    {
        if (s_closing) {
            return true;
        }
        if (s_change == Leave) {
            return true;
        }
        s_closing = s_view == ViewMain;
        s_acting = false;
        if (!s_closing) {
            ReadMain();
        }
        Go(ViewMain);
        return true;
    }

    bool Left() { return s_left; }

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float opacity)
    {
        s_host = host;
        Advance();
        if (s_left) {
            return;
        }
        if (++s_age >= kRefresh) {
            s_age = 0;
            if (s_view == ViewMain) {
                ReadMain();
            } else if (s_view == ViewZones) {
                memset(s_times, 0, sizeof(s_times));
            }
        }
        const InOut &curves = s_view == ViewMain ? s_page : s_sub;
        const float shown = s_change == Leave ? Clamp01(Eval(curves.out, (float)s_changeFrame, 0.0f))
                          : s_change == Enter ? Clamp01(Eval(curves.in, (float)s_changeFrame, 1.0f)) : 1.0f;
        /* The first view slides in from the right and back out to it. */
        s_dx = s_view == ViewMain ? s_shift * (1.0f - shown) : 0.0f;
        s_base = opacity;
        s_opacity = s_base * shown;
        SetOpacity(s_opacity);
        if (s_view == ViewMain) {
            DrawMain(ink);
        } else if (s_view == ViewZones) {
            DrawZones(ink);
        } else {
            DrawSpin(ink);
        }
        SetOpacity(s_base);
    }

    void Input(const MenuHostApi *host, const S2Document::Pad &pad)
    {
        s_host = host;
        if (s_change == Leave || s_acting) {
            return;
        }
        Track(pad.touches, pad.touchCount);
        if (pad.tapped) {
            if (!s_drag.dragged) {
                Tap(pad.x, pad.y);
            }
            return;
        }
        Buttons(pad);
    }

} /* namespace S2DateTime */
