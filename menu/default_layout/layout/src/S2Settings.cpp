/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Settings.hpp"
#include "S2Kit.hpp"
#include "S2Dialog.hpp"
#include "S2Bluetooth.hpp"
#include "S2Network.hpp"
#include "S2DataMng.hpp"
#include "S2Document.hpp"
#include "S2KeyMeter.hpp"
#include "S2Calibrate.hpp"
#include "S2Motion.hpp"
#include "S2List.hpp"
#include "S2Popup.hpp"
#include "S2DateTime.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include "Input.hpp"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2Settings {

    using namespace S2Kit;
    using namespace S2Motion;

    namespace {

        constexpr int kMaxElements = 20;
        constexpr int kMaxPages = 24;
        constexpr int kMaxRows = 28;
        constexpr int kMaxOptions = 16;
        constexpr int kMaxFades = 8;
        constexpr int kMaxLeaving = 4;
        constexpr int kAppletPrefix = 7;       /* "applet:" */
        constexpr int kDocPrefix = 4;          /* "doc:" */
        constexpr int kPagePrefix = 5;         /* "page:" */
        constexpr int kNotices = -2;           /* s_applet: the web applet with the notices */
        constexpr int kControllers = 1;        /* s_applet: Change Grip/Order */
        constexpr unsigned kRefresh = 60;      /* frames between reads of the values on screen */
        constexpr float kShowFrames = 8.0f;    /* a row that a setting brings up */

        enum Kind {
            KindUnknown, KindPlate, KindTitle, KindLine, KindDelimiter, KindNav, KindContent,
            KindLights, KindController, KindHints, KindFader
        };
        struct KindInfo { const char *type; Kind kind; const char *colors[7]; };
        constexpr KindInfo kKinds[] = {
            { "plate", KindPlate, { "color" } },
            { "fader", KindFader, { "color" } },
            { "screenTitle", KindTitle, { "color" } },
            { "line", KindLine, { "color" } },
            { "navDelimiter", KindDelimiter, { "color" } },
            { "nav", KindNav, { "color", "currentColor", "focusColor", "lineColor" } },
            { "content", KindContent, { "color", "subColor", "lineColor", "focusColor", "accentColor", "plateColor" } },
            { "playerLights", KindLights, { "onColor", "glowColor", "offColor" } },
            { "controller", KindController, { "color" } },
            { "hints", KindHints, { "color" } },
        };
        struct Element {
            Kind kind;
            float x, y, w, h;
            int colors[7]; /* in the order of kKinds */
            unsigned fades;
        };

        /* The ones up to RowButton take the cursor. */
        enum RowType { RowToggle, RowSelect, RowSlider, RowRadio, RowUser, RowButton, RowInfo, RowHeader, RowAside, RowText, RowLine, RowHelp, RowLogo, RowNotice, RowMeter, RowInfoHead, RowCount };
        constexpr const char *kRowTypes[RowCount] = {
            "toggle", "select", "slider", "radio", "user", "button", "info", "header", "aside", "text", "line", "help", "logo", "notice", "meter", "infoHead"
        };
        struct Option { char text[48]; int value; };
        struct Row {
            RowType type;
            char text[512];
            char key[24];    /* setting; button: the text shown on its right */
            char action[20];
            int value;       /* radio: what it stands for */
            int min, max, step;
            Option *options; /* select */
            int optionCount;
            char showIf[16]; /* a setting that must hold showWhen for the row to be there */
            int showWhen;
            float above;     /* margin over the row, where the page has its own */
            float height;    /* info rows: their own height, or 0 */
            char disableIf[16]; /* a setting that greys the row out when it holds disableWhen */
            int disableWhen;
            int line;         /* stock's Line on the button: 1 both edges, 2 bottom, 3 top */
            bool center;      /* button: its text in the middle, as LCmnBtnFullScText */
            char swatch[8];   /* radio: the colour of a theme's picture, or none */
            char noticeKey[20]; /* 0: act; 1: show the first dialog, then act; 2: show the second instead */
            char notice[2][48];
            char altText[48], altIf[16]; /* the text where the setting altIf is on */
        };
        /* SetCntUser's LCmnBtnCard: the users, four to a line. A "user" row's value is the user's place. */
        constexpr int kUsersMax = 8, kUsersPerLine = 4;
        constexpr float kCardW = 240.0f, kCardH = 316.0f, kCardInset = 12.0f, kCardPitch = 252.0f;
        constexpr float kCardLineGap = 20.0f, kCardsTop = 26.0f; /* the top: over what every page has */
        constexpr float kCardPicture = 178.0f, kCardPictureY = 120.0f, kCardNameY = 261.0f, kCardNameInset = 12.0f;

        const int kNarrowFont = 200; /* + the category: build_scene.py FONT_NARROW */

        /* A category, or a page a button opens over them: it has a name and a width instead of a place. */
        struct Page { char text[48]; Row *rows; int rowCount; bool line; /* under its category */ char name[24]; float width; };

        struct Sounds { char cursor[2][kClipName]; char decide[kClipName]; };
        struct Fade { char name[20]; InOut curves; };

        struct Screen {
            Element elements[kMaxElements];
            int elementCount;
            const Element *nav, *content; /* required */
            const Element *hints;
            char cancelClip[kClipName];
            char okText[32], backText[32], searchText[32], viewText[32];
            char title[48];
            int titleSize;

            Fade fades[kMaxFades];
            int fadeCount;
            InOut page, fader, cursor, base, accent, toggle;
            Curve decide;
            InOut touch;
            Curve limitX, limitY, meterWait, listIn, contentIn;

            Page pages[kMaxPages];
            int pageCount;
            int navCount; /* the categories come first */
            int subList;  /* the content's "pages", read after them */

            float navPitch, navHeight, navTextX, accentX, accentW, accentH;
            float navTop, navBottom, lineInset, navTextW;
            int navTextSize;
            unsigned repeatDelay, repeatPeriod;
            Sounds navSounds, contentSounds;

            float rowHeight, textX, asideInset, headerHeight, infoHeight, afterHeader;

            float infoInset, infoTextX; /* LSetTextInfoNet: its plate and its label, from the content's edge */
            int infoSize;
            float barX, barW, barH;
            float toggleInset;
            int rowSize, textSize, asideSize, headerSize;
            float top, bottom, asideGap, afterAside, textGap, headerGap, lineGap;
            float sliderInset, sliderBar, sliderKnob;  /* inset: left end of the meter in the row */
            float sliderW, sliderTravel, sliderHeight, sliderIcon;
            int sliderTrack, sliderFill, sliderFace, sliderRim, invalid;
            float toggleW, toggleH, toggleKnob;
            int toggleOn, toggleOff, toggleInk;

            int art[14]; /* support illustration (5), Mii logo (2), amiibo logo (7) */
            int qrColor;
            float helpHeight, helpGap, logoW, logoH, logoGap, amiiboW, amiiboH;


        };

        Screen s;
        Sheet s_sheet = {};
        const MenuHostApi *s_host = NULL;

        enum Phase { PhaseClosed, PhaseOpen, PhaseClosing };
        Phase s_phase = PhaseClosed;
        unsigned s_frame = 0;
        bool s_prepared = false;
        int s_page = 0;
        /* The category, row and scroll a sub-page was opened from; s_parent is -1 on a category. */
        int s_parent = -1, s_parentFocus = -1;
        float s_parentScroll = 0.0f, s_contentX = 0.0f, s_contentW = 0.0f;
        unsigned s_subFrame = 0;
        int s_focus = -1; /* row with the cursor, or -1 while it is in the categories */
        bool s_sliding = false;
        InputRepeat s_repeat = {};

        /// What the current page shows.
        struct State {
            bool known;      /* the system answered */
            int value;
            char text[320];  /* value of a row, or an aside with its values filled in */
            unsigned frame;  /* since a toggle turned */
            bool shown, disabled;
            unsigned showFrame; /* since it came up or went */
        } s_state[kMaxRows];
        unsigned s_stateAge = 0;

        struct Button { int page, row; };
        constexpr Button kNoButton = { -1, -1 };
        bool Same(Button a, Button b) { return a.page == b.page && a.row == b.row; }

        unsigned s_cursorFrame = 0;
        struct Leaving { Button button; unsigned frame; } s_leaving[kMaxLeaving];
        int s_oldPage = -1;
        unsigned s_pageFrame = 0;
        Button s_decided = kNoButton;
        unsigned s_decideFrame = 0;
        bool s_acting = false; /* the pressed button acts when its highlight has ended */
        Button s_touched = kNoButton;
        unsigned s_touchFrame = 0;
        bool s_touching = false;
        S2List::Drag s_drag; /* a finger on the nav column or the content */
        bool s_dragNav = false;
        int s_limitX = 0, s_limitY = 0;
        unsigned s_limitFrame = 0;

        float s_scroll = 0.0f, s_navScroll = 0.0f;
        S2List::Glide s_glide; /* a held direction over the page */

        Motion s_motion = {}, s_navMotion = {};

        int s_popupRow = 0;   /* row of the page it is for */

        enum FaderStep { FaderIdle, FaderIn, FaderOut };
        FaderStep s_fader = FaderIdle;
        unsigned s_faderFrame = 0;
        int s_applet = -1;    /* what opens after FaderIn */

        /// A page of S2Document over the categories: they fade out, it comes in, and back.
        enum DocStep { DocNone, DocIn, DocOut };
        DocStep s_doc = DocNone;
        unsigned s_docFrame = 0;

        /// A toggle that waits for its dialog.
        int s_pending = -1;

        bool s_storageRead = false;
        float s_okLeft = 0.0f, s_backLeft = 0.0f, s_searchLeft = 0.0f;
        float s_searchRight = 0.0f;
        float s_group = 1.0f;

        void SetGroup(float opacity)
        {
            s_group = opacity;
            SetOpacity(opacity);
        }

        /* ---- loading ---- */

        void ReadSounds(const JxDoc &d, int obj, Sounds &out)
        {
            const int o = Jx::ObjGet(d, obj, "sounds");
            StrOf(d, o, "cursor", out.cursor[0], kClipName);
            StrOf(d, o, "cursorRepeat", out.cursor[1], kClipName);
            StrOf(d, o, "decide", out.decide, kClipName);
        }

        /// @brief common.json: what every screen of the settings shares.
        bool ReadShared(const JxDoc &d)
        {
            const int obj = Jx::ObjGet(d, 0, "animations");
            ReadInOut(d, obj, "cursor", s.cursor);
            ReadInOut(d, obj, "base", s.base);
            ReadInOut(d, obj, "toggle", s.toggle);
            ReadInOut(d, obj, "touch", s.touch);
            ReadCurve(d, obj, "decide", s.decide);
            ReadCurve(d, obj, "limitX", s.limitX);
            ReadCurve(d, obj, "limitY", s.limitY);
            S2List::Read(d);
            S2Popup::Read(d);
            ReadCues(d);
            return true;
        }

        void ReadAnimations(const JxDoc &d)
        {
            const int obj = Jx::ObjGet(d, 0, "animations");
            const int list = Jx::ObjGet(d, obj, "fades");
            for (int i = 0, n = Jx::ArrSize(d, list); i < n && s.fadeCount < kMaxFades; i++) {
                const int entry = Jx::ArrAt(d, list, i);
                Fade &fade = s.fades[s.fadeCount++];
                StrOf(d, entry, "name", fade.name, sizeof(fade.name));
                ReadCurve(d, entry, "in", fade.curves.in);
                ReadCurve(d, entry, "out", fade.curves.out);
            }
            ReadInOut(d, obj, "page", s.page);
            ReadInOut(d, obj, "fader", s.fader);
            ReadInOut(d, obj, "accent", s.accent);
            ReadCurve(d, obj, "meterWait", s.meterWait);
            ReadCurve(d, obj, "dataList", s.listIn);
            ReadCurve(d, obj, "dataContent", s.contentIn);
        }

        unsigned ReadFades(const JxDoc &d, int obj)
        {
            const int list = Jx::ObjGet(d, obj, "fades");
            unsigned out = 0;
            for (int i = 0, n = Jx::ArrSize(d, list); i < n; i++) {
                char name[sizeof(Fade::name)];
                StrAt(d, Jx::ArrAt(d, list, i), name, sizeof(name));
                for (int k = 0; k < s.fadeCount; k++) {
                    out |= strcmp(s.fades[k].name, name) == 0 ? 1u << k : 0;
                }
            }
            return out;
        }

        /* LSetBtnNavLCntTheme: P_Picture's box and its square-cornered outline (P_ThumbOutline). */
        constexpr float kSwatchW = 96.0f, kSwatchH = 64.0f, kSwatchInset = 32.0f, kSwatchGap = 32.0f, kSwatchLine = 2.0f;

        bool ReadRow(const JxDoc &d, int obj, Row &out)
        {
            char word[20];
            StrOf(d, obj, "type", word, sizeof(word));
            int type = 0;
            while (type < RowCount && strcmp(word, kRowTypes[type]) != 0) {
                type++;
            }
            if (type == RowCount) {
                return false;
            }
            out.type = (RowType)type;
            StrOf(d, obj, "text", out.text, sizeof(out.text));
            StrOf(d, obj, out.type == RowButton ? "value" : "key", out.key, sizeof(out.key));
            StrOf(d, obj, "action", out.action, sizeof(out.action));
            out.value = (int)NumOr(d, obj, "value", 0.0f);
            out.min = (int)NumOr(d, obj, "min", 0.0f);
            out.max = (int)NumOr(d, obj, "max", 100.0f);
            out.step = (int)NumOr(d, obj, "step", 5.0f);
            out.max = out.max > out.min ? out.max : out.min + 1;
            out.step = out.step > 0 ? out.step : 1;
            const int show = Jx::ObjGet(d, obj, "showIf");
            StrOf(d, show, "key", out.showIf, sizeof(out.showIf));
            out.showWhen = (int)NumOr(d, show, "value", 1.0f);
            out.above = NumOr(d, obj, "above", -1.0f);
            out.line = (int)NumOr(d, obj, "line", 0.0f);
            out.center = NumOr(d, obj, "center", 0.0f) != 0.0f;
            StrOf(d, obj, "swatch", out.swatch, sizeof(out.swatch));
            out.height = NumOr(d, obj, "height", 0.0f);
            StrOf(d, obj, "altText", out.altText, sizeof(out.altText));
            StrOf(d, obj, "altIf", out.altIf, sizeof(out.altIf));
            const int disable = Jx::ObjGet(d, obj, "disableIf");
            StrOf(d, disable, "key", out.disableIf, sizeof(out.disableIf));
            out.disableWhen = (int)NumOr(d, disable, "value", 1.0f);
            const int notice = Jx::ObjGet(d, obj, "notice");
            StrOf(d, notice, "key", out.noticeKey, sizeof(out.noticeKey));
            const int dialogs = Jx::ObjGet(d, notice, "dialogs");
            for (int i = 0; i < 2 && i < Jx::ArrSize(d, dialogs); i++) {
                StrAt(d, Jx::ArrAt(d, dialogs, i), out.notice[i], sizeof(out.notice[i]));
            }
            const int list = Jx::ObjGet(d, obj, "options");
            const int n = out.type == RowSelect ? Jx::ArrSize(d, list) : 0;
            out.options = n > 0 ? (Option *)calloc((size_t)(n < kMaxOptions ? n : kMaxOptions), sizeof(Option)) : NULL;
            for (int i = 0; out.options && i < n && i < kMaxOptions; i++) {
                const int entry = Jx::ArrAt(d, list, i);
                StrAt(d, Jx::ArrAt(d, entry, 0), out.options[i].text, sizeof(out.options[i].text));
                out.options[i].value = (int)NumAt(d, Jx::ArrAt(d, entry, 1), 0.0f);
                out.optionCount++;
            }
            return true;
        }

        /// @brief Add the pages of a list: the categories, or those a button opens.
        void ReadPages(const JxDoc &d, int list)
        {
            for (int i = 0, n = Jx::ArrSize(d, list); i < n && s.pageCount < kMaxPages; i++) {
                const int entry = Jx::ArrAt(d, list, i);
                const int rows = Jx::ObjGet(d, entry, "page");
                const int m = Jx::ArrSize(d, rows);
                Page &page = s.pages[s.pageCount];
                page.rows = m > 0 ? (Row *)calloc((size_t)(m < kMaxRows ? m : kMaxRows), sizeof(Row)) : NULL;
                if (!page.rows) {
                    continue;
                }
                s.pageCount++;
                StrOf(d, entry, "text", page.text, sizeof(page.text));
                StrOf(d, entry, "name", page.name, sizeof(page.name));
                page.width = NumOr(d, entry, "width", 0.0f);
                page.line = NumOr(d, entry, "line", 0.0f) != 0.0f;
                for (int k = 0; k < m && page.rowCount < kMaxRows; k++) {
                    if (ReadRow(d, Jx::ArrAt(d, rows, k), page.rows[page.rowCount])) {
                        page.rowCount++;
                    }
                }
            }
        }

        void ReadNav(const JxDoc &d, int obj)
        {
            s.navPitch = NumOr(d, obj, "pitch", 112.0f);
            s.navHeight = NumOr(d, obj, "itemHeight", 112.0f);
            s.navTextX = NumOr(d, obj, "textX", 64.0f);
            s.navTextSize = (int)NumOr(d, obj, "textSize", 33.0f);
            s.navTop = NumOr(d, obj, "top", 32.0f);
            s.navBottom = NumOr(d, obj, "bottom", 64.0f);
            s.lineInset = NumOr(d, obj, "lineInset", 4.0f);
            s.navTextW = NumOr(d, obj, "textWidth", 368.0f);
            const int accent = Jx::ObjGet(d, obj, "accent");
            s.accentX = NumOr(d, accent, "x", 26.0f);
            s.accentW = NumOr(d, accent, "w", 6.0f);
            s.accentH = NumOr(d, accent, "h", 86.0f);
            const float delay = NumOr(d, obj, "repeatDelay", 12.0f), period = NumOr(d, obj, "repeatPeriod", 4.0f);
            s.repeatDelay = delay < 1.0f ? 1 : (unsigned)delay;
            s.repeatPeriod = period < 1.0f ? 1 : (unsigned)period;
            ReadSounds(d, obj, s.navSounds);

            const int list = Jx::ObjGet(d, obj, "items");
            ReadPages(d, list);
            s.navCount = s.pageCount;
        }

        void ReadContent(const JxDoc &d, int obj)
        {
            s.rowHeight = NumOr(d, obj, "rowHeight", 128.0f);
            s.textX = NumOr(d, obj, "textX", 36.0f);
            s.infoSize = (int)NumOr(d, obj, "infoSize", 26.0f);
            s.infoInset = NumOr(d, obj, "infoInset", 12.0f);
            s.infoTextX = NumOr(d, obj, "infoTextX", 28.0f);
            s.rowSize = (int)NumOr(d, obj, "rowSize", 40.0f);
            s.textSize = (int)NumOr(d, obj, "textSize", 28.0f);
            s.asideSize = (int)NumOr(d, obj, "asideSize", 25.0f);
            s.headerSize = (int)NumOr(d, obj, "headerSize", 28.0f);
            s.asideInset = NumOr(d, obj, "asideInset", 12.0f);
            s.headerHeight = NumOr(d, obj, "headerHeight", 80.0f);
            s.infoHeight = NumOr(d, obj, "infoHeight", 90.0f);
            s.subList = Jx::ObjGet(d, obj, "pages");
            const int help = Jx::ObjGet(d, obj, "help");
            s.helpHeight = NumOr(d, help, "h", 310.0f);
            s.helpGap = NumOr(d, help, "gap", 64.0f);
            for (int i = 0; i < 14; i++) {
                char name[12];
                snprintf(name, sizeof(name), "color%d", i);
                s.art[i] = ColorAt(d, help, name);
            }
            s.qrColor = ColorAt(d, help, "codeColor");
            const int logo = Jx::ObjGet(d, obj, "logo");
            s.logoW = NumOr(d, logo, "w", 206.0f);
            s.logoH = NumOr(d, logo, "h", 114.0f);
            s.logoGap = NumOr(d, logo, "gap", 32.0f);
            const int amiibo = Jx::ObjGet(d, obj, "amiibo");
            s.amiiboW = NumOr(d, amiibo, "w", 410.0f);
            s.amiiboH = NumOr(d, amiibo, "h", 130.0f);
            const int bar = Jx::ObjGet(d, obj, "indicator");
            s.barX = NumOr(d, bar, "x", 1878.0f);
            s.barW = NumOr(d, bar, "w", 6.0f);
            s.barH = NumOr(d, bar, "h", 820.0f);
            const int gaps = Jx::ObjGet(d, obj, "spacing");
            s.top = NumOr(d, gaps, "top", 64.0f);
            s.bottom = NumOr(d, gaps, "bottom", 64.0f);
            s.asideGap = NumOr(d, gaps, "aside", 12.0f);
            s.afterAside = NumOr(d, gaps, "afterAside", 48.0f);
            s.textGap = NumOr(d, gaps, "text", 32.0f);
            s.headerGap = NumOr(d, gaps, "header", 72.0f);
            s.afterHeader = NumOr(d, gaps, "afterHeader", 16.0f);
            s.lineGap = NumOr(d, gaps, "line", 24.0f);
            const int slider = Jx::ObjGet(d, obj, "slider");
            s.sliderInset = NumOr(d, slider, "x", 124.0f);
            s.sliderBar = NumOr(d, slider, "bar", 10.0f);
            s.sliderW = NumOr(d, slider, "w", 864.0f);
            s.sliderTravel = NumOr(d, slider, "travel", 832.0f);
            s.sliderHeight = NumOr(d, slider, "height", 112.0f);
            s.sliderIcon = NumOr(d, slider, "iconX", 44.0f);
            s.sliderTrack = ColorAt(d, slider, "trackColor");
            s.sliderFill = ColorAt(d, slider, "fillColor");
            s.sliderFace = ColorAt(d, slider, "knobColor");
            s.sliderRim = ColorAt(d, slider, "rimColor");
            s.invalid = ColorAt(d, obj, "invalidColor");
            s.sliderKnob = NumOr(d, slider, "knob", 48.0f);
            const int toggle = Jx::ObjGet(d, obj, "toggle");
            s.toggleW = NumOr(d, toggle, "w", 70.0f);
            s.toggleH = NumOr(d, toggle, "h", 36.0f);
            s.toggleKnob = NumOr(d, toggle, "knob", 34.0f);
            s.toggleInset = NumOr(d, toggle, "inset", 14.0f);
            s.toggleOn = ColorAt(d, toggle, "onColor");
            s.toggleOff = ColorAt(d, toggle, "offColor");
            s.toggleInk = ColorAt(d, toggle, "knobColor");
            ReadSounds(d, obj, s.contentSounds);
            S2Document::Read(d, Jx::ObjGet(d, obj, "documents"));
            S2KeyMeter::Read(d, Jx::ObjGet(d, obj, "keyMeter"));
            const int sounds = Jx::ObjGet(d, obj, "sounds");
        }

        void ReadElement(const JxDoc &d, int obj)
        {
            char type[20];
            StrOf(d, obj, "type", type, sizeof(type));
            const KindInfo *info = NULL;
            for (const KindInfo &k : kKinds) {
                info = strcmp(k.type, type) == 0 ? &k : info;
            }
            if (!info) {
                return;
            }
            Element &e = s.elements[s.elementCount++];
            e.kind = info->kind;
            e.fades = ReadFades(d, obj);
            e.x = NumOr(d, obj, "x", 0.0f);
            e.y = NumOr(d, obj, "y", 0.0f);
            e.w = NumOr(d, obj, "w", 0.0f);
            e.h = NumOr(d, obj, "h", 0.0f);
            for (int i = 0; i < 7 && info->colors[i]; i++) {
                e.colors[i] = ColorAt(d, obj, info->colors[i]);
            }
            if (e.kind == KindTitle) {
                StrOf(d, obj, "text", s.title, sizeof(s.title));
                s.titleSize = (int)NumOr(d, obj, "size", 40.0f);
            } else if (e.kind == KindNav) {
                s.nav = &e;
                ReadNav(d, obj);
            } else if (e.kind == KindContent) {
                s.content = &e;
                ReadContent(d, obj);
            } else if (e.kind == KindHints) {
                s.hints = &e;
                const int text = Jx::ObjGet(d, obj, "text");
                StrOf(d, text, "ok", s.okText, sizeof(s.okText));
                StrOf(d, text, "back", s.backText, sizeof(s.backText));
                StrOf(d, text, "search", s.searchText, sizeof(s.searchText));
                StrOf(d, text, "view", s.viewText, sizeof(s.viewText));
            }
        }

        bool ReadScreen(const JxDoc &d)
        {
            StrOf(d, Jx::ObjGet(d, 0, "sounds"), "cancel", s.cancelClip, kClipName);
            ReadAnimations(d); /* before the elements, which name the fades */
            const int list = Jx::ObjGet(d, 0, "elements");
            for (int i = 0, n = Jx::ArrSize(d, list); i < n && s.elementCount < kMaxElements; i++) {
                ReadElement(d, Jx::ArrAt(d, list, i));
            }
            if (s.content) {
                ReadPages(d, s.subList);
            }
            return s.nav && s.content && s.pageCount > 0;
        }

        void FreePages()
        {
            for (int i = 0; i < s.pageCount; i++) {
                for (int k = 0; k < s.pages[i].rowCount; k++) {
                    free(s.pages[i].rows[k].options);
                }
                free(s.pages[i].rows);
            }
            s.pageCount = 0;
        }

        /* ---- values ---- */

        const Row &RowAt(int row) { return s.pages[s_page].rows[row]; }

        bool Focusable(const Row &row) { return row.type <= RowButton; }

        /// @return True when the row of the current page is there.
        /// @brief A row for one of the paired Bluetooth devices, by its place in their list.
        bool IsDevice(const Row &row) { return strcmp(row.action, "btDevice") == 0; }

        bool UserThere(const Row &row) { return row.value >= 0 && row.value < s_host->avatarCount(); }

        bool Shown(int i)
        {
            const Row &row = RowAt(i);
            if (row.type == RowUser) {
                return UserThere(row);
            }
            /* The console takes eight users; then there is nothing to add. */
            if (strcmp(row.action, "addUser") == 0 && s_host->avatarCount() >= kUsersMax) {
                return false;
            }
            return (!row.showIf[0] && !IsDevice(row)) || s_state[i].shown;
        }

        void ReadShown(int i)
        {
            const Row &row = RowAt(i);
            int value = 0;
            s_state[i].disabled = row.disableIf[0] && s_host->settingGet(row.disableIf, &value) != 0
                                  && value == row.disableWhen;
            if (!row.showIf[0]) {
                return;
            }
            const bool shown = s_host->settingGet(row.showIf, &value) != 0 && value == row.showWhen;
            if (shown != s_state[i].shown) {
                s_state[i].showFrame = 0;
            }
            s_state[i].shown = shown;
        }

        /// @brief The text of a row with each %s taken by the value its key names, in order.
        void FillText(const Row &row, char *out, size_t size)
        {
            const char *key = row.key, *in = row.text;
            size_t n = 0;
            while (*in && n + 1 < size) {
                if (in[0] != '%' || in[1] != 's') {
                    out[n++] = *in++;
                    continue;
                }
                in += 2;
                char name[sizeof(row.key)] = { 0 }, value[96] = { 0 };
                const size_t len = strcspn(key, ",");
                memcpy(name, key, len);
                key += key[len] ? len + 1 : len;
                if (s_host->settingText(name, value, sizeof(value)) < 0) {
                    value[0] = '-';
                    value[1] = 0;
                }
                const char *written = strcmp(name, "timeZone") == 0 ? S2DateTime::ZoneLabel(value) : value;
                const int added = snprintf(out + n, size - n, "%s", written);
                n += added < 0 ? 0 : (size_t)added < size - n ? (size_t)added : size - n - 1;
            }
            out[n] = 0;
        }

        void ReadValue(int i)
        {
            const Row &row = RowAt(i);
            State &state = s_state[i];
            ReadShown(i);
            if (IsDevice(row)) {
                if (row.value == 0) {
                    S2Bluetooth::ReadPaired(s_host); /* the first of them reads for all */
                }
                state.shown = row.value < S2Bluetooth::PairedCount();
                state.known = state.shown;
                if (state.shown) {
                    Row &named = s.pages[s_page].rows[i];
                    snprintf(named.text, sizeof(named.text), "%s", S2Bluetooth::PairedName(row.value));
                    state.value = S2Bluetooth::Connected(row.value);
                }
                return;
            }
            /* A row that is away keeps what it showed: it fades out like that. */
            if (!row.key[0] || (row.showIf[0] && !state.shown)) {
                return;
            }
            if (row.type == RowAside) {
                FillText(row, state.text, sizeof(state.text));
                return;
            }
            if (row.type == RowInfo || row.type == RowInfoHead || row.type == RowButton) {
                state.known = s_host->settingText(row.key, state.text, sizeof(state.text)) >= 0;
                state.text[sizeof(state.text) - 1] = 0;
                return;
            }
            int value = 0;
            state.known = s_host->settingGet(row.key, &value) != 0;
            if (state.known && value != state.value) {
                state.value = value;
                /* A switch slides when it changes in view. A row just brought up is already set. */
                state.frame = row.showIf[0] && state.showFrame == 0 ? 1000 : 0;
            }
        }

        /// @brief Read what the page shows. Its switches appear already turned.
        void ReadPage()
        {
            memset(s_state, 0, sizeof(s_state));
            for (int i = 0; i < s.pages[s_page].rowCount; i++) {
                ReadValue(i);
                /* Summing what is on the storages takes a moment: once each time settings open. */
                if (s.pages[s_page].rows[i].type == RowMeter && !s_storageRead) {
                    S2DataMng::ReadStorage(s_host);
                    s_storageRead = true;
                }
                s_state[i].frame = 1000;
                s_state[i].showFrame = 1000;
            }
            s_stateAge = 0;
        }

        /* ---- cursor ---- */

        Button Current() { return { s_page, s_focus }; }

        void Leave()
        {
            for (int i = kMaxLeaving - 1; i > 0; i--) {
                s_leaving[i] = s_leaving[i - 1];
            }
            s_leaving[0] = { Current(), 0 };
        }

        void FollowCursor(const Follow &how); /* below, with the layout */
        int NextRow(int from, int delta);

        void MoveTo(int page, int focus, const Follow &how = kPress)
        {
            if (Same({ page, focus }, Current())) {
                return;
            }
            Leave();
            s_cursorFrame = 0;
            s_limitX = s_limitY = 0;
            const bool changed = page != s_page;
            if (changed && (s_oldPage < 0 || !Running(s.page.out, s_pageFrame + 1))) {
                s_oldPage = s_page;
                s_pageFrame = 0;
            }
            s_page = page;
            s_focus = focus;
            if (changed) {
                s_scroll = 0.0f;
                s_motion = {};
                ReadPage();
            }
            FollowCursor(how);
        }

        void Limit(int x, int y)
        {
            s_limitX = x;
            s_limitY = y;
            s_limitFrame = 0;
        }

        /// @return The next row with a cursor in a direction, or -1. from -1: before the first one.
        int NextRow(int from, int delta)
        {
            const Page &page = s.pages[s_page];
            for (int i = from + delta; i >= 0 && i < page.rowCount; i += delta) {
                if (Focusable(page.rows[i]) && Shown(i)) {
                    return i;
                }
            }
            return -1;
        }

        /// @return Where up (-1) or down (1) goes from a row, or -1: the cards are a grid.
        int RowStep(int from, int delta)
        {
            const Page &page = s.pages[s_page];
            if (from >= 0 && page.rows[from].type == RowUser) {
                const int user = page.rows[from].value, count = s_host->avatarCount();
                const int to = user + delta * kUsersPerLine;
                if (to >= 0 && to < count) {
                    return from + delta * kUsersPerLine;
                }
                if (delta > 0 && user / kUsersPerLine < (count - 1) / kUsersPerLine) {
                    return from + (count - 1 - user); /* a shorter last line: its last card */
                }
                /* Past the cards: the next row that is not one. */
                for (int i = from + delta; i >= 0 && i < page.rowCount; i += delta) {
                    if (page.rows[i].type != RowUser && Focusable(page.rows[i]) && Shown(i)) {
                        return i;
                    }
                }
                return -1;
            }
            const int next = NextRow(from, delta);
            /* Up into the cards: the first of the last line. */
            if (delta < 0 && next >= 0 && page.rows[next].type == RowUser) {
                return next - page.rows[next].value % kUsersPerLine;
            }
            return next;
        }

        /* ---- layout of a page ---- */

        struct Place { float y, h; };

        const char *TextOf(int pageIndex, int i)
        {
            const Row &row = s.pages[pageIndex].rows[i];
            return pageIndex == s_page && row.type == RowAside && row.key[0] ? s_state[i].text : row.text;
        }

        /// @brief Where each row is, from the top of the unscrolled page. Rows that are not there have no height.
        /// @return The height of the page.
        /// @param before As the page was before rows came and went, for the ones fading out.
        float Measure(int pageIndex, Place *out, bool before = false)
        {
            const Page &page = s.pages[pageIndex];
            const float textWidth = s.content->w - 2.0f * s.asideInset;
            float y = s.top;
            const Row *previous = NULL;
            for (int i = 0; i < page.rowCount; i++) {
                const Row &row = page.rows[i];
                const bool was = before && row.showIf[0] && (float)s_state[i].showFrame < kShowFrames;
                if (pageIndex == s_page && Shown(i) == was) {
                    out[i] = { y, 0.0f };
                    continue;
                }
                if (row.type == RowUser) {
                    if (!UserThere(row)) {
                        out[i] = { y, 0.0f };
                    } else if (row.value % kUsersPerLine != 0) {
                        out[i] = { y - kCardH, kCardH }; /* beside the one before */
                    } else {
                        y += previous ? kCardLineGap : kCardsTop;
                        out[i] = { y, kCardH };
                        y += kCardH;
                        previous = &row;
                    }
                    continue;
                }
                if (previous) {
                    y += row.above >= 0.0f ? row.above
                         : row.type == RowAside ? s.asideGap
                         : row.type == RowHeader ? s.headerGap
                         : previous->type == RowHeader ? s.afterHeader
                         : previous->type == RowAside ? s.afterAside
                         : row.type == RowLine || previous->type == RowLine ? s.lineGap
                         : row.type == RowText || previous->type == RowText ? s.textGap : 0.0f;
                }
                float h = s.rowHeight;
                if (row.type == RowAside || row.type == RowText) {
                    const bool aside = row.type == RowAside;
                    h = Paragraph(aside ? s.asideSize : s.textSize, TextOf(pageIndex, i), 0.0f, 0.0f, textWidth, Col(0), false);
                } else if (row.type == RowHelp) {
                    h = s.helpHeight;
                } else if (row.type == RowLogo) {
                    const bool amiibo = strcmp(row.action, "amiibo") == 0;
                    const float text = Paragraph(s.textSize, row.text, 0.0f, 0.0f, textWidth - (amiibo ? s.amiiboW : s.logoW) - s.logoGap, Col(0), false);
                    h = text > (amiibo ? s.amiiboH : s.logoH) ? text : (amiibo ? s.amiiboH : s.logoH);
                } else if (row.type == RowHeader) {
                    h = s.headerHeight;
                } else if (row.type == RowSlider) {
                    h = s.sliderHeight;
                } else if (row.type == RowNotice) {
                    h = s.content->h - s.top - s.bottom;
                } else if (row.type == RowLine) {
                    h = 1.0f;
                } else if (row.type == RowInfo) {
                    h = row.height > 0.0f ? row.height : s.infoHeight;
                } else if (row.type == RowMeter) {
                    h = S2DataMng::kMeterBlock;
                }
                if (row.height > 0.0f
                    && (row.type == RowButton || row.type == RowHeader || row.type == RowMeter || row.type == RowInfoHead)) {
                    h = row.height;
                }
                out[i] = { y, h };
                y += h;
                previous = &row;
            }
            return y + s.bottom;
        }

        float MaxScroll(float height) { return height > s.content->h ? height - s.content->h : 0.0f; }

        float NavHeight() { return s.navTop + (float)s.navCount * s.navPitch + s.navBottom; }

        float MaxNavScroll() { return NavHeight() > s.nav->h ? NavHeight() - s.nav->h : 0.0f; }

        float Clamp(float v, float max) { return v < 0.0f ? 0.0f : v > max ? max : v; }

        void FollowCursor(const Follow &how)
        {
            /* Where the list is heading, so that a move during a move builds on its end. */
            const float at = s_motion.frame < s_motion.frames ? s_motion.to : s_scroll;
            Place places[kMaxRows];
            const float max = MaxScroll(Measure(s_page, places));
            float to = at;
            if (s_focus < 0) {
                to = 0.0f;
            } else {
                /* A finger only scrolls to a button that is not all in view. */
                to = S2List::Follow(at, places[s_focus].y, places[s_focus].h, s.content->h, max, &how == &kTouch);
            }
            if (to != at) {
                Start(s_motion, s_scroll, to, how.frames, how.ease);
            }

            if (s_parent >= 0) {
                return;
            }
            const float navAt = s_navMotion.frame < s_navMotion.frames ? s_navMotion.to : s_navScroll;
            float navTo = s_page == 0 ? 0.0f : s_page == s.navCount - 1 ? MaxNavScroll()
                          : Clamp(Lock(navAt, s.navTop + (float)s_page * s.navPitch, s.navHeight, s.nav->h, S2List::s_config.margin), MaxNavScroll());
            if (navTo != navAt) {
                Start(s_navMotion, s_navScroll, navTo, how.frames, how.ease);
            }
        }

        /* ---- drawing ---- */

        float FadeOf(const Element &e)
        {
            const bool closing = s_phase == PhaseClosing;
            float opacity = 1.0f;
            for (int i = 0; i < s.fadeCount; i++) {
                if (e.fades & (1u << i)) {
                    const InOut &c = s.fades[i].curves;
                    opacity *= Clamp01(closing ? Eval(c.out, (float)s_frame, 0.0f) : Eval(c.in, (float)s_frame, 1.0f));
                }
            }
            return opacity;
        }

        bool Closed()
        {
            for (int i = 0; i < s.fadeCount; i++) {
                if ((float)s_frame < LastFrame(s.fades[i].curves.out)) {
                    return false;
                }
            }
            return true;
        }

        /// @brief How much of a part of the cursor a button has: growing where it is, going where it was.
        float CursorPart(const InOut &c, Button button)
        {
            if (CursorHidden()) {
                return 0.0f;
            }
            if (!S2Popup::IsOpen(S2Popup::OwnerSettings) && Same(button, Current())) {
                return Clamp01(Eval(c.in, (float)s_cursorFrame, 1.0f));
            }
            for (const Leaving &l : s_leaving) {
                if (Same(l.button, button)) {
                    return Clamp01(Eval(c.out, (float)l.frame, 0.0f));
                }
            }
            return 0.0f;
        }

        void DrawBase(const Box &b, Button button, Rgb color)
        {
            const float opacity = CursorPart(s.base, button);
            if (opacity > 0.0f) {
                SetOpacity(s_group * opacity);
                Nine("btn_base", b.x, b.y, b.w, b.h, color);
                SetOpacity(s_group);
            }
        }

        void DrawCursor(const Box &b, Button button)
        {
            float light = Same(button, s_decided) ? Clamp01(Eval(s.decide, (float)s_decideFrame, 0.0f)) : 0.0f;
            if (Same(button, s_touched)) {
                const float touch = s_touching ? Eval(s.touch.in, (float)s_touchFrame, 0.0f)
                                               : Eval(s.touch.out, (float)s_touchFrame, 0.0f);
                light = light > touch ? light : Clamp01(touch);
            }
            if (light > 0.0f) {
                SetOpacity(s_group * light);
                Nine("btn_base", b.x, b.y, b.w, b.h, Highlight());
            }
            if (Same(button, Current())) {
                Aim((float)b.x + (float)b.w * 0.5f);
            }
            const float opacity = CursorPart(s.cursor, button);
            if (opacity > 0.0f) {
                int x = b.x - 4, y = b.y - 4;
                if (Same(button, Current())) {
                    x += Round((float)s_limitX * Eval(s.limitX, (float)s_limitFrame, 0.0f) / kPx);
                    y += Round((float)s_limitY * Eval(s.limitY, (float)s_limitFrame, 0.0f) / kPx);
                }
                SetOpacity(s_group * opacity);
                Shadow("btn_line_sh", 11, x, y, b.w + 8, b.h + 8);
                CursorLine("btn_line", x, y, b.w + 8, b.h + 8, 11);
            }
            SetOpacity(s_group);
        }

        /// @brief A sprite centred on a point in design units.
        void Centred(const char *name, float cx, float cy, Rgb c, float a = 1.0f)
        {
            const Sprite *sp = Find(name);
            if (sp) {
                Blit(Round(cx / kPx - sp->w * 0.5f), Round(cy / kPx - sp->h * 0.5f), sp->w, sp->h,
                     sp->x, sp->y, sp->w, sp->h, c, a);
            }
        }

        /// @brief A flat bar with round ends, in design units.
        void Pill(float x, float y, float w, float h, Rgb c)
        {
            const Box b = Snap(x, y, w, h);
            Fill(b.x, b.y, b.w, b.h, c);
        }

        Box NavBox(int index)
        {
            return Snap(s.nav->x, s.nav->y + s.navTop + (float)index * s.navPitch - s_navScroll, s.nav->w, s.navHeight);
        }

        bool NavShown(int index)
        {
            const float y = s.navTop + (float)index * s.navPitch - s_navScroll;
            return y + s.navHeight > 0.0f && y < s.nav->h;
        }

        void DrawNav(const Element &e)
        {
            for (int i = 0; i < s.navCount; i++) {
                if (!NavShown(i)) {
                    continue;
                }
                const float y = e.y + s.navTop + (float)i * s.navPitch - s_navScroll, center = y + s.navHeight * 0.5f;
                const bool current = i == s_page;
                DrawBase(NavBox(i), { i, -1 }, Col(e.colors[2]));
                UiFit(s.navTextSize, kNarrowFont + i, s.pages[i].text, e.x + s.navTextX, center, s.navTextW, Col(e.colors[current ? 1 : 0]));
                if (s.pages[i].line) {
                    HLine(e.x + s.lineInset, y + (s.navHeight + s.navPitch) * 0.5f - 1.0f, e.w - 2.0f * s.lineInset, Col(e.colors[3]));
                }
                float bar = 0.0f;
                if (current) {
                    bar = s_oldPage < 0 ? 1.0f : Eval(s.accent.in, (float)s_pageFrame, 1.0f);
                } else if (i == s_oldPage) {
                    bar = Eval(s.accent.out, (float)s_pageFrame, 0.0f);
                }
                if (bar > 0.0f) {
                    const Box b = Snap(e.x + s.accentX, center - s.accentH * 0.5f, s.accentW, s.accentH);
                    Fill(b.x, b.y, b.w, b.h, Col(e.colors[1]), Clamp01(bar));
                }
            }
            for (int i = 0; i < s.navCount; i++) {
                if (NavShown(i)) {
                    DrawCursor(NavBox(i), { i, -1 });
                }
            }
        }

        float ValueRight(const Element &e) { return e.x + e.w - s.textX; }

        float ToggleX(const Element &e) { return e.x + e.w - s.toggleInset - s.toggleW; }

        void RightText(const Element &e, const char *text, float centerY, Rgb c)
        {
            UiLine(s.rowSize, text, ValueRight(e) - UiWidth(s.rowSize, text), centerY, c);
        }

        void DrawToggle(const Element &e, int row, float centerY)
        {
            const State &state = s_state[row];
            const float x = ToggleX(e), travel = s.toggleW - s.toggleH;
            const float t = Clamp01(state.value ? Eval(s.toggle.in, (float)state.frame, 1.0f)
                                                : Eval(s.toggle.out, (float)state.frame, 0.0f));
            Rgb off = Col(s.toggleOff), on = Col(s.toggleOn);
            const Rgb body = { off.r + (on.r - off.r) * t, off.g + (on.g - off.g) * t, off.b + (on.b - off.b) * t };
            Centred("toggle_base", x + s.toggleW * 0.5f, centerY, body);
            Centred("toggle_knob", x + s.toggleH * 0.5f + travel * t, centerY, Col(s.toggleInk));
        }

        /// The meter of a slider; the knob stays a little inside its ends.
        struct Track { float x, w, y; };

        Track TrackOf(const Element &e, float centerY)
        {
            return { e.x + s.sliderInset + (s.sliderW - s.sliderTravel) * 0.5f, s.sliderTravel, centerY };
        }

        /// @brief LCmnNavLCntSlider with its icon; the cursor is around the knob.
        void DrawSlider(const Element &e, int rowIndex, const Row &row, float centerY, Button button)
        {
            const State &state = s_state[rowIndex];
            const Track track = TrackOf(e, centerY);
            const float t = Clamp01((float)(state.value - row.min) / (float)(row.max - row.min));
            const float left = e.x + s.sliderInset, knob = track.x + track.w * t;
            Centred("bright", e.x + s.sliderIcon, centerY, Col(e.colors[0]));
            Pill(left, centerY - s.sliderBar * 0.5f, s.sliderW, s.sliderBar, Col(s.sliderTrack));
            Pill(left, centerY - s.sliderBar * 0.5f, knob - left, s.sliderBar, Col(s.sliderFill));
            Centred("knob_rim", knob, centerY, Col(s.sliderRim));
            Centred("slider_knob", knob, centerY, Col(s.sliderFace));
            if (Same(button, Current())) {
                Aim((e.x + e.w * 0.5f) / kPx); /* the row's place, not the knob's */
            }
            const float opacity = CursorPart(s.cursor, button);
            const Sprite *ring = Find("knob_cursor");
            if (ring && opacity > 0.0f) {
                SetOpacity(s_group * opacity);
                CursorLine("knob_cursor", Round(knob / kPx - ring->w * 0.5f), Round(centerY / kPx - ring->h * 0.5f),
                           ring->w, ring->h, ring->h / 2);
                SetOpacity(s_group);
            }
        }

        const char *OptionText(const Row &row, int value)
        {
            for (int i = 0; i < row.optionCount; i++) {
                if (row.options[i].value == value) {
                    return row.options[i].text;
                }
            }
            return "";
        }

        /// @brief LCmnUrlHelp: a plate with the illustration, the code of the address, and the address under them.
        void DrawHelp(const Element &e, const Row &row, float y, float h)
        {
            const float left = e.x + s.asideInset, width = e.w - 2.0f * s.asideInset, middle = e.x + e.w * 0.5f;
            const Box plate = Snap(left, y, width, h);
            Nine("card", plate.x, plate.y, plate.w, plate.h, Col(e.colors[5]));
            const float art = 210.0f, code = 196.0f;
            const float top = (float)plate.y * kPx + 24.0f; /* everything rounds with the plate */
            const float x = middle - (art + s.helpGap + code) * 0.5f;
            const char *layers[5] = { "help_0", "help_1", "help_2", "help_3", "help_4" };
            for (int i = 0; i < 5; i++) {
                Centred(layers[i], x + art * 0.5f, top + code * 0.5f, Col(s.art[i]));
            }
            const float codeX = x + art + s.helpGap;
            const Box back = Snap(codeX, top, code, code);
            Fill(back.x, back.y, back.w, back.h, Col(s.toggleInk));
            Centred("qr", codeX + code * 0.5f, top + code * 0.5f, Col(s.qrColor));
            UiLine(s.textSize, row.text, middle - UiWidth(s.textSize, row.text) * 0.5f, top + code + 48.0f, Col(e.colors[0]));
        }

        /// @brief One row at its place.
        /// @return What a row's cursor goes round: the row, or a user's card.
        Box RowBoxOf(const Element &e, const Row &row, float y, float h)
        {
            if (row.type != RowUser) {
                return Snap(e.x, y, e.w, h);
            }
            return Snap(e.x + kCardInset + (float)(row.value % kUsersPerLine) * kCardPitch, y, kCardW, h);
        }

        void DrawRow(const Element &e, int pageIndex, int i, float y, float h)
        {
            const Row &row = s.pages[pageIndex].rows[i];
            const bool current = pageIndex == s_page;
            const float center = y + h * 0.5f, textWidth = e.w - 2.0f * s.asideInset;
            const Rgb ink = Col(e.colors[0]), sub = Col(e.colors[1]), rule = Col(e.colors[2]);
            /* The values belong to the current page; a leaving one only fades its texts. */
            const bool known = current && s_state[i].known;
            if (Focusable(row) && row.type != RowSlider && row.type != RowUser) {
                DrawBase(Snap(e.x, y, e.w, h), { pageIndex, i }, Col(e.colors[3]));
            }
            switch (row.type) {
            case RowUser: {
                const Box card = RowBoxOf(e, row, y, h);
                Shadow("fill_sh", 10, card.x, card.y, card.w, card.h);
                Nine("btn_base", card.x, card.y, card.w, card.h, Col(e.colors[5]));
                const float middle = (float)card.x * kPx + kCardW * 0.5f;
                const int picture = s_host->avatarPicture(row.value);
                if (picture >= 0) {
                    const Box face = Snap(middle - kCardPicture * 0.5f, y + kCardPictureY - kCardPicture * 0.5f,
                                          kCardPicture, kCardPicture);
                    Picture(picture, face.x, face.y, face.w, face.h);
                }
                const char *name = s_host->avatarName(row.value);
                if (!name) {
                    break;
                }
                const float width = UiWidth(s.rowSize, name), box = kCardW - 2.0f * kCardNameInset;
                if (width <= box) {
                    UiLine(s.rowSize, name, middle - width * 0.5f, y + kCardNameY, ink);
                    break;
                }
                /* Too long for the card: the stock scrolling text while the cursor is on it. */
                const float gap = 2.6f * (float)s.rowSize, speed = 3.0f * logf((float)s.rowSize / 25.0f + 1.0f);
                const float frame = current && i == s_focus
                                        ? fmodf((float)s_cursorFrame, 60.0f + (width + gap) / speed) - 60.0f : 0.0f;
                ScrollText(s.rowSize, name, middle - box * 0.5f, y + kCardNameY + TextDrop(s.rowSize), box,
                           frame > 0.0f ? frame * speed : 0.0f, gap, ink);
                break;
            }
            case RowToggle: {
                const bool disabled = current && s_state[i].disabled;
                UiLine(s.rowSize, row.text, e.x + s.textX, center, disabled ? Col(s.invalid) : ink);
                if (known) {
                    const float group = s_group;
                    SetGroup(disabled ? group * 0.4f : group);
                    DrawToggle(e, i, center);
                    SetGroup(group);
                }
                break;
            }
            case RowSelect:
                UiLine(s.rowSize, row.text, e.x + s.textX, center, ink);
                if (known) {
                    RightText(e, OptionText(row, s_state[i].value), center, Col(e.colors[4]));
                }
                break;
            case RowSlider:
                if (known) {
                    DrawSlider(e, i, row, center, { pageIndex, i });
                }
                break;
            case RowRadio: {
                float textX = e.x + s.textX;
                if (row.swatch[0]) {
                    const float x = e.x + kSwatchInset, y = center - kSwatchH * 0.5f;
                    const Box rim = Snap(x - kSwatchLine, y - kSwatchLine, kSwatchW + 2.0f * kSwatchLine, kSwatchH + 2.0f * kSwatchLine);
                    const Box face = Snap(x, y, kSwatchW, kSwatchH);
                    Fill(rim.x, rim.y, rim.w, rim.h, Col("FgPaleMain"));
                    Fill(face.x, face.y, face.w, face.h, Col(row.swatch));
                    textX = x + kSwatchW + kSwatchGap;
                }
                UiLine(s.rowSize, row.text, textX, center, ink);
                const float cx = ValueRight(e) - 24.0f;
                if (known && s_state[i].value == row.value) {
                    Centred("radio_on", cx, center, Col(e.colors[4]));
                    Centred("radio_dot", cx, center, Col(s.toggleInk));
                } else {
                    Centred("radio", cx, center, sub);
                }
                break;
            }
            case RowButton:
                UiLine(s.rowSize, row.text, row.center ? e.x + (e.w - UiWidth(s.rowSize, row.text)) * 0.5f : e.x + s.textX, center, ink);
                if (known && IsDevice(row) && s_state[i].value) {
                    Centred("check_mark", ValueRight(e) - 24.0f, center, Col(e.colors[4]));
                }
                if (known && row.key[0]) {
                    RightText(e, s_state[i].text, center, Col(e.colors[4]));
                }
                break;
            case RowInfo: {
                /* LSetTextInfoNet: every other row of the table lies on a plate. */
                int above = 0;
                for (int k = i - 1; k >= 0 && RowAt(k).type != RowInfoHead; k--) {
                    above += Shown(k) ? 1 : 0;
                }
                if (above % 2) {
                    const Box plate = Snap(e.x + s.infoInset, y, e.w - 2.0f * s.infoInset, h);
                    Fill(plate.x, plate.y, plate.w, plate.h, Col(e.colors[5]));
                }
                const float right = e.x + e.w - s.infoTextX;
                UiLine(s.infoSize, row.text, e.x + s.infoTextX, center, ink);
                if (known && strcmp(row.key, "inetBars") == 0) {
                    char name[16];
                    snprintf(name, sizeof(name), "net_wifi%c_i", s_state[i].text[0]);
                    Centred(name, right - 24.0f, center, Col(e.colors[2]));
                    name[10] = 'a';
                    Centred(name, right - 24.0f, center, sub);
                } else if (known) {
                    UiLine(s.infoSize, s_state[i].text, right - UiWidth(s.infoSize, s_state[i].text), center, sub);
                }
            }
                break;
            case RowInfoHead: {
                /* LSetTextInfoHead: the table's name and, against its right, how the console is connected. */
                const Box plate = Snap(e.x + s.infoInset - 20.0f, y, e.w - 2.0f * s.infoInset + 40.0f, h);
                Fill(plate.x, plate.y, plate.w, plate.h, Col(e.colors[5]));
                const float right = e.x + e.w - s.infoTextX + 4.0f;
                UiLine(s.textSize, row.text, e.x + s.infoTextX - 4.0f, center, ink);
                if (known) {
                    UiLine(s.textSize, s_state[i].text, right - UiWidth(s.textSize, s_state[i].text), center, ink);
                }
            }
                break;
            case RowHeader:
            {
                /* LCmnHeader2 with its mark. */
                const Box mark = Snap(e.x, center - 18.0f, 6.0f, 36.0f);
                Fill(mark.x, mark.y, mark.w, mark.h, ink);
                UiLine(s.headerSize, row.text, e.x + 21.0f, center, ink);
            }
                break;
            case RowMeter: {
                const S2Document::Ink meter = { ink, sub, rule, Col(e.colors[5]), Col(e.colors[3]), Col(e.colors[4]),
                                                Col(s.toggleOff) };
                const float left = e.x;
                S2DataMng::DrawMeter(0, left, y + S2DataMng::kMeterTitle, meter);
                S2DataMng::DrawMeter(1, left + S2DataMng::kMeterStep, y + S2DataMng::kMeterTitle, meter);
                S2DataMng::DrawLegend(e.x,
                                      y + S2DataMng::kLegendRow,
                                      meter);
                break;
            }
            case RowAside:
                Paragraph(s.asideSize, TextOf(pageIndex, i), e.x + s.asideInset, y, textWidth, sub, true);
                break;
            case RowText:
                Paragraph(s.textSize, row.text, e.x + s.asideInset, y, textWidth, ink, true);
                break;
            case RowLine:
                HLine(e.x + 4.0f, y, e.w - 8.0f, rule);
                break;
            case RowHelp:
                DrawHelp(e, row, y, h);
                break;
            case RowLogo: {
                const bool amiibo = strcmp(row.action, "amiibo") == 0;
                const float logo = amiibo ? s.amiiboW : s.logoW;
                const float left = e.x + s.asideInset, width = textWidth - logo - s.logoGap;
                if (amiibo) {
                    const float middle = left + logo * 0.5f, dash = logo * 0.5f - 20.0f; /* the dashes are 40 wide */
                    Centred("amiibo_text", middle, center, Col(s.art[7]));
                    for (int k = 0; k < 6; k++) {
                        char name[12];
                        snprintf(name, sizeof(name), "amiibo_%d", k);
                        Centred(name, middle + (k < 3 ? -dash : dash), center, Col(s.art[8 + k]));
                    }
                } else {
                    Centred("mii_edge", left + logo * 0.5f, center, Col(s.art[5]));
                    Centred("mii_face", left + logo * 0.5f, center, Col(s.art[6]));
                }
                const float text = Paragraph(s.textSize, row.text, 0.0f, 0.0f, width, ink, false);
                Paragraph(s.textSize, row.text, left + logo + s.logoGap, center - text * 0.5f, width, ink, true);
                break;
            }
            case RowNotice: {
                const float height = Paragraph(s.textSize, row.text, 0.0f, 0.0f, textWidth, ink, false);
                Paragraph(s.textSize, row.text, e.x + e.w * 0.5f - UiWidth(s.textSize, row.text) * 0.5f,
                          e.y + (e.h - height) * 0.5f, textWidth, ink, true);
                break;
            }
            case RowCount:
                break;
            }
            if (row.type != RowLine && (row.line == 1 || row.line == 3)) {
                HLine(e.x, y, e.w, rule);
            }
            if (row.type != RowLine && (row.line == 1 || row.line == 2)) {
                HLine(e.x, y + h - 1.0f, e.w, rule);
            }
        }

        /// @brief Draw the rows of the current page, or of the one that is leaving.
        void DrawRows(const Element &e, int pageIndex)
        {
            const Page &page = s.pages[pageIndex];
            const bool current = pageIndex == s_page;
            Place places[kMaxRows];
            Measure(pageIndex, places);
            const float textWidth = e.w - 2.0f * s.asideInset;
            const float scroll = current ? s_scroll : 0.0f;
            const float limit = e.y + e.h;
            const Rgb ink = Col(e.colors[0]), sub = Col(e.colors[1]), rule = Col(e.colors[2]);
            for (int i = 0; i < page.rowCount; i++) {
                const float y = e.y + places[i].y - scroll, h = places[i].h;
                if (y + h < e.y || y > limit || (current && !Shown(i))) {
                    continue;
                }
                const float group = s_group;
                if (current && page.rows[i].showIf[0]) {
                    SetGroup(group * Clamp01((float)s_state[i].showFrame / kShowFrames));
                }
                DrawRow(e, pageIndex, i, y, h);
                SetGroup(group);
            }
            /* What a setting took away fades where it was. */
            Place gone[kMaxRows];
            if (current) {
                Measure(pageIndex, gone, true);
            }
            for (int i = 0; current && i < page.rowCount; i++) {
                if (page.rows[i].showIf[0] && !Shown(i) && (float)s_state[i].showFrame < kShowFrames) {
                    const float group = s_group;
                    SetGroup(group * Clamp01(1.0f - (float)s_state[i].showFrame / kShowFrames));
                    DrawRow(e, pageIndex, i, e.y + gone[i].y - scroll, gone[i].h);
                    SetGroup(group);
                }
            }
            for (int i = 0; i < page.rowCount; i++) {
                const float y = e.y + places[i].y - scroll;
                if (Focusable(page.rows[i]) && page.rows[i].type != RowSlider && places[i].h > 0.0f
                    && y + places[i].h >= e.y && y <= limit) {
                    const Box b = RowBoxOf(e, page.rows[i], y, places[i].h);
                    DrawCursor(b, { pageIndex, i });
                    if (pageIndex == s_page && i == s_popupRow) {
                        S2Popup::DrawRing(b, s_group * S2Popup::Ring(S2Popup::OwnerSettings));
                        SetOpacity(s_group);
                    }
                }
            }
            const float height = Measure(pageIndex, places);
            if (height > e.h) {
                const float track = s.barH, bar = track * e.h / height;
                const float y = e.y + (e.h - track) * 0.5f + (track - bar) * Clamp01(scroll / MaxScroll(height));
                Pill(s.barX, y, s.barW, bar, rule);
            }
        }

        /// @return How much of the page shows after going into or out of a sub-page.
        float SubShown() { return Clamp01(Eval(s.page.in, (float)s_subFrame, 1.0f)); }

        void DrawContent(const Element &e)
        {
            int page = s_page;
            float opacity = 1.0f;
            if (s_oldPage >= 0 && Running(s.page.out, s_pageFrame)) {
                page = s_oldPage;
                opacity = Eval(s.page.out, (float)s_pageFrame, 0.0f);
            } else if (s_oldPage >= 0) {
                opacity = Eval(s.page.in, (float)s_pageFrame - LastFrame(s.page.out), 1.0f);
            }
            opacity *= SubShown();
            if (opacity <= 0.0f) {
                return;
            }
            SetOpacity(s_group * Clamp01(opacity));
            const float group = s_group;
            s_group *= Clamp01(opacity);
            DrawRows(e, page);
            SetGroup(group);
        }

        /* ---- the choices of a select row ---- */

        /// @brief Put the dropdown on a row: its values, or a device's commands.
        void OpenChoices(int index)
        {
            const Row &row = s.pages[s_page].rows[index];
            Place places[kMaxRows];
            Measure(s_page, places);
            S2Popup::Request r = {};
            r.commands = IsDevice(row);
            r.chosen = -1;
            for (int i = 0; i < row.optionCount && i < S2Popup::kMaxEntries; i++) {
                r.texts[r.count++] = row.options[i].text;
                if (!r.commands && s_state[index].known && row.options[i].value == s_state[index].value) {
                    r.chosen = i;
                }
            }
            r.cursor = r.chosen < 0 ? 0 : r.chosen;
            r.top = s.content->y + places[index].y - s_scroll;
            r.height = places[index].h;
            r.right = s.content->x + s.content->w;
            s_popupRow = index;
            S2Popup::Open(S2Popup::OwnerSettings, r);
        }

        /// @return How much of the categories and their page shows.
        float MenuShown()
        {
            if (s_doc == DocNone) {
                return 1.0f;
            }
            const float after = (float)s_docFrame - LastFrame(s.page.out);
            return s_doc == DocIn ? Clamp01(Eval(s.page.out, (float)s_docFrame, 0.0f))
                                  : after <= 0.0f ? 0.0f : Clamp01(Eval(s.page.in, after, 1.0f));
        }

        /// @return How much of the page over them shows.
        float DocShown()
        {
            if (s_doc == DocNone) {
                return 0.0f;
            }
            const float after = (float)s_docFrame - LastFrame(s.page.out);
            return s_doc == DocOut ? Clamp01(Eval(s.page.out, (float)s_docFrame, 0.0f))
                                   : after <= 0.0f ? 0.0f : Clamp01(Eval(s.page.in, after, 1.0f));
        }

        /* A document's footer keys, as drawn: for touch. */
        struct FooterKey {
            unsigned long long button;
            float left, right;
        } s_keys[2];
        int s_keyCount = 0;

        void DrawHints(const Element &e)
        {
            float right = e.x;
            const bool live = !S2Popup::Busy(S2Popup::OwnerSettings) && !S2Popup::Busy(S2Popup::OwnerNetwork)
                              && !S2Dialog::IsOpen();
            /* The network list searches with Y and puts that last; Bluetooth pairing uses X. */
            const bool network = S2Network::Searches();
            if (s_doc == DocIn && S2Document::Searches() && !network) {
                s_searchRight = right;
                Hint(right, e.y, "\xEE\x83\xA2", s.searchText, Col(e.colors[0]), live);
                s_searchLeft = right + 22.0f;
            }
            if (s_doc != DocIn || S2Document::Takes()) {
                Hint(right, e.y, "\xEE\x83\xA0", s.okText, Col(e.colors[0]), live);
            }
            s_okLeft = right + 22.0f;
            Hint(right, e.y, "\xEE\x83\xA1", s.backText, Col(e.colors[0]), live);
            s_backLeft = right + 22.0f;
            s_keyCount = 0;
            for (int i = 0; s_doc == DocIn && i < 2; i++) {
                unsigned long long button = 0;
                const char *glyph = NULL, *text = S2Document::Key(i, button, glyph);
                if (!text) {
                    break;
                }
                const float from = right;
                Hint(right, e.y, glyph, text, Col(e.colors[0]), live);
                s_keys[s_keyCount++] = { button, right + 22.0f, from };
            }
            const bool password = S2Network::ViewsPassword();
            if (s_doc == DocIn && (network || password)) {
                s_searchRight = right;
                Hint(right, e.y, "\xEE\x83\xA3", password ? s.viewText : s.searchText, Col(e.colors[0]), live);
                s_searchLeft = right + 22.0f;
            }
        }

        void DrawElement(const Element &e)
        {
            const Rgb color = Col(e.colors[0]);
            switch (e.kind) {
                case KindPlate: {
                    const Box b = Snap(e.x, e.y, e.w, e.h);
                    Fill(b.x, b.y, b.w, b.h, color);
                    break;
                }
                case KindTitle:
                    if (s_doc != DocNone && DocShown() > 0.0f) {
                        SetOpacity(s_group * DocShown());
                        if (!S2Document::DrawHeader(e.x, e.y, color)) {
                            UiLine(s.titleSize, S2Document::Title(), e.x, e.y, color);
                        }
                    } else if (s_parent >= 0) {
                        SetOpacity(s_group * MenuShown() * SubShown());
                        UiLine(s.titleSize, s.pages[s_page].text, e.x, e.y, color);
                    } else {
                        SetOpacity(s_group * MenuShown());
                        /* The gear, then the name. */
                        const Sprite *gear = Find("title_gear");
                        if (gear) {
                            const Box g = Snap(e.x + 26.5f - 33.5f, e.y - 1.5f - 33.5f, 67.0f, 67.0f);
                            Put("title_gear", color, g.x, g.y);
                        }
                        UiLine(s.titleSize, s.title, e.x + 63.0f, e.y, color);
                    }
                    SetOpacity(s_group);
                    break;
                case KindLine:       HLine(e.x, e.y, e.w, color); break;
                case KindDelimiter:  Put("nav_line", color, Round(e.x / kPx), Round(e.y / kPx)); break;
                case KindNav:        DrawNav(e); break;
                case KindContent:    DrawContent(e); break;
                case KindLights:     PlayerLights(e.x, e.y, color, Col(e.colors[1]), Col(e.colors[2])); break;
                case KindController: Controller(e.x, e.y, color); break;
                case KindHints:      DrawHints(e); break;
                default:             break; /* popup and fader are above everything */
            }
        }

        /* ---- input ---- */

        void StartClosing()
        {
            Leave();
            s_phase = PhaseClosing;
            s_frame = 0;
        }

        /// @brief Read the rows again, and move the cursor off one that has gone.
        void ReadRows()
        {
            for (int i = 0; i < s.pages[s_page].rowCount; i++) {
                ReadValue(i);
            }
            if (s_focus >= 0 && !Shown(s_focus)) {
                int to = NextRow(s_focus, -1);
                to = to >= 0 ? to : NextRow(s_focus, 1);
                MoveTo(s_page, to);
            }
        }

        /// @brief Store a new value of a row, and show what the system holds then.
        bool Store(int row, int value)
        {
            const bool ok = s_host->settingSet(RowAt(row).key, value) != 0;
            /* One setting can move others, and which rows are there. */
            ReadRows();
            if (!ok) {
                Play(s_sheet.invalidClip);
            }
            return ok;
        }

        /* A slider sounds when it starts to move and when it is let go. */
        void Sliding()
        {
            if (!s_sliding) {
                s_sliding = true;
                Play(Cue().sliderStart);
            }
        }

        void SettleSlider(unsigned long long held, int touchCount)
        {
            if (s_sliding && touchCount == 0 && !(held & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight))) {
                s_sliding = false;
                Play(Cue().sliderFinish);
            }
        }

        /// @brief The cue of the cursor arriving on a row, by the stock button it is.
        const char *RowCue(int index, bool repeat)
        {
            const Row &row = RowAt(index);
            switch (row.type) {
            case RowToggle: return Cue().toggle[repeat];
            case RowSelect: return Cue().select[repeat];
            case RowSlider: return Cue().slider[repeat];
            case RowRadio: return Cue().radio[repeat];
            case RowUser: return Cue().user[repeat];
            case RowButton:
                /* One that shows a value is stock's select or input row. */
                if (row.key[0] && !IsDevice(row)) {
                    return Cue().select[repeat];
                }
                break;
            default: break;
            }
            return s.contentSounds.cursor[repeat];
        }

        void Slide(int row, int steps, bool repeat)
        {
            const Row &r = RowAt(row);
            int value = s_state[row].value + steps * r.step;
            value = value < r.min ? r.min : value > r.max ? r.max : value;
            if (!s_state[row].known || value == s_state[row].value) {
                if (!repeat) {
                    Limit(steps, 0);
                    Play(s_sheet.limitClip);
                }
                return;
            }
            if (Store(row, value)) {
                Sliding();
            }
        }

        void Rename(int row)
        {
            char name[200] = { 0 };
            if (s_host->qextSwkbdShow(s_state[row].text, RowAt(row).text, 32, name, sizeof(name)) < 0) {
                return;
            }
            if (!name[0] || s_host->settingSetText(RowAt(row).key, name) == 0) {
                Play(s_sheet.invalidClip);
            }
            ReadValue(row);
        }

        /// @return The applet a button opens, or -1.
        int AppletOf(const Row &row)
        {
            return strncmp(row.action, "applet:", kAppletPrefix) == 0 ? atoi(row.action + kAppletPrefix) : -1;
        }

        /// @brief The content's place: the layout's beside the categories, or a sub-page's own across the screen.
        void PlaceContent(float x, float w)
        {
            Element &content = s.elements[s.content - s.elements];
            content.x = x;
            content.w = w;
        }

        /// @brief Show a page in place of the one shown, with the cursor on a row.
        void Switch(int page, int focus, float scroll)
        {
            Leave();
            s_page = page;
            s_oldPage = -1;
            s_scroll = scroll;
            s_motion = {};
            s_glide.Stop();
            s_cursorFrame = 0;
            s_limitX = s_limitY = 0;
            s_subFrame = 0;
            ReadPage();
            s_focus = focus >= 0 ? focus : NextRow(-1, 1);
        }

        void EnterSub(const char *name)
        {
            for (int i = s.navCount; i < s.pageCount; i++) {
                if (strcmp(s.pages[i].name, name) == 0) {
                    s_parent = s_page;
                    s_parentFocus = s_focus;
                    s_parentScroll = s_scroll;
                    s_contentX = s.content->x;
                    s_contentW = s.content->w;
                    PlaceContent((1920.0f - s.pages[i].width) * 0.5f, s.pages[i].width);
                    Switch(i, -1, 0.0f);
                    return;
                }
            }
            Play(s_sheet.invalidClip);
        }

        void LeaveSub()
        {
            const int parent = s_parent;
            s_parent = -1;
            PlaceContent(s_contentX, s_contentW);
            Switch(parent, s_parentFocus, s_parentScroll);
        }

        void Act(int row)
        {
            const Row &r = RowAt(row);
            if (strcmp(r.action, "nickname") == 0) {
                Rename(row);
            } else if (strcmp(r.action, "addUser") == 0) {
                s_host->qextUserCreate();
            } else if (AppletOf(r) >= 0 || strcmp(r.action, "legal:notices") == 0) {
                s_applet = AppletOf(r) >= 0 ? AppletOf(r) : kNotices;
                s_fader = FaderIn;
                s_faderFrame = 0;
            } else if (strcmp(r.action, "btPair") == 0) {
                if (S2Bluetooth::MayPair(s_host) && S2Document::Open(s_host, "btpair", { s.content->y, s.content->h })) {
                    s_doc = DocIn;
                    s_docFrame = 0;
                }
            } else if (strncmp(r.action, "page:", kPagePrefix) == 0) {
                EnterSub(r.action + kPagePrefix);
            } else if (strncmp(r.action, "doc:", kDocPrefix) == 0) {
                if (S2Document::Open(s_host, r.action + kDocPrefix, { s.content->y, s.content->h })) {
                    s_doc = DocIn;
                    s_docFrame = 0;
                } else if (!S2Dialog::IsOpen()) { /* it may say why in a dialog of its own */
                    Play(s_sheet.invalidClip);
                }
            }
        }

        bool CanAct(const Row &row)
        {
            return AppletOf(row) >= 0 || strcmp(row.action, "nickname") == 0 || strcmp(row.action, "addUser") == 0
                   || strcmp(row.action, "legal:notices") == 0 || strncmp(row.action, "doc:", kDocPrefix) == 0
                   || strcmp(row.action, "btPair") == 0 || strncmp(row.action, "page:", kPagePrefix) == 0;
        }

        /// @brief Open the applet once the screen is covered. The menu sleeps until it is closed.
        void StepFader()
        {
            if (s_fader == FaderIn && !Running(s.fader.in, s_faderFrame)) {
                /* No title id: the notices are the console's own. */
                if ((s_applet == kNotices ? s_host->qextOpenLegal(0, 0) : (unsigned)s_host->qextLaunchApplet(s_applet)) != 0) {
                    Play(s_sheet.invalidClip);
                }
                s_fader = FaderOut;
                s_faderFrame = 0;
                ReadPage();
            } else if (s_fader == FaderOut && !Running(s.fader.out, s_faderFrame)) {
                s_fader = FaderIdle;
            }
        }

        void Light()
        {
            s_decided = Current();
            s_decideFrame = 0;
        }

        void Toggle(int row)
        {
            const bool on = !s_state[row].value;
            if (Store(row, on)) {
                Play(Cue().toggleDecide);
                Play(on ? Cue().toggleOn : Cue().toggleOff);
            }
        }

        /// @brief The pages' dialogs and the Bluetooth ones share the input.
        void Pressed(const char *button)
        {
            if (S2Network::Busy()) {
                S2Network::Answer(s_host, button);
            } else if (S2Bluetooth::Busy()) {
                if (S2Bluetooth::Answer(s_host, button)) {
                    s_applet = kControllers;
                    s_fader = FaderIn;
                    s_faderFrame = 0;
                }
            } else if (s_pending >= 0) {
                Toggle(s_pending);
                s_pending = -1;
            }
        }

        /// @brief Show what stock says before this toggle turns.
        /// @return True when it does not turn now.
        bool Notice(const Row &row)
        {
            int which = 0;
            if (!row.noticeKey[0] || s_host->settingGet(row.noticeKey, &which) == 0 || which < 1 || which > 2
                || !row.notice[which - 1][0] || !S2Dialog::Open(s_host, row.notice[which - 1])) {
                return false;
            }
            Play(s.contentSounds.decide);
            s_pending = which == 1 ? s_focus : -1;
            return true;
        }

        /// @brief The popup of a paired device.
        void OpenDevice()
        {
            Row &row = s.pages[s_page].rows[s_focus];
            row.options = row.options ? row.options : (Option *)calloc(S2Bluetooth::kChoices, sizeof(Option));
            if (!row.options) {
                return;
            }
            row.optionCount = S2Bluetooth::kChoices;
            snprintf(row.options[S2Bluetooth::ChoiceConnect].text, sizeof(row.options[0].text), "%s",
                     S2Bluetooth::Connected(row.value) ? "Disconnect" : "Connect");
            snprintf(row.options[S2Bluetooth::ChoiceRemove].text, sizeof(row.options[0].text), "Remove Device");
            Light();
            Play(s.contentSounds.decide);
            OpenChoices(s_focus);
        }

        void Decide()
        {
            if (s_focus < 0) {
                const int first = NextRow(-1, 1);
                if (first >= 0) {
                    Light();
                    MoveTo(s_page, first);
                    Play(s.navSounds.decide);
                } else {
                    Play(s_sheet.invalidClip);
                }
                return;
            }
            const Row &row = RowAt(s_focus);
            const State &state = s_state[s_focus];
            switch (row.type) {
            case RowToggle:
                if (state.disabled || !state.known) {
                    Play(s_sheet.invalidClip);
                    break;
                }
                Light();
                if (!Notice(row)) {
                    Toggle(s_focus);
                }
                break;
            case RowRadio:
                Light();
                {
                    const bool same = state.known && state.value == row.value;
                    if (Store(s_focus, row.value)) {
                        Play(same ? Cue().radioUnchanged : Cue().radioCheck);
                    }
                }
                break;
            case RowSelect:
                if (state.known && row.optionCount > 0) {
                    Light();
                    Play(s.contentSounds.decide);
                    OpenChoices(s_focus);
                } else {
                    Play(s_sheet.invalidClip);
                }
                break;
            case RowUser:
            case RowButton:
                if (IsDevice(row)) {
                    OpenDevice();
                } else if (CanAct(row)) {
                    Light();
                    s_acting = true;
                    Play(s.contentSounds.decide);
                } else {
                    Play(s_sheet.invalidClip);
                }
                break;
            default:
                break;
            }
        }

        void Back()
        {
            if (s_parent >= 0) {
                LeaveSub();
            } else if (s_focus >= 0) {
                MoveTo(s_page, -1);
            } else {
                StartClosing();
            }
            Play(s.cancelClip);
        }

        void Choose(int choice)
        {
            if (IsDevice(RowAt(s_popupRow))) {
                Play(s.contentSounds.decide);
                S2Bluetooth::Choose(s_host, RowAt(s_popupRow).value, (S2Bluetooth::Choice)choice);
            } else {
                Store(s_popupRow, RowAt(s_popupRow).options[choice].value);
            }
        }

        void Move(int delta, bool repeat)
        {
            const bool nav = s_focus < 0 && s_parent < 0;
            const int to = nav ? s_page + delta : RowStep(s_focus, delta);
            if (to < 0 || (nav && to >= s.navCount)) {
                if (!repeat) {
                    Limit(0, delta);
                    Play(s_sheet.limitClip);
                }
                return;
            }
            const Follow &how = repeat ? kRepeat : kPress;
            nav ? MoveTo(to, -1, how) : MoveTo(s_page, to, how);
            Play(nav ? s.navSounds.cursor[repeat] : RowCue(to, repeat));
        }

        Button ButtonAt(float x, float y)
        {
            const Element &nav = *s.nav, &content = *s.content;
            if (y < content.y || y >= content.y + content.h) {
                return kNoButton;
            }
            if (s_parent < 0 && x >= nav.x && x < nav.x + nav.w) {
                const float at = y - nav.y - s.navTop + s_navScroll;
                const int page = (int)floorf(at / s.navPitch);
                if (page >= 0 && page < s.navCount && at - (float)page * s.navPitch < s.navHeight) {
                    return { page, -1 };
                }
            } else if (x >= content.x && x < content.x + content.w) {
                Place places[kMaxRows];
                Measure(s_page, places);
                const float at = y - content.y + s_scroll;
                for (int i = 0; i < s.pages[s_page].rowCount; i++) {
                    if (Focusable(RowAt(i)) && Shown(i) && at >= places[i].y && at < places[i].y + places[i].h) {
                        const float left = content.x + kCardInset + (float)(RowAt(i).value % kUsersPerLine) * kCardPitch;
                        if (RowAt(i).type == RowUser && (x < left || x >= left + kCardW)) {
                            continue;
                        }
                        return { s_page, i };
                    }
                }
            }
            return kNoButton;
        }

        /// @brief The value under a finger on a slider.
        void SlideTo(int row, float x)
        {
            const Row &r = RowAt(row);
            const Track track = TrackOf(*s.content, 0.0f);
            const int raw = (int)lroundf(Clamp01((x - track.x) / track.w) * (float)(r.max - r.min));
            const int value = r.min + (raw + r.step / 2) / r.step * r.step;
            if (s_state[row].known && value != s_state[row].value && Store(row, value)) {
                Sliding();
            }
        }

        /// @brief Follow the finger: it lights the button below it, scrolls its list, or moves a slider.
        /// @return True while the finger does something of its own, so that no tap follows.
        bool TrackTouch(const LayoutTouch *touches, int count)
        {
            if (const LayoutTouch *down = s_drag.Begin(touches, count, s_motion)) {
                s_navMotion.frames = 0; /* a finger stops a moving list */
                s_dragNav = down->x < s.content->x;
                s_touched = ButtonAt(down->x, down->y);
                s_touching = true;
                s_touchFrame = 0;
                if (s_touched.page >= 0) {
                    Play(s_sheet.touchClip);
                }
            }
            if (!s_touching) {
                return false;
            }
            const bool slider = s_touched.row >= 0 && s_touched.page == s_page && RowAt(s_touched.row).type == RowSlider;
            if (slider) {
                for (int i = 0; touches && i < count; i++) {
                    if (touches[i].fingerId == s_drag.finger) {
                        MoveTo(s_page, s_touched.row);
                        SlideTo(s_focus, touches[i].x);
                    }
                }
            }
            Place places[kMaxRows];
            const bool lifted = s_drag.Follow(touches, count, s_dragNav ? s_navScroll : s_scroll,
                                              s_dragNav ? s_navMotion : s_motion,
                                              s_dragNav ? MaxNavScroll() : MaxScroll(Measure(s_page, places)), !slider);
            if (s_drag.dragged) {
                if (s_touched.page >= 0) {
                    Play(Cue().untouch);
                }
                s_touched = kNoButton; /* a drag lets go of the button */
            }
            if (lifted) {
                s_touching = false;
                s_touchFrame = 0;
            }
            return slider || s_drag.dragged;
        }

        void Tap(float x, float y)
        {
            const Button button = ButtonAt(x, y);
            if (button.page >= 0) {
                MoveTo(button.page, button.row, kTouch);
                if (button.row >= 0 && RowAt(button.row).type != RowSlider) {
                    Decide();
                }
                return;
            }
            if (s.hints && fabsf(y - s.hints->y) <= 44.0f && x <= s.hints->x + 40.0f) {
                if (x >= s_okLeft) {
                    Decide();
                } else if (x >= s_backLeft) {
                    Back();
                }
            }
        }

        void Advance()
        {
            s_frame++;
            s_cursorFrame++;
            s_pageFrame++;
            s_decideFrame++;
            s_touchFrame++;
            s_limitFrame++;
            s_faderFrame++;
            s_docFrame++;
            s_subFrame++;
            if (s_doc == DocOut && (float)s_docFrame >= LastFrame(s.page.out) + LastFrame(s.page.in)) {
                s_doc = DocNone;
                S2Document::Close();
            }
            for (Leaving &l : s_leaving) {
                l.frame++;
            }
            for (State &state : s_state) {
                state.frame++;
                state.showFrame++;
            }
            S2Popup::Tick();
            if (s_phase == PhaseOpen && ++s_stateAge >= kRefresh) {
                s_stateAge = 0;
                ReadRows();
            }
        }

    } // namespace

    bool Load(const char *packDir)
    {
        FreePages();
        memset(&s, 0, sizeof(s));
        s_parent = -1;
        s_phase = PhaseClosed;
        s_prepared = false;
        S2DataMng::SetPack(packDir);
        S2Calibrate::Load(packDir);
        return S2Kit::Load(s_sheet, packDir, "settings", ReadScreen) && S2Kit::ReadLayout(packDir, "common", ReadShared);
    }

    void Unload(const MenuHostApi *host)
    {
        s_phase = PhaseClosed;
        S2Document::Unload(host);
        S2Kit::Unload(s_sheet, host);
        FreePages();
    }

    bool Open(const MenuHostApi *host)
    {
        if (!Begin(s_sheet, host)) {
            return false;
        }
        s_host = host;
        if (s_parent >= 0) { /* it was closed on a sub-page */
            PlaceContent(s_contentX, s_contentW);
            s_parent = -1;
        }
        s_subFrame = 1000;
        s_page = 0;
        s_focus = -1;
        s_sliding = false;
        s_frame = 0;
        s_cursorFrame = s_pageFrame = 0;
        s_oldPage = -1;
        s_decided = s_touched = kNoButton;
        s_touching = s_acting = false;
        s_drag.Reset();
        s_fader = FaderIdle;
        S2Popup::Reset();
        S2Popup::SetSounds(s.contentSounds.cursor[0], s_sheet.limitClip);
        s_pending = -1;
        s_storageRead = false;
        s_scroll = s_navScroll = 0.0f;
        s_glide.Stop();
        s_motion = s_navMotion = {};
        s_limitX = s_limitY = 0;
        s_doc = DocNone;
        S2Document::Close();
        S2Bluetooth::Reset();
        S2Network::Close();
        for (int i = 0; i < s.pageCount; i++) {
            for (int k = 0; k < s.pages[i].rowCount; k++) {
                Row &row = s.pages[i].rows[k];
                int on = 0;
                if (row.altIf[0] && host->settingGet(row.altIf, &on) != 0 && on != 0) {
                    memcpy(row.text, row.altText, sizeof(row.altText));
                }
            }
        }
        for (Leaving &l : s_leaving) {
            l.button = kNoButton;
        }
        ReadPage();
        S2Document::SetStyle({ &s.cursor, &s.base, &s.toggle, &s.touch, &s.decide, &s.limitX, &s.limitY,
                               s.contentSounds.cursor[0], s.contentSounds.cursor[1], s.contentSounds.decide,
                               s.cancelClip, &s.meterWait,
                               &s.listIn, &s.contentIn});
        s_repeat.Reset();
        s_phase = PhaseOpen;
        return true;
    }

    void Close()
    {
        s_phase = PhaseClosed;
        s_doc = DocNone;
        S2Document::Close();
    }

    bool IsActive()
    {
        return s_phase != PhaseClosed;
    }

    bool IsOpen()
    {
        return s_phase == PhaseOpen;
    }

    void Draw(const MenuHostApi *host)
    {
        s_host = host;
        if (!s_prepared) {
            s_prepared = true;
            Begin(s_sheet, host);
        }
        if (s_phase == PhaseClosed || !Begin(s_sheet, host)) {
            return;
        }
        Advance();
        if (s_doc == DocIn && S2Document::Left()) {
            s_doc = DocOut;
            s_docFrame = 0;
        }
        if (s_phase == PhaseClosing && Closed()) {
            s_phase = PhaseClosed;
            return;
        }
        S2Bluetooth::Tick(host);
        S2Calibrate::Tick(host);
        Begin(s_sheet, host); /* a dialog it opened draws from a sheet of its own */
        if (S2Bluetooth::TakeChanged()) {
            ReadRows();
        }
        Step(s_motion, s_scroll);
        Step(s_navMotion, s_navScroll);
        for (int i = 0; i < s.elementCount; i++) {
            const Element &e = s.elements[i];
            const bool menu = e.kind == KindNav || e.kind == KindContent || e.kind == KindDelimiter;
            SetGroup(FadeOf(e) * (menu ? MenuShown() : 1.0f));
            const bool categories = e.kind == KindNav || e.kind == KindDelimiter;
            if ((!menu || MenuShown() > 0.0f) && !(categories && s_parent >= 0)) {
                DrawElement(e);
            }
            /* In the content's place, so that the header and footer cover what scrolls past them. */
            if (e.kind == KindContent && s_doc != DocNone && DocShown() > 0.0f) {
                const float opacity = FadeOf(e) * DocShown();
                SetGroup(opacity);
                S2Document::Draw(host, { Col(e.colors[0]), Col(e.colors[1]), Col(e.colors[2]), Col(e.colors[5]),
                                         Col(e.colors[3]), Col(e.colors[4]), Col(s.toggleOff) }, opacity);
            }
        }
        SetGroup(1.0f);
        S2Popup::Draw();
        if (s_doc != DocNone) {
            const int *c = s.content->colors;
            S2Document::DrawOver({ Col(c[0]), Col(c[1]), Col(c[2]), Col(c[5]), Col(c[3]), Col(c[4]), Col(s.toggleOff) });
        }
        if (s_fader != FaderIdle) {
            for (int i = 0; i < s.elementCount; i++) {
                if (s.elements[i].kind == KindFader) {
                    const Curve &curve = s_fader == FaderIn ? s.fader.in : s.fader.out;
                    Fill(0, 0, 1280, 720, Col(s.elements[i].colors[0]),
                         Clamp01(Eval(curve, (float)s_faderFrame, s_fader == FaderIn ? 1.0f : 0.0f)));
                }
            }
        }
    }

    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount)
    {
        SettleSlider(held, touchCount);
        s_host = host;
        if (s_phase != PhaseOpen || !Begin(s_sheet, host)) {
            return;
        }
        u64 moves = down;
        RepeatSpec repeat;
        repeat.holdFrames = s.repeatDelay - 1;
        repeat.period = s.repeatPeriod;
        s_repeat.Poll(moves, held, HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight,
                      repeat);
        if (s_doc != DocNone) {
            if (s_doc != DocIn) {
                host->takeTap(NULL, NULL);
                return;
            }
            /* Deleting has its dialogs to itself. */
            if (S2DataMng::Working()) {
                S2DataMng::Work(host, down, touches, touchCount);
                return;
            }
            if (S2Dialog::IsActive()) {
                const char *button = S2Dialog::Input(host, down, touches, touchCount);
                if (button && !S2Document::Answer(host, button)) {
                    Pressed(button);
                }
                return;
            }
            float tx = 0.0f, ty = 0.0f;
            const bool tapped = host->takeTap(&tx, &ty) != 0;
            StepFader();
            if (s_fader != FaderIdle) {
                return;
            }
            if (tapped && (S2Document::Searches() || S2Network::ViewsPassword()) && s.hints && fabsf(ty - s.hints->y) <= 44.0f && tx >= s_searchLeft
                && tx < s_searchRight) {
                down |= S2Network::Searches() || S2Network::ViewsPassword() ? HidNpadButton_Y : HidNpadButton_X;
            }
            const bool back = tapped && s.hints && fabsf(ty - s.hints->y) <= 44.0f && tx >= s_backLeft && tx < s_okLeft;
            for (int i = 0; tapped && s.hints && i < s_keyCount; i++) {
                if (fabsf(ty - s.hints->y) <= 44.0f && tx >= s_keys[i].left && tx < s_keys[i].right) {
                    down |= s_keys[i].button;
                }
            }
            /* OK, where the page has one: the rightmost, but for a search hint. */
            if (tapped && S2Document::Takes() && s.hints && fabsf(ty - s.hints->y) <= 44.0f && tx >= s_okLeft
                && tx <= s.hints->x + 40.0f && !(S2Document::Searches() && tx >= s_searchLeft && tx < s_searchRight)) {
                down |= HidNpadButton_A;
            }
            if ((down & HidNpadButton_B) || back) {
                Play(s.cancelClip);
                if (!S2Document::Back()) {
                    s_doc = DocOut;
                    s_docFrame = 0;
                }
            } else {
                S2Document::Input(host, { down, moves, held, touches, touchCount, tapped, tx, ty });
            }
            return;
        }
        if (S2Popup::Busy(S2Popup::OwnerSettings)) {
            float px = 0.0f, py = 0.0f;
            const bool tap = host->takeTap(&px, &py) != 0;
            const int choice = S2Popup::Input(down, moves, tap, px, py);
            if (choice >= 0) {
                Choose(choice);
            }
            return;
        }
        if (S2Dialog::IsActive()) {
            const char *button = S2Dialog::Input(host, down, touches, touchCount);
            if (button) {
                Pressed(button);
            }
            return;
        }
        float x = 0.0f, y = 0.0f;
        const bool tapped = host->takeTap(&x, &y) != 0;
        StepFader();
        if (s_fader != FaderIdle) {
            return;
        }
        if (s_acting) {
            if (!Running(s.decide, s_decideFrame + 1)) {
                s_acting = false;
                if (s_focus >= 0) {
                    Act(s_focus);
                }
            }
            return;
        }
        const bool dragged = TrackTouch(touches, touchCount);
        if (touchCount > 0 || tapped) {
            s_glide.Stop();
        }
        if (tapped) {
            if (!dragged) {
                Tap(x, y);
            }
            return;
        }
        if (down & HidNpadButton_A) {
            Decide();
            return;
        }
        if (down & HidNpadButton_B) {
            Back();
            return;
        }
        const bool slider = s_focus >= 0 && RowAt(s_focus).type == RowSlider;
        /* A held direction glides over the page; see S2List. */
        Place places[kMaxRows];
        const float max = MaxScroll(Measure(s_page, places));
        int moved = -1, limit = 0;
        const bool glides = s_glide.Run(
            s_focus, down, held, moves, s_scroll, s_motion, s.content->h, max,
            [](int from, int dir) { return RowStep(from, dir); },
            [&places](int i) { return S2List::Span{ places[i].y, places[i].h }; }, moved, limit);
        if (moved >= 0) {
            Leave();
            s_cursorFrame = 0;
            s_limitX = s_limitY = 0;
            s_focus = moved;
            Play(RowCue(s_focus, true));
        } else if (limit != 0) {
            Limit(0, limit);
            Play(s_sheet.limitClip);
        }
        if (glides) {
        } else if (moves & HidNpadButton_AnyUp) {
            Move(-1, !(down & HidNpadButton_AnyUp));
        } else if (moves & HidNpadButton_AnyDown) {
            Move(1, !(down & HidNpadButton_AnyDown));
        } else if (slider && (moves & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight))) {
            Slide(s_focus, moves & HidNpadButton_AnyLeft ? -1 : 1,
                  !(down & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight)));
        } else if (s_focus >= 0 && RowAt(s_focus).type == RowUser && (moves & HidNpadButton_AnyRight)) {
            const int user = RowAt(s_focus).value;
            if (user % kUsersPerLine < kUsersPerLine - 1 && user + 1 < s_host->avatarCount()) {
                MoveTo(s_page, s_focus + 1);
                Play(RowCue(s_focus, !(down & HidNpadButton_AnyRight)));
            } else if (down & HidNpadButton_AnyRight) {
                Limit(1, 0);
                Play(s_sheet.limitClip);
            }
        } else if (s_focus >= 0 && RowAt(s_focus).type == RowUser && RowAt(s_focus).value % kUsersPerLine != 0
                   && (moves & HidNpadButton_AnyLeft)) {
            MoveTo(s_page, s_focus - 1);
            Play(RowCue(s_focus, !(down & HidNpadButton_AnyLeft)));
        } else if (down & HidNpadButton_AnyRight) {
            const int first = s_focus < 0 ? NextRow(-1, 1) : -1;
            if (first >= 0) {
                MoveTo(s_page, first);
                Play(RowCue(s_focus, false));
            } else {
                Limit(1, 0);
                Play(s_sheet.limitClip);
            }
        } else if (down & HidNpadButton_AnyLeft) {
            if (s_focus >= 0 && s_parent < 0) {
                MoveTo(s_page, -1);
                Play(s.navSounds.cursor[0]);
            } else {
                Limit(-1, 0);
                Play(s_sheet.limitClip);
            }
        }
    }

} /* namespace S2Settings */
