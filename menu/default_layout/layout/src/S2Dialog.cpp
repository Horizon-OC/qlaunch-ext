/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Dialog.hpp"
#include "S2Kit.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace S2Dialog {

    using namespace S2Kit;

    namespace {

        constexpr int kMaxDialogs = 160;
        constexpr int kMaxButtons = 4;

        /* Left and right share the bottom row; the others have a row of their own. */
        enum Kind { KindBottom, KindLeft, KindRight, KindOption, KindCheck, KindEx, KindTop };
        enum Content { ContentText, ContentLoading, ContentProgress, ContentIcon, ContentNetwork };

        struct Button {
            char name[16];
            char text[48];
            Kind kind;
        };

        struct Dialog {
            char name[64];
            char text[320];
            char aside[400];
            float textHeight; /* the text is centred in it; 0 follows the text */
            Content content;
            bool dynamic; /* the text comes from SetMessage */
            Button buttons[kMaxButtons];
            int buttonCount;
            int defaultButton, cancelButton; /* cancel: what B presses, or -1 */
            bool cursor;                     /* false: the cursor appears with the first press */
        };

        /* NetDlgCntTest: design units, x from the dialog's centre. */
        struct Network {
            static constexpr int kDots = 13;
            float top, graphic, bottom; /* dialog top to the icons, icons to the text, text to the button */
            float console, ap, internet, left, right;
            float wiredConsole, wiredInternet, wiredRight;
            float consoleSize, apSize, internetSize, markSize;
            float labelY;
            int labelSize;
            char consoleText[32], apText[48], internetText[32];
            float dot, dots[kDots];
            int dotCount, dotFirst, dotStep, dotLoop;
            int accent, main;
            char success[96], failure[160], signIn[96], doneText[24];
            Curve dotAlpha, dotScale, dotsOut, markAlpha, markScale;
            Curve textOutAlpha, textOutScale, textInAlpha, textInScale, tall, textHeight;
        };

        struct Screen {
            Network net;
            int maskColor;
            char maskAlpha[24];

            bool window; /* the layout has the dialog element */
            float x, y, w, minHeight, maxHeight; /* x, y: centre */
            int color, textColor, lineColor, buttonColor, focusColor;
            int textSize, buttonSize;
            float textWidth, margin, buttonHeight;
            float loadingSize, loadingGap;
            int loadingFrames; /* one turn */
            int asideSize, asideColor;
            float optionHeight;

            struct {
                float size, textWidth;
                int color; /* while the title has no picture */
            } icon;
            struct {
                float gap, rowHeight, w, h, iconSize, sideGap;
                int color, fillColor, textSize;
                char percent[8], paused[24], hour[24], hours[24], minute[32], minutes[32];
            } progress;
            struct {
                float w, h, above, below, contentMargin;
                int color, textSize;
            } ex;
            struct {
                float size, gap;
                int color, lineColor, checkedColor, markColor, shadeColor, textSize;
                char shadeAlpha[24];
            } check;

            char openClip[kClipName], moveClip[kClipName], decideClip[kClipName], cancelClip[kClipName];
            char checkClip[kClipName], uncheckClip[kClipName];
            unsigned openDelay;
            InOut mask, box, content; /* opening and closing */
            Curve loading;            /* the icon comes in */
            InOut turn, time, mark;   /* the progress bar's icon and text, and the check */
            InOut cursor, base, touch;
            Curve decide, limitX, limitY;

            Dialog dialogs[kMaxDialogs];
            int dialogCount;
        };

        Screen s;
        char s_message[320];
        Sheet s_sheet = {};
        const MenuHostApi *s_host = NULL;

        enum Phase { PhaseClosed, PhaseOpen, PhaseClosing };
        Phase s_phase = PhaseClosed;
        bool s_prepared = false;    /* the picture's upload was tried */
        unsigned s_frame = 0;       /* since the phase began */
        const Dialog *s_dialog = NULL, *s_next = NULL;
        NetStage s_netStage = NetJoining;
        bool s_netWired = false;
        unsigned s_netFrame = 0;                               /* since the dots began */
        unsigned s_leftFrame = 0, s_rightFrame = 0;            /* since that half changed */
        unsigned s_resultFrame = 0;                            /* since the result came in */
        bool s_closeWanted = false;
        bool s_expect = false;      /* another dialog will follow */
        bool s_maskHeld = false;    /* this dialog replaced another one */
        int s_focus = -1;           /* button with the cursor */
        int s_last = -1;            /* the one that had it before */
        int s_column = 0;           /* kind of the last button in the bottom row */
        unsigned s_cursorFrame = 0; /* since that changed */
        int s_pressed = -1;
        unsigned s_decideFrame = 0;
        bool s_checked = false;
        unsigned s_checkFrame = 0;

        struct Progress { float percent; Status status; int minutes; };
        Progress s_progress = { 0.0f, StatusNone, 0 };
        u64 s_title = 0; /* whose icon is shown */
        Status s_status = StatusNone, s_oldStatus = StatusNone; /* text on screen, and the one that fades out */
        unsigned s_statusFrame = 0;
        bool s_icon = true;
        unsigned s_iconFrame = 0;
        bool s_touching = false;
        int s_touched = -1; /* button under the last touch */
        int s_finger = 0;
        unsigned s_touchFrame = 0;
        int s_limitX = 0, s_limitY = 0; /* direction of the bounce */
        unsigned s_limitFrame = 0;

        /* ---- loading ---- */

        void ReadWindow(const JxDoc &d, int obj)
        {
            s.window = true;
            s.x = NumOr(d, obj, "x", 960.0f);
            s.y = NumOr(d, obj, "y", 540.0f);
            s.w = NumOr(d, obj, "w", 1072.0f);
            s.minHeight = NumOr(d, obj, "minHeight", 424.0f);
            s.maxHeight = NumOr(d, obj, "maxHeight", 900.0f);
            s.color = ColorAt(d, obj, "color");
            s.textColor = ColorAt(d, obj, "textColor");
            s.lineColor = ColorAt(d, obj, "lineColor");
            s.buttonColor = ColorAt(d, obj, "buttonColor");
            s.focusColor = ColorAt(d, obj, "focusColor");
            s.textSize = (int)NumOr(d, obj, "textSize", 29.0f);
            s.textWidth = NumOr(d, obj, "textWidth", 880.0f);
            s.margin = NumOr(d, obj, "margin", 48.0f);
            s.buttonHeight = NumOr(d, obj, "buttonHeight", 112.0f);
            s.buttonSize = (int)NumOr(d, obj, "buttonSize", 30.0f);
            const int icon = Jx::ObjGet(d, obj, "loading");
            s.loadingSize = NumOr(d, icon, "size", 80.0f);
            s.loadingGap = NumOr(d, icon, "gap", 32.0f);
            s.loadingFrames = (int)NumOr(d, icon, "turnFrames", 80.0f);
            s.loadingFrames = s.loadingFrames < 1 ? 1 : s.loadingFrames;
            s.asideSize = (int)NumOr(d, obj, "asideSize", 25.0f);
            s.asideColor = ColorAt(d, obj, "asideColor");
            s.optionHeight = NumOr(d, obj, "optionHeight", 128.0f);

            const int title = Jx::ObjGet(d, obj, "icon");
            s.icon.size = NumOr(d, title, "size", 276.0f);
            s.icon.textWidth = NumOr(d, title, "textWidth", 554.0f);
            s.icon.color = ColorAt(d, title, "color");

            const int bar = Jx::ObjGet(d, obj, "progress"), texts = Jx::ObjGet(d, bar, "texts");
            s.progress.gap = NumOr(d, bar, "gap", 32.0f);
            s.progress.w = NumOr(d, bar, "w", 600.0f);
            s.progress.h = NumOr(d, bar, "h", 12.0f);
            s.progress.iconSize = NumOr(d, bar, "iconSize", 48.0f);
            s.progress.sideGap = NumOr(d, bar, "sideGap", 12.0f);
            s.progress.rowHeight = NumOr(d, bar, "rowHeight", 76.0f);
            s.progress.textSize = (int)NumOr(d, bar, "textSize", 26.0f);
            s.progress.color = ColorAt(d, bar, "color");
            s.progress.fillColor = ColorAt(d, bar, "fillColor");
            StrOf(d, texts, "percent", s.progress.percent, sizeof(s.progress.percent));
            StrOf(d, texts, "paused", s.progress.paused, sizeof(s.progress.paused));
            StrOf(d, texts, "hour", s.progress.hour, sizeof(s.progress.hour));
            StrOf(d, texts, "hours", s.progress.hours, sizeof(s.progress.hours));
            StrOf(d, texts, "minute", s.progress.minute, sizeof(s.progress.minute));
            StrOf(d, texts, "minutes", s.progress.minutes, sizeof(s.progress.minutes));

            const int ex = Jx::ObjGet(d, obj, "exButton");
            s.ex.w = NumOr(d, ex, "w", 624.0f);
            s.ex.h = NumOr(d, ex, "h", 90.0f);
            s.ex.above = NumOr(d, ex, "above", 24.0f);
            s.ex.below = NumOr(d, ex, "below", 28.0f);
            s.ex.contentMargin = NumOr(d, ex, "contentMargin", 14.0f);
            s.ex.textSize = (int)NumOr(d, ex, "textSize", 28.0f);
            s.ex.color = ColorAt(d, ex, "color");

            const int check = Jx::ObjGet(d, obj, "check");
            s.check.size = NumOr(d, check, "size", 48.0f);
            s.check.gap = NumOr(d, check, "gap", 32.0f);
            s.check.textSize = (int)NumOr(d, check, "textSize", 28.0f);
            s.check.color = ColorAt(d, check, "color");
            s.check.lineColor = ColorAt(d, check, "lineColor");
            s.check.checkedColor = ColorAt(d, check, "checkedColor");
            s.check.markColor = ColorAt(d, check, "markColor");
            s.check.shadeColor = ColorAt(d, check, "shadeColor");
            StrOf(d, check, "shadeAlpha", s.check.shadeAlpha, sizeof(s.check.shadeAlpha));
        }

        void ReadNetwork(const JxDoc &d, int obj)
        {
            Network &n = s.net;
            n.top = NumOr(d, obj, "top", 100.0f);
            n.graphic = NumOr(d, obj, "graphic", 100.0f);
            n.bottom = NumOr(d, obj, "bottom", 48.0f);
            const int console = Jx::ObjGet(d, obj, "console"), ap = Jx::ObjGet(d, obj, "ap");
            const int internet = Jx::ObjGet(d, obj, "internet"), wired = Jx::ObjGet(d, obj, "wired");
            n.console = NumOr(d, console, "x", -366.0f);
            n.consoleSize = NumOr(d, console, "size", 136.0f);
            StrOf(d, console, "text", n.consoleText, sizeof(n.consoleText));
            n.ap = NumOr(d, ap, "x", 0.0f);
            n.apSize = NumOr(d, ap, "size", 94.0f);
            StrOf(d, ap, "text", n.apText, sizeof(n.apText));
            n.internet = NumOr(d, internet, "x", 366.0f);
            n.internetSize = NumOr(d, internet, "size", 104.0f);
            StrOf(d, internet, "text", n.internetText, sizeof(n.internetText));
            n.left = NumOr(d, obj, "leftX", -170.0f);
            n.right = NumOr(d, obj, "rightX", 176.0f);
            n.wiredConsole = NumOr(d, wired, "console", -240.0f);
            n.wiredInternet = NumOr(d, wired, "internet", 240.0f);
            n.wiredRight = NumOr(d, wired, "right", 0.0f);
            n.markSize = NumOr(d, obj, "markSize", 72.0f);
            n.labelY = NumOr(d, obj, "labelY", 56.0f);
            n.labelSize = (int)NumOr(d, obj, "labelSize", 25.0f);
            n.accent = ColorAt(d, obj, "accent");
            n.main = ColorAt(d, obj, "main");

            const int dots = Jx::ObjGet(d, obj, "dots"), list = Jx::ObjGet(d, dots, "x");
            n.dot = NumOr(d, dots, "size", 20.0f);
            n.dotFirst = (int)NumOr(d, dots, "first", -15.0f);
            n.dotStep = (int)NumOr(d, dots, "step", 4.0f);
            n.dotLoop = (int)NumOr(d, dots, "loop", 40.0f);
            n.dotLoop = n.dotLoop < 1 ? 1 : n.dotLoop;
            n.dotCount = 0;
            for (int i = 0, count = Jx::ArrSize(d, list); i < count && i < Network::kDots; i++) {
                n.dots[n.dotCount++] = NumAt(d, Jx::ArrAt(d, list, i), 0.0f);
            }

            const int texts = Jx::ObjGet(d, obj, "texts");
            StrOf(d, texts, "success", n.success, sizeof(n.success));
            StrOf(d, texts, "failure", n.failure, sizeof(n.failure));
            StrOf(d, texts, "signIn", n.signIn, sizeof(n.signIn));
            StrOf(d, texts, "done", n.doneText, sizeof(n.doneText));

            const int anims = Jx::ObjGet(d, obj, "animations");
            ReadCurve(d, anims, "dotAlpha", n.dotAlpha);
            ReadCurve(d, anims, "dotScale", n.dotScale);
            ReadCurve(d, anims, "dotsOut", n.dotsOut);
            ReadCurve(d, anims, "markAlpha", n.markAlpha);
            ReadCurve(d, anims, "markScale", n.markScale);
            ReadCurve(d, anims, "textOutAlpha", n.textOutAlpha);
            ReadCurve(d, anims, "textOutScale", n.textOutScale);
            ReadCurve(d, anims, "textInAlpha", n.textInAlpha);
            ReadCurve(d, anims, "textInScale", n.textInScale);
            ReadCurve(d, anims, "textHeight", n.textHeight);
            ReadCurve(d, anims, "tall", n.tall);
        }

        Kind KindOf(const char *name)
        {
            static const char *const kNames[] = { "bottom", "left", "right", "option", "check", "ex", "top" };
            for (int i = 0; i < (int)(sizeof(kNames) / sizeof(kNames[0])); i++) {
                if (strcmp(name, kNames[i]) == 0) {
                    return (Kind)i;
                }
            }
            return KindBottom;
        }

        void ReadDialog(const JxDoc &d, int obj)
        {
            Dialog &out = s.dialogs[s.dialogCount++];
            StrOf(d, obj, "name", out.name, sizeof(out.name));
            StrOf(d, obj, "text", out.text, sizeof(out.text));
            StrOf(d, obj, "aside", out.aside, sizeof(out.aside));
            out.textHeight = NumOr(d, obj, "textHeight", 0.0f);
            out.dynamic = Jx::IsTrue(d, Jx::ObjGet(d, obj, "dynamic"));
            char word[16];
            StrOf(d, obj, "content", word, sizeof(word));
            out.content = strcmp(word, "loading") == 0 ? ContentLoading
                          : strcmp(word, "progress") == 0 ? ContentProgress
                          : strcmp(word, "icon") == 0 ? ContentIcon
                          : strcmp(word, "network") == 0 ? ContentNetwork : ContentText;
            const int cursor = Jx::ObjGet(d, obj, "cursor");
            out.cursor = cursor < 0 || Jx::IsTrue(d, cursor);

            const int list = Jx::ObjGet(d, obj, "buttons");
            out.defaultButton = out.cancelButton = -1;
            for (int i = 0, n = Jx::ArrSize(d, list); i < n && i < kMaxButtons; i++) {
                const int entry = Jx::ArrAt(d, list, i);
                Button &button = out.buttons[out.buttonCount++];
                StrOf(d, entry, "name", button.name, sizeof(button.name));
                StrOf(d, entry, "text", button.text, sizeof(button.text));
                StrOf(d, entry, "kind", word, sizeof(word));
                button.kind = KindOf(word);
                if (Jx::IsTrue(d, Jx::ObjGet(d, entry, "default"))) {
                    out.defaultButton = i;
                }
                if (Jx::IsTrue(d, Jx::ObjGet(d, entry, "cancel"))) {
                    out.cancelButton = i;
                }
            }
            if (out.defaultButton < 0) {
                out.defaultButton = out.buttonCount - 1;
            }
        }

        bool ReadScreen(const JxDoc &d)
        {
            const int sounds = Jx::ObjGet(d, 0, "sounds");
            StrOf(d, sounds, "open", s.openClip, kClipName);
            s.openDelay = (unsigned)NumOr(d, sounds, "openDelay", 10.0f);
            StrOf(d, sounds, "move", s.moveClip, kClipName);
            StrOf(d, sounds, "decide", s.decideClip, kClipName);
            StrOf(d, sounds, "cancel", s.cancelClip, kClipName);
            StrOf(d, sounds, "check", s.checkClip, kClipName);
            StrOf(d, sounds, "uncheck", s.uncheckClip, kClipName);

            const int obj = Jx::ObjGet(d, 0, "animations");
            ReadInOut(d, obj, "mask", s.mask);
            ReadInOut(d, obj, "window", s.box);
            ReadInOut(d, obj, "content", s.content);
            ReadCurve(d, obj, "loading", s.loading);
            ReadInOut(d, obj, "icon", s.turn);
            ReadInOut(d, obj, "time", s.time);
            ReadInOut(d, obj, "check", s.mark);
            ReadInOut(d, obj, "cursor", s.cursor);
            ReadInOut(d, obj, "base", s.base);
            ReadInOut(d, obj, "touch", s.touch);
            ReadCurve(d, obj, "decide", s.decide);
            ReadCurve(d, obj, "limitX", s.limitX);
            ReadCurve(d, obj, "limitY", s.limitY);

            const int elements = Jx::ObjGet(d, 0, "elements");
            for (int i = 0, n = Jx::ArrSize(d, elements); i < n; i++) {
                const int entry = Jx::ArrAt(d, elements, i);
                char type[20];
                StrOf(d, entry, "type", type, sizeof(type));
                if (strcmp(type, "mask") == 0) {
                    s.maskColor = ColorAt(d, entry, "color");
                    StrOf(d, entry, "alpha", s.maskAlpha, sizeof(s.maskAlpha));
                } else if (strcmp(type, "dialog") == 0) {
                    ReadWindow(d, entry);
                } else if (strcmp(type, "network") == 0) {
                    ReadNetwork(d, entry);
                }
            }
            const int list = Jx::ObjGet(d, 0, "dialogs");
            for (int i = 0, n = Jx::ArrSize(d, list); i < n && s.dialogCount < kMaxDialogs; i++) {
                ReadDialog(d, Jx::ArrAt(d, list, i));
            }
            return s.window && s.dialogCount > 0;
        }

        /* ---- state ---- */

        void Show(const Dialog *dialog, bool maskHeld)
        {
            s_dialog = dialog;
            s_next = NULL;
            s_expect = false;
            s_phase = PhaseOpen;
            s_frame = 0;
            s_maskHeld = maskHeld;
            s_closeWanted = false;
            s_focus = dialog->cursor ? dialog->defaultButton : -1;
            s_last = s_pressed = s_touched = -1;
            s_column = s_focus >= 0 ? dialog->buttons[s_focus].kind : KindRight;
            s_cursorFrame = 0;
            s_touching = false;
            s_checked = false;
            s_checkFrame = 1000;
            s_limitX = s_limitY = 0;
            s_status = s_progress.status;
            s_oldStatus = StatusNone;
            s_statusFrame = 0;
            s_icon = s_status != StatusPaused;
            s_iconFrame = 1000;
        }

        float Longest(const Curve &a, const Curve &b, const Curve &c)
        {
            return fmaxf(LastFrame(a), fmaxf(LastFrame(b), LastFrame(c)));
        }

        bool Opened()
        {
            return (float)s_frame >= Longest(s.mask.in, s.box.in, s.content.in);
        }

        void Focus(int button)
        {
            if (button != s_focus) {
                s_last = s_focus;
                s_focus = button;
                s_cursorFrame = 0;
                s_limitX = s_limitY = 0;
                if (button >= 0 && (s_dialog->buttons[button].kind == KindLeft || s_dialog->buttons[button].kind == KindRight)) {
                    s_column = s_dialog->buttons[button].kind;
                }
            }
        }

        void StartClosing()
        {
            s_phase = PhaseClosing;
            s_frame = 0;
            Focus(-1);
        }

        float Fade(const InOut &c)
        {
            return Clamp01(s_phase == PhaseClosing ? Eval(c.out, (float)s_frame, 0.0f) : Eval(c.in, (float)s_frame, 1.0f));
        }

        /// @brief The mask stays while one dialog replaces another.
        float MaskFade()
        {
            return (s_phase == PhaseClosing ? s_next || s_expect : s_maskHeld) ? 1.0f : Fade(s.mask);
        }

        float CursorPart(const InOut &c, int button)
        {
            if (CursorHidden()) {
                return 0.0f;
            }
            return Clamp01(button == s_focus ? Eval(c.in, (float)s_cursorFrame, 1.0f)
                           : button == s_last ? Eval(c.out, (float)s_cursorFrame, 0.0f) : 0.0f);
        }

        /// @brief Follow the progress that was set; a changed text fades over.
        void StepProgress()
        {
            if (s_progress.status != s_status) {
                s_oldStatus = s_status;
                s_status = s_progress.status;
                s_statusFrame = 0;
            }
            if (s_icon != (s_status != StatusPaused)) {
                s_icon = !s_icon;
                s_iconFrame = 0;
            }
        }

        /* ---- layout and drawing ---- */

        /// @brief The icon of the title at the left edge, and the text in the column next to it.
        float DrawIconText(const Dialog &dialog, float y, bool draw)
        {
            const float left = s.x - s.textWidth * 0.5f, column = left + s.textWidth - s.icon.textWidth;
            const Rgb ink = Col(s.textColor), sub = Col(s.asideColor);
            const float text = Paragraph(s.textSize, dialog.text, column, y, s.icon.textWidth, ink, false);
            const float aside = Paragraph(s.asideSize, dialog.aside, column, y, s.icon.textWidth, sub, false);
            const float height = fmaxf(text + aside, s.icon.size);
            if (draw) {
                const Box box = Snap(left, y + (height - s.icon.size) * 0.5f, s.icon.size, s.icon.size);
                const int slot = s_host->iconsSmall(s_title, box.w);
                if (slot >= 0 && s_host->gfxTexValid(slot)) {
                    Picture(slot, box.x, box.y, box.w, box.h);
                } else {
                    Fill(box.x, box.y, box.w, box.h, Col(s.icon.color));
                }
                y += (height - text - aside) * 0.5f;
                Paragraph(s.textSize, dialog.text, column, y, s.icon.textWidth, ink, true, true);
                Paragraph(s.asideSize, dialog.aside, column, y + text, s.icon.textWidth, sub, true, true);
            }
            return height;
        }

        /// @brief Text and aside, one below the other.
        float DrawTexts(const Dialog &dialog, float y, bool draw)
        {
            if (dialog.content == ContentIcon) {
                return DrawIconText(dialog, y, draw);
            }
            const float left = s.x - s.textWidth * 0.5f;
            const char *const body = dialog.dynamic ? s_message : dialog.text;
            float height = 0.0f;
            if (dialog.textHeight > 0.0f) {
                height = Paragraph(s.textSize, body, left, y, s.textWidth, Col(s.textColor), false);
                y += (dialog.textHeight - height) * 0.5f;
            }
            height = Paragraph(s.textSize, body, left, y, s.textWidth, Col(s.textColor), draw, true);
            height += Paragraph(s.asideSize, dialog.aside, left, y + height, s.textWidth, Col(s.asideColor), draw, true);
            return dialog.textHeight > height ? dialog.textHeight : height;
        }

        /* ---- the connecting dialog ---- */

        bool NetDone() { return s_netStage != NetJoining && s_netStage != NetTesting; }

        const char *NetResult()
        {
            return s_netStage == NetSuccess ? s.net.success : s_netStage == NetNeedsSignIn ? s.net.signIn : s.net.failure;
        }

        /* The text area grows for a result that wraps (ScaleMargin). */
        float NetTextHeight()
        {
            const float low = Eval(s.net.textHeight, 0.0f, 140.0f);
            if (!NetDone() ||
                Paragraph(s.textSize, NetResult(), 0.0f, 0.0f, s.textWidth, Col(s.textColor), false) <
                    (float)s.textSize * kLineHeight * 1.5f) {
                return low;
            }
            return Eval(s.net.tall, (float)s_resultFrame, low);
        }

        void DrawMark(const char *name, float centerX, float centerY, Rgb c, float scale = 1.0f)
        {
            const Sprite *sp = Find(name);
            if (!sp) {
                return;
            }
            const int x = Round(centerX / kPx), y = Round(centerY / kPx);
            SetZoom(scale, (float)x, (float)y);
            Blit(x - sp->w / 2, y - sp->h / 2, sp->w, sp->h, sp->x, sp->y, sp->w, sp->h, c, 1.0f);
            SetZoom(1.0f);
        }

        void DrawDots(float centerX, float centerY, float opacity)
        {
            const Network &n = s.net;
            const Sprite *dot = Find("net_dot");
            if (!dot) {
                return;
            }
            float peak = 0.0f;
            for (int i = 0; i < n.dotScale.count; i++) {
                peak = fmaxf(peak, n.dotScale.keys[i].value);
            }
            const float frame = (float)(s_netFrame % (unsigned)n.dotLoop);
            for (int i = 0; i < n.dotCount; i++) {
                const float t = frame - (float)(n.dotFirst + i * n.dotStep);
                if (t <= 0.0f || t >= LastFrame(n.dotAlpha)) {
                    continue;
                }
                const float zoom = peak > 0.0f ? Eval(n.dotScale, t, 0.0f) / peak : 1.0f;
                const int x = Round((centerX + n.dots[i]) / kPx), y = Round(centerY / kPx);
                SetOpacity(opacity * Clamp01(Eval(n.dotAlpha, t, 0.0f)));
                SetZoom(zoom, (float)x, (float)y);
                Blit(x - dot->w / 2, y - dot->h / 2, dot->w, dot->h, dot->x, dot->y, dot->w, dot->h, Col(n.accent), 1.0f);
                SetZoom(1.0f);
            }
            SetOpacity(opacity);
        }

        /* One half of the way: moving dots, then a check or a cross. */
        void DrawSegment(float centerX, float centerY, bool done, bool failed, unsigned since, float opacity)
        {
            const Network &n = s.net;
            const float dots = done || failed ? Clamp01(Eval(n.dotsOut, (float)since, 0.0f)) : 1.0f;
            if (dots > 0.0f) {
                DrawDots(centerX, centerY, opacity * dots);
            }
            if (done || failed) {
                SetOpacity(opacity * Clamp01(Eval(n.markAlpha, (float)since, 1.0f)));
                DrawMark(done ? "net_check" : "net_ng", centerX, centerY, Col(done ? n.accent : n.main),
                         Eval(n.markScale, (float)since, 1.0f));
                SetOpacity(opacity);
            }
        }

        void DrawStation(const char *sprite, const char *label, float centerX, float centerY, int color)
        {
            DrawMark(sprite, centerX, centerY, Col(color));
            UiLine(s.net.labelSize, label, floorf(centerX - UiWidth(s.net.labelSize, label) * 0.5f),
                   centerY + s.net.labelY, Col(color));
        }

        void DrawNetworkText(const char *text, float centerY, float alpha, float scale, float opacity)
        {
            if (alpha <= 0.0f) {
                return;
            }
            const float left = s.x - s.textWidth * 0.5f;
            const float height = Paragraph(s.textSize, text, left, 0.0f, s.textWidth, Col(s.textColor), false);
            SetOpacity(opacity * Clamp01(alpha));
            SetZoom(scale, floorf(s.x / kPx), floorf(centerY / kPx));
            Paragraph(s.textSize, text, left, centerY - height * 0.5f, s.textWidth, Col(s.textColor), true, true);
            SetZoom(1.0f);
            SetOpacity(opacity);
        }

        void DrawNetwork(const Dialog &dialog, float top, float opacity)
        {
            const Network &n = s.net;
            const float y = top + n.top;
            const bool linked = s_netStage != NetJoining && s_netStage != NetJoinFailed;
            const bool online = s_netStage == NetSuccess;
            const bool offline = s_netStage == NetTestFailed || s_netStage == NetNeedsSignIn;

            DrawStation("net_console", n.consoleText, s.x + (s_netWired ? n.wiredConsole : n.console), y, n.accent);
            if (!s_netWired) {
                DrawSegment(s.x + n.left, y, linked, s_netStage == NetJoinFailed, s_leftFrame, opacity);
                DrawStation("net_ap", n.apText, s.x + n.ap, y, linked && s_leftFrame >= 1 ? n.accent : n.main);
                if (linked) {
                    DrawSegment(s.x + n.right, y, online, offline, s_rightFrame, opacity);
                }
            } else {
                /* The one segment runs through joining and testing. */
                DrawSegment(s.x + n.wiredRight, y, online, offline || s_netStage == NetJoinFailed, s_rightFrame, opacity);
            }
            DrawStation("net_internet", n.internetText, s.x + (s_netWired ? n.wiredInternet : n.internet), y,
                        online && s_rightFrame >= 1 ? n.accent : n.main);

            const float middle = y + n.graphic + NetTextHeight() * 0.5f, t = (float)s_resultFrame;
            if (!NetDone()) {
                DrawNetworkText(dialog.text, middle, 1.0f, 1.0f, opacity);
            } else {
                DrawNetworkText(dialog.text, middle, Eval(n.textOutAlpha, t, 0.0f), Eval(n.textOutScale, t, 1.0f), opacity);
                DrawNetworkText(NetResult(), middle, Eval(n.textInAlpha, t, 1.0f), Eval(n.textInScale, t, 1.0f), opacity);
            }
        }

        const char *ButtonText(const Button &button)
        {
            return s_dialog && s_dialog->content == ContentNetwork && NetDone() ? s.net.doneText : button.text;
        }

        float ContentHeight(const Dialog &dialog)
        {
            const float text = DrawTexts(dialog, 0.0f, false);
            switch (dialog.content) {
            case ContentLoading:
                return text + s.loadingGap + s.loadingSize;
            case ContentProgress:
                return text + s.progress.gap + s.progress.rowHeight + (float)s.progress.textSize * kLineHeight;
            default:
                return text;
            }
        }

        bool HasEx(const Dialog &dialog)
        {
            return dialog.buttonCount > 0 && dialog.buttons[0].kind == KindEx;
        }

        float RowHeight(const Dialog &dialog, int button)
        {
            switch (dialog.buttons[button].kind) {
            case KindEx:
                return s.ex.above + s.ex.h + s.ex.below;
            case KindOption:
                return s.optionHeight;
            case KindLeft:
                return 0.0f; /* the right one counts for both */
            default:
                return s.buttonHeight;
            }
        }

        /// @brief Height of the buttons from this one down.
        float ButtonsHeight(const Dialog &dialog, int from = 0)
        {
            float height = 0.0f;
            for (int i = from; i < dialog.buttonCount; i++) {
                height += RowHeight(dialog, i);
            }
            return height;
        }

        float Height(const Dialog &dialog)
        {
            if (dialog.content == ContentNetwork) {
                return s.net.top + s.net.graphic + NetTextHeight() + s.net.bottom + ButtonsHeight(dialog);
            }
            const float extra = HasEx(dialog) ? s.ex.contentMargin : 0.0f;
            const float height = extra + ContentHeight(dialog) + 2.0f * s.margin + ButtonsHeight(dialog);
            return height < s.minHeight ? s.minHeight : (height > s.maxHeight ? s.maxHeight : height);
        }

        Box ButtonBox(const Dialog &dialog, int button)
        {
            const Kind kind = dialog.buttons[button].kind;
            const float top = s.y + Height(dialog) * 0.5f - ButtonsHeight(dialog, button);
            if (kind == KindEx) {
                return Snap(s.x - s.ex.w * 0.5f, top + s.ex.above, s.ex.w, s.ex.h);
            }
            const float left = kind == KindRight ? s.x : s.x - s.w * 0.5f;
            const float w = kind == KindLeft || kind == KindRight ? s.w * 0.5f : s.w;
            return Snap(left, top, w, kind == KindOption ? s.optionHeight : s.buttonHeight);
        }

        /// @brief The picture has half a turn; the ring is symmetric, so the other half is the same art upside down.
        void DrawLoading(const char *prefix, float centerX, float centerY)
        {
            const int half = s.loadingFrames / 2 > 0 ? s.loadingFrames / 2 : 1;
            const int step = (int)(s_frame % (unsigned)(2 * half));
            char name[20];
            snprintf(name, sizeof(name), "%s_%02d", prefix, step % half);
            const Sprite *sp = Find(name);
            if (sp) {
                const bool turned = step >= half;
                Blit(Round(centerX / kPx) - sp->w / 2, Round(centerY / kPx) - sp->h / 2, sp->w, sp->h,
                     turned ? sp->x + sp->w : sp->x, turned ? sp->y + sp->h : sp->y,
                     turned ? -sp->w : sp->w, turned ? -sp->h : sp->h, Col(s.lineColor), 1.0f);
            }
        }

        void DrawStatus(Status status, float centerY)
        {
            char text[96];
            if (status == StatusPaused) {
                snprintf(text, sizeof(text), "%s", s.progress.paused);
            } else {
                const int hours = s_progress.minutes / 60, minutes = s_progress.minutes % 60;
                int length = 0;
                if (hours > 0) {
                    length = snprintf(text, sizeof(text), "%d%s", hours, hours == 1 ? s.progress.hour : s.progress.hours);
                }
                snprintf(text + length, sizeof(text) - (size_t)length, "%d%s", minutes,
                         minutes == 1 ? s.progress.minute : s.progress.minutes);
            }
            UiLine(s.progress.textSize, text, floorf(s.x - UiWidth(s.progress.textSize, text) * 0.5f), centerY, Col(s.textColor));
        }

        void DrawProgress(float top, float opacity)
        {
            const float middle = top + s.progress.rowHeight * 0.5f, side = s.progress.w * 0.5f + s.progress.sideGap;
            const Box bar = Snap(s.x - s.progress.w * 0.5f, middle - s.progress.h * 0.5f, s.progress.w, s.progress.h);
            Nine("dlg_bar", bar.x, bar.y, bar.w, bar.h, Col(s.progress.color));
            const int fill = Round((float)bar.w * s_progress.percent / 100.0f);
            if (fill > 0) {
                Nine("dlg_bar", bar.x, bar.y, fill < bar.h ? bar.h : fill, bar.h, Col(s.progress.fillColor));
            }
            char text[24];
            snprintf(text, sizeof(text), "%d%s", (int)s_progress.percent, s.progress.percent);
            UiLine(s.progress.textSize, text, s.x + side, middle, Col(s.textColor));

            SetOpacity(opacity * Clamp01(s_icon ? Eval(s.turn.in, (float)s_iconFrame, 1.0f)
                                                : Eval(s.turn.out, (float)s_iconFrame, 0.0f)));
            DrawLoading("loads", s.x - side - s.progress.iconSize * 0.5f, middle);

            const float line = top + s.progress.rowHeight + (float)s.progress.textSize * kLineHeight * 0.5f;
            if (s_oldStatus != StatusNone) {
                SetOpacity(opacity * Clamp01(Eval(s.time.out, (float)s_statusFrame, 0.0f)));
                DrawStatus(s_oldStatus, line);
            }
            if (s_status != StatusNone) {
                /* One text replaces the other at once; the first one waits for its keys. */
                const float skip = s_oldStatus != StatusNone && s.time.in.count > 0 ? s.time.in.keys[0].frame : 0.0f;
                SetOpacity(opacity * Clamp01(Eval(s.time.in, (float)s_statusFrame + skip, 1.0f)));
                DrawStatus(s_status, line);
            }
            SetOpacity(opacity);
        }

        void DrawCheck(float x, float centerY, float opacity)
        {
            const Box b = Snap(x, centerY - s.check.size * 0.5f, s.check.size, s.check.size);
            const float last = LastFrame(s.mark.in);
            if (!s_checked || (float)s_checkFrame < last) {
                Nine("chk", b.x, b.y, b.w, b.h, Col(s.check.color));
                Nine("chk_rim", b.x, b.y, b.w, b.h, Col(s.check.lineColor));
            }
            const float scale = s_checked ? Eval(s.mark.in, (float)s_checkFrame, 1.0f) : Eval(s.mark.out, (float)s_checkFrame, 0.0f);
            if (!s_checked && !Running(s.mark.out, s_checkFrame)) {
                return;
            }
            /* The off state shows below while the mark shrinks away. */
            const float end = LastFrame(s.mark.out);
            SetOpacity(opacity * (s_checked ? 1.0f : Clamp01(1.0f - (float)s_checkFrame / (end > 0.0f ? end : 1.0f))));
            const int w = Round((float)b.w * scale), left = b.x + (b.w - w) / 2, top = b.y + (b.h - w) / 2;
            Nine("chk", left, top, w, w, Col(s.check.checkedColor));
            const Sprite *mark = Find("chk_mark"), *shade = Find("chk_shade");
            if (mark && shade) {
                Blit(left, top, w, w, shade->x, shade->y, shade->w, shade->h, Col(s.check.shadeColor), AlphaLevel(s.check.shadeAlpha));
                Blit(left, top, w, w, mark->x, mark->y, mark->w, mark->h, Col(s.check.markColor), 1.0f);
            }
            SetOpacity(opacity);
        }

        /// @brief Fill a button in the shape it has.
        void FillButton(Kind kind, const Box &b, Rgb c)
        {
            switch (kind) {
            case KindBottom: Nine("dlg_btn", b.x, b.y, b.w, b.h, c); break;
            case KindLeft:   Nine("dlg_btnl", b.x, b.y, b.w, b.h, c); break;
            case KindRight:  Nine("dlg_btnr", b.x, b.y, b.w, b.h, c); break;
            case KindEx:     Nine("dlg_ex", b.x, b.y, b.w, b.h, c); break;
            default:         Fill(b.x, b.y, b.w, b.h, c); break;
            }
        }

        /// @brief The lines between the buttons; the one in focus covers those of the left and right half.
        void DrawLines(const Dialog &dialog, bool split)
        {
            for (int i = 0; i < dialog.buttonCount; i++) {
                const Kind kind = dialog.buttons[i].kind;
                const float top = s.y + Height(dialog) * 0.5f - ButtonsHeight(dialog, i);
                if (split && kind == KindRight) {
                    HLine(s.x - s.w * 0.5f, top, s.w, Col(s.lineColor));
                    VLine(s.x, top, s.buttonHeight, Col(s.lineColor));
                } else if (!split && (kind == KindBottom || kind == KindOption || kind == KindCheck || kind == KindTop)) {
                    HLine(s.x - s.w * 0.5f, top, s.w, Col(s.lineColor));
                }
            }
        }

        void DrawButton(const Dialog &dialog, int index, float opacity)
        {
            const Button &button = dialog.buttons[index];
            const Box b = ButtonBox(dialog, index);
            const float base = CursorPart(s.base, index);
            if (button.kind == KindEx) {
                Nine("dlg_exrim", b.x, b.y, b.w, b.h, Col(s.ex.color), 1.0f - base);
            }
            if (base > 0.0f) {
                SetOpacity(opacity * base);
                FillButton(button.kind, b, Col(s.focusColor));
                SetOpacity(opacity);
            }
            const int size = button.kind == KindEx ? s.ex.textSize : button.kind == KindCheck ? s.check.textSize : s.buttonSize;
            const float left = (float)b.x * kPx, top = s.y + Height(dialog) * 0.5f - ButtonsHeight(dialog, index);
            const float middle = button.kind == KindEx ? top + s.ex.above + s.ex.h * 0.5f
                                 : top + (button.kind == KindOption ? s.optionHeight : s.buttonHeight) * 0.5f;
            const char *const label = ButtonText(button);
            const float width = UiWidth(size, label), mark = button.kind == KindCheck ? s.check.size + s.check.gap : 0.0f;
            const float x = floorf(left + ((float)b.w * kPx - width - mark) * 0.5f);
            if (button.kind == KindCheck) {
                DrawCheck(x, middle, opacity);
            }
            UiLine(size, label, x + mark, middle, Col(s.buttonColor));
        }

        void DrawCursor(const Dialog &dialog, int index, float opacity)
        {
            const Kind kind = dialog.buttons[index].kind;
            const Box b = ButtonBox(dialog, index);
            const float line = CursorPart(s.cursor, index);
            if (index == s_focus) {
                Aim((float)b.x + (float)b.w * 0.5f);
            }
            float light = index == s_pressed ? Eval(s.decide, (float)s_decideFrame, 0.0f) : 0.0f;
            if (index == s_touched) {
                light = fmaxf(light, Eval(s_touching ? s.touch.in : s.touch.out, (float)s_touchFrame, 0.0f));
            }
            if (light > 0.0f) {
                SetOpacity(opacity * Clamp01(light));
                FillButton(kind, b, Highlight());
            }
            if (line > 0.0f) {
                static const char *const kLines[] = { "dlg_line", "dlg_linel", "dlg_liner", "dlg_linem", "dlg_linem", "dlg_lineex", "dlg_linem" };
                const int radius = kind == KindEx ? 11 : 14;
                const int bounceX = index == s_focus || s_focus < 0 ? s_limitX : 0, bounceY = index == s_focus || s_focus < 0 ? s_limitY : 0;
                const int x = b.x - 4 + Round((float)bounceX * Eval(s.limitX, (float)s_limitFrame, 0.0f) / kPx);
                const int y = b.y - 4 + Round((float)bounceY * Eval(s.limitY, (float)s_limitFrame, 0.0f) / kPx);
                char shadow[20];
                snprintf(shadow, sizeof(shadow), "%s_sh", kLines[kind]);
                SetOpacity(opacity * line);
                Shadow(shadow, radius, x, y, b.w + 8, b.h + 8);
                CursorLine(kLines[kind], x, y, b.w + 8, b.h + 8, radius);
            }
            SetOpacity(opacity);
        }

        void DrawWindow(const Dialog &dialog)
        {
            const float height = Height(dialog), top = s.y - height * 0.5f;
            const Box window = Snap(s.x - s.w * 0.5f, top, s.w, height);
            const float opacity = Fade(s.box);
            SetOpacity(opacity);
            Nine("dlg", window.x, window.y, window.w, window.h, Col(s.color));

            const float inner = opacity * Fade(s.content), extra = HasEx(dialog) ? s.ex.contentMargin : 0.0f;
            SetOpacity(inner);
            float y = top + extra + (height - extra - ButtonsHeight(dialog) - ContentHeight(dialog)) * 0.5f;
            if (dialog.content == ContentNetwork) {
                DrawNetwork(dialog, top, inner);
            } else {
                y += DrawTexts(dialog, y, true);
            }
            if (dialog.content == ContentLoading) {
                SetOpacity(s_phase == PhaseOpen ? inner * Clamp01(Eval(s.loading, (float)s_frame, 1.0f)) : inner);
                DrawLoading("load", s.x, y + s.loadingGap + s.loadingSize * 0.5f);
                SetOpacity(inner);
            } else if (dialog.content == ContentProgress) {
                DrawProgress(y + s.progress.gap, inner);
            }
            DrawLines(dialog, true);
            for (int i = 0; i < dialog.buttonCount; i++) {
                DrawButton(dialog, i, inner);
            }
            DrawLines(dialog, false);
            for (int i = 0; i < dialog.buttonCount; i++) {
                if (i != s_focus) {
                    DrawCursor(dialog, i, inner);
                }
            }
            if (s_focus >= 0) {
                DrawCursor(dialog, s_focus, inner);
            }
        }

        /* ---- input ---- */

        void Press(int button, const char *clip)
        {
            s_pressed = button;
            s_decideFrame = 0;
            /* A check box is one of stock's toggle buttons. */
            Play(s_dialog->buttons[button].kind == KindCheck ? Cue().toggleDecide : clip);
            if (s_dialog->buttons[button].kind == KindCheck) {
                s_checked = !s_checked;
                s_checkFrame = 0;
                Play(s_checked ? s.checkClip : s.uncheckClip);
            }
        }

        /// @brief Button at a point in design units, or -1.
        int ButtonAt(float x, float y)
        {
            for (int i = 0; i < s_dialog->buttonCount; i++) {
                const Box b = ButtonBox(*s_dialog, i);
                const float px = x / kPx, py = y / kPx;
                if (px >= (float)b.x && px < (float)(b.x + b.w) && py >= (float)b.y && py < (float)(b.y + b.h)) {
                    return i;
                }
            }
            return -1;
        }

        void TrackTouch(const LayoutTouch *touches, int count)
        {
            const LayoutTouch *t = NULL;
            for (int i = 0; touches && i < count; i++) {
                const int button = ButtonAt(touches[i].x, touches[i].y);
                if (touches[i].phase == kLayoutTouchDown && !s_touching && button >= 0) {
                    s_touching = true;
                    s_touched = button;
                    s_touchFrame = 0;
                    s_finger = touches[i].fingerId;
                    Play(s_sheet.touchClip);
                }
                if (s_touching && touches[i].fingerId == s_finger) {
                    t = &touches[i];
                }
            }
            if (s_touching && (!t || t->phase == kLayoutTouchUp || ButtonAt(t->x, t->y) != s_touched)) {
                if (t && t->phase != kLayoutTouchUp) {
                    Play(Cue().untouch);
                }
                s_touching = false;
                s_touchFrame = 0;
            }
        }

        /// @brief Button next to the one with the cursor, or -1 at the edge.
        int Neighbour(int dx, int dy)
        {
            const Dialog &dialog = *s_dialog;
            const Kind kind = dialog.buttons[s_focus].kind;
            if (dy == 0) {
                const int to = s_focus + dx;
                const bool pair = dx > 0 ? kind == KindLeft : kind == KindRight;
                return pair && to >= 0 && to < dialog.buttonCount ? to : -1;
            }
            int to = s_focus + dy;
            if (dy > 0 && kind == KindLeft) {
                to++;
            } else if (dy < 0 && kind == KindRight) {
                to--;
            }
            if (to < 0 || to >= dialog.buttonCount) {
                return -1;
            }
            /* The bottom row gets the cursor where it was before. */
            return dy > 0 && dialog.buttons[to].kind == KindLeft && s_column == KindRight && to + 1 < dialog.buttonCount ? to + 1 : to;
        }

    } // namespace

    bool Load(const char *packDir)
    {
        memset(&s, 0, sizeof(s));
        Drop();
        s_prepared = false;
        return S2Kit::Load(s_sheet, packDir, "dialogs", ReadScreen);
    }

    void Unload(const MenuHostApi *host)
    {
        Drop();
        S2Kit::Unload(s_sheet, host);
    }

    bool Open(const MenuHostApi *host, const char *name)
    {
        const Dialog *dialog = NULL;
        for (int i = 0; i < s.dialogCount; i++) {
            dialog = strcmp(s.dialogs[i].name, name) == 0 ? &s.dialogs[i] : dialog;
        }
        if (!dialog || !Begin(s_sheet, host)) {
            return false;
        }
        if (s_phase == PhaseClosed) {
            Show(dialog, false);
        } else {
            s_next = dialog;
            s_closeWanted = true;
        }
        return true;
    }

    void SetProgress(float percent, Status status, int minutes)
    {
        s_progress = { percent, status, minutes };
    }

    void ResetNetwork(bool wired)
    {
        s_netStage = NetJoining;
        s_netWired = wired;
        s_netFrame = s_leftFrame = s_rightFrame = s_resultFrame = 0;
    }

    void SetNetwork(NetStage stage)
    {
        const bool wasLinked = s_netStage != NetJoining && s_netStage != NetJoinFailed;
        const bool linked = stage != NetJoining && stage != NetJoinFailed;
        const bool wasDone = NetDone();
        s_netStage = stage;
        if (linked != wasLinked || stage == NetJoinFailed) {
            s_leftFrame = 0;
        }
        if (NetDone() && !wasDone) {
            s_rightFrame = s_resultFrame = 0;
        }
    }

    void SetTitle(u64 titleId)
    {
        s_title = titleId;
    }

    void SetMessage(const char *text)
    {
        snprintf(s_message, sizeof(s_message), "%s", text);
    }

    bool Checked()
    {
        return s_checked;
    }

    void Expect()
    {
        s_expect = true;
    }

    void Close()
    {
        s_next = NULL;
        s_closeWanted = true;
        s_expect = false;
    }

    void Drop()
    {
        s_phase = PhaseClosed;
        s_dialog = s_next = NULL;
        s_expect = false;
    }

    bool IsActive()
    {
        return s_phase != PhaseClosed;
    }

    bool IsOpen()
    {
        return s_phase == PhaseOpen || s_next || s_expect;
    }

    void Draw(const MenuHostApi *host)
    {
        s_host = host;
        if (!s_prepared) {
            s_prepared = true; /* upload early, before icons use the memory; Open tries again */
            Begin(s_sheet, host);
        }
        if (s_phase == PhaseClosed || !Begin(s_sheet, host)) {
            return;
        }
        s_frame++;
        s_cursorFrame++;
        s_decideFrame++;
        s_touchFrame++;
        s_limitFrame++;
        s_checkFrame++;
        s_statusFrame++;
        s_iconFrame++;
        s_netFrame++;
        s_leftFrame++;
        s_rightFrame++;
        s_resultFrame++;
        if (s_phase == PhaseOpen && s_closeWanted && s_pressed < 0 && Opened()) {
            StartClosing();
        } else if (s_phase == PhaseClosing && (float)s_frame >= Longest(s.mask.out, s.box.out, s.content.out)) {
            const Dialog *next = s_next;
            if (next) {
                Show(next, true);
                s_frame = s_cursorFrame = s_statusFrame = 1;
            } else if (!s_expect) {
                Drop();
                return;
            }
        }
        if (s_phase == PhaseOpen && s_frame == s.openDelay) {
            Play(s.openClip);
        }

        StepProgress();
        SetOpacity(MaskFade());
        Fill(0, 0, 1280, 720, Col(s.maskColor), AlphaLevel(s.maskAlpha));
        DrawWindow(*s_dialog);
        SetOpacity(1.0f);
    }

    const char *Input(const MenuHostApi *host, unsigned long long down, const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        float x = 0.0f, y = 0.0f;
        const bool tapped = host->takeTap(&x, &y) != 0;
        if (s_phase != PhaseOpen || !Begin(s_sheet, host)) {
            return NULL;
        }
        if (s_pressed >= 0) {
            if (Running(s.decide, s_decideFrame + 1)) {
                return NULL;
            }
            const Button &button = s_dialog->buttons[s_pressed];
            s_pressed = -1;
            if (button.kind == KindCheck) {
                return NULL;
            }
            const bool done = s_dialog->content == ContentNetwork && NetDone();
            StartClosing();
            return done ? "ok" : button.name;
        }
        if (s_closeWanted || s_dialog->buttonCount == 0) {
            return NULL;
        }

        TrackTouch(touches, touchCount);
        const int touched = tapped ? ButtonAt(x, y) : -1;
        if (touched >= 0) {
            Press(touched, s.decideClip);
            return NULL;
        }
        if ((down & HidNpadButton_B) && s_dialog->cancelButton >= 0) {
            Press(s_dialog->cancelButton, s.cancelClip);
            return NULL;
        }

        const int dx = (down & HidNpadButton_AnyRight ? 1 : 0) - (down & HidNpadButton_AnyLeft ? 1 : 0);
        const int dy = (down & HidNpadButton_AnyDown ? 1 : 0) - (down & HidNpadButton_AnyUp ? 1 : 0);
        if (s_focus < 0) {
            if ((down & HidNpadButton_A) || dx || dy) {
                Focus(s_dialog->defaultButton);
            }
        } else if (down & HidNpadButton_A) {
            Press(s_focus, s.decideClip);
        } else if (dx || dy) {
            const int to = Neighbour(dy ? 0 : dx, dy);
            if (to >= 0) {
                Focus(to);
                Play(s_dialog->buttons[to].kind == KindCheck ? Cue().toggle[0] : s.moveClip);
            } else {
                s_limitX = dy ? 0 : dx;
                s_limitY = dy;
                s_limitFrame = 0;
                Play(s_sheet.limitClip);
            }
        }
        return NULL;
    }


} /* namespace S2Dialog */
