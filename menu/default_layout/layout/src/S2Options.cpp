/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Options.hpp"
#include "S2Dialog.hpp"
#include "S2Manage.hpp"
#include "S2Scene.hpp"
#include "S2Kit.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include "Input.hpp"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace S2Options {

    using namespace S2Kit;

    namespace {

        constexpr int kMaxElements = 20;
        constexpr int kMaxPages = 8;
        constexpr int kMaxItems = 12;
        constexpr int kMaxFades = 8;
        constexpr int kMaxLeaving = 4;
        constexpr int kMaxNameLength = 64;

        enum Kind {
            KindUnknown, KindMask, KindPlate, KindHeader, KindLine, KindDelimiter, KindNav, KindContent,
            KindLights, KindController, KindHints, KindFader
        };
        struct KindInfo { const char *type; Kind kind; const char *colors[5]; };
        constexpr KindInfo kKinds[] = {
            { "mask", KindMask, { "color" } },
            { "plate", KindPlate, { "color" } },
            { "fader", KindFader, { "color" } },
            { "titleHeader", KindHeader, { "color", "subColor", "errorColor", "errorBgColor" } },
            { "line", KindLine, { "color" } },
            { "navDelimiter", KindDelimiter, { "color" } },
            { "nav", KindNav, { "color", "currentColor", "focusColor" } },
            { "content", KindContent, { "color", "subColor", "lineColor", "focusColor", "cardColor" } },
            { "playerLights", KindLights, { "onColor", "glowColor", "offColor" } },
            { "controller", KindController, { "color" } },
            { "hints", KindHints, { "color" } },
        };
        struct Element {
            Kind kind;
            float x, y, w, h; /* top left, or the centre of footer parts */
            int colors[5];    /* in the order of kKinds */
            unsigned fades;   /* bit per Screen::fades that it follows */
        };

        enum ItemType { ItemButton, ItemAside, ItemText, ItemCard };
        /// When an item is shown: always, by whether the software is there, by whether there is data to delete,
        /// or by the update state of the title.
        enum When {
            WhenAlways, WhenInstalled, WhenMissing, WhenData, WhenNoData, WhenUpdate, WhenRedownload, WhenDownloading, WhenApplying, WhenCount
        };
        constexpr const char *kWhen[WhenCount] = {
            "always", "installed", "missing", "data", "noData", "update", "redownload", "downloading", "applying"
        };
        struct Item {
            ItemType type;
            When when;
            char text[320];     /* card: its title */
            char values[2][48]; /* card: text for Switch and Switch 2 software */
            char action[20];
            char prompt[48];
            int maxLength;
            float gap; /* space above, or -1 for the usual one */
        };
        struct Page { char text[48]; Item items[kMaxItems]; int itemCount; bool showsUpdate; };

        struct Sounds { char cursor[2][kClipName]; char decide[kClipName]; }; /* cursor: [held] */
        struct Fade { char name[20]; InOut curves; };

        struct Screen {
            Element elements[kMaxElements];
            int elementCount;
            const Element *nav, *content; /* required */
            const Element *hints;
            char maskAlpha[24];
            char cancelClip[kClipName];
            char okText[32], backText[32];

            Fade fades[kMaxFades]; /* while the screen opens and closes */
            int fadeCount;
            InOut page;                  /* old page out, then new page in */
            InOut state;                 /* the same for a new update state, and for items that change */
            InOut fader;                 /* around an applet */
            InOut cursor, base, accent;  /* cursor line, button base, bar of the current entry */
            Curve decide;                /* highlight of a button that was pressed */
            InOut touch;                 /* highlight below a finger */
            Curve limitX, limitY;        /* cursor offset at an end, in the pressed direction */

            float iconSize, titleX, titleWidth, titleY, infoY, infoGap;
            int titleSize, infoSize;
            char versionPrefix[16], separator[8];

            Page pages[kMaxPages];
            int pageCount;
            float navPitch, navTextX, accentX, accentW, accentH;
            int navTextSize;
            unsigned repeatDelay, repeatPeriod;
            Sounds navSounds, contentSounds;

            float buttonHeight, textX;
            int buttonSize, textSize, asideSize;
            float top, asideGap, afterAside, cardGap, textGap;
        };

        Screen s;
        Sheet s_sheet = {};
        const MenuHostApi *s_host = NULL;

        enum Phase { PhaseClosed, PhaseOpen, PhaseClosing };
        Phase s_phase = PhaseClosed;
        unsigned s_frame = 0; /* since the phase began */
        u64 s_title = 0;
        bool s_detailsRead = false;
        bool s_prepared = false; /* the picture's upload was tried */
        char s_version[40], s_publisher[128];
        int s_page = 0;
        int s_focus = -1; /* item with the cursor, or -1 while the cursor is in the navigation */
        InputRepeat s_repeat = {};

        /// A button: an item of a page, or a navigation entry (item -1).
        struct Button { int page, item; };
        constexpr Button kNoButton = { -1, -1 };
        bool Same(Button a, Button b) { return a.page == b.page && a.item == b.item; }

        /* Running animations; every count is frames since the start. */
        unsigned s_cursorFrame = 0;
        struct Leaving { Button button; unsigned frame; } s_leaving[kMaxLeaving]; /* the cursor left these */
        int s_oldPage = -1; /* page before the last change */
        unsigned s_pageFrame = 0;
        Button s_decided = kNoButton;
        unsigned s_decideFrame = 0;
        bool s_acting = false; /* the pressed button acts when its highlight has ended */
        Button s_touched = kNoButton;
        unsigned s_touchFrame = 0;
        bool s_touching = false;
        int s_finger = 0;
        int s_limitX = 0, s_limitY = 0; /* direction of the bounce */
        unsigned s_limitFrame = 0;

        /* Software updates; the values are described in Qext.hpp. */
        constexpr int kStateMask = 0xF, kStateWaitCommit = 0x10, kStateNeedSystem = 0x20;
        constexpr int kTaskUpdate = 0; /* update::Task of the loader */
        constexpr int kJobRunning = 1, kJobLatest = 2, kJobFailed = 4;
        constexpr unsigned kStatePeriod = 60;
        enum UpdateStep { UpdateIdle, UpdateStart, UpdateCheck, UpdateError };
        UpdateStep s_step = UpdateIdle;
        int s_state = -1;          /* last state of the title, -1 when it cannot be updated */
        int s_shown = 0;           /* state the page shows */
        bool s_changing = false;   /* the page goes from s_shown to s_state */
        unsigned s_changeFrame = 0;
        unsigned s_stateAge = 0;   /* frames since s_state was read */
        bool s_covered = false;    /* a dialog has the cursor */

        constexpr unsigned kInstalledPeriod = 30;
        bool s_installed = false;  /* what the pages show */
        bool s_swapping = false;   /* their items go from s_installed to the opposite and come in again */
        bool s_swapped = false;    /* the second half of that */
        unsigned s_swapFrame = 0;
        unsigned s_installedAge = 0;

        /* Documents of the title, in the order of qextOpenLegal. */
        constexpr const char *kLegal[] = { "important", "ipnotices", "support" };
        enum FaderStep { FaderIdle, FaderIn, FaderOut };
        FaderStep s_fader = FaderIdle;
        unsigned s_faderFrame = 0;
        constexpr int kTransfer = 3;
        int s_behind = -1;         /* what opens after FaderIn: index in kLegal, or kTransfer */
        bool s_hasData = false;    /* there is something to delete */

        float s_okLeft = 0.0f, s_backLeft = 0.0f; /* touch areas of the hints */

        /* ---- loading ---- */

        void ReadSounds(const JxDoc &d, int obj, Sounds &out)
        {
            const int o = Jx::ObjGet(d, obj, "sounds");
            StrOf(d, o, "cursor", out.cursor[0], kClipName);
            StrOf(d, o, "cursorRepeat", out.cursor[1], kClipName);
            StrOf(d, o, "decide", out.decide, kClipName);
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
            ReadInOut(d, obj, "state", s.state);
            ReadInOut(d, obj, "fader", s.fader);
            ReadInOut(d, obj, "cursor", s.cursor);
            ReadInOut(d, obj, "base", s.base);
            ReadInOut(d, obj, "accent", s.accent);
            ReadInOut(d, obj, "touch", s.touch);
            ReadCurve(d, obj, "decide", s.decide);
            ReadCurve(d, obj, "limitX", s.limitX);
            ReadCurve(d, obj, "limitY", s.limitY);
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

        bool ReadItem(const JxDoc &d, int obj, Item &out)
        {
            static const char *const kTypes[] = { "button", "aside", "text", "card" };
            char word[20];
            StrOf(d, obj, "type", word, sizeof(word));
            int type = 0;
            while (type < 4 && strcmp(word, kTypes[type]) != 0) {
                type++;
            }
            if (type == 4) {
                return false;
            }
            out.type = (ItemType)type;
            StrOf(d, obj, "when", word, sizeof(word));
            out.when = WhenAlways;
            for (int i = 0; i < WhenCount; i++) {
                out.when = strcmp(word, kWhen[i]) == 0 ? (When)i : out.when;
            }
            out.gap = NumOr(d, obj, "gap", -1.0f);
            StrOf(d, obj, out.type == ItemCard ? "title" : "text", out.text, sizeof(out.text));
            StrOf(d, obj, "switch", out.values[0], sizeof(out.values[0]));
            StrOf(d, obj, "switch2", out.values[1], sizeof(out.values[1]));
            StrOf(d, obj, "action", out.action, sizeof(out.action));
            StrOf(d, obj, "prompt", out.prompt, sizeof(out.prompt));
            out.maxLength = (int)NumOr(d, obj, "maxLength", (float)kMaxNameLength);
            out.maxLength = out.maxLength < 1 || out.maxLength > kMaxNameLength ? kMaxNameLength : out.maxLength;
            return true;
        }

        void ReadNav(const JxDoc &d, int obj)
        {
            s.navPitch = NumOr(d, obj, "pitch", 112.0f);
            s.navTextX = NumOr(d, obj, "textX", 64.0f);
            s.navTextSize = (int)NumOr(d, obj, "textSize", 30.0f);
            const int accent = Jx::ObjGet(d, obj, "accent");
            s.accentX = NumOr(d, accent, "x", 26.0f);
            s.accentW = NumOr(d, accent, "w", 6.0f);
            s.accentH = NumOr(d, accent, "h", 86.0f);
            const float delay = NumOr(d, obj, "repeatDelay", 12.0f), period = NumOr(d, obj, "repeatPeriod", 4.0f);
            s.repeatDelay = delay < 1.0f ? 1 : (unsigned)delay;
            s.repeatPeriod = period < 1.0f ? 1 : (unsigned)period;
            ReadSounds(d, obj, s.navSounds);

            const int list = Jx::ObjGet(d, obj, "items");
            for (int i = 0, n = Jx::ArrSize(d, list); i < n && s.pageCount < kMaxPages; i++) {
                const int entry = Jx::ArrAt(d, list, i);
                Page &page = s.pages[s.pageCount++];
                StrOf(d, entry, "text", page.text, sizeof(page.text));
                const int items = Jx::ObjGet(d, entry, "page");
                for (int k = 0, m = Jx::ArrSize(d, items); k < m && page.itemCount < kMaxItems; k++) {
                    Item &item = page.items[page.itemCount];
                    if (ReadItem(d, Jx::ArrAt(d, items, k), item)) {
                        page.itemCount++;
                        page.showsUpdate |= item.when >= WhenUpdate;
                    }
                }
            }
        }

        void ReadHeader(const JxDoc &d, int obj)
        {
            s.iconSize = NumOr(d, obj, "iconSize", 104.0f);
            s.titleX = NumOr(d, obj, "textX", 128.0f);
            s.titleWidth = NumOr(d, obj, "textWidth", 1344.0f);
            s.titleY = NumOr(d, obj, "titleY", 33.0f);
            s.titleSize = (int)NumOr(d, obj, "titleSize", 34.0f);
            s.infoY = NumOr(d, obj, "infoY", 77.0f);
            s.infoSize = (int)NumOr(d, obj, "infoSize", 25.0f);
            s.infoGap = NumOr(d, obj, "infoGap", 16.0f);
            StrOf(d, obj, "versionPrefix", s.versionPrefix, sizeof(s.versionPrefix));
            StrOf(d, obj, "separator", s.separator, sizeof(s.separator));
        }

        void ReadContent(const JxDoc &d, int obj)
        {
            s.buttonHeight = NumOr(d, obj, "buttonHeight", 112.0f);
            s.textX = NumOr(d, obj, "textX", 32.0f);
            s.buttonSize = (int)NumOr(d, obj, "buttonSize", 32.0f);
            s.textSize = (int)NumOr(d, obj, "textSize", 28.0f);
            s.asideSize = (int)NumOr(d, obj, "asideSize", 25.0f);
            const int gaps = Jx::ObjGet(d, obj, "spacing");
            s.top = NumOr(d, gaps, "top", 64.0f);
            s.asideGap = NumOr(d, gaps, "aside", 12.0f);
            s.afterAside = NumOr(d, gaps, "afterAside", 48.0f);
            s.cardGap = NumOr(d, gaps, "card", 64.0f);
            s.textGap = NumOr(d, gaps, "text", 32.0f);
            ReadSounds(d, obj, s.contentSounds);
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
                return; /* a type this version does not know */
            }
            Element &e = s.elements[s.elementCount++];
            e.kind = info->kind;
            e.fades = ReadFades(d, obj);
            e.x = NumOr(d, obj, "x", 0.0f);
            e.y = NumOr(d, obj, "y", 0.0f);
            e.w = NumOr(d, obj, "w", 0.0f);
            e.h = NumOr(d, obj, "h", 0.0f);
            for (int i = 0; i < 5 && info->colors[i]; i++) {
                e.colors[i] = ColorAt(d, obj, info->colors[i]);
            }
            if (e.kind == KindMask) {
                StrOf(d, obj, "alpha", s.maskAlpha, sizeof(s.maskAlpha));
            } else if (e.kind == KindHeader) {
                ReadHeader(d, obj);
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
            return s.nav && s.content && s.pageCount > 0;
        }

        /* ---- state ---- */

        /// @brief Opacity of an element while the screen opens or closes: the product of its fades.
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

        Button Current()
        {
            return { s_page, s_focus };
        }

        /// @brief The cursor leaves its button: it fades out there.
        void Leave()
        {
            if (s_covered) {
                return; /* it is not there */
            }
            for (int i = kMaxLeaving - 1; i > 0; i--) {
                s_leaving[i] = s_leaving[i - 1];
            }
            s_leaving[0] = { Current(), 0 };
        }

        /// @brief Move the cursor, and change the page when the navigation entry is another one.
        void MoveTo(int page, int focus)
        {
            if (Same({ page, focus }, Current())) {
                return;
            }
            Leave();
            s_cursorFrame = 0;
            s_limitX = s_limitY = 0;
            if (page != s_page) {
                /* While the old page still fades out, only its successor changes. */
                if (s_oldPage < 0 || !Running(s.page.out, s_pageFrame + 1)) {
                    s_oldPage = s_page;
                    s_pageFrame = 0;
                }
            }
            s_page = page;
            s_focus = focus;
        }

        void Limit(int x, int y)
        {
            s_limitX = x;
            s_limitY = y;
            s_limitFrame = 0;
        }

        void ResetAnimations()
        {
            for (Leaving &l : s_leaving) {
                l.button = kNoButton;
            }
            s_cursorFrame = s_pageFrame = 0;
            s_oldPage = -1;
            s_decided = s_touched = kNoButton;
            s_touching = s_acting = s_changing = s_swapping = false;
            s_fader = FaderIdle;
            s_limitX = s_limitY = 0;
        }

        void AdvanceAnimations()
        {
            s_frame++;
            s_cursorFrame++;
            s_pageFrame++;
            s_decideFrame++;
            s_touchFrame++;
            s_limitFrame++;
            s_changeFrame++;
            s_stateAge++;
            s_swapFrame++;
            s_installedAge++;
            s_faderFrame++;
            for (Leaving &l : s_leaving) {
                l.frame++;
            }
        }

        const AppRow *Row()
        {
            for (int i = 0; i < s_host->rowCount(); i++) {
                if (s_host->rowAt(i)->tid == s_title) {
                    return s_host->rowAt(i);
                }
            }
            return NULL;
        }

        void ReadDetails()
        {
            s_detailsRead = true;
            for (int i = 0, n = s_host->qextTitleCount(); i < n; i++) {
                if (s_host->qextTitleId(i) == s_title) {
                    if (s_host->qextTitleVersion(i, s_version, sizeof(s_version)) < 0) {
                        s_version[0] = 0;
                    }
                    if (s_host->qextTitlePublisher(i, s_publisher, sizeof(s_publisher)) < 0) {
                        s_publisher[0] = 0;
                    }
                    s_version[sizeof(s_version) - 1] = s_publisher[sizeof(s_publisher) - 1] = 0;
                    return;
                }
            }
        }

        bool Shown(const Item &item, const AppRow *row)
        {
            if (item.when == WhenAlways) {
                return true;
            }
            if (item.when == WhenData || item.when == WhenNoData) {
                return (item.when == WhenData) == s_hasData;
            }
            return item.when >= WhenUpdate ? item.when - WhenUpdate == s_shown : (item.when == WhenInstalled) == s_installed;
        }

        bool FollowsInstalled(const Item &item)
        {
            return item.when == WhenInstalled || item.when == WhenMissing;
        }

        void ReadHasData()
        {
            const int data = s_host->qextTitleData(s_title);
            s_hasData = data < 0 || (data & 1); /* erase::Info of the loader */
        }

        /// @brief Follow whether the software is there: the card can come or go, or a download can end.
        void WatchInstalled()
        {
            if (s_swapping) {
                const bool out = Running(s.state.out, s_swapFrame);
                const bool in = !out && Running(s.state.in, s_swapFrame - (unsigned)LastFrame(s.state.out));
                if (!out && !s_swapped) {
                    s_installed = !s_installed;
                    s_swapped = true;
                    ReadHasData();
                }
                s_swapping = out || in;
                return;
            }
            if (s_installedAge < kInstalledPeriod) {
                return;
            }
            s_installedAge = 0;
            if ((s_host->qextTitleInstalled(s_title) != 0) == s_installed) {
                return;
            }
            s_swapping = true;
            s_swapped = false;
            s_swapFrame = 0;
            if (s_focus >= 0 && FollowsInstalled(s.pages[s_page].items[s_focus])) {
                /* The cursor goes to the first button that stays. */
                s_acting = false;
                int first = -1;
                for (int i = s.pages[s_page].itemCount - 1; i >= 0; i--) {
                    const Item &item = s.pages[s_page].items[i];
                    first = item.type == ItemButton && item.when == WhenAlways ? i : first;
                }
                MoveTo(s_page, first);
            }
        }

        /// @brief Opacity of the items that come or go with the software.
        float SwapFade()
        {
            if (!s_swapping) {
                return 1.0f;
            }
            return Clamp01(!s_swapped ? Eval(s.state.out, (float)s_swapFrame, 0.0f)
                                      : Eval(s.state.in, (float)s_swapFrame - LastFrame(s.state.out), 1.0f));
        }

        /// @brief Follow the update state while its page is open, as stock does once a second.
        void WatchState()
        {
            if (!s.pages[s_page].showsUpdate) {
                s_changing = false;
                s_stateAge = kStatePeriod; /* read it on entry */
                return;
            }
            if (s_changing && !Running(s.state.out, s_changeFrame)) {
                s_shown = s_state < 0 ? 0 : s_state & kStateMask;
                s_changing = Running(s.state.in, s_changeFrame - (unsigned)LastFrame(s.state.out));
            }
            if (s_stateAge < kStatePeriod || s_changing) {
                return;
            }
            const bool entered = s_oldPage != s_page && s_pageFrame <= 1;
            s_stateAge = 0;
            s_state = s_host->qextUpdateState(s_title);
            const int next = s_state < 0 ? 0 : s_state & kStateMask;
            if (next == s_shown) {
                return;
            }
            if (s_shown >= WhenDownloading - WhenUpdate) {
                s_detailsRead = false; /* the version can be a new one */
            }
            if (entered) {
                s_shown = next;
                return;
            }
            s_changing = true;
            s_changeFrame = 0;
            MoveTo(s_page, -1);
            s_acting = false;
        }

        /// @brief Opacity of the page while the update state changes.
        float StateFade()
        {
            if (!s_changing) {
                return 1.0f;
            }
            return Clamp01(Running(s.state.out, s_changeFrame)
                               ? Eval(s.state.out, (float)s_changeFrame, 0.0f)
                               : Eval(s.state.in, (float)s_changeFrame - LastFrame(s.state.out), 1.0f));
        }

        /// @brief The cursor goes to a dialog, or comes back from it.
        void WatchDialog()
        {
            const bool covered = S2Dialog::IsOpen();
            if (covered && !s_covered) {
                Leave();
            } else if (!covered && s_covered) {
                s_cursorFrame = 0;
            }
            s_covered = covered;
        }

        /// @brief Next shown button after (or before) an item.
        /// @return Item index, or -1.
        int NextButton(const AppRow *row, int from, int delta)
        {
            const Page &page = s.pages[s_page];
            for (int i = from + delta; i >= 0 && i < page.itemCount; i += delta) {
                if (page.items[i].type == ItemButton && Shown(page.items[i], row)) {
                    return i;
                }
            }
            return -1;
        }

        /* ---- drawing ---- */

        float s_group = 1.0f; /* opacity of what is being drawn; parts multiply it */

        void SetGroup(float opacity)
        {
            s_group = opacity;
            SetOpacity(opacity);
        }

        /// @brief Opacity of a part that comes with the cursor and fades where the cursor left.
        float CursorPart(const InOut &c, Button button)
        {
            if (CursorHidden()) {
                return 0.0f;
            }
            if (s_phase == PhaseOpen && !s_covered && Same(button, Current())) {
                return Clamp01(Eval(c.in, (float)s_cursorFrame, 1.0f));
            }
            for (const Leaving &l : s_leaving) {
                if (Same(button, l.button)) {
                    return Clamp01(Eval(c.out, (float)l.frame, 0.0f));
                }
            }
            return 0.0f;
        }

        /// @brief Button base below its text.
        void DrawBase(const Box &b, Button button, Rgb color)
        {
            const float opacity = CursorPart(s.base, button);
            if (opacity > 0.0f) {
                SetOpacity(s_group * opacity);
                Nine("btn_base", b.x, b.y, b.w, b.h, color);
                SetOpacity(s_group);
            }
        }

        /// @brief Highlight and cursor line above a button (LCmnBtnPartsOverlay, LCmnBtnPartsCursor).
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

        void DrawHeader(const Element &e, const AppRow *row)
        {
            const Box icon = Snap(e.x, e.y, s.iconSize, s.iconSize);
            const int slot = s_host->iconsSmall(s_title, icon.w);
            if (slot >= 0 && s_host->gfxTexValid(slot)) {
                Picture(slot, icon.x, icon.y, icon.w, icon.w);
            } else {
                Fill(icon.x, icon.y, icon.w, icon.h, Col(e.colors[3]));
                Put("no_icon", Col(e.colors[2]), icon.x, icon.y);
            }

            const float x = e.x + s.titleX, base = e.y + s.titleY + TextDrop(s.titleSize);
            const float width = UiWidth(s.titleSize, row->name);
            if (width <= s.titleWidth) {
                UiText(s.titleSize, row->name, x, base, Col(e.colors[0]));
            } else {
                /* The stock scrolling text: wait 60 frames, scroll by the width plus 2.6 em, repeat. */
                const float gap = 2.6f * (float)s.titleSize, speed = 3.0f * logf((float)s.titleSize / 25.0f + 1.0f);
                const float frame = fmodf((float)s_frame, 60.0f + (width + gap) / speed) - 60.0f;
                ScrollText(s.titleSize, row->name, x, base, s.titleWidth, frame > 0.0f ? frame * speed : 0.0f, gap,
                           Col(e.colors[0]));
            }

            const Rgb sub = Col(e.colors[1]);
            const float y = e.y + s.infoY;
            float pen = x;
            auto part = [&](const char *text) {
                UiLine(s.infoSize, text, pen, y, sub);
                pen += UiWidth(s.infoSize, text) + s.infoGap;
            };
            if (s_version[0]) {
                char version[sizeof(s.versionPrefix) + sizeof(s_version)];
                snprintf(version, sizeof(version), "%s%s", s.versionPrefix, s_version);
                part(version);
            }
            if (s_version[0] && s_publisher[0]) {
                part(s.separator);
            }
            if (s_publisher[0]) {
                part(s_publisher);
            }
        }

        Box NavBox(int index)
        {
            return Snap(s.nav->x, s.nav->y + (float)index * s.navPitch, s.nav->w, s.nav->h);
        }

        void DrawNav(const Element &e)
        {
            for (int i = 0; i < s.pageCount; i++) {
                const float y = e.y + (float)i * s.navPitch, center = y + e.h * 0.5f;
                const bool current = i == s_page;
                DrawBase(NavBox(i), { i, -1 }, Col(e.colors[2]));
                UiLine(s.navTextSize, s.pages[i].text, e.x + s.navTextX, center, Col(e.colors[current ? 1 : 0]));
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
            for (int i = 0; i < s.pageCount; i++) {
                DrawCursor(NavBox(i), { i, -1 });
            }
        }

        /// @brief Place a page's items from top to bottom, and draw or hit-test them.
        /// @param tapY With draw off: the design y to look for.
        /// @return The button at tapY, or -1.
        int Items(const Element &e, const AppRow *row, int pageIndex, bool draw, float tapY)
        {
            const Page &page = s.pages[pageIndex];
            const float textWidth = e.w - 2.0f * s.textX;
            float y = e.y + s.top;
            const Item *previous = NULL;
            Box boxes[kMaxItems];
            unsigned buttons = 0;
            const float group = s_group;
            for (int i = 0; i < page.itemCount; i++) {
                const Item &item = page.items[i];
                if (!Shown(item, row)) {
                    continue;
                }
                SetGroup(FollowsInstalled(item) ? group * SwapFade() : group);
                if (previous) {
                    y += item.gap >= 0.0f ? item.gap
                         : item.type == ItemAside ? s.asideGap
                         : previous->type == ItemCard ? s.cardGap
                         : previous->type == ItemAside ? s.afterAside
                         : item.type != ItemButton || previous->type != ItemButton ? s.textGap : 0.0f;
                }
                if (item.type == ItemButton) {
                    if (!draw && tapY >= y && tapY < y + s.buttonHeight) {
                        return i;
                    }
                    if (draw) {
                        const Box box = Snap(e.x, y, e.w, s.buttonHeight);
                        DrawBase(box, { pageIndex, i }, Col(e.colors[3]));
                        boxes[i] = box;
                        buttons |= 1u << i;
                        /* Buttons that touch share one line (LCmnBtnPartsLine1, 8 narrower than the base). */
                        if (!previous || previous->type != ItemButton) {
                            HLine(e.x + 4.0f, y, e.w - 8.0f, Col(e.colors[2]));
                        }
                        HLine(e.x + 4.0f, y + s.buttonHeight - 1.0f, e.w - 8.0f, Col(e.colors[2]));
                        UiLine(s.buttonSize, item.text, e.x + s.textX, y + s.buttonHeight * 0.5f, Col(e.colors[0]));
                    }
                    y += s.buttonHeight;
                } else if (item.type == ItemCard) {
                    /* LCmnHeader2 80, margin 16, one line, margin 14, and 16 above and below. */
                    const float line = (float)s.textSize * kLineHeight, height = 16.0f + 80.0f + 16.0f + line + 14.0f + 16.0f;
                    if (draw) {
                        const Box box = Snap(e.x + 4.0f, y, e.w - 8.0f, height);
                        const bool switch2 = (s_title >> 56) == 0x04; /* Switch 1 titles start with 01 */
                        Nine("card", box.x, box.y, box.w, box.h, Col(e.colors[4]));
                        UiLine(s.textSize, item.text, e.x + 32.0f, y + 16.0f + 40.0f, Col(e.colors[0]));
                        UiLine(s.textSize, item.values[switch2], e.x + 48.0f, y + 16.0f + 80.0f + 16.0f + line * 0.5f,
                               Col(e.colors[0]));
                    }
                    y += height;
                } else {
                    const bool aside = item.type == ItemAside;
                    y += Paragraph(aside ? s.asideSize : s.textSize, item.text, e.x + s.textX, y, textWidth,
                                   Col(e.colors[aside ? 1 : 0]), draw);
                }
                previous = &item;
            }
            for (int i = 0; i < page.itemCount; i++) {
                if (buttons & (1u << i)) {
                    SetGroup(FollowsInstalled(page.items[i]) ? group * SwapFade() : group);
                    DrawCursor(boxes[i], { pageIndex, i });
                }
            }
            SetGroup(group);
            return -1;
        }

        /// @brief The current page, or the change to it: the old page goes, then the new one comes.
        void DrawContent(const Element &e, const AppRow *row)
        {
            int page = s_page;
            float opacity = 1.0f;
            if (s_oldPage >= 0 && Running(s.page.out, s_pageFrame)) {
                page = s_oldPage;
                opacity = Eval(s.page.out, (float)s_pageFrame, 0.0f);
            } else if (s_oldPage >= 0) {
                opacity = Eval(s.page.in, (float)s_pageFrame - LastFrame(s.page.out), 1.0f);
            }
            if (opacity <= 0.0f) {
                return;
            }
            SetGroup(s_group * Clamp01(opacity) * (s.pages[page].showsUpdate ? StateFade() : 1.0f));
            Items(e, row, page, true, 0.0f);
        }

        void DrawHints(const Element &e)
        {
            float right = e.x;
            const bool live = !S2Dialog::IsOpen();
            Hint(right, e.y, "\xEE\x83\xA0", s.okText, Col(e.colors[0]), live);
            s_okLeft = right + 22.0f; /* halfway between the hints */
            Hint(right, e.y, "\xEE\x83\xA1", s.backText, Col(e.colors[0]), live);
            s_backLeft = right + 22.0f;
        }

        void DrawElement(const Element &e, const AppRow *row)
        {
            const Rgb color = Col(e.colors[0]);
            switch (e.kind) {
                case KindPlate: {
                    const Box b = Snap(e.x, e.y, e.w, e.h);
                    Fill(b.x, b.y, b.w, b.h, color);
                    break;
                }
                case KindHeader:     DrawHeader(e, row); break;
                case KindLine:       HLine(e.x, e.y, e.w, color); break;
                case KindDelimiter:  Put("nav_line", color, Round(e.x / kPx), Round(e.y / kPx)); break;
                case KindNav:        DrawNav(e); break;
                case KindContent:    DrawContent(e, row); break;
                case KindLights:     PlayerLights(e.x, e.y, color, Col(e.colors[1]), Col(e.colors[2])); break;
                case KindController: Controller(e.x, e.y, color); break;
                case KindHints:      DrawHints(e); break;
                case KindFader:
                    if (s_fader != FaderIdle) {
                        const Curve &curve = s_fader == FaderIn ? s.fader.in : s.fader.out;
                        const float last = s_fader == FaderIn ? 1.0f : 0.0f;
                        Fill(0, 0, 1280, 720, color, Clamp01(Eval(curve, (float)s_faderFrame, last)));
                    }
                    break;
                case KindMask:
                case KindUnknown:    break;
            }
        }

        /* ---- input ---- */

        void StartClosing()
        {
            Leave();
            s_phase = PhaseClosing;
            s_frame = 0;
        }

        /// @brief Ask for a new name; the loader stores it and never changes the software itself.
        void Rename(const Item &item, const AppRow *row)
        {
            char name[kMaxNameLength * 4 + 1] = { 0 };
            if (s_host->qextSwkbdShow(row->name, item.prompt, (unsigned)item.maxLength, name, sizeof(name)) < 0) {
                return; /* cancelled */
            }
            const bool ok = name[0] && s_host->qextTitleRename(s_title, name) == 0;
            if (ok) {
                s_host->refreshTitles();
            }
            if (!ok) {
                Play(s_sheet.invalidClip);
            }
        }

        /// @brief Look for an update of the title, or say why that is not possible now.
        void CheckUpdate()
        {
            const int state = s_host->qextUpdateState(s_title);
            if (state < 0) {
                Play(s_sheet.invalidClip);
            } else if (state & kStateNeedSystem) {
                S2Dialog::Open(s_host, "OptCntUpdateWaitSystemUpdateToCommit");
            } else if (state & kStateWaitCommit) {
                S2Dialog::Open(s_host, "OptCntUpdateWaitCommit");
            } else {
                const bool again = (state & kStateMask) == WhenRedownload - WhenUpdate;
                S2Dialog::Open(s_host, again ? "OptCntUpdateCheck" : "OptCntUpdateCheckUpdate");
                s_step = UpdateStart;
            }
        }

        /// @brief One frame of a running check.
        void StepUpdate()
        {
            if (s_step == UpdateStart) {
                /* A cancelled job can need a moment to end before the next one starts. */
                s_step = s_host->qextUpdateStart(s_title, kTaskUpdate) == 0 ? UpdateCheck : UpdateStart;
            } else if (s_step == UpdateCheck) {
                const int job = s_host->qextUpdateJob();
                if (job == kJobRunning) {
                    return;
                }
                s_step = job == kJobFailed ? UpdateError : UpdateIdle;
                s_stateAge = kStatePeriod;
                S2Dialog::Close();
                if (job == kJobLatest) {
                    S2Dialog::Open(s_host, "OptCntUpdateLatest");
                }
            } else if (s_step == UpdateError && !S2Dialog::IsActive()) {
                s_step = UpdateIdle;
                if (s_host->qextUpdateError() == 1) {
                    CheckUpdate();
                }
            }
        }

        void CancelUpdate()
        {
            if (s_step != UpdateIdle) {
                s_step = UpdateIdle;
                s_host->qextUpdateCancel();
            }
        }

        /// @brief Take the screen away at once, with everything it started.
        void Vanish()
        {
            if (s_phase != PhaseClosed) {
                s_phase = PhaseClosed;
                CancelUpdate();
                S2Manage::Drop();
                S2Dialog::Drop();
            }
        }

        /// @return Index in kLegal, or -1.
        int LegalOf(const Item &item)
        {
            for (int i = 0; i < 3; i++) {
                if (strcmp(item.action, kLegal[i]) == 0) {
                    return i;
                }
            }
            return -1;
        }

        void StartFader(FaderStep step)
        {
            s_fader = step;
            s_faderFrame = 0;
        }

        /// @brief Open the document or the transfer once the screen is covered. The menu sleeps until it is closed.
        void StepFader()
        {
            if (s_fader == FaderIn && !Running(s.fader.in, s_faderFrame)) {
                if ((s_behind == kTransfer ? s_host->qextSaveTransfer(s_title) : s_host->qextOpenLegal(s_title, s_behind)) != 0) {
                    Play(s_sheet.invalidClip);
                }
                StartFader(FaderOut);
            } else if (s_fader == FaderOut && !Running(s.fader.out, s_faderFrame)) {
                s_fader = FaderIdle;
            }
        }

        /// @brief Do what the pressed button is for.
        void Act(const Item &item, const AppRow *row)
        {
            if (strcmp(item.action, "rename") == 0) {
                Rename(item, row);
            } else if (strcmp(item.action, "update") == 0) {
                CheckUpdate();
            } else if (LegalOf(item) >= 0) {
                s_behind = LegalOf(item);
                StartFader(FaderIn);
            } else if (strcmp(item.action, "delete") == 0 ? !S2Manage::StartDelete(s_host, s_title)
                                                          : !S2Manage::StartTransfer(s_host, s_title)) {
                Play(s_sheet.invalidClip);
            }
        }

        /// @brief Whether the button does something now.
        bool CanAct(const Item &item)
        {
            static const char *const kAlways[] = { "rename", "delete", "saveTransfer" };
            for (const char *action : kAlways) {
                if (strcmp(item.action, action) == 0) {
                    return true;
                }
            }
            return LegalOf(item) >= 0 || (strcmp(item.action, "update") == 0 && s_state >= 0);
        }

        /// @brief One frame of deleting or of preparing a transfer.
        void StepManage(unsigned long long down, const LayoutTouch *touches, int touchCount)
        {
            switch (S2Manage::Input(s_host, down, touches, touchCount)) {
            case S2Manage::Transfer:
                s_behind = kTransfer;
                StartFader(FaderIn);
                break;
            case S2Manage::Deleted:
                S2Scene::Remove(s_title);
                StartClosing();
                break;
            case S2Manage::Emptied:
                s_host->holdTitles(0);
                StartClosing();
                break;
            default:
                break;
            }
        }

        /// @brief Light up the button with the cursor.
        void Light()
        {
            s_decided = Current();
            s_decideFrame = 0;
        }

        void Decide(const AppRow *row)
        {
            if (s_focus < 0) {
                const int first = NextButton(row, -1, 1);
                if (first >= 0) {
                    Light();
                    MoveTo(s_page, first);
                    Play(s.navSounds.decide);
                } else {
                    Play(s_sheet.invalidClip);
                }
                return;
            }
            const Item &item = s.pages[s_page].items[s_focus];
            if (CanAct(item)) {
                Light();
                s_acting = true;
                Play(s.contentSounds.decide);
            } else {
                Play(s_sheet.invalidClip);
            }
        }

        void Back()
        {
            if (s_focus >= 0) {
                MoveTo(s_page, -1);
                Play(s.cancelClip);
            } else {
                StartClosing();
                Play(s.cancelClip);
            }
        }

        void Move(const AppRow *row, int delta, bool repeat)
        {
            const bool nav = s_focus < 0;
            const int to = nav ? s_page + delta : NextButton(row, s_focus, delta);
            if (to < 0 || (nav && to >= s.pageCount)) {
                if (!repeat) {
                    Limit(0, delta);
                    Play(s_sheet.limitClip);
                }
                return;
            }
            nav ? MoveTo(to, -1) : MoveTo(s_page, to);
            Play((nav ? s.navSounds : s.contentSounds).cursor[repeat]);
        }

        /// @brief The button at a point, or kNoButton.
        Button ButtonAt(const AppRow *row, float x, float y)
        {
            const Element &nav = *s.nav, &content = *s.content;
            if (x >= nav.x && x < nav.x + nav.w && y >= nav.y) {
                const int page = (int)((y - nav.y) / s.navPitch);
                if (page < s.pageCount) {
                    return { page, -1 };
                }
            } else if (x >= content.x && x < content.x + content.w) {
                const int item = Items(content, row, s_page, false, y);
                if (item >= 0) {
                    return { s_page, item };
                }
            }
            return kNoButton;
        }

        /// @brief Light up the button below a finger until the finger leaves it.
        void TrackTouch(const AppRow *row, const LayoutTouch *touches, int count)
        {
            const LayoutTouch *t = NULL;
            for (int i = 0; touches && i < count; i++) {
                if (touches[i].phase == kLayoutTouchDown && !s_touching) {
                    const Button button = ButtonAt(row, touches[i].x, touches[i].y);
                    if (button.page >= 0) {
                        s_touched = button;
                        s_touching = true;
                        s_touchFrame = 0;
                        s_finger = touches[i].fingerId;
                        Play(s_sheet.touchClip);
                    }
                }
                if (s_touching && touches[i].fingerId == s_finger) {
                    t = &touches[i];
                }
            }
            if (s_touching && (!t || t->phase == kLayoutTouchUp || !Same(ButtonAt(row, t->x, t->y), s_touched))) {
                if (t && t->phase != kLayoutTouchUp) {
                    Play(Cue().untouch);
                }
                s_touching = false;
                s_touchFrame = 0;
            }
        }

        void Tap(const AppRow *row, float x, float y)
        {
            const Button button = ButtonAt(row, x, y);
            if (button.page >= 0) {
                MoveTo(button.page, button.item);
                if (button.item >= 0) {
                    Decide(row);
                }
                return;
            }
            if (s.hints && fabsf(y - s.hints->y) <= 44.0f && x <= s.hints->x + 40.0f) {
                if (x >= s_okLeft) {
                    Decide(row);
                } else if (x >= s_backLeft) {
                    Back();
                }
            }
        }

    } // namespace

    bool Load(const char *packDir)
    {
        memset(&s, 0, sizeof(s));
        s_phase = PhaseClosed;
        s_prepared = false;
        return S2Kit::Load(s_sheet, packDir, "options", ReadScreen);
    }

    void Unload(const MenuHostApi *host)
    {
        s_phase = PhaseClosed;
        S2Kit::Unload(s_sheet, host);
    }

    bool Open(const MenuHostApi *host, u64 titleId)
    {
        if (!titleId || !Begin(s_sheet, host)) {
            return false;
        }
        s_title = titleId;
        s_detailsRead = false;
        s_version[0] = s_publisher[0] = 0;
        s_page = 0;
        s_focus = -1;
        s_step = UpdateIdle;
        s_state = -1;
        s_shown = 0;
        s_stateAge = kStatePeriod;
        s_covered = false;
        s_installed = host->qextTitleInstalled(titleId) != 0;
        s_installedAge = 0;
        s_host = host;
        ReadHasData();
        s_frame = 0;
        ResetAnimations();
        s_repeat.Reset();
        s_phase = PhaseOpen;
        return true;
    }

    void Close()
    {
        Vanish();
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
            s_prepared = true; /* upload early, before icons use the memory; Open tries again */
            Begin(s_sheet, host);
        }
        if (s_phase == PhaseClosed) {
            return;
        }
        const AppRow *row = Row();
        if (!row || !Begin(s_sheet, host)) {
            Vanish(); /* the title is gone */
            return;
        }
        AdvanceAnimations();
        if (s_phase == PhaseOpen) {
            if (!S2Manage::IsActive()) {
                WatchState();
                WatchInstalled();
            }
            WatchDialog();
        }
        if (!s_detailsRead) {
            ReadDetails();
        }
        if (s_phase == PhaseClosing && Closed()) {
            s_phase = PhaseClosed;
            return;
        }
        if (s_focus >= 0 && !Shown(s.pages[s_page].items[s_focus], row)) {
            s_focus = -1;
        }

        for (int i = 0; i < s.elementCount; i++) {
            const Element &e = s.elements[i];
            SetGroup(FadeOf(e));
            if (e.kind == KindMask) {
                Fill(0, 0, 1280, 720, Col(e.colors[0]), AlphaLevel(s.maskAlpha));
            } else {
                DrawElement(e, row);
            }
        }
        SetGroup(1.0f);
    }

    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        if (s_phase == PhaseOpen) {
            StepUpdate();
        }
        if (S2Manage::IsActive()) {
            StepManage(down, touches, touchCount);
            return;
        }
        if (S2Dialog::IsActive()) {
            if (S2Dialog::Input(host, down, touches, touchCount)) {
                CancelUpdate(); /* only the dialogs of a running check find something to cancel */
            }
            return;
        }
        float x = 0.0f, y = 0.0f;
        const bool tapped = host->takeTap(&x, &y) != 0;
        const AppRow *row = Row();
        if (s_phase != PhaseOpen || !row || !Begin(s_sheet, host)) {
            return;
        }
        StepFader();
        if (s_step != UpdateIdle || s_fader != FaderIdle) {
            return;
        }
        if (s_acting) {
            if (!Running(s.decide, s_decideFrame + 1)) {
                s_acting = false;
                if (s_focus >= 0) {
                    Act(s.pages[s_page].items[s_focus], row);
                }
            }
            return;
        }
        TrackTouch(row, touches, touchCount);
        if (tapped) {
            Tap(row, x, y);
            return;
        }
        if (down & HidNpadButton_A) {
            Decide(row);
            return;
        }
        if (down & HidNpadButton_B) {
            Back();
            return;
        }

        u64 moves = down;
        RepeatSpec repeat;
        repeat.holdFrames = s.repeatDelay - 1;
        repeat.period = s.repeatPeriod;
        s_repeat.Poll(moves, held, HidNpadButton_AnyUp | HidNpadButton_AnyDown, repeat);
        if (moves & HidNpadButton_AnyUp) {
            Move(row, -1, !(down & HidNpadButton_AnyUp));
        } else if (moves & HidNpadButton_AnyDown) {
            Move(row, 1, !(down & HidNpadButton_AnyDown));
        } else if (down & HidNpadButton_AnyRight) {
            const int first = s_focus < 0 ? NextButton(row, -1, 1) : -1;
            if (first >= 0) {
                MoveTo(s_page, first);
                Play(s.contentSounds.cursor[0]);
            } else {
                Limit(1, 0);
                Play(s_sheet.limitClip);
            }
        } else if (down & HidNpadButton_AnyLeft) {
            if (s_focus >= 0) {
                MoveTo(s_page, -1);
                Play(s.navSounds.cursor[0]);
            } else {
                Limit(-1, 0);
                Play(s_sheet.limitClip);
            }
        }
    }

} /* namespace S2Options */
