/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Motion.hpp"
#include "S2Users.hpp"
#include "S2Dialog.hpp"
#include "S2Kit.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace S2Users {

    using namespace S2Kit;

    namespace {

        constexpr int kMaxUsers = 8;
        constexpr int kSkip = 100; /* focus on the skip button; the users and then "add" come before */
        constexpr unsigned kRepeatDelay = 24, kRepeatPeriod = 6; /* a held direction, in frames */

        struct Screen {
            int maskColor;
            char maskAlpha[24];

            char header[96], skip[24], okText[24], backText[24];
            int color, textColor, discColor;
            float sheetY, headerY, usersY;
            int headerSize, nameSize, skipSize;
            float tile, gap, picture, pictureDy, nameDy, nameWidth, cursorW, cursorH, pictureCursor;
            float scrollDelay, scrollSpeed, scrollGap;
            float skipRaise, skipY, skipW, skipH;
            float addDisc, addIcon, addW, addCursor, spacer, spacerTight;
            int addColor, addMax;
            char addClip[kClipName], touchClip[kClipName];

            float lineX, lineY, lineW;
            int lineColor;
            float lightsX, lightsY, padX, padY, hintsX, hintsY;
            int onColor, glowColor, offColor, padColor, hintColor;

            char cursorClip[kClipName], repeatClip[kClipName], decideClip[kClipName];
            char limitEdgeClip[kClipName], cancelClip[kClipName], skipClip[kClipName];
            InOut mask, sheet, content, offsetY, cursor;
            Curve decide;
        };

        Screen s;
        Sheet s_sheet = {};
        const MenuHostApi *s_host = NULL;
        enum Phase { PhaseClosed, PhaseOpen, PhaseDeciding, PhaseClosing };
        Phase s_phase = PhaseClosed;
        bool s_prepared = false;
        Frames s_frame = 0;       /* since the phase began */
        bool s_canSkip = false;
        int s_focus = 0;            /* the user with the cursor; Count() is "add", kSkip the skip button */
        int s_last = -1;            /* the one that had it before */
        int s_column = 0;           /* the user to go back to from the skip button */
        Frames s_cursorFrame = 0;
        int s_pressed = -1;
        int s_result = Cancelled;
        Frames s_held = 0;        /* frames a direction has been down */
        float s_scroll = 0.0f, s_wait = 0.0f;

        bool ReadScreen(const JxDoc &d)
        {
            const int sounds = Jx::ObjGet(d, 0, "sounds");
            StrOf(d, sounds, "cursor", s.cursorClip, kClipName);
            StrOf(d, sounds, "cursorRepeat", s.repeatClip, kClipName);
            StrOf(d, sounds, "decide", s.decideClip, kClipName);
            StrOf(d, sounds, "limit", s.limitEdgeClip, kClipName);
            StrOf(d, sounds, "cancel", s.cancelClip, kClipName);
            StrOf(d, sounds, "skip", s.skipClip, kClipName);
            StrOf(d, sounds, "add", s.addClip, kClipName);
            StrOf(d, sounds, "touch", s.touchClip, kClipName);
            const int animations = Jx::ObjGet(d, 0, "animations");
            ReadInOut(d, animations, "mask", s.mask);
            ReadInOut(d, animations, "sheet", s.sheet);
            ReadInOut(d, animations, "content", s.content);
            ReadInOut(d, animations, "offsetY", s.offsetY);
            ReadInOut(d, animations, "cursor", s.cursor);
            ReadCurve(d, animations, "decide", s.decide);

            bool found = false;
            const int elements = Jx::ObjGet(d, 0, "elements");
            for (int i = 0, n = Jx::ArrSize(d, elements); i < n; i++) {
                const int e = Jx::ArrAt(d, elements, i);
                char type[20];
                StrOf(d, e, "type", type, sizeof(type));
                if (strcmp(type, "mask") == 0) {
                    s.maskColor = ColorAt(d, e, "color");
                    StrOf(d, e, "alpha", s.maskAlpha, sizeof(s.maskAlpha));
                } else if (strcmp(type, "userSelect") == 0) {
                    found = true;
                    StrOf(d, e, "header", s.header, sizeof(s.header));
                    StrOf(d, e, "skip", s.skip, sizeof(s.skip));
                    s.color = ColorAt(d, e, "color");
                    s.textColor = ColorAt(d, e, "textColor");
                    s.discColor = ColorAt(d, e, "discColor");
                    s.sheetY = NumOr(d, e, "sheetY", 450.0f);
                    s.headerY = NumOr(d, e, "headerY", 526.0f);
                    s.headerSize = (int)NumOr(d, e, "headerSize", 34.0f);
                    s.usersY = NumOr(d, e, "usersY", 724.0f);
                    s.tile = NumOr(d, e, "tile", 180.0f);
                    s.gap = NumOr(d, e, "gap", 32.0f);
                    s.picture = NumOr(d, e, "picture", 180.0f);
                    s.pictureDy = NumOr(d, e, "pictureDy", -36.0f);
                    s.nameDy = NumOr(d, e, "nameDy", 124.0f);
                    s.nameSize = (int)NumOr(d, e, "nameSize", 32.0f);
                    s.nameWidth = NumOr(d, e, "nameWidth", 194.0f);
                    s.cursorW = NumOr(d, e, "cursorW", 216.0f);
                    s.cursorH = NumOr(d, e, "cursorH", 288.0f);
                    s.pictureCursor = NumOr(d, e, "pictureCursor", 204.0f);
                    s.scrollDelay = NumOr(d, e, "scrollDelay", 60.0f);
                    s.scrollSpeed = NumOr(d, e, "scrollSpeed", 2.4725f);
                    s.scrollGap = NumOr(d, e, "scrollGap", 83.2f);
                    const int add = Jx::ObjGet(d, e, "add");
                    s.addDisc = NumOr(d, add, "disc", 84.0f);
                    s.addIcon = NumOr(d, add, "icon", 64.0f);
                    s.addW = NumOr(d, add, "w", 140.0f);
                    s.addCursor = NumOr(d, add, "cursor", 96.0f);
                    s.addColor = ColorAt(d, add, "color");
                    s.addMax = (int)NumOr(d, add, "max", 8.0f);
                    s.spacer = NumOr(d, add, "spacer", 120.0f);
                    s.spacerTight = NumOr(d, add, "spacerTight", 24.0f);
                    s.skipRaise = NumOr(d, e, "skipRaise", 130.0f);
                    s.skipY = NumOr(d, e, "skipY", 880.0f);
                    s.skipW = NumOr(d, e, "skipW", 360.0f);
                    s.skipH = NumOr(d, e, "skipH", 80.0f);
                    s.skipSize = (int)NumOr(d, e, "skipSize", 32.0f);
                } else if (strcmp(type, "line") == 0) {
                    s.lineX = NumOr(d, e, "x", 30.0f);
                    s.lineY = NumOr(d, e, "y", 968.0f);
                    s.lineW = NumOr(d, e, "w", 1860.0f);
                    s.lineColor = ColorAt(d, e, "color");
                } else if (strcmp(type, "playerLights") == 0) {
                    s.lightsX = NumOr(d, e, "x", 57.0f);
                    s.lightsY = NumOr(d, e, "y", 1020.0f);
                    s.onColor = ColorAt(d, e, "onColor");
                    s.glowColor = ColorAt(d, e, "glowColor");
                    s.offColor = ColorAt(d, e, "offColor");
                } else if (strcmp(type, "controller") == 0) {
                    s.padX = NumOr(d, e, "x", 108.0f);
                    s.padY = NumOr(d, e, "y", 1020.0f);
                    s.padColor = ColorAt(d, e, "color");
                } else if (strcmp(type, "hints") == 0) {
                    s.hintsX = NumOr(d, e, "x", 1823.0f);
                    s.hintsY = NumOr(d, e, "y", 1020.0f);
                    s.hintColor = ColorAt(d, e, "color");
                    const int text = Jx::ObjGet(d, e, "text");
                    StrOf(d, text, "ok", s.okText, sizeof(s.okText));
                    StrOf(d, text, "back", s.backText, sizeof(s.backText));
                }
            }
            return found;
        }

        int Count()
        {
            const int n = s_host->avatarCount();
            return n > kMaxUsers ? kMaxUsers : (n < 0 ? 0 : n);
        }

        /// @brief "Add user" is offered while there is room for one more.
        bool CanAdd()
        {
            return Count() < s.addMax;
        }

        /* A_Users: a spacer that balances it (narrow with one place left), the users, the add button. */
        float Spacer()
        {
            return Count() == s.addMax - 1 ? s.spacerTight : s.spacer;
        }

        float RowWidth()
        {
            const float users = (float)Count() * (s.tile + s.gap) - s.gap;
            return CanAdd() ? Spacer() + s.gap + users + s.gap + s.addW : users;
        }

        /// @brief Centre of a user's tile; the row is centred.
        float TileX(int index)
        {
            const float left = 960.0f - RowWidth() * 0.5f + (CanAdd() ? Spacer() + s.gap : 0.0f);
            return left + s.tile * 0.5f + (float)index * (s.tile + s.gap);
        }

        float AddX()
        {
            return 960.0f + RowWidth() * 0.5f - s.addW * 0.5f;
        }

        /// @brief The last place of the row: "add", or the last user.
        int Last()
        {
            return CanAdd() ? Count() : Count() - 1;
        }

        /// @brief The skip button makes the sheet taller: its header and users are higher.
        float Raise()
        {
            return s_canSkip ? s.skipRaise : 0.0f;
        }

        void Focus(int to)
        {
            if (to != s_focus) {
                s_last = s_focus;
                s_focus = to;
                s_cursorFrame = 0;
                s_scroll = 0.0f;
                s_wait = s.scrollDelay;
            }
        }

        void Answer(int result, const char *clip)
        {
            s_result = result;
            s_frame = 0;
            Play(clip);
            if (result == Cancelled) {
                s_phase = PhaseClosing;
            } else {
                s_phase = PhaseDeciding;
                s_pressed = s_focus;
            }
        }

        void Choose(int index)
        {
            Focus(index);
            if (index == kSkip) {
                Answer(Skipped, s.skipClip);
            } else if (index >= Count()) {
                Answer(AddUser, s.addClip);
            } else {
                Answer(index, s.decideClip);
            }
        }

        void Move(int delta, bool repeat)
        {
            const int to = s_focus + delta;
            if (to >= 0 && to <= Last()) {
                Focus(to);
                Play(repeat ? s.repeatClip : s.cursorClip);
            } else if (!repeat) {
                Play(s.limitEdgeClip);
            }
        }

        float Value(const InOut &c, float closedEnd, float openEnd)
        {
            return s_phase == PhaseClosing ? Eval(c.out, (float)s_frame, closedEnd) : Eval(c.in, (float)s_frame, openEnd);
        }

        /* While the pressed tile flashes, everything stands as it was when open. */
        float Fade(const InOut &c)
        {
            return s_phase == PhaseDeciding ? 1.0f : Clamp01(Value(c, 0.0f, 1.0f));
        }

        float CursorAlpha(int index)
        {
            if (CursorHidden()) {
                return 0.0f;
            }
            const Curve &c = index == s_focus ? s.cursor.in : s.cursor.out;
            return index == s_focus || index == s_last
                ? Clamp01(Eval(c, (float)s_cursorFrame, index == s_focus ? 1.0f : 0.0f)) : 0.0f;
        }

        void Cursor(const char *line, const char *shadow, int radius, const Box &b, float alpha, float opacity, bool round = false)
        {
            if (alpha > 0.0f) {
                SetOpacity(opacity * alpha);
                Shadow(shadow, radius, b.x, b.y, b.w, b.h);
                CursorLine(line, b.x, b.y, b.w, b.h, radius, round);
                SetOpacity(opacity);
            }
        }

        void Centered(int size, const char *text, float cx, float cy, Rgb ink)
        {
            UiText(size, text, cx - UiWidth(size, text) * 0.5f, cy + TextDrop(size), ink);
        }

        /// @brief A nickname under its picture; the selected one scrolls when it does not fit.
        void Name(const char *name, int index, float cx, float cy)
        {
            const float width = UiWidth(s.nameSize, name);
            if (width <= s.nameWidth) {
                Centered(s.nameSize, name, cx, cy, Col(s.textColor));
                return;
            }
            float offset = 0.0f;
            if (index == s_focus) {
                if (s_wait > 0.0f) {
                    s_wait -= FrameClock::Step();
                } else {
                    s_scroll += s.scrollSpeed * FrameClock::Step();
                    if (s_scroll > width + s.scrollGap) {
                        s_scroll = 0.0f;
                        s_wait = s.scrollDelay;
                    }
                }
                offset = s_scroll;
            }
            ScrollText(s.nameSize, name, cx - s.nameWidth * 0.5f, cy + TextDrop(s.nameSize), s.nameWidth, offset,
                       s.scrollGap, Col(s.textColor));
        }

        void DrawUser(int index, float dy, float opacity)
        {
            const float cx = TileX(index), cy = s.usersY + dy;
            const Box disc = Snap(cx - s.picture * 0.5f, cy + s.pictureDy - s.picture * 0.5f, s.picture, s.picture);
            const Box ring = Snap(cx - s.pictureCursor * 0.5f, cy + s.pictureDy - s.pictureCursor * 0.5f,
                                  s.pictureCursor, s.pictureCursor);
            if (index == s_focus) {
                Aim((float)ring.x + (float)ring.w * 0.5f);
            }
            Cursor("sel_line", "sel_line_sh", 68, ring, CursorAlpha(index), opacity, true);
            Shadow("pic_sh", 60, disc.x, disc.y, disc.w, disc.h);
            Nine("pic_base", disc.x, disc.y, disc.w, disc.h, Col(s.discColor));
            const int slot = s_host->avatarPicture(index);
            if (slot >= 0 && s_host->gfxTexValid(slot)) {
                Picture(slot, disc.x, disc.y, disc.w, disc.h);
            }
            if (index == s_pressed) {
                SetOpacity(opacity * Clamp01(Eval(s.decide, (float)s_frame, 0.0f)));
                Nine("pic_base", disc.x, disc.y, disc.w, disc.h, Highlight());
                SetOpacity(opacity);
            }
            const float lit = S2Dialog::IsOpen() ? 0.0f
                              : Lit(kLitCard + (unsigned)index, Snap(cx - s.cursorW * 0.5f, cy - s.cursorH * 0.5f,
                                                                     s.cursorW, s.cursorH));
            if (lit > 0.0f) {
                /* LCmnBtnSelectPlayer's L_Overlay: a circle, margin 6 around the picture. */
                Nine("lit_card", disc.x - 4, disc.y - 4, disc.w + 8, disc.h + 8, Highlight(), lit);
            }
            Name(s_host->avatarName(index), index, cx, cy + s.nameDy);
        }

        void DrawAdd(float dy, float opacity)
        {
            const float cx = AddX(), cy = s.usersY + dy;
            const Box disc = Snap(cx - s.addDisc * 0.5f, cy - s.addDisc * 0.5f, s.addDisc, s.addDisc);
            const Box ring = Snap(cx - s.addCursor * 0.5f, cy - s.addCursor * 0.5f, s.addCursor, s.addCursor);
            Nine("add_base", disc.x, disc.y, disc.w, disc.h, Col(s.discColor));
            if (s_pressed == Count()) {
                SetOpacity(opacity * Clamp01(Eval(s.decide, (float)s_frame, 0.0f)));
                Nine("add_base", disc.x, disc.y, disc.w, disc.h, Highlight());
                SetOpacity(opacity);
            }
            const float lit = S2Dialog::IsOpen() ? 0.0f
                              : Lit(kLitCard + (unsigned)Count(),
                                    Snap(cx - s.addW * 0.5f, cy - s.addCursor * 0.5f, s.addW, s.addCursor));
            if (lit > 0.0f) {
                /* LCmnBtnAdd's L_Overlay fills the button of 90, around the base of 84. */
                Nine("lit_add", disc.x - 2, disc.y - 2, disc.w + 4, disc.h + 4, Highlight(), lit);
            }
            const Sprite *icon = Find("add_icon");
            if (icon) {
                Put("add_icon", Col(s.addColor), disc.x + disc.w / 2 - icon->w / 2, disc.y + disc.h / 2 - icon->h / 2);
            }
            if (s_focus == Count()) {
                Aim((float)ring.x + (float)ring.w * 0.5f);
            }
            Cursor("add_line", "add_line_sh", 32, ring, CursorAlpha(Count()), opacity, true);
        }

        Box SkipBox(float dy)
        {
            return Snap(960.0f - s.skipW * 0.5f, s.skipY + dy - s.skipH * 0.5f, s.skipW, s.skipH);
        }

        bool Inside(float x, float y, float cx, float cy, float w, float h)
        {
            return fabsf(x - cx) <= w * 0.5f && fabsf(y - cy) <= h * 0.5f;
        }

    } // namespace

    bool Load(const char *packDir)
    {
        s_phase = PhaseClosed;
        s_prepared = false;
        return S2Kit::Load(s_sheet, packDir, "users", ReadScreen);
    }

    void Unload(const MenuHostApi *host)
    {
        Drop();
        S2Kit::Unload(s_sheet, host);
    }

    bool Open(const MenuHostApi *host, bool canSkip)
    {
        s_host = host;
        if (!Begin(s_sheet, host) || Count() == 0) {
            return false;
        }
        s_canSkip = canSkip;
        s_phase = PhaseOpen;
        s_frame = 0;
        s_focus = 0;
        s_last = s_pressed = -1;
        s_column = 0;
        s_cursorFrame = 1000;
        s_held = 0;
        s_scroll = 0.0f;
        s_wait = s.scrollDelay;
        return true;
    }

    bool IsActive()
    {
        return s_phase != PhaseClosed;
    }

    void Drop()
    {
        s_phase = PhaseClosed;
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

        SetOpacity(Fade(s.mask) * AlphaLevel(s.maskAlpha));
        Fill(0, 0, 1280, 720, Col(s.maskColor));

        const float opacity = Fade(s.content);
        const float dy = s_phase == PhaseDeciding ? 0.0f : Value(s.offsetY, 15.0f, 0.0f);
        const float upper = dy - Raise();
        SetOpacity(Fade(s.sheet)); /* its background is not part of the fading content */
        const int top = Round((s.sheetY + upper) / kPx);
        Fill(0, top, 1280, 720 - top, Col(s.color));
        SetOpacity(opacity);
        Centered(s.headerSize, s.header, 960.0f, s.headerY + upper, Col(s.textColor));
        for (int i = 0; i < Count(); i++) {
            DrawUser(i, upper, opacity);
        }
        if (CanAdd()) {
            DrawAdd(upper, opacity);
        }
        if (s_canSkip) {
            const Box b = SkipBox(dy);
            const Box ring = { b.x - 4, b.y - 4, b.w + 8, b.h + 8 };
            Nine("skip", b.x, b.y, b.w, b.h, Col(s.discColor));
            if (s_pressed == kSkip) {
                SetOpacity(opacity * Clamp01(Eval(s.decide, (float)s_frame, 0.0f)));
                Nine("skip", b.x, b.y, b.w, b.h, Highlight());
                SetOpacity(opacity);
            }
            const float lit = S2Dialog::IsOpen() ? 0.0f : Lit(kLitCard + 0xFF, b);
            if (lit > 0.0f) {
                Nine("skip", b.x, b.y, b.w, b.h, Highlight(), lit);
            }
            if (s_focus == kSkip) {
                Aim((float)ring.x + (float)ring.w * 0.5f);
            }
            Cursor("skip_line", "skip_line_sh", 31, ring, CursorAlpha(kSkip), opacity);
            Centered(s.skipSize, s.skip, 960.0f, s.skipY + dy, Col(s.textColor));
        }

        HLine(s.lineX, s.lineY + dy, s.lineW, Col(s.lineColor));
        PlayerLights(s.lightsX, s.lightsY + dy, Col(s.onColor), Col(s.glowColor), Col(s.offColor));
        Controller(s.padX, s.padY + dy, Col(s.padColor));
        float right = s.hintsX;
        const bool live = !S2Dialog::IsOpen();
        Hint(right, s.hintsY + dy, "\xEE\x83\xA0", s.okText, Col(s.hintColor), live);
        Hint(right, s.hintsY + dy, "\xEE\x83\xA1", s.backText, Col(s.hintColor), live);
        SetOpacity(1.0f);
    }

    namespace {
        int s_finger = -1; /* the one on a card, or -1 */
        float s_fingerX = 0.0f, s_fingerY = 0.0f;
    }

    int Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
              const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        float x = 0.0f, y = 0.0f;
        const bool tapped = host->takeTap(&x, &y) != 0;

        if (s_phase == PhaseClosed) {
            return Waiting;
        }
        if (s_phase == PhaseDeciding) {
            if ((float)s_frame >= LastFrame(s.decide) && s_result == AddUser) {
                s_phase = PhaseOpen; /* the system's screen covers the sheet, which stays */
                s_frame = 1000;
                s_pressed = -1;
                s_held = 0;
                return AddUser;
            }
            if ((float)s_frame >= LastFrame(s.decide)) {
                s_phase = PhaseClosing;
                s_frame = 0;
                s_pressed = -1;
            }
            return Waiting;
        }
        if (s_phase == PhaseClosing) {
            const float length = fmaxf(LastFrame(s.content.out), fmaxf(LastFrame(s.mask.out), LastFrame(s.offsetY.out)));
            if ((float)s_frame < length) {
                return Waiting;
            }
            s_phase = PhaseClosed;
            return s_result;
        }

        const int count = Count();
        if (s_focus != kSkip && s_focus > Last()) {
            Focus(Last()); /* the list changed */
        }
        const unsigned long long left = HidNpadButton_AnyLeft, rightKey = HidNpadButton_AnyRight;
        if ((held & (left | rightKey)) != 0) {
            ++s_held;
        } else {
            s_held = 0;
        }
        const bool repeat = s_held > kRepeatDelay && s_held.Every((float)kRepeatPeriod, (float)kRepeatDelay);
        const unsigned long long moves = down | (repeat ? held : 0);

        const float upper = -Raise();
        for (int i = 0; touches && i < touchCount; i++) {
            /* A finger that wanders lets go of what it touched. */
            if (s_finger >= 0 && (int)touches[i].fingerId == s_finger) {
                if (touches[i].phase == kLayoutTouchUp) {
                    s_finger = -1;
                } else if (fabsf(touches[i].x - s_fingerX) >= S2Motion::kDragStart
                           || fabsf(touches[i].y - s_fingerY) >= S2Motion::kDragStart) {
                    Play(Cue().untouch);
                    s_finger = -1;
                }
            }
            if (touches[i].phase != kLayoutTouchDown) {
                continue;
            }
            const float tx = touches[i].x, ty = touches[i].y;
            bool hit = (CanAdd() && Inside(tx, ty, AddX(), s.usersY + upper, s.addW, s.addCursor))
                       || (s_canSkip && Inside(tx, ty, 960.0f, s.skipY, s.skipW, s.skipH));
            for (int k = 0; k < count && !hit; k++) {
                hit = Inside(tx, ty, TileX(k), s.usersY + upper, s.cursorW, s.cursorH);
            }
            if (hit) {
                s_finger = (int)touches[i].fingerId;
                s_fingerX = tx;
                s_fingerY = ty;
                Play(s.touchClip);
            }
        }
        if (tapped) {
            for (int i = 0; i < count; i++) {
                if (Inside(x, y, TileX(i), s.usersY + upper, s.cursorW, s.cursorH)) {
                    Choose(i);
                    return Waiting;
                }
            }
            if (CanAdd() && Inside(x, y, AddX(), s.usersY + upper, s.addW, s.addCursor)) {
                Choose(count);
            } else if (s_canSkip && Inside(x, y, 960.0f, s.skipY, s.skipW, s.skipH)) {
                Choose(kSkip);
            } else if (y >= s.lineY && x > s.hintsX - 150.0f) {
                Choose(s_focus);
            } else if (y >= s.lineY && x > s.hintsX - 340.0f) {
                Answer(Cancelled, s.cancelClip);
            }
            return Waiting;
        }

        if (down & HidNpadButton_A) {
            Choose(s_focus);
        } else if (down & HidNpadButton_B) {
            Answer(Cancelled, s.cancelClip);
        } else if (s_focus != kSkip && (moves & left)) {
            Move(-1, !(down & left));
        } else if (s_focus != kSkip && (moves & rightKey)) {
            Move(1, !(down & rightKey));
        } else if (s_canSkip && s_focus != kSkip && (down & HidNpadButton_AnyDown)) {
            s_column = s_focus;
            Focus(kSkip);
            Play(s.cursorClip);
        } else if (s_focus == kSkip && (down & HidNpadButton_AnyUp)) {
            Focus(s_column);
            Play(s.cursorClip);
        }
        return Waiting;
    }

} /* namespace S2Users */
