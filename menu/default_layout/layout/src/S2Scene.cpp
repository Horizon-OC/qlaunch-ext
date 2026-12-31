/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Scene.hpp"
#include "S2Kit.hpp"
#include "S2Close.hpp"
#include "S2Dialog.hpp"
#include "S2Download.hpp"
#include "S2Rights.hpp"
#include "S2Options.hpp"
#include "S2Settings.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include "Input.hpp"
#include "Json.hpp"
#include "Icons.hpp"
#include "Qext.hpp"
#include "S2Motion.hpp"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2Scene {

    using namespace S2Kit;

    namespace {

        /* What stands before a title in the balloon. */
        constexpr int kMarks = 4;
        enum Card { CardNone, CardIn, CardOut, CardMark /* the first of kMarks symbols */ };

        constexpr int kMaxElements = 48;
        constexpr int kMaxAvatars = 8;

        enum Row { RowAvatars, RowTiles, RowApplets };

        /// One entry of the layout's "elements", in draw order.
        enum Kind {
            KindUnknown, KindBackground, KindUserRow, KindClock, KindNetwork, KindBattery, KindGameRow,
            KindPanel, KindButton, KindPlayerLights, KindController, KindHints
        };
        struct Element {
            Kind kind;
            char name[24];      /* pane name in the stock layout */
            float x, y, w, h;   /* centre; top left for panels and the game row */
            float pitch;        /* rows: distance between items */
            float labelY;       /* balloon centre relative to y */
            int color;
            int color2, color3; /* second and third state colours, see kKinds */
            bool disc;          /* button: disc in color2 behind the icon */
            bool spin;          /* button: its gear turns before the screen opens */
            char icon[16];
            char label[40];
            char action[20];
            char cursor[kClipName], cursorRepeat[kClipName], touch[kClipName], decide[kClipName];
        };

        /// Element types of the layout file and the keys of their colours.
        struct KindInfo { const char *type; Kind kind; const char *color2, *color3; };
        constexpr KindInfo kKinds[] = {
            { "background", KindBackground, NULL, NULL },
            { "userRow", KindUserRow, NULL, NULL },
            { "clock", KindClock, NULL, NULL },
            { "network", KindNetwork, "offColor", NULL },
            { "battery", KindBattery, "lowColor", "chargeColor" },
            { "gameRow", KindGameRow, NULL, NULL },
            { "panel", KindPanel, NULL, NULL },
            { "button", KindButton, "discColor", NULL },
            { "playerLights", KindPlayerLights, "glowColor", "offColor" },
            { "controller", KindController, NULL, NULL },
            { "hints", KindHints, NULL, NULL },
        };

        /// How something comes or goes.
        struct Motion { Curve opacity, scale; };

        constexpr int kMaxPlayers = 4;

        enum Fade { FadeLaunch, FadeBack, FadeResume, FadeHome, FadeCount, FadeNone };
        constexpr const char *kFades[FadeCount] = { "launch", "back", "resume", "home" };

        struct Scene {
            Element elements[kMaxElements];
            int elementCount;
            int buttons[kMaxElements]; /* element index of each button, in order */
            int buttonCount;
            const Element *users, *hints; /* null when the layout has none */

            /* The game row. */
            float tileX, tileY, tileSize, tilePitch, tileLabelY;
            int tileSlots;
            float lockLeft, lockRight;            /* N_ScrollLockArea */
            float rowRight;                       /* last slot's right edge at the end of the row */
            float wrapFrames, wrapSpan;           /* end to end: wrapFrames + distance / wrapSpan */
            float pressFrames, repeatFrames;      /* cursor scroll lengths */
            unsigned repeatDelay, repeatPeriod;   /* held direction, in frames */
            float dragStart;                      /* touch travel that begins a drag */
            char tileCursor[2][2][kClipName];     /* [empty slot][held] */
            char tileTouch[kClipName];
            char enterClip[kClipName], homeClip[kClipName];
            bool entered;
            char cardInsert[kClipName], cardEject[kClipName];
            char virtualInsert[kClipName], virtualEject[kClipName];
            char tileOptions[kClipName];          /* opens the options */
            char tileDelete[kClipName];
            char tileLaunch[kClipName], tileResume[kClipName];
            Motion remove; /* a deleted title goes */

            /* A pressed tile, and what covers the screen until the software shows and after it. */
            Curve press, overlay; /* scale; opacity of the colour over the picture */
            Motion glow;           /* a title starts */
            Curve gearFlash;       /* over the pressed settings button; the gear itself is baked a frame each */
            float glowSize;
            Motion fades[FadeCount];

            /* N_Suspend: who plays the running software, on its tile. */
            struct Playing {
                char text[24]; /* empty = the layout has none */
                float bottom, stripBottom;    /* from the tile's bottom edge; above a download strip */
                float height, iconSize, alpha;
                float widths[3], gaps[3];     /* plate; space before it: nobody, 1 user, more */
                float pitch[kMaxPlayers + 1]; /* distance between icons, by users */
                int color, textColor;
                Motion in, out;
                Curve bobX, bobY, bobUp;       /* scale; position */
                float bobDelay, bobFrames[kMaxPlayers + 1];
            } playing;

            char marks[kMarks][8]; /* symbols of CmnCursor, in the order of qext_title_mark */
            int markSize, markColor;

            /* LHomeProgressBarDl: strip and bar on a tile whose software is being downloaded or installed. */
            float stripH, stripAlpha, stripePeriod;
            int stripeFrames; /* one period; 0 = the layout has no strip */
            int stripColor, stripeColor, barColor, fillColor;
            float barY, barW, barH; /* barY: centre, from the top of the strip */
            InOut download;

            /* The cursor balloon. */
            int titleColor;
            float titleWidth, titleGap, titleSpeed, titleDelay;
            float headerWidth, headerGap;
            float balloonMin, balloonMax;

            char optionsText[32], okText[32], closeText[32];
        };

        Scene s;
        Sheet s_sheet = {};
        bool s_covered = false; /* another screen is open on top */
        bool s_noCursor = false; /* that, or a dialog */

        /* Navigation state. */
        int s_row = RowTiles;
        int s_applet = 0;
        int s_avatar = 0;
        float s_scroll = 0.0f;
        int s_followSel = -1;
        int s_blank = -1;    /* focused empty slot, or -1 */
        int s_blankSel = -1; /* host selection when it was focused */
        InputRepeat s_repeat = {};
        bool s_dragging = false;
        bool s_bumped = false;  /* this finger has run into an end of the row */
        float s_bumpIn = 0.0f;  /* frames until a thrown row gets to its end */
        int s_pressFinger = -1; /* the one on a button, or -1 */
        float s_pressX = 0.0f, s_pressY = 0.0f;
        float s_okLeft = 1e6f, s_optionsLeft = 1e6f, s_closeLeft = 1e6f; /* touch areas of the hints */
        bool s_tracking = false;
        int s_finger = -1;
        float s_dragStartX = 0.0f, s_dragLastX = 0.0f;
        constexpr int kTouchSamples = 5;
        float s_samples[kTouchSamples] = {}; /* newest first */
        float s_unsampled = 0.0f;           /* frames since the last one: they are 60 Hz apart */

        /* Scroll animation of the game row; curves as in the stock list scroller. */
        enum Ease { EaseLinear, EaseCubic, EaseQuad };
        struct ScrollAnim { bool active; Ease ease; float from, to, frame, frames; };
        ScrollAnim s_anim = {};

        /* Scrolling title of the cursor balloon. */
        struct Marquee { char text[kAppNameMax + 4]; int row, item; Frames frame; float wait, offset; };
        Marquee s_title = {};

        /* Downloads of the titles on screen; one title is looked up at a time. */
        constexpr int kMaxDownloads = 16;
        constexpr unsigned kDownloadPeriod = 8; /* frames between two look-ups */
        struct Download { u64 tid; float percent; bool running; Frames frame; };
        Download s_downloads[kMaxDownloads] = {};
        int s_downloadNext = 0; /* row to look up next */
        u64 s_suspended = 0;
        Frames s_frame = 0;

        /* The tile of a deleted title. */
        u64 s_removed = 0;
        bool s_removing = false;     /* nothing covers it any more */
        Frames s_removeFrame = 0;

        /* The tile that was pressed. */
        u64 s_decided = 0;
        Frames s_decideFrame = 0;
        /* The settings button, turning; its screen opens on the last frame and fades in over it. */
        const Element *s_spin = NULL;
        Frames s_spinFrame = 0;
        constexpr unsigned kSpinOverlap = 8;

        /* On the way to software. */
        enum Leave { LeaveNone, LeaveWait /* for the pressed tile */, LeaveFade, LeaveGone };
        Leave s_leave = LeaveNone;
        u64 s_leaveTitle = 0;
        bool s_resume = false;
        Fade s_fade = FadeNone;
        Frames s_fadeFrame = 0;

        /* The balloon of the running software. */
        struct Balloon { u64 tid; bool on; Frames frame, loop; int count; int slots[kMaxPlayers]; };
        Balloon s_playing = {};

        /* What a dialog of this screen is for. */
        enum Ask { AskNothing, AskSleep, AskSleepNow, AskClose, AskNotice };
        Ask s_ask = AskNothing;
        u64 s_askTitle = 0; /* starts once the other software is closed, or 0 */

        /* Last known card state per title (WatchCards); -1 until the first look. */
        constexpr int kMaxCards = 64;
        struct CardSeen { u64 tid; int card; };
        CardSeen s_cards[kMaxCards];
        int s_cardCount = -1;
        float s_cardTime = 0.0f;

        /* Per-frame draw context. */
        const MenuHostApi *s_host = NULL;

        /* ---- loading ---------------------------------------------------- */

        /// @brief Numbers of a list; missing ones repeat the last.
        void ReadList(const JxDoc &d, int obj, const char *key, float *out, int count)
        {
            const int list = Jx::ObjGet(d, obj, key), n = Jx::ArrSize(d, list);
            for (int i = 0; i < count; i++) {
                out[i] = i < n ? NumAt(d, Jx::ArrAt(d, list, i), 0.0f) : (i > 0 ? out[i - 1] : 0.0f);
            }
        }

        void ReadMotion(const JxDoc &d, int obj, const char *name, Motion &out)
        {
            const int motion = Jx::ObjGet(d, obj, name);
            ReadCurve(d, motion, "opacity", out.opacity);
            ReadCurve(d, motion, "scale", out.scale);
        }

        float LastFrameOf(const Motion &m)
        {
            return fmaxf(LastFrame(m.opacity), LastFrame(m.scale));
        }

        void LoadPlaying(const JxDoc &d, int item)
        {
            Scene::Playing &p = s.playing;
            StrAt(d, Jx::ObjGet(d, item, "text"), p.text, sizeof(p.text));
            p.bottom = NumOr(d, item, "bottom", 24.0f);
            p.stripBottom = NumOr(d, item, "stripBottom", 64.0f);
            p.height = NumOr(d, item, "h", 56.0f);
            p.iconSize = NumOr(d, item, "iconSize", 72.0f);
            p.alpha = NumOr(d, item, "alpha", 1.0f);
            ReadList(d, item, "widths", p.widths, 3);
            ReadList(d, item, "gaps", p.gaps, 3);
            ReadList(d, item, "iconPitch", p.pitch, kMaxPlayers + 1);
            p.color = ColorAt(d, item, "color");
            p.textColor = ColorAt(d, item, "textColor");
        }

        void LoadGameRow(const JxDoc &d, int item)
        {
            s.tileX = NumOr(d, item, "x", 159.0f);
            s.tileY = NumOr(d, item, "y", 300.0f);
            s.tileSize = NumOr(d, item, "size", 384.0f);
            s.tilePitch = NumOr(d, item, "pitch", 406.0f);
            s.tileLabelY = NumOr(d, item, "labelY", -48.0f);
            s.tileSlots = (int)NumOr(d, item, "slots", 12.0f);

            int o = Jx::ObjGet(d, item, "scroll");
            s.lockLeft = NumOr(d, o, "lockLeft", 158.5f);
            s.lockRight = NumOr(d, o, "lockRight", 1761.5f);
            s.rowRight = NumOr(d, o, "rowRight", 1772.0f);
            s.wrapFrames = NumOr(d, o, "wrapFrames", 7.0f);
            s.wrapSpan = NumOr(d, o, "wrapSpan", 1920.0f);
            s.pressFrames = NumOr(d, o, "pressFrames", 7.0f);
            s.repeatFrames = NumOr(d, o, "repeatFrames", 4.0f);
            s.repeatDelay = (unsigned)NumOr(d, o, "repeatDelay", 12.0f);
            s.repeatPeriod = (unsigned)NumOr(d, o, "repeatPeriod", 4.0f);
            s.repeatDelay = s.repeatDelay < 1 ? 1 : s.repeatDelay;
            s.repeatPeriod = s.repeatPeriod < 1 ? 1 : s.repeatPeriod;
            s.dragStart = NumOr(d, o, "dragStart", 20.0f);

            o = Jx::ObjGet(d, item, "download");
            s.stripH = NumOr(d, o, "h", 42.0f);
            s.stripAlpha = NumOr(d, o, "alpha", 1.0f);
            s.stripePeriod = NumOr(d, o, "stripePeriod", 12.87f);
            s.stripeFrames = (int)NumOr(d, o, "stripeFrames", 0.0f);
            s.stripColor = ColorAt(d, o, "color");
            s.stripeColor = ColorAt(d, o, "stripeColor");
            o = Jx::ObjGet(d, o, "bar");
            s.barY = NumOr(d, o, "y", 22.0f);
            s.barW = NumOr(d, o, "w", 328.0f);
            s.barH = NumOr(d, o, "h", 6.0f);
            s.barColor = ColorAt(d, o, "color");
            s.fillColor = ColorAt(d, o, "fillColor");

            o = Jx::ObjGet(d, item, "sounds");
            StrAt(d, Jx::ObjGet(d, o, "cursor"), s.tileCursor[0][0], kClipName);
            StrAt(d, Jx::ObjGet(d, o, "cursorRepeat"), s.tileCursor[0][1], kClipName);
            StrAt(d, Jx::ObjGet(d, o, "emptyCursor"), s.tileCursor[1][0], kClipName);
            StrAt(d, Jx::ObjGet(d, o, "emptyCursorRepeat"), s.tileCursor[1][1], kClipName);
            StrAt(d, Jx::ObjGet(d, o, "touch"), s.tileTouch, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "cardInsert"), s.cardInsert, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "cardEject"), s.cardEject, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "virtualInsert"), s.virtualInsert, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "virtualEject"), s.virtualEject, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "options"), s.tileOptions, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "delete"), s.tileDelete, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "launch"), s.tileLaunch, kClipName);
            StrAt(d, Jx::ObjGet(d, o, "resume"), s.tileResume, kClipName);
            s.glowSize = NumOr(d, item, "glowSize", 423.4f);
            LoadPlaying(d, Jx::ObjGet(d, item, "playing"));

            o = Jx::ObjGet(d, item, "marks");
            StrAt(d, Jx::ObjGet(d, o, "cardLoaded"), s.marks[0], sizeof(s.marks[0]));
            StrAt(d, Jx::ObjGet(d, o, "cardNotLoaded"), s.marks[1], sizeof(s.marks[1]));
            StrAt(d, Jx::ObjGet(d, o, "attention"), s.marks[2], sizeof(s.marks[2]));
            StrAt(d, Jx::ObjGet(d, o, "cloud"), s.marks[3], sizeof(s.marks[3]));
            s.markSize = (int)NumOr(d, o, "size", 33.0f);
            s.markColor = ColorAt(d, o, "color");
        }

        void LoadElement(const JxDoc &d, int item)
        {
            char type[20] = { 0 };
            StrAt(d, Jx::ObjGet(d, item, "type"), type, sizeof(type));
            const KindInfo *info = NULL;
            for (const KindInfo &k : kKinds) {
                info = strcmp(k.type, type) == 0 ? &k : info;
            }
            if (!info) {
                return; /* a type this version does not know */
            }

            const int index = s.elementCount++;
            Element &e = s.elements[index];
            e.kind = info->kind;
            StrAt(d, Jx::ObjGet(d, item, "name"), e.name, sizeof(e.name));
            e.x = NumOr(d, item, "x", 0.0f);
            e.y = NumOr(d, item, "y", 0.0f);
            e.w = NumOr(d, item, "w", 0.0f);
            e.h = NumOr(d, item, "h", 0.0f);
            e.pitch = NumOr(d, item, "pitch", 0.0f);
            e.labelY = NumOr(d, item, "labelY", 0.0f);
            e.color = ColorAt(d, item, e.kind == KindPlayerLights ? "onColor" : "color");
            e.color2 = info->color2 ? ColorAt(d, item, info->color2) : 0;
            e.color3 = info->color3 ? ColorAt(d, item, info->color3) : 0;
            e.disc = e.kind == KindButton && Jx::ObjGet(d, item, "discColor") >= 0;
            e.spin = Jx::ObjGet(d, item, "spin") >= 0;
            StrAt(d, Jx::ObjGet(d, item, "icon"), e.icon, sizeof(e.icon));
            StrAt(d, Jx::ObjGet(d, item, "label"), e.label, sizeof(e.label));
            StrAt(d, Jx::ObjGet(d, item, "action"), e.action, sizeof(e.action));
            const int sounds = Jx::ObjGet(d, item, "sounds");
            StrAt(d, Jx::ObjGet(d, sounds, "cursor"), e.cursor, sizeof(e.cursor));
            StrAt(d, Jx::ObjGet(d, sounds, "decide"), e.decide, sizeof(e.decide));
            StrAt(d, Jx::ObjGet(d, sounds, "cursorRepeat"), e.cursorRepeat, sizeof(e.cursorRepeat));
            StrAt(d, Jx::ObjGet(d, sounds, "touch"), e.touch, sizeof(e.touch));

            if (e.kind == KindButton) {
                s.buttons[s.buttonCount++] = index;
            } else if (e.kind == KindUserRow) {
                s.users = &e;
            } else if (e.kind == KindGameRow) {
                LoadGameRow(d, item);
            } else if (e.kind == KindHints) {
                s.hints = &e;
                const int text = Jx::ObjGet(d, item, "text");
                StrAt(d, Jx::ObjGet(d, text, "options"), s.optionsText, sizeof(s.optionsText));
                StrAt(d, Jx::ObjGet(d, text, "ok"), s.okText, sizeof(s.okText));
                StrAt(d, Jx::ObjGet(d, text, "close"), s.closeText, sizeof(s.closeText));
            }
        }

        bool ReadScreen(const JxDoc &d)
        {
            const int cues = Jx::ObjGet(d, 0, "sounds");
            StrOf(d, cues, "enter", s.enterClip, kClipName);
            StrOf(d, cues, "home", s.homeClip, kClipName);

            const int o = Jx::ObjGet(d, 0, "balloon");
            s.titleColor = ColorAt(d, o, "color");
            s.titleWidth = NumOr(d, o, "textWidth", 640.0f);
            s.titleGap = NumOr(d, o, "scrollGap", 83.2f);
            s.titleSpeed = NumOr(d, o, "scrollSpeed", 2.4725f);
            s.titleDelay = NumOr(d, o, "scrollDelay", 60.0f);
            s.headerWidth = NumOr(d, o, "iconWidth", 46.0f);
            s.headerGap = NumOr(d, o, "iconGap", 5.0f);
            s.balloonMin = NumOr(d, o, "minX", 75.0f);
            s.balloonMax = NumOr(d, o, "maxX", 1845.0f);

            const int animations = Jx::ObjGet(d, 0, "animations");
            ReadInOut(d, animations, "download", s.download);
            ReadMotion(d, animations, "delete", s.remove);

            const int press = Jx::ObjGet(d, animations, "press");
            ReadCurve(d, press, "scale", s.press);
            ReadCurve(d, press, "overlay", s.overlay);
            ReadMotion(d, animations, "glow", s.glow);
            ReadCurve(d, Jx::ObjGet(d, animations, "gear"), "flash", s.gearFlash);
            for (int i = 0; i < FadeCount; i++) {
                ReadMotion(d, Jx::ObjGet(d, animations, "software"), kFades[i], s.fades[i]);
            }
            Scene::Playing &playing = s.playing; /* its row is read later and leaves these alone */
            const int balloon = Jx::ObjGet(d, animations, "playing"), bob = Jx::ObjGet(d, balloon, "bob");
            ReadMotion(d, balloon, "in", playing.in);
            ReadMotion(d, balloon, "out", playing.out);
            ReadCurve(d, bob, "scaleX", playing.bobX);
            ReadCurve(d, bob, "scaleY", playing.bobY);
            ReadCurve(d, bob, "up", playing.bobUp);
            playing.bobDelay = NumOr(d, bob, "delay", 10.0f);
            ReadList(d, bob, "frames", playing.bobFrames, kMaxPlayers + 1);

            const int list = Jx::ObjGet(d, 0, "elements");
            for (int i = 0, n = Jx::ArrSize(d, list); i < n && s.elementCount < kMaxElements; i++) {
                LoadElement(d, Jx::ArrAt(d, list, i));
            }
            return s.tileSize > 0.0f; /* the game row is required */
        }

        /* ---- shared geometry --------------------------------------------- */

        /// @brief Slots in the game row: stock always has 12, empty ones included.
        int Slots()
        {
            int n = s_host->rowCount();
            return n > s.tileSlots ? n : s.tileSlots;
        }

        /// @brief Focused slot of the game row; it can be an empty one.
        int Slot()
        {
            int n = s_host->rowCount(), sel = s_host->appSelection();
            if (s_blank >= n && s_blank < Slots() && sel == s_blankSel) {
                return s_blank;
            }
            s_blank = -1;
            return sel < 0 || n <= 0 ? 0 : (sel >= n ? n - 1 : sel);
        }

        /// @brief Focused title, or -1 on an empty slot.
        int Selected()
        {
            int slot = Slot();
            return slot < s_host->rowCount() ? slot : -1;
        }

        void FocusSlot(int slot)
        {
            if (slot < s_host->rowCount()) {
                s_blank = -1;
                s_host->appSetSelection(slot);
            } else {
                /* The host only knows titles, so an empty slot is remembered here. */
                s_blank = slot;
                s_blankSel = s_host->appSelection();
            }
        }

        /// @brief One step of the balloon title: wait, scroll one text length plus the gap, repeat.
        /// @return Scroll offset in design units.
        float StepTitle(const char *text, float width)
        {
            Marquee &m = s_title;
            int item = s_row == RowTiles ? Slot() : s_row == RowApplets ? s_applet : s_avatar;
            if (m.row != s_row || m.item != item || fabsf(s_frame - FrameClock::Step() - m.frame) > 0.01f /* not drawn last loop */ || strcmp(m.text, text) != 0) {
                snprintf(m.text, sizeof(m.text), "%s", text);
                m.row = s_row;
                m.item = item;
                m.wait = s.titleDelay;
                m.offset = 0.0f;
            } else if (width > s.titleWidth) {
                if (m.wait > 0.0f) {
                    m.wait -= FrameClock::Step();
                } else {
                    m.offset += s.titleSpeed * FrameClock::Step();
                    if (m.offset > width + s.titleGap) {
                        m.offset = 0.0f;
                        m.wait = s.titleDelay;
                    }
                }
            }
            m.frame = s_frame;
            return m.offset;
        }

        /// @brief Cursor balloon (CmnCursor): header icon and title centred on the target.
        /// @param centerY Balloon centre.
        /// @param card What stands before the title.
        void Label(const char *name, float centerX, float centerY, int card = CardNone)
        {
            const float textWidth = UiWidth(FontUi, name);
            const float offset = StepTitle(name, textWidth);
            const float lead = card != CardNone ? s.headerWidth + s.headerGap : 0.0f;
            float w = (textWidth > s.titleWidth ? s.titleWidth : textWidth) + lead;
            float x = centerX - w * 0.5f;
            if (x + w > s.balloonMax) {
                x = s.balloonMax - w;
            }
            if (x < s.balloonMin) {
                x = s.balloonMin;
            }
            if (card >= CardMark) {
                const char *mark = s.marks[card - CardMark];
                UiText(s.markSize, mark, x + (s.headerWidth - UiWidth(s.markSize, mark)) * 0.5f,
                       centerY + TextDrop(s.markSize), Col(s.markColor));
            } else if (card != CardNone) {
                /* HomeBalloonCard01In/Out: fixed colours in both themes. */
                static const Rgb inks[5] = {
                    { 0.157f, 0.157f, 0.157f }, { 0.0f, 0.0f, 0.0f }, { 0.902f, 0.0f, 0.071f },
                    { 0.878f, 0.878f, 0.878f }, { 1.0f, 1.0f, 1.0f }
                };
                const int left = Round((x + s.headerWidth * 0.5f - 14.0f) / kPx), top = Round(centerY / kPx);
                const bool in = card == CardIn;
                const float art = in ? 1.0f : AlphaLevel("AlphaLevelOut05");
                for (int k = 0; k < 5; k++) {
                    char layer[20];
                    snprintf(layer, sizeof(layer), "card_%s%d", in ? "in" : "out", k);
                    Put(layer, inks[k], left, top, art);
                }
                const float line = AlphaLevel("AlphaLevelOut04");
                if (line > 0.0f) {
                    Put(in ? "card_in_line" : "card_out_line", Col("FgSub"), left, top, line);
                }
                if (!in) {
                    Put("card_dash", Col("FgAccent"), left, top); /* the empty slot */
                }
            }
            if (textWidth > s.titleWidth) {
                ScrollText(FontUi, name, x + lead, centerY + TextDrop(FontUi), s.titleWidth, offset, s.titleGap, Col(s.titleColor));
            } else {
                UiText(FontUi, name, x + lead, centerY + TextDrop(FontUi), Col(s.titleColor));
            }
        }

        const Element &Button(int index)
        {
            return s.elements[s.buttons[index]];
        }

        int TileFb(int index)
        {
            return Round((s.tileX + (float)index * s.tilePitch - s_scroll) / kPx);
        }

        float MaxScroll()
        {
            float right = s.tileX + (float)(Slots() - 1) * s.tilePitch + s.tileSize;
            float over = right - s.rowRight;
            return over > 0.0f ? over : 0.0f;
        }

        int AvatarCount()
        {
            int n = s.users ? s_host->avatarCount() : 0;
            return n > kMaxAvatars ? kMaxAvatars : (n < 0 ? 0 : n);
        }

        bool CanClose(int sel)
        {
            return s_suspended != 0 && sel >= 0 && s_host->rowAt(sel)->tid == s_suspended;
        }

        /* ---- scene parts ------------------------------------------------- */

        bool TileVisible(int index)
        {
            const int x = TileFb(index);
            return x < 1280 && x + Round(s.tileSize / kPx) > 0;
        }

        /// @brief Look up one title on screen every few frames.
        void WatchDownloads()
        {
            for (Download &entry : s_downloads) {
                entry.frame++;
            }
            const int rows = s_host->rowCount();
            if (!s.stripeFrames || !s_frame.Every((float)kDownloadPeriod) || rows <= 0) {
                return;
            }
            for (int i = 0; i < rows; i++) {
                const int row = (s_downloadNext + i) % rows;
                if (!TileVisible(row)) {
                    continue;
                }
                s_downloadNext = row + 1;
                const u64 tid = s_host->rowAt(row)->tid;
                const float percent = s_host->qextUpdateProgress(tid);
                Download *entry = NULL;
                for (Download &other : s_downloads) {
                    entry = other.tid == tid ? &other : entry;
                }
                if (!entry && percent >= 0.0f) {
                    for (Download &other : s_downloads) {
                        const bool free = !other.running && !Running(s.download.out, other.frame);
                        entry = !entry && (!other.tid || free) ? &other : entry;
                    }
                    if (entry) {
                        *entry = { tid, percent, false, 0 };
                    }
                }
                if (entry) {
                    if (entry->running != (percent >= 0.0f)) {
                        entry->running = percent >= 0.0f;
                        entry->frame = 0;
                    }
                    entry->percent = percent >= 0.0f ? percent : entry->percent;
                }
                return;
            }
        }

        /// @brief Let the tile of a deleted title fade, then let the list go.
        void StepRemove()
        {
            if (!s_removed) {
                return;
            }
            if (!s_removing) {
                if (!S2Options::IsActive()) {
                    s_removing = true;
                    s_removeFrame = 0;
                    Play(s.tileDelete);
                }
                return;
            }
            s_removeFrame++;
            const unsigned last = (unsigned)LastFrameOf(s.remove);
            if (s_removeFrame.Passed((float)(last + 1))) {
                s_host->holdTitles(0);
            } else if (s_removeFrame > last + 3) {
                s_removed = 0; /* the list has caught up */
                s_removing = false;
            }
        }

        void DrawDownload(u64 tid, int x, int y, int size)
        {
            const Download *entry = NULL;
            for (const Download &other : s_downloads) {
                entry = tid && other.tid == tid ? &other : entry;
            }
            if (!entry) {
                return;
            }
            const float opacity = Clamp01(entry->running ? Eval(s.download.in, (float)entry->frame, 1.0f)
                                                         : Eval(s.download.out, (float)entry->frame, 0.0f));
            if (opacity <= 0.0f) {
                return;
            }
            SetOpacity(opacity);
            const int top = y + size - Round(s.stripH / kPx);
            Put("dl_strip", Col(s.stripColor), x, top, s.stripAlpha);
            char name[20];
            snprintf(name, sizeof(name), "dl_%02d", (int)fmodf(s_frame, (float)s.stripeFrames));
            Put(name, Col(s.stripeColor), x, top);

            const int w = Round(s.barW / kPx), h = Round(s.barH / kPx);
            const int left = x + (size - w) / 2, bar = top + Round(s.barY / kPx) - h / 2;
            Nine("dl_bar", left, bar, w, h, Col(s.barColor));
            const int fill = Round((float)w * entry->percent / 100.0f);
            if (fill > 0) {
                Nine("dl_bar", left, bar, fill < h ? h : fill, h, Col(s.fillColor));
            }
            SetOpacity(1.0f);
        }

        /// @brief Shadow and picture of a tile.
        /// @return False when it has no picture.
        bool DrawTileBody(const AppRow *row, int x, int y, int size, bool shadow)
        {
            if (shadow) {
                Shadow("tile_sh", 16, x, y, size, size);
            }
            const int art = row ? row->iconSlot : -1;
            if (art < 0 || !s_host->gfxTexValid(art)) {
                /* Empty slot, or an icon that is still loading. */
                Nine("tile", x, y, size, size, Col("BgFill"));
                Nine("tile_in", x, y, size, size, Col("BgLight"));
                return false;
            }
            /* The corners are part of the picture's alpha (see Icons.cpp). A removed game card
               changes only the balloon icon; the picture stays as it is. */
            Picture(art, x, y, size, size);
            return true;
        }

        bool HasStrip(u64 tid)
        {
            for (const Download &entry : s_downloads) {
                if (tid && entry.tid == tid && entry.running) {
                    return true;
                }
            }
            return false;
        }

        /// @brief Follow the running software: its balloon comes, bobs and goes.
        void StepPlaying()
        {
            Balloon &b = s_playing;
            b.frame++;
            b.loop++;
            if (s_suspended != 0 && (!b.on || b.tid != s_suspended)) {
                b = { s_suspended, true, 0, 0, 0, {} };
                const int users = s_host->playerCount();
                b.count = users < 0 ? 0 : (users > kMaxPlayers ? kMaxPlayers : users);
                for (int i = 0; i < b.count; i++) {
                    b.slots[i] = s_host->playerSlot(i);
                }
            } else if (s_suspended == 0 && b.on) {
                b.on = false;
                b.frame = 0;
            }
        }

        /// @brief N_Suspend: the users' icons and a plate, side by side and centred on the tile.
        /// @param cx Tile centre, in framebuffer pixels.
        /// @param bottom Bottom edge of the tile.
        void DrawPlaying(u64 tid, float cx, float bottom)
        {
            const Scene::Playing &p = s.playing;
            const Balloon &b = s_playing;
            const Motion &motion = b.on ? p.in : p.out;
            if (!p.text[0] || !tid || b.tid != tid || (!b.on && (float)b.frame >= LastFrameOf(motion))) {
                return;
            }
            const float opacity = Clamp01(Eval(motion.opacity, (float)b.frame, 1.0f));
            const float scale = Eval(motion.scale, (float)b.frame, 1.0f);
            const int kind = b.count > 2 ? 2 : b.count;
            const float icons = b.count > 0 ? p.iconSize + (float)(b.count - 1) * p.pitch[b.count] : 0.0f;
            const float gap = p.gaps[kind], width = p.widths[kind];
            const float lift = HasStrip(tid) ? p.stripBottom : p.bottom;
            const float cy = bottom - (lift + p.height * 0.5f) / kPx;
            const float left = cx * kPx - (icons + gap + width) * 0.5f; /* design units */

            SetOpacity(opacity);
            if (scale != 1.0f) {
                SetZoom(scale, cx, cy);
            }
            const float plate = left + icons + gap;
            const int px = Round(plate / kPx), pw = Round((plate + width) / kPx) - px;
            const int ph = Round(p.height / kPx), py = Round(cy - (float)ph * 0.5f);
            Nine("play", px, py, pw, ph, Col(p.color), p.alpha);
            const float size = 32.0f * 0.96f; /* the em of FontPlaying */
            Text(FontPlaying, p.text, plate + (width - TextWidth(FontPlaying, p.text)) * 0.5f,
                 Round(cy + size * (901.0f / 1024.0f - 0.5f) / kPx), Col(p.textColor));

            const float length = p.bobFrames[b.count];
            const float at = length > 0.0f ? fmodf(b.loop, floorf(length)) : 0.0f;
            for (int i = b.count - 1; i >= 0; i--) { /* the first user is on top */
                const float frame = fmaxf(at - (float)i * p.bobDelay, 0.0f);
                const float w = p.iconSize / kPx * Eval(p.bobX, frame, 1.0f), h = p.iconSize / kPx * Eval(p.bobY, frame, 1.0f);
                const float x = (left + p.iconSize * 0.5f + (float)i * p.pitch[b.count]) / kPx;
                const float y = cy - Eval(p.bobUp, frame, 0.0f) / kPx;
                const int iw = Round(w), ih = Round(h), ix = Round(x - w * 0.5f), iy = Round(y - h * 0.5f);
                int slot = b.slots[i];
                Rgb tint = { 1.0f, 1.0f, 1.0f };
                if (slot < 0 || !s_host->gfxTexValid(slot)) {
                    const Sprite *disc = Find("play_user");
                    if (disc) {
                        Blit(ix, iy, iw, ih, disc->x, disc->y, disc->w, disc->h, Col("BgFill"), 1.0f);
                    }
                    slot = s_host->iconsHudSlot(kHudUser);
                    tint = Col("FgSub");
                }
                if (slot >= 0 && s_host->gfxTexValid(slot)) {
                    Picture(slot, ix, iy, iw, ih, tint);
                }
            }
            SetOpacity(1.0f);
        }

        /// @brief The pressed tile: its frame, or -1.
        float DecideFrame(u64 tid)
        {
            const bool active = tid && s_decided == tid && (Running(s.press, s_decideFrame) || Running(s.overlay, s_decideFrame));
            return active ? (float)s_decideFrame : -1.0f;
        }

        /// @brief A soft white square that grows over the tile of a title that starts.
        void DrawGlow(float cx, float cy)
        {
            const float opacity = Clamp01(Eval(s.glow.opacity, (float)s_fadeFrame, 0.0f));
            const int size = Round(s.glowSize / kPx * Eval(s.glow.scale, (float)s_fadeFrame, 1.0f) * 0.5f) * 2;
            Nine("glow", Round(cx) - size / 2, Round(cy) - size / 2, size, size, Col("White"), opacity);
        }

        void DrawTile(int index, bool selected)
        {
            int size = Round(s.tileSize / kPx);
            int x = TileFb(index), y = Round(s.tileY / kPx);
            if (x > 1280 + 16 || x + size < -16) {
                return;
            }

            const AppRow *row = index < s_host->rowCount() ? s_host->rowAt(index) : NULL;
            const float cx = (float)x + (float)size * 0.5f, cy = (float)y + (float)size * 0.5f;
            const float pressed = row ? DecideFrame(row->tid) : -1.0f;
            const float zoom = pressed >= 0 ? Eval(s.press, (float)pressed, 1.0f) : 1.0f;
            SetZoom(zoom, cx, cy);

            if (selected) {
                if (s_row == RowTiles) {
                    Aim(cx);
                }
                Shadow("tile_line_sh", 24, x - 8, y - 8, size + 16, size + 16);
                Nine("tile_fill", x - 4, y - 4, size + 8, size + 8, Col("InnerCursor"));
                CursorLine("tile_line", x - 8, y - 8, size + 16, size + 16, 12);
            }
            if (row && s_removing && row->tid == s_removed) {
                const float opacity = Clamp01(Eval(s.remove.opacity, (float)s_removeFrame, 0.0f));
                if (opacity > 0.0f) {
                    const int w = Round((float)size * Eval(s.remove.scale, (float)s_removeFrame, 1.0f));
                    x += (size - w) / 2;
                    y += (size - w) / 2;
                    size = w;
                    SetOpacity(opacity);
                    DrawTileBody(row, x, y, size, !selected);
                    SetOpacity(1.0f);
                }
                return;
            }
            const bool art = DrawTileBody(row, x, y, size, !selected);
            const float lit = s_noCursor ? 0.0f : Lit(kLitTile + (unsigned)index, { x, y, size, size });
            if (row) {
                /* The balloon scales within the tile; both at once does not happen. */
                DrawPlaying(row->tid, cx, (float)(y + size));
                SetZoom(zoom, cx, cy);
            }
            if (art) {
                DrawDownload(row->tid, x, y, size);
            }
            if (pressed >= 0) {
                const float cover = Clamp01(Eval(s.overlay, (float)pressed, 0.0f));
                if (cover > 0.0f) {
                    Nine("tile", x, y, size, size, Highlight(), cover);
                }
            }
            if (lit > 0.0f) {
                /* LHomeBtnIconGame's L_Overlay: 394 around the icon of 384, radius 23. */
                Nine("lit_tile", x - 3, y - 3, size + 7, size + 7, Highlight(), lit);
            }
            if (row && s_leave == LeaveFade && !s_resume && row->tid == s_leaveTitle && s.glow.opacity.count > 0) {
                DrawGlow(cx, cy);
            }
            SetZoom(1.0f);
        }

        int CardState(const AppRow *row)
        {
            if (row->mark > 0 && row->mark <= kMarks && s.marks[row->mark - 1][0]) {
                return CardMark + row->mark - 1;
            }
            return !row->onGameCard ? CardNone : row->ejected ? CardOut : CardIn;
        }

        void DrawTiles()
        {
            int sel = s_row == RowTiles && !s_noCursor && !CursorHidden() ? Slot() : -1;
            for (int i = 0; i < Slots(); i++) {
                if (i != sel) {
                    DrawTile(i, false);
                }
            }
            if (sel >= 0) {
                DrawTile(sel, true);
                if (sel >= s_host->rowCount()) {
                    return; /* an empty slot has no title */
                }
                const AppRow *row = s_host->rowAt(sel);
                /* A drag can move the selected tile off screen; its title goes with it. */
                const int x = TileFb(sel);
                if (x < 1280 && x + Round(s.tileSize / kPx) > 0) {
                    Label(row->name, (float)x * kPx + s.tileSize * 0.5f, s.tileY + s.tileLabelY, CardState(row));
                }
            }
        }

        void DrawPanel(const Element &e)
        {
            char name[20];
            snprintf(name, sizeof(name), "pn_%.16s", e.name);
            const Sprite *sp = Find(name);
            if (sp) {
                const int x = Round(e.x / kPx), y = Round(e.y / kPx) + sp->oy, w = Round(e.w / kPx), k = sp->w / 2;
                const Rgb c = Col(e.color);
                Blit(x, y, k, sp->h, sp->x, sp->y, k, sp->h, c, 1.0f);
                Blit(x + k, y, w - 2 * k, sp->h, sp->x + k, sp->y, 1, sp->h, c, 1.0f);
                Blit(x + w - k, y, k, sp->h, sp->x + k + 1, sp->y, k, sp->h, c, 1.0f);
            }
        }

        void DrawButton(const Element &e)
        {
            const int cx = Round(e.x / kPx), cy = Round(e.y / kPx);
            if (s_row == RowApplets && !s_noCursor && !CursorHidden() && &e == &Button(s_applet)) {
                Aim((float)cx);
                Nine("applet_base", cx - 38, cy - 38, 76, 76, Col("BgSelect"));
                Shadow("applet_line_sh", 42, cx - 42, cy - 42, 84, 84);
                CursorLine("applet_line", cx - 42, cy - 42, 84, 84, 16);
                Label(e.label, e.x, e.y + e.labelY);
            }
            if (e.disc) {
                Put("disc", Col(e.color2), cx, cy);
            }
            char name[20];
            snprintf(name, sizeof(name), "ap_%s", e.icon);
            if (&e == s_spin) {
                const unsigned last = (unsigned)LastFrame(s.gearFlash), frame = s_spinFrame < (float)last ? (unsigned)s_spinFrame : last;
                Nine("applet_base", cx - 38, cy - 38, 76, 76, Col("White"), Eval(s.gearFlash, fminf(s_spinFrame, (float)last), 0.0f));
                snprintf(name, sizeof(name), "gear%02u", frame);
            }
            Put(name, Col(e.color), cx, cy);
            const float lit = s_noCursor ? 0.0f
                              : Lit(kLitApplet + (unsigned)(&e - &Button(0)), { cx - 40, cy - 40, 80, 80 });
            if (lit > 0.0f) {
                /* LHomeBtnApplet*'s L_Overlay: a circle, the button of 114 and a margin of 3. */
                Nine("lit_applet", cx - 40, cy - 40, 80, 80, Highlight(), lit);
            }
        }

        void DrawUsers(const Element &e)
        {
            for (int i = 0; i < AvatarCount(); i++) {
                const int cx = Round((e.x + (float)i * e.pitch) / kPx), cy = Round(e.y / kPx);
                if (s_row == RowAvatars && !s_noCursor && !CursorHidden() && i == s_avatar) {
                    Aim((float)cx);
                    Shadow("user_line_sh", 34, cx - 34, cy - 34, 68, 68);
                    CursorLine("user_line", cx - 34, cy - 34, 68, 68, 13);
                    char label[sizeof(e.label) + 48];
                    const char *at = strstr(e.label, "{name}");
                    if (at) {
                        snprintf(label, sizeof(label), "%.*s%s%s", (int)(at - e.label), e.label,
                                 s_host->avatarName(i), at + 6);
                    }
                    Label(at ? label : e.label, (float)cx * kPx, e.y + e.labelY);
                } else {
                    Put("av_sh", { 0.0f, 0.0f, 0.05f }, cx, cy, kShadowScale);
                }
                Nine("user_base", cx - 30, cy - 30, 60, 60, Col("BgFill"));
                int slot = s_host->avatarSlot(i);
                bool art = slot > 0 && s_host->gfxTexValid(slot);
                slot = art ? slot : s_host->iconsHudSlot(kHudUser);
                if (slot >= 0 && s_host->gfxTexValid(slot)) {
                    Rgb c = art ? Rgb{ 1.0f, 1.0f, 1.0f } : Col("FgSub");
                    Picture(slot, cx - 27, cy - 27, 54, 54, c);
                }
                const float lit = s_noCursor ? 0.0f : Lit(kLitAvatar + (unsigned)i, { cx - 35, cy - 35, 70, 70 });
                if (lit > 0.0f) {
                    Nine("user_base", cx - 30, cy - 30, 60, 60, Highlight(), lit);
                }
            }
        }

        /// @brief One HUD glyph centred in its layout cell.
        void HudCell(unsigned cp, float centerX, int baseFb, Rgb c)
        {
            const Glyph *g = FindGlyph(FontHud, cp, 0);
            if (g) {
                DrawGlyph(FontHud, cp, centerX - g->adv * kPx * 0.5f, baseFb, c);
            }
        }

        /* System Battery (%): LCmnHud puts the number left of the battery and the rest moves over. */
        constexpr float kHudCell = 23.0f;      /* LCmnHudBatteryNum's digits */
        constexpr float kHudPercent = 26.0f;   /* and the room of its sign */
        constexpr unsigned kPercentRefresh = 30;
        bool s_percentOn = false;
        Frames s_percentAge = kPercentRefresh;

        int PercentDigits()
        {
            const unsigned percent = s_host->clockBatt();
            return percent >= 100 ? 3 : percent >= 10 ? 2 : 1;
        }

        /// @return How far the clock and the signal move left for the number.
        float PercentRoom()
        {
            return s_percentOn ? (float)PercentDigits() * kHudCell + kHudPercent + 8.0f : 0.0f;
        }

        /// @brief LCmnHudTime: fixed cells, 24 per digit and 20 for the separator slot.
        void DrawClock(const Element &e)
        {
            const Rgb ink = Col(e.color);
            const int base = Round(e.y / kPx) + 6;
            const char *time = s_host->clockTimeStr();
            const char *half = s_host->clockAmPm();
            bool meridiem = half && (half[0] == 'A' || half[0] == 'P');
            const float right = e.x - PercentRoom();
            float x = right - (meridiem ? 60.0f : 10.0f);
            for (int i = time ? (int)strlen(time) - 1 : -1; i >= 0; i--) {
                HudCell((unsigned char)time[i], x, base, ink);
                bool nextToSeparator = i > 0 && ((time[i] < '0' || time[i] > '9') != (time[i - 1] < '0' || time[i - 1] > '9'));
                x -= nextToSeparator ? 22.0f : 24.0f;
            }
            if (meridiem) {
                HudCell((unsigned char)half[0], right - 34.0f, base, ink);
                HudCell('M', right - 12.0f, base, ink);
            }
        }

        void DrawNetwork(const Element &e)
        {
            const Rgb ink = Col(e.color), off = Col(e.color2);
            const int x = Round((e.x - PercentRoom()) / kPx), y = Round(e.y / kPx);
            if (s_host->clockPlane() > 0) {
                Put("plane", ink, x, y);
            } else if (s_host->clockNetType() == QEXT_NET_ETHERNET) {
                Put("wire", ink, x, y);
            } else {
                int bars = s_host->clockWifi();
                bool on = s_host->clockNetType() == QEXT_NET_WIFI && bars >= 0;
                char name[20];
                if (on) {
                    snprintf(name, sizeof(name), "wifi%02d_i", bars > 3 ? 3 : bars);
                    Put(name, off, x, y);
                    snprintf(name, sizeof(name), "wifi%02d_a", bars > 3 ? 3 : bars);
                    Put(name, ink, x, y);
                } else {
                    Put("wifiUnset_i", off, x, y);
                }
            }
        }

        void DrawBattery(const Element &e)
        {
            const Rgb ink = Col(e.color);
            const int x = Round(e.x / kPx), y = Round(e.y / kPx);
            unsigned percent = s_host->clockBatt();
            percent = percent > 100 ? 100 : percent;
            bool charging = s_host->clockCharging() > 0;
            int width = (int)(24u * percent + 50u) / 100;
            if (s_percentOn) {
                char number[8];
                snprintf(number, sizeof(number), "%u%%", percent);
                /* The battery's box is 80 wide, and the number ends 8 before it. */
                float at = e.x - 40.0f - 8.0f - kHudPercent * 0.5f;
                for (int i = (int)strlen(number) - 1; i >= 0; i--) {
                    HudCell((unsigned char)number[i], at, Round(e.y / kPx) + 6, ink);
                    at -= i == (int)strlen(number) - 1 ? (kHudPercent + kHudCell) * 0.5f : kHudCell;
                }
            }
            Put("batt", ink, x, y);
            Fill(x - 12, y - 6, width < 1 ? 1 : width, 12, Col(charging ? e.color3 : (percent <= 15 ? e.color2 : e.color)));
            if (charging) {
                Put("chg_edge", Col("Bg"), x, y);
                Put("chg_ink", ink, x, y);
            }
        }

        void DrawHints(const Element &e)
        {
            const Rgb ink = Col(e.color);
            float right = e.x;
            const int sel = Selected();
            /* Where each hint begins, halfway to the next one; a tap goes by these. */
            const bool live = !s_noCursor;
            s_okLeft = s_optionsLeft = s_closeLeft = 1e6f;
            if (s_row != RowTiles || sel >= 0) {
                Hint(right, e.y, "\xEE\x83\xA0", s.okText, ink, live);
                s_okLeft = right + 22.0f;
            }
            if (s_row == RowTiles && sel >= 0) {
                Hint(right, e.y, "\xEE\x83\xAF", s.optionsText, ink, live);
                s_optionsLeft = right + 22.0f;
                if (CanClose(sel)) {
                    Hint(right, e.y, "\xEE\x83\xA2", s.closeText, ink, live);
                    s_closeLeft = right + 22.0f;
                }
            }
        }

        void DrawElement(const Element &e)
        {
            if (s_covered && (e.kind == KindPlayerLights || e.kind == KindController || e.kind == KindHints)) {
                return; /* the screen on top has its own footer */
            }
            switch (e.kind) {
                case KindBackground:   Fill(0, 0, 1280, 720, Col(e.color)); break;
                case KindUserRow:      DrawUsers(e); break;
                case KindClock:        DrawClock(e); break;
                case KindNetwork:      DrawNetwork(e); break;
                case KindBattery:      DrawBattery(e); break;
                case KindGameRow:      DrawTiles(); break;
                case KindPanel:        DrawPanel(e); break;
                case KindButton:       DrawButton(e); break;
                case KindPlayerLights: PlayerLights(e.x, e.y, Col(e.color), Col(e.color2), Col(e.color3)); break;
                case KindController:   Controller(e.x, e.y, Col(e.color)); break;
                case KindHints:        DrawHints(e); break;
                case KindUnknown:      break;
            }
        }

        /* ---- input ------------------------------------------------------- */

        /// @brief Card sounds (physicalCard_Insert / _Eject and card_Insert / _Eject of LHomeBtnIconGame) for titles whose card came or went.
        void WatchCards()
        {
            const float now = s_host->appTime();
            const bool live = s_cardCount >= 0 && now - s_cardTime < 1.0f; /* silent after coming back to Home */
            s_cardTime = now;

            const char *clip = NULL;
            if (s_cardCount < 0) {
                s_cardCount = 0;
            }
            for (int i = 0; i < s_host->rowCount(); i++) {
                const AppRow *row = s_host->rowAt(i);
                const int card = CardState(row);
                const bool loaded = card == CardMark, notLoaded = card == CardMark + 1; /* virtual */
                if (card != CardIn && card != CardOut && !loaded && !notLoaded) {
                    continue;
                }
                int k = 0;
                while (k < s_cardCount && s_cards[k].tid != row->tid) {
                    k++;
                }
                if (k == s_cardCount) {
                    if (k == kMaxCards) {
                        continue;
                    }
                    s_cards[s_cardCount++] = { row->tid, CardNone };
                }
                const int before = s_cards[k].card;
                s_cards[k].card = card;
                if (card == before) {
                    continue;
                }
                if (card == CardIn || loaded) {
                    clip = loaded ? s.virtualInsert : s.cardInsert;
                } else if (!clip && before == (notLoaded ? CardMark : CardIn)) {
                    clip = notLoaded ? s.virtualEject : s.cardEject;
                }
            }
            if (live && clip) {
                Play(clip);
            }
        }

        float ClampScroll(float pos)
        {
            float limit = MaxScroll();
            return pos < 0.0f ? 0.0f : (pos > limit ? limit : pos);
        }

        void ScrollTo(float target, float frames, Ease ease)
        {
            s_anim.active = target != s_scroll && frames >= 1.0f;
            s_anim.ease = ease;
            s_anim.from = s_scroll;
            s_anim.to = target;
            s_anim.frame = 0.0f;
            s_anim.frames = frames;
            if (!s_anim.active) {
                s_scroll = target;
            }
        }

        void StepScroll()
        {
            if (s_anim.active) {
                s_anim.frame += FrameClock::Step();
                float t = s_anim.frame / s_anim.frames, u = t - 1.0f;
                float k = s_anim.ease == EaseCubic ? 1.0f + u * u * u : s_anim.ease == EaseQuad ? 1.0f - u * u : t;
                s_scroll = s_anim.from + (s_anim.to - s_anim.from) * k;
                if (s_anim.frame + 0.025f >= s_anim.frames) {
                    s_scroll = s_anim.to;
                    s_anim.active = false;
                }
            }
            s_scroll = ClampScroll(s_scroll); /* the row can get shorter */
        }

        /// @brief Scroll a tile into the lock area; nothing moves when it is already inside.
        void BringIntoView(int index, float frames, Ease ease)
        {
            s_followSel = index;
            float left = s.tileX + (float)index * s.tilePitch, right = left + s.tileSize;
            float target;
            if (index <= 0) {
                target = 0.0f;
            } else if (index >= Slots() - 1) {
                target = MaxScroll();
            } else if (left - s_scroll >= s.lockLeft && right - s_scroll <= s.lockRight) {
                target = s_scroll;
            } else if ((left + right) * 0.5f - s_scroll > (s.lockLeft + s.lockRight) * 0.5f) {
                target = ClampScroll(right - s.lockRight);
            } else {
                target = ClampScroll(left - s.lockLeft);
            }
            ScrollTo(target, frames, ease);
        }

        /// @brief Catch selection changes made outside this file (start, sorting, removal).
        void FollowSelection()
        {
            int sel = Slot();
            if (sel != s_followSel && !s_dragging) {
                BringIntoView(sel, s_followSel < 0 ? 0.0f : s.pressFrames, EaseCubic);
            }
        }

        /// @brief Release of a drag: at least one tile of travel, further when faster, then settle on a tile edge.
        /// This is stock's snapping list (AutoAttractOn), which only the HOME row has.
        void Flick()
        {
            const float limit = MaxScroll();
            if (s_scroll <= 0.0f || s_scroll >= limit) {
                return;
            }
            const float dx = S2Motion::Fling(s_samples[0] - s_samples[kTouchSamples - 1], 1024.0f);
            float target = s_scroll, frames = 8.0f;
            if (fabsf(s_samples[0] - s_samples[kTouchSamples - 1]) >= S2Motion::kFlingStart) {
                const float d = fabsf(dx) > s.tileSize ? fabsf(dx) : s.tileSize;
                target = ClampScroll(s_scroll - (dx < 0.0f ? -d : d));
                frames = floorf(fabsf(target - s_scroll) / 60.0f) + 8.0f;
            }
            const float at = target + s.lockLeft - s.tileX;
            int i = at < 0.0f ? 0 : (int)(at / s.tilePitch);
            if (at > (float)i * s.tilePitch + s.tileSize * 0.5f) {
                i++;
            }
            if (i < 1) {
                target = 0.0f;
            } else if (i >= Slots() - 1) {
                target = limit;
            } else {
                target = ClampScroll(s.tileX + (float)i * s.tilePitch - s.lockLeft);
            }
            ScrollTo(target, frames, EaseCubic);
            /* Thrown into an end: it sounds when the row gets there. */
            if (!s_bumped && (target <= 0.0f || target >= limit)) {
                s_bumpIn = frames;
            }
        }

        int NearestApplet(float x)
        {
            int best = 0;
            for (int i = 1; i < s.buttonCount; i++) {
                if (fabsf(Button(i).x - x) < fabsf(Button(best).x - x)) {
                    best = i;
                }
            }
            return best;
        }

        /// @brief Options of the selected title.
        void OpenOptions()
        {
            const bool ok = S2Options::Open(s_host, s_host->rowAt(Selected())->tid);
            Play(ok ? s.tileOptions : s_sheet.invalidClip);
        }

        void AskToClose(u64 startAfter)
        {
            S2Close::Open(s_host);
            s_ask = AskClose;
            s_askTitle = startAfter;
        }

        /// @brief One frame of a dialog that this screen opened.
        void StepAsk(u64 down, u64 held, const LayoutTouch *touches, int touchCount)
        {
            const char *button = S2Dialog::Input(s_host, down, touches, touchCount);
            if (s_ask == AskClose) {
                const S2Close::State state = S2Close::Step(button);
                if (state != S2Close::StateRunning) {
                    s_ask = AskNothing;
                    if (state == S2Close::StateClosed && s_askTitle) {
                        Start(s_host, s_askTitle, held);
                    }
                }
            } else if (s_ask == AskSleepNow) {
                if (!S2Dialog::IsActive()) {
                    s_ask = AskNothing;
                    s_host->qextSleep();
                }
            } else if (button) {
                s_ask = s_ask == AskSleep && strcmp(button, "sleep") == 0 ? AskSleepNow : AskNothing;
            }
        }

        void ActivateApplet(const Element &a)
        {
            bool ok = false;
            if (strncmp(a.action, "applet:", 7) == 0) {
                ok = s_host->qextLaunchApplet(atoi(a.action + 7)) == 0;
            } else if (strcmp(a.action, "settings") == 0 && a.spin) {
                Play(a.decide);
                s_spin = &a;
                s_spinFrame = 0;
                return;
            } else if (strcmp(a.action, "settings") == 0) {
                ok = S2Settings::Open(s_host);
            } else if (strcmp(a.action, "sleep") == 0) {
                Play(a.decide);
                s_ask = S2Dialog::Open(s_host, "HomeConfirmSleep") ? AskSleep : AskSleepNow;
                return;
            }
            Play(ok ? a.decide : s_sheet.invalidClip);
        }

        void SetFade(Fade fade)
        {
            s_fade = fade;
            s_fadeFrame = 0;
        }

        float FadeOpacity()
        {
            return s_fade == FadeNone ? 0.0f
                 : Clamp01(Eval(s.fades[s_fade].opacity, (float)s_fadeFrame, s_leave != LeaveNone ? 1.0f : 0.0f));
        }

        /// @brief The way to software: once the pressed tile is back up, the screen fades.
        void Leaving(u64 tid, bool resume)
        {
            s_leave = LeaveWait;
            s_leaveTitle = tid;
            s_resume = resume;
        }

        void Activate(u64 held)
        {
            if (s_row == RowTiles) {
                if (Selected() >= 0) {
                    const AppRow *row = s_host->rowAt(Selected());
                    const u64 tid = row->tid;
                    s_host->appSetSelection(Selected());
                    /* A running title only comes back. A download is asked about before a missing card, like in stock. */
                    const bool resume = s_host->qextGameRunning() && s_host->qextSuspendedTitle() == tid;
                    Play(resume ? s.tileResume : s.tileLaunch);
                    s_decided = tid;
                    s_decideFrame = 0;
                    if (resume) {
                        Leaving(tid, true);
                    } else if (!S2Download::Open(s_host, tid)) {
                        if (row->ejected) {
                            Start(s_host, tid, held);
                        } else {
                            S2Rights::Launch(s_host, tid, held);
                        }
                    }
                } else {
                    Play(s_sheet.invalidClip);
                }
            } else if (s_row == RowApplets) {
                ActivateApplet(Button(s_applet));
            } else {
                /* Applet kinds from 3 up open the profile page of user (kind - 3). */
                bool ok = s_host->qextLaunchApplet(3 + s_avatar) == 0;
                Play(ok ? s.users->decide : s_sheet.invalidClip);
            }
        }

        void Step(int delta, bool repeat)
        {
            if (s_row == RowTiles) {
                int to = Slot() + delta;
                const bool wrap = to < 0 || to >= Slots();
                if (wrap && repeat) {
                    return; /* a held direction stops at the end */
                }
                to = to < 0 ? Slots() - 1 : (to >= Slots() ? 0 : to);
                FocusSlot(to);
                if (wrap) {
                    float frames = s.wrapFrames + (s.wrapSpan > 0.0f ? floorf(MaxScroll() / s.wrapSpan) : 0.0f);
                    s_followSel = to;
                    ScrollTo(to == 0 ? 0.0f : MaxScroll(), frames, EaseCubic);
                } else {
                    BringIntoView(to, repeat ? s.repeatFrames : s.pressFrames, repeat ? EaseLinear : EaseQuad);
                }
                Play(s.tileCursor[Selected() < 0][repeat]);
                return;
            }
            int &index = s_row == RowApplets ? s_applet : s_avatar;
            int count = s_row == RowApplets ? s.buttonCount : AvatarCount();
            int to = index + delta;
            if (to < 0 || to >= count) {
                if (!repeat) {
                    Play(s_sheet.limitClip);
                }
                return;
            }
            index = to;
            const auto &to_ = s_row == RowApplets ? Button(index) : *s.users;
            Play(repeat ? to_.cursorRepeat : to_.cursor);
        }

        void EnterRow(int row)
        {
            s_row = row;
            if (row == RowTiles) {
                BringIntoView(Slot(), s.pressFrames, EaseCubic);
            }
            Play(row == RowApplets ? Button(s_applet).cursor
                 : row == RowAvatars ? s.users->cursor : s.tileCursor[Selected() < 0][0]);
        }

        void Vertical(int delta)
        {
            if (s_row == RowTiles && delta > 0 && s.buttonCount > 0) {
                s_applet = NearestApplet((float)TileFb(Slot()) * kPx + s.tileSize * 0.5f);
                EnterRow(RowApplets);
            } else if (s_row == RowTiles && delta < 0 && AvatarCount() > 0) {
                s_avatar = 0;
                EnterRow(RowAvatars);
            } else if ((s_row == RowApplets && delta < 0) || (s_row == RowAvatars && delta > 0)) {
                EnterRow(RowTiles);
            }
        }

        bool Inside(float x, float y, float cx, float cy, float half)
        {
            return fabsf(x - cx) <= half && fabsf(y - cy) <= half;
        }

        /// @return What a finger on this point sounds like, or NULL where there is nothing.
        const char *TouchCue(float x, float y)
        {
            for (int i = 0; i < Slots(); i++) {
                if (Inside(x, y, (float)TileFb(i) * kPx + s.tileSize * 0.5f, s.tileY + s.tileSize * 0.5f, s.tileSize * 0.5f)) {
                    return s.tileTouch;
                }
            }
            for (int i = 0; i < s.buttonCount; i++) {
                if (Inside(x, y, Button(i).x, Button(i).y, 60.0f)) {
                    return Button(i).touch;
                }
            }
            for (int i = 0; i < AvatarCount(); i++) {
                if (Inside(x, y, s.users->x + (float)i * s.users->pitch, s.users->y, 52.0f)) {
                    return s.users->touch;
                }
            }
            return NULL;
        }

        void TouchSounds(const LayoutTouch *touches, int count)
        {
            if (s_bumpIn > 0.0f && (s_bumpIn -= FrameClock::Step()) <= 0.001f) {
                Play(Cue().scrollLimit);
            }
            for (int i = 0; touches && i < count; i++) {
                const LayoutTouch &t = touches[i];
                if (t.phase == kLayoutTouchDown && s_pressFinger < 0) {
                    const char *cue = TouchCue(t.x, t.y);
                    if (cue) {
                        s_pressFinger = (int)t.fingerId;
                        s_pressX = t.x;
                        s_pressY = t.y;
                        Play(cue);
                        if (cue == s.tileTouch) {
                            ShowCursor(); /* the game row keeps its cursor, and a tap moves it */
                        }
                    }
                } else if (s_pressFinger == (int)t.fingerId) {
                    if (t.phase == kLayoutTouchUp) {
                        s_pressFinger = -1;
                    } else if (fabsf(t.x - s_pressX) >= s.dragStart || fabsf(t.y - s_pressY) >= s.dragStart) {
                        Play(Cue().untouch);
                        s_pressFinger = -1;
                    }
                }
            }
        }

        /// @brief First tap selects, a second tap on the same item activates it.
        void Tap(float x, float y, u64 held)
        {
            for (int i = 0; i < Slots(); i++) {
                if (Inside(x, y, (float)TileFb(i) * kPx + s.tileSize * 0.5f, s.tileY + s.tileSize * 0.5f, s.tileSize * 0.5f)) {
                    if (s_row == RowTiles && i == Slot()) {
                        Activate(held);
                    } else {
                        s_row = RowTiles;
                        FocusSlot(i);
                        BringIntoView(i, s.pressFrames, EaseCubic);
                    }
                    return;
                }
            }
            for (int i = 0; i < s.buttonCount; i++) {
                if (Inside(x, y, Button(i).x, Button(i).y, 60.0f)) {
                    /* One tap: the cursor that would show a selection is gone. */
                    s_row = RowApplets;
                    s_applet = i;
                    Activate(held);
                    return;
                }
            }
            for (int i = 0; i < AvatarCount(); i++) {
                if (Inside(x, y, s.users->x + (float)i * s.users->pitch, s.users->y, 52.0f)) {
                    s_row = RowAvatars;
                    s_avatar = i;
                    Activate(held);
                    return;
                }
            }
            if (!s.hints || fabsf(y - s.hints->y) > 44.0f || x > s.hints->x + 40.0f) {
                return;
            }
            if (x >= s_okLeft) {
                Activate(held);
            } else if (x >= s_optionsLeft) {
                OpenOptions();
            } else if (x >= s_closeLeft) {
                AskToClose(0);
            }
        }

        void Drag(const LayoutTouch *touches, int count)
        {
            const LayoutTouch *t = NULL;
            for (int i = 0; touches && i < count; i++) {
                if (touches[i].phase == kLayoutTouchDown && !s_tracking &&
                    touches[i].y > s.tileY - 12.0f && touches[i].y < s.tileY + s.tileSize + 12.0f) {
                    s_tracking = true;
                    s_dragging = false;
                    s_finger = touches[i].fingerId;
                    s_dragStartX = s_dragLastX = touches[i].x;
                    s_unsampled = 0.0f;
                    for (float &sample : s_samples) {
                        sample = touches[i].x;
                    }
                    s_anim.active = false; /* a touch stops the row */
                    s_bumpIn = 0;
                    s_bumped = false;
                }
                if (s_tracking && touches[i].fingerId == s_finger) {
                    t = &touches[i];
                }
            }
            if (!s_tracking) {
                return;
            }
            if (t && t->phase != kLayoutTouchUp) {
                float move = t->x - s_dragLastX;
                s_dragLastX = t->x;
                for (s_unsampled += FrameClock::Step(); s_unsampled > 0.999f; s_unsampled -= 1.0f) {
                    for (int i = kTouchSamples - 1; i > 0; i--) {
                        s_samples[i] = s_samples[i - 1];
                    }
                    s_samples[0] = t->x;
                }
                if (!s_dragging && fabsf(t->x - s_dragStartX) >= s.dragStart) {
                    s_dragging = true;
                }
                if (s_dragging) {
                    const float to = s_scroll - move;
                    if (!s_bumped && MaxScroll() > 0.0f && (to < 0.0f || to > MaxScroll())) {
                        s_bumped = true;
                        Play(Cue().scrollLimit);
                    }
                    s_scroll = ClampScroll(to);
                }
                return;
            }
            if (s_dragging) {
                Flick();
                while (s_host->takeTap(NULL, NULL)) {
                }
            }
            s_tracking = s_dragging = false;
        }

    } // namespace

    bool Load(const char *packDir)
    {
        memset(&s, 0, sizeof(s));
        s_row = RowTiles;
        s_applet = s_avatar = 0;
        /* The cues are every screen's, and some open before the settings do. */
        S2Kit::ReadLayout(packDir, "common", [](const JxDoc &d) {
            S2Kit::ReadCues(d);
            return true;
        });
        return S2Kit::Load(s_sheet, packDir, "home", ReadScreen);
    }

    void Unload(const MenuHostApi *host)
    {
        S2Kit::Unload(s_sheet, host);
    }

    void Start(const MenuHostApi *host, unsigned long long titleId, unsigned long long held)
    {
        s_host = host;
        for (int i = 0; i < host->rowCount(); i++) {
            const AppRow *row = host->rowAt(i);
            if (row->tid != titleId) {
                continue;
            }
            host->appSetSelection(i);
            if (row->ejected) {
                if (S2Dialog::Open(host, "AlcGameCardMismatched")) {
                    s_ask = AskNotice;
                }
            } else if (host->qextGameRunning() && host->qextSuspendedTitle() != titleId) {
                AskToClose(titleId);
            } else if (host->qextGameRunning()) {
                Leaving(titleId, true);
            } else if (host->qextUserNeeded(titleId)) {
                S2Rights::AskUser(host, titleId); /* which comes back here with a user */
            } else {
                Leaving(titleId, false);
            }
            return;
        }
    }

    void Remove(unsigned long long titleId)
    {
        s_removed = titleId;
        s_removing = false;
    }

    bool IsAsking()
    {
        return s_ask != AskNothing;
    }

    void Drop()
    {
        s_ask = AskNothing;
        if (s_leave != LeaveNone) {
            s_leave = LeaveNone;
            SetFade(FadeNone);
        }
    }

    bool IsLeaving()
    {
        return s_leave != LeaveNone;
    }

    void StepLeave(const MenuHostApi *host)
    {
        s_host = host;
        if (s_leave == LeaveWait) {
            if (DecideFrame(s_leaveTitle) < 0) {
                s_leave = LeaveFade;
                SetFade(s_resume && host->gamePicture() >= 0 ? FadeResume : FadeLaunch);
            }
        } else if (s_leave == LeaveFade && (float)++s_fadeFrame > LastFrameOf(s.fades[s_fade])) {
            /* The covered screen was shown once and stays until the software shows. */
            if (host->appActivate(0)) {
                s_leave = LeaveGone;
            } else {
                s_leave = LeaveNone;
                SetFade(s_fade == FadeResume && host->gamePicture() >= 0 ? FadeHome : FadeBack);
                if (S2Dialog::Open(host, "HomeCannotLaunch")) {
                    s_ask = AskNotice;
                } else {
                    Play(s_sheet.invalidClip);
                }
            }
        }
    }

    void Return(const MenuHostApi *host)
    {
        s_host = host;
        s_leave = LeaveNone;
        s_decided = 0;
        s_spin = NULL;
        s_suspended = host->qextGameRunning() ? host->qextSuspendedTitle() : 0;
        s_playing = {};
        SetFade(s_suspended && host->gamePicture() >= 0 ? FadeHome : FadeBack);
        if (s_suspended) {
            PlayHome(); /* HOME over running software */
        }
    }

    void PlayHome()
    {
        Play(s.homeClip);
    }

    void DrawFade(const MenuHostApi *host)
    {
        s_host = host;
        if (s_fade == FadeNone || !Begin(s_sheet, host)) {
            return;
        }
        const Motion &fade = s.fades[s_fade];
        const int picture = s_fade == FadeResume || s_fade == FadeHome ? host->gamePicture() : -1;
        SetOpacity(FadeOpacity());
        if (picture >= 0) {
            SetZoom(Eval(fade.scale, (float)s_fadeFrame, 1.0f), 640.0f, 360.0f);
            Picture(picture, 0, 0, 1280, 720);
        } else {
            Fill(0, 0, 1280, 720, { 0.0f, 0.0f, 0.0f });
        }
        if (s_leave == LeaveNone && (float)++s_fadeFrame > LastFrameOf(fade)) {
            SetFade(FadeNone);
        }
    }

    void Draw(const MenuHostApi *host, bool covered, bool dialog)
    {
        s_host = host;
        s_covered = covered;
        s_noCursor = covered || dialog;
        if (!Begin(s_sheet, host)) {
            return;
        }
        SetVeil(FadeOpacity());
        const bool poll = s_frame.Every(4.0f);
        ++s_frame;
        if (poll) {
            s_suspended = host->qextGameRunning() ? host->qextSuspendedTitle() : 0;
        }

        WatchCards();
        StepRemove();
        FollowSelection();
        StepScroll();
        WatchDownloads();
        StepPlaying();

        if (++s_percentAge >= kPercentRefresh) { /* the setting can turn while the menu is up */
            s_percentAge = 0;
            int on = 0;
            s_percentOn = host->settingGet && host->settingGet("batteryPercentage", &on) != 0 && on != 0;
        }

        for (int i = 0; i < s.elementCount; i++) {
            DrawElement(s.elements[i]);
        }
        s_decideFrame++;
        if (s_spin) {
            const unsigned last = (unsigned)LastFrame(s.gearFlash);
            if ((++s_spinFrame).Passed((float)(last + 1)) && !S2Settings::Open(s_host)) {
                Play(s_sheet.invalidClip);
                s_spin = NULL;
            } else if (s_spinFrame > last + 1 + kSpinOverlap) {
                s_spin = NULL;
            }
        }
    }

    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        if (!s.entered) {
            s.entered = true; /* the first frame: sound is up by now */
            Play(s.enterClip);
        }
        if (!Begin(s_sheet, host)) {
            return;
        }
        if (s_ask != AskNothing) {
            StepAsk(down, held, touches, touchCount);
            return;
        }
        if (s_removed || s_spin) {
            return;
        }
        if (s_row == RowAvatars && s_avatar >= AvatarCount()) {
            s_row = RowTiles;
        }

        TouchSounds(touches, touchCount);
        Drag(touches, touchCount);
        float tapX = 0.0f, tapY = 0.0f;
        if (host->takeTap(&tapX, &tapY)) {
            Tap(tapX, tapY, held);
            return;
        }

        if (down & HidNpadButton_A) {
            Activate(held);
            return;
        }
        if (s_row == RowTiles && (down & HidNpadButton_Plus) && Selected() >= 0) {
            OpenOptions();
            return;
        }
        if ((down & HidNpadButton_X) && s_row == RowTiles && CanClose(Selected())) {
            AskToClose(0);
            return;
        }

        u64 moves = down;
        RepeatSpec repeat;
        repeat.holdFrames = s.repeatDelay - 1;
        repeat.period = s.repeatPeriod;
        s_repeat.Poll(moves, held, HidNpadButton_AnyLeft | HidNpadButton_AnyRight, repeat);
        if (moves & HidNpadButton_AnyLeft) {
            Step(-1, !(down & HidNpadButton_AnyLeft));
        } else if (moves & HidNpadButton_AnyRight) {
            Step(1, !(down & HidNpadButton_AnyRight));
        } else if (down & HidNpadButton_AnyUp) {
            Vertical(-1);
        } else if (down & HidNpadButton_AnyDown) {
            Vertical(1);
        }
    }

} /* namespace S2Scene */
