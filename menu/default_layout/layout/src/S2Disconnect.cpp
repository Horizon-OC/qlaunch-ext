/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Disconnect.hpp"
#include "S2Dialog.hpp"
#include "S2KeyMeter.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include <stdio.h>
#include <string.h>

namespace S2Disconnect {

    using namespace S2Kit;

    namespace {

        constexpr int kMaxLines = 8;
        struct Config {
            char text[256], aside[256], hold[16], paired[96], dialog[40], docked[40];
            float centerY, margin, paragraphGap;
            int textSize, asideSize, countSize, holdSize, keySize;
            int holdFrames, decideFrames;
        } s_config;

        int s_held = 0;     /* frames */
        int s_decide = -1;  /* frames since the hold finished, or -1 */
        int s_paired = 0;
        bool s_docked = false;
        bool s_left = false; /* cleared: the page closes */
        S2KeyMeter::Meter s_meter;

        void Refresh(const MenuHostApi *host)
        {
            int value = 0;
            s_paired = host->settingGet("pairedControllers", &value) ? value : 0;
            value = 0;
            s_docked = host->settingGet("docked", &value) && value;
        }

        /// @brief Give up a hold part way.
        void Release(const MenuHostApi *host)
        {
            if (s_held > 0) {
                S2KeyMeter::Cancel(host);
            }
            s_held = 0;
        }

        /* A_Cnt: the text, LSetKeyMeter and the count in a column, a margin apart, the column centred. */
        struct Column { float text, aside, key, count; };

        float Height(const char *text, int size)
        {
            int lines = 1;
            for (const char *p = text; *p; p++) {
                lines += *p == '\n';
            }
            return (float)(lines * size) * kLineHeight;
        }

        Column Place()
        {
            const Config &c = s_config;
            const float main = Height(c.text, c.textSize), gap = c.paragraphGap * (float)c.textSize * kLineHeight;
            const float aside = Height(c.aside, c.asideSize), count = (float)c.countSize * kLineHeight;
            const float meter = 2.0f * S2KeyMeter::kRadius;
            const float total = main + gap + aside + c.margin + meter + c.margin + count;
            const float top = c.centerY - total * 0.5f;
            Column at;
            at.text = top + main * 0.5f;
            at.aside = top + main + gap + aside * 0.5f;
            at.key = top + main + gap + aside + c.margin + S2KeyMeter::kRadius;
            at.count = at.key + S2KeyMeter::kRadius + c.margin + count * 0.5f;
            return at;
        }

    } // namespace

    void Read(const JxDoc &d, int obj)
    {
        Config &c = s_config;
        memset(&c, 0, sizeof(c));
        StrOf(d, obj, "text", c.text, sizeof(c.text));
        StrOf(d, obj, "aside", c.aside, sizeof(c.aside));
        StrOf(d, obj, "hold", c.hold, sizeof(c.hold));
        StrOf(d, obj, "paired", c.paired, sizeof(c.paired));
        StrOf(d, obj, "dialog", c.dialog, sizeof(c.dialog));
        StrOf(d, obj, "dockedDialog", c.docked, sizeof(c.docked));
        c.centerY = NumOr(d, obj, "centerY", 540.0f);
        c.margin = NumOr(d, obj, "margin", 64.0f);
        c.paragraphGap = NumOr(d, obj, "paragraphGap", 0.6f);
        c.textSize = (int)NumOr(d, obj, "textSize", 32.0f);
        c.asideSize = (int)NumOr(d, obj, "asideSize", 25.0f);
        c.countSize = (int)NumOr(d, obj, "countSize", 28.0f);
        c.holdSize = (int)NumOr(d, obj, "holdSize", 28.0f);
        c.keySize = (int)NumOr(d, obj, "keySize", 92.0f);
        c.holdFrames = (int)NumOr(d, obj, "holdFrames", 43.0f);
        c.decideFrames = (int)NumOr(d, obj, "decideFrames", 24.0f);
    }

    void Open(const MenuHostApi *host)
    {
        s_held = 0;
        s_decide = -1;
        s_left = false;
        Refresh(host);
        if (s_docked) {
            S2Dialog::Open(host, s_config.docked);
        }
    }

    bool Left() { return s_left; }

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float dx)
    {
        const Config &c = s_config;
        const Column at = Place();
        CentredLines(c.textSize, c.text, 960.0f + dx, at.text, ink.text);
        CentredLines(c.asideSize, c.aside, 960.0f + dx, at.aside, ink.sub);

        const float x = 960.0f + dx;
        const float share = s_decide >= 0 ? 1.0f : (float)s_held / (float)(c.holdFrames > 0 ? c.holdFrames : 1);
        const float burst = (float)s_decide;
        S2KeyMeter::Draw(host, s_meter, x, at.key, share, burst, "\xee\x83\xa2" /* the X button */, c.keySize,
                         c.hold, c.holdSize, ink.accent, ink.text);

        char count[128];
        snprintf(count, sizeof(count), c.paired, s_paired, s_paired == 1 ? "" : "s");
        CentredLines(c.countSize, count, 960.0f + dx, at.count, ink.text);

        if (s_decide >= 0 && !s_left && ++s_decide >= c.decideFrames) {
            host->settingSet("clearPairings", 1);
            Refresh(host);
            S2Dialog::Open(host, c.dialog);
            s_left = true;
        }
    }

    void Input(const MenuHostApi *host, const S2Document::Pad &pad)
    {
        if (s_decide >= 0) {
            return;
        }
        int value = 0;
        const bool attached = host->settingGet("handheldPads", &value) && value;
        bool held = (pad.held & HidNpadButton_X) != 0 && !(pad.down & HidNpadButton_B);
        for (int i = 0; i < pad.touchCount; i++) {
            held = held || S2KeyMeter::Hit(pad.touches[i], 960.0f, Place().key);
        }
        /* The Joy-Con on the console are what is left to use afterwards. */
        if (!held || !attached || s_docked) {
            Release(host);
            return;
        }
        if (s_held++ == 0) {
            S2KeyMeter::Start(host);
        }
        if (s_held >= s_config.holdFrames) {
            s_decide = 0;
            S2KeyMeter::Finish(host);
        }
    }

} /* namespace S2Disconnect */
