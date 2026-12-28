/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Bluetooth.hpp"
#include "S2Cursor.hpp"
#include "S2Dialog.hpp"
#include "S2Motion.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace S2Bluetooth {

    using namespace S2Kit;
    using namespace S2Motion;

    namespace {

        constexpr int kMaxPaired = 10, kMaxFound = 15; /* stock pairs up to ten */
        constexpr int kRowSize = 32, kHeaderSize = 28, kTextSize = 29;
        constexpr float kRow = 112.0f, kHeader = 96.0f, kFooter = 112.0f;
        constexpr unsigned kPoll = 15;
        constexpr unsigned kSettle = 30, kConnectFails = 180, kTimeout = 1800, kDisconnectFails = 600; /* frames */

        struct Device { char address[13]; char name[64]; bool connected; };

        Device s_paired[kMaxPaired], s_found[kMaxFound];
        int s_pairedCount = 0, s_foundCount = 0;

        enum Flow { FlowNone, FlowNotice, FlowRemove, FlowControllers, FlowConnect, FlowDisconnect };
        Flow s_flow = FlowNone;
        char s_target[13];
        unsigned s_flowFrame = 0;
        bool s_changed = false, s_done = false;

        /* The pairing page. */
        S2Document::Style s_style = {};
        S2Document::Area s_area = {};
        S2Cursor s_cursor;
        bool s_open = false, s_searching = false, s_fromPage = false;
        unsigned s_age = 0, s_searched = 0, s_searchFrames = 1800, s_spin = 0;
        float s_width = 1000.0f, s_turnFrames = 80.0f;
        char s_searchText[160], s_selectText[96];
        int s_focus = 0;
        float s_scroll = 0.0f, s_dx = 0.0f, s_opacity = 1.0f;
        Motion s_motion = {};
        bool s_touching = false, s_dragged = false;
        int s_finger = 0;
        float s_downY = 0.0f, s_downScroll = 0.0f;
        float s_samples[kTouchSamples];
        int s_sampleCount = 0;

        /* ---- the lists ---- */

        /// @brief Lines of "C<12 hex digits><name>".
        int Parse(const MenuHostApi *host, const char *key, Device *out, int max)
        {
            static char text[2048];
            text[0] = 0;
            if (host->settingText(key, text, sizeof(text)) < 0) {
                return 0;
            }
            int n = 0;
            for (char *line = text; line && *line && n < max;) {
                char *end = strchr(line, '\n');
                if (end) {
                    *end = 0;
                }
                if (strlen(line) > 13) {
                    Device &d = out[n++];
                    d.connected = line[0] == '1';
                    memcpy(d.address, line + 1, 12);
                    d.address[12] = 0;
                    snprintf(d.name, sizeof(d.name), "%s", line + 13);
                }
                line = end ? end + 1 : NULL;
            }
            return n;
        }

        const Device *Paired(const char *address)
        {
            for (int i = 0; i < s_pairedCount; i++) {
                if (strcmp(s_paired[i].address, address) == 0) {
                    return &s_paired[i];
                }
            }
            return NULL;
        }

        /* ---- flows ---- */

        void Say(const MenuHostApi *host, const char *dialog)
        {
            s_flow = S2Dialog::Open(host, dialog) ? FlowNotice : FlowNone;
        }

        int State(const MenuHostApi *host)
        {
            int state = 0;
            return host->settingGet("btState", &state) != 0 ? state : 0;
        }

        /// @return False when a dialog says why audio devices cannot be used now.
        bool Usable(const MenuHostApi *host)
        {
            const int state = State(host);
            if (state & 1) {
                Say(host, "SetBtAudioFlightMode");
                return false;
            }
            if (state & 2) {
                s_flow = S2Dialog::Open(host, "SetBtAudioControllerOver") ? FlowControllers : FlowNone;
                return false;
            }
            return true;
        }

        void Start(const MenuHostApi *host, Flow flow, const char *address)
        {
            const bool connect = flow == FlowConnect;
            snprintf(s_target, sizeof(s_target), "%s", address);
            s_flowFrame = 0;
            if (host->settingSetText(connect ? "btConnect" : "btDisconnect", s_target) == 0) {
                Say(host, connect ? "SetBtAudioConnectFailure" : "SetBtAudioDisconnectFailure");
                return;
            }
            s_flow = S2Dialog::Open(host, connect ? "SetBtAudioConnecting" : "SetBtAudioDisconnecting") ? flow : FlowNone;
        }

        /* ---- the pairing page ---- */

        void Search(const MenuHostApi *host, bool on)
        {
            if (on == s_searching) {
                return;
            }
            const bool done = host->settingSet("btSearch", on) != 0;
            s_searching = done && on;
            s_searched = 0;
            if (on && !done) {
                Say(host, "SetBtAudioSearchFailure");
                s_done = true;
            }
        }

        float Top() { return s_area.y + kHeader; }
        float ViewHeight() { return s_area.h - kHeader; }
        float MaxScroll()
        {
            const float max = (float)s_foundCount * kRow + (s_searching ? kFooter : 0.0f) - ViewHeight();
            return max > 0.0f ? max : 0.0f;
        }
        float Within(float scroll) { return scroll < 0.0f ? 0.0f : scroll > MaxScroll() ? MaxScroll() : scroll; }
        float Left() { return 960.0f - s_width * 0.5f + s_dx; }

        void Scrolled(const Follow &how)
        {
            const float at = s_motion.frame < s_motion.frames ? s_motion.to : s_scroll;
            const float to = s_focus <= 0 ? 0.0f : s_focus >= s_foundCount - 1 ? MaxScroll()
                             : Within(Lock(at, (float)s_focus * kRow, kRow, ViewHeight(), s_style.scrollMargin));
            if (to != at) {
                S2Motion::Start(s_motion, s_scroll, to, how.frames, how.ease);
            }
        }

        void Spinner(const char *prefix, float cx, float cy, Rgb c)
        {
            const int half = s_turnFrames >= 2.0f ? (int)s_turnFrames / 2 : 1;
            const int step = (int)(s_spin % (unsigned)(2 * half));
            char name[20];
            snprintf(name, sizeof(name), "%s_%02d", prefix, step % half);
            const Sprite *sp = Find(name);
            if (sp) {
                const bool turned = step >= half; /* the ring is symmetric */
                Blit(Round(cx / kPx) - sp->w / 2, Round(cy / kPx) - sp->h / 2, sp->w, sp->h,
                     turned ? sp->x + sp->w : sp->x, turned ? sp->y + sp->h : sp->y,
                     turned ? -sp->w : sp->w, turned ? -sp->h : sp->h, c, 1.0f);
            }
        }

        void Choose(const MenuHostApi *host, int index)
        {
            if (index < 0 || index >= s_foundCount || !Usable(host)) {
                return;
            }
            s_cursor.Light(index);
            Play(s_style.decideClip);
            Search(host, false);
            s_fromPage = true;
            Start(host, FlowConnect, s_found[index].address);
        }

    } // namespace

    void ReadPaired(const MenuHostApi *host) { s_pairedCount = Parse(host, "btPaired", s_paired, kMaxPaired); }
    int PairedCount() { return s_pairedCount; }
    const char *PairedName(int index) { return index >= 0 && index < s_pairedCount ? s_paired[index].name : ""; }
    bool Connected(int index) { return index >= 0 && index < s_pairedCount && s_paired[index].connected; }

    void Choose(const MenuHostApi *host, int index, Choice choice)
    {
        if (index < 0 || index >= s_pairedCount) {
            return;
        }
        const Device &d = s_paired[index];
        s_fromPage = false;
        if (choice == ChoiceRemove) {
            snprintf(s_target, sizeof(s_target), "%s", d.address);
            s_flow = S2Dialog::Open(host, "SetBtAudioRemove") ? FlowRemove : FlowNone;
        } else if (d.connected) {
            Start(host, FlowDisconnect, d.address);
        } else if (Usable(host)) {
            Start(host, FlowConnect, d.address);
        }
    }

    bool MayPair(const MenuHostApi *host)
    {
        if (!Usable(host)) {
            return false;
        }
        ReadPaired(host);
        if (s_pairedCount >= kMaxPaired) {
            Say(host, "SetBtAudioPairingOver");
            return false;
        }
        return true;
    }

    void Tick(const MenuHostApi *host)
    {
        if (s_flow != FlowConnect && s_flow != FlowDisconnect) {
            return;
        }
        if (++s_flowFrame < kSettle || s_flowFrame % kPoll != 0) {
            return;
        }
        const bool connect = s_flow == FlowConnect;
        int busy = 0;
        if (connect && host->settingGet("btBusy", &busy) == 0) {
            busy = 0;
        }
        ReadPaired(host);
        const Device *d = Paired(s_target);
        const bool on = d && d->connected;
        if (on == connect) {
            s_changed = true;
            Say(host, connect ? "SetBtAudioConnected" : "SetBtAudioDisconnected");
            s_done = connect && s_fromPage;
        } else if (s_flowFrame >= kTimeout || (!busy && s_flowFrame >= (connect ? kConnectFails : kDisconnectFails))) {
            s_changed = true;
            Say(host, connect ? "SetBtAudioConnectFailure" : "SetBtAudioDisconnectFailure");
        }
    }

    bool Busy() { return s_flow != FlowNone; }

    bool Answer(const MenuHostApi *host, const char *button)
    {
        const Flow flow = s_flow;
        s_flow = FlowNone;
        if (flow == FlowRemove && strcmp(button, "remove") == 0) {
            host->settingSetText("btRemove", s_target);
            s_changed = true;
        }
        return flow == FlowControllers && strcmp(button, "change") == 0;
    }

    bool TakeChanged()
    {
        const bool changed = s_changed;
        s_changed = false;
        return changed;
    }

    void Reset()
    {
        s_flow = FlowNone;
        s_changed = s_done = false;
    }

    void Read(const JxDoc &d, int obj)
    {
        StrOf(d, obj, "searchingText", s_searchText, sizeof(s_searchText));
        StrOf(d, obj, "selectText", s_selectText, sizeof(s_selectText));
        s_width = NumOr(d, obj, "width", 1000.0f);
        s_searchFrames = (unsigned)NumOr(d, obj, "searchFrames", 1800.0f);
        s_turnFrames = NumOr(d, obj, "turnFrames", 80.0f);
    }

    void SetStyle(const S2Document::Style &style) { s_style = style; }

    void OpenPair(const MenuHostApi *host, S2Document::Area area)
    {
        s_area = area;
        s_open = true;
        s_foundCount = 0;
        s_focus = 0;
        s_scroll = 0.0f;
        s_motion = {};
        s_age = s_spin = 0;
        s_touching = s_dragged = false;
        s_done = false;
        s_cursor.Reset();
        s_searching = false;
        Search(host, true);
    }

    void ClosePair(const MenuHostApi *host)
    {
        if (host) {
            Search(host, false);
        }
        s_open = false;
    }

    void DrawPair(const MenuHostApi *host, const S2Document::Ink &ink, float opacity, float dx)
    {
        s_dx = dx;
        s_opacity = opacity;
        s_spin++;
        s_cursor.Tick();
        S2Motion::Step(s_motion, s_scroll);
        if (s_searching && !Busy()) {
            if (++s_age >= kPoll) {
                s_age = 0;
                s_foundCount = Parse(host, "btFound", s_found, kMaxFound);
            }
            if (++s_searched >= s_searchFrames) {
                Search(host, false);
                if (!s_foundCount) {
                    Say(host, "SetBtAudioSearchFailure");
                    s_done = true;
                }
            }
        }
        if (!s_foundCount) {
            const float middle = s_area.y + s_area.h * 0.5f;
            Paragraph(kTextSize, s_searchText, Left(), middle - 120.0f, s_width, ink.text, true, true);
            if (s_searching) {
                Spinner("load", 960.0f + dx, middle + 40.0f, ink.sub);
            }
            return;
        }
        UiLine(kHeaderSize, s_selectText, Left() + 36.0f, s_area.y + kHeader * 0.5f, ink.sub);
        const float left = Left();
        for (int pass = 0; pass < 2; pass++) { /* the cursor over its neighbours' lines */
            for (int i = 0; i < s_foundCount; i++) {
                const float y = Top() + (float)i * kRow - s_scroll;
                if (y < Top() - 1.0f || y >= s_area.y + s_area.h) {
                    continue;
                }
                const Box b = Snap(left, y, s_width, kRow);
                if (pass) {
                    s_cursor.Over(s_style, b, i, s_focus, ink.text, s_opacity, s_touching);
                    continue;
                }
                s_cursor.Base(s_style, b, i, s_focus, ink.focus, s_opacity);
                UiLine(kRowSize, s_found[i].name, left + 36.0f, y + kRow * 0.5f, ink.text);
                HLine(left + 4.0f, y + kRow - 1.0f, s_width - 8.0f, ink.rule);
            }
        }
        const float foot = Top() + (float)s_foundCount * kRow - s_scroll + kFooter * 0.5f;
        if (s_searching && foot < s_area.y + s_area.h) {
            Spinner("loads", 960.0f + dx, foot, ink.sub);
        }
    }

    void InputPair(const MenuHostApi *host, const S2Document::Pad &pad)
    {
        const unsigned long long moves = pad.moves;
        const LayoutTouch *t = NULL;
        for (int i = 0; pad.touches && i < pad.touchCount; i++) {
            const LayoutTouch &touch = pad.touches[i];
            if (touch.phase == kLayoutTouchDown && !s_touching) {
                s_touching = true;
                s_dragged = false;
                s_finger = touch.fingerId;
                s_downY = touch.y;
                s_downScroll = s_scroll;
                s_sampleCount = 0;
                s_motion.frames = 0;
                const int at = (int)floorf((touch.y - Top() + s_scroll) / kRow);
                s_cursor.touched = touch.y >= Top() && touch.x >= Left() && touch.x < Left() + s_width && at < s_foundCount ? at : -1;
                s_cursor.touchFrame = 0;
            }
            if (s_touching && touch.fingerId == s_finger) {
                t = &touch;
            }
        }
        if (s_touching) {
            if (t && (s_dragged || fabsf(t->y - s_downY) > kDragStart)) {
                s_scroll = Within(s_downScroll + s_downY - t->y);
                s_dragged = true;
                s_cursor.touched = -1;
            }
            if (t) {
                s_samples[s_sampleCount++ % kTouchSamples] = t->y;
            }
            if (!t || t->phase == kLayoutTouchUp) {
                if (s_dragged && s_sampleCount >= 2 && s_scroll > 0.0f && s_scroll < MaxScroll()) {
                    int frames = 0;
                    const float v = Fling(s_samples, s_sampleCount, frames);
                    S2Motion::Start(s_motion, s_scroll, Within(s_scroll - v), frames, EaseOut);
                }
                s_touching = false;
                s_cursor.touchFrame = 0;
            }
        }
        if (pad.tapped) {
            const int at = (int)floorf((pad.y - Top() + s_scroll) / kRow);
            if (!s_dragged && pad.y >= Top() && pad.x >= Left() && pad.x < Left() + s_width && at >= 0 && at < s_foundCount) {
                if (at != s_focus) {
                    s_cursor.Left(s_focus);
                    s_focus = at;
                }
                Choose(host, at);
            }
        } else if (pad.down & HidNpadButton_A) {
            Choose(host, s_focus);
        } else if ((pad.down & HidNpadButton_X) && !s_searching) {
            Play(s_style.decideClip);
            s_foundCount = s_focus = 0;
            s_scroll = 0.0f;
            s_motion = {};
            Search(host, true);
        } else if ((moves & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) && s_foundCount) {
            const int by = (moves & HidNpadButton_AnyUp) ? -1 : 1, to = s_focus + by;
            const bool repeat = !(pad.down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown));
            if (to >= 0 && to < s_foundCount) {
                s_cursor.Left(s_focus);
                s_focus = to;
                Scrolled(repeat ? kRepeat : kPress);
                Play(repeat ? s_style.repeatClip : s_style.cursorClip);
            } else if (!repeat) {
                s_cursor.Limit(0, by);
                Play("Cmn_Btn_Cursor_Limit");
            }
        }
    }

    bool PairTakes() { return s_foundCount > 0; }
    bool PairSearches() { return s_open && !s_searching && !Busy(); }

    bool TakeDone()
    {
        /* After its dialog has been answered. */
        if (!s_done || Busy()) {
            return false;
        }
        s_done = false;
        return true;
    }

} /* namespace S2Bluetooth */
