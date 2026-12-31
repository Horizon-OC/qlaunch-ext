/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "S2Document.hpp"
#include "LayoutApi.hpp"

/// The settings cursor for the pages over the settings screen. A button is a number of the page's
/// own; which one is focused is the page's to say.
struct S2Cursor {
    static constexpr int kMaxLeaving = 4;

    struct Leaving { int id; unsigned frame; } leaving[kMaxLeaving] = {};
    unsigned frame = 0, decideFrame = 0, touchFrame = 0, limitFrame = 0;
    int decided = -1, touched = -1;
    int limitX = 0, limitY = 0;

    void Reset()
    {
        for (Leaving &l : leaving) {
            l = { -1, 0 };
        }
        decided = touched = -1;
        frame = 0;
        limitX = limitY = 0;
    }

    /// @brief The cursor leaves a button for another.
    void Left(int id)
    {
        for (int i = kMaxLeaving - 1; i > 0; i--) {
            leaving[i] = leaving[i - 1];
        }
        leaving[0] = { id, 0 };
        frame = 0;
        limitX = limitY = 0;
    }

    /// @brief The highlight of a pressed button.
    void Light(int id)
    {
        decided = id;
        decideFrame = 0;
    }

    void Limit(int x, int y)
    {
        limitX = x;
        limitY = y;
        limitFrame = 0;
    }

    void Tick()
    {
        frame++;
        decideFrame++;
        touchFrame++;
        limitFrame++;
        for (Leaving &l : leaving) {
            l.frame++;
        }
    }

    /// @brief How much of a part of the cursor a button has: growing where it is, going where it was.
    float Part(const S2Kit::InOut &c, int id, int focused) const
    {
        if (S2Kit::CursorHidden()) {
            return 0.0f;
        }
        if (id == focused) {
            return S2Kit::Clamp01(S2Kit::Eval(c.in, (float)frame, 1.0f));
        }
        for (const Leaving &l : leaving) {
            if (l.id == id) {
                return S2Kit::Clamp01(S2Kit::Eval(c.out, (float)l.frame, 0.0f));
            }
        }
        return 0.0f;
    }

    /// @brief What lies under a button's contents.
    void Base(const S2Document::Style &style, const S2Kit::Box &b, int id, int focused, S2Kit::Rgb fill, float opacity) const
    {
        const float part = Part(*style.base, id, focused);
        if (part > 0.0f) {
            S2Kit::SetOpacity(opacity * part);
            S2Kit::Nine("btn_base", b.x, b.y, b.w, b.h, fill);
            S2Kit::SetOpacity(opacity);
        }
    }

    /// @brief What lies over them: the highlight of a press or a touch, and the cursor.
    void Over(const S2Document::Style &style, const S2Kit::Box &b, int id, int focused,
              float opacity, bool touching) const
    {
        using namespace S2Kit;
        float light = id == decided ? Clamp01(Eval(*style.decide, (float)decideFrame, 0.0f)) : 0.0f;
        if (id == touched) {
            const float touch = Clamp01(Eval(touching ? style.touch->in : style.touch->out, (float)touchFrame, 0.0f));
            light = light > touch ? light : touch;
        }
        if (id == focused) {
            Aim((float)b.x + (float)b.w * 0.5f);
        }
        if (light > 0.0f) {
            SetOpacity(opacity * light);
            Nine("btn_base", b.x, b.y, b.w, b.h, Highlight());
        }
        const float part = Part(*style.cursor, id, focused);
        if (part > 0.0f) {
            int x = b.x - 4, y = b.y - 4;
            if (id == focused) {
                x += Round((float)limitX * Eval(*style.limitX, (float)limitFrame, 0.0f) / kPx);
                y += Round((float)limitY * Eval(*style.limitY, (float)limitFrame, 0.0f) / kPx);
            }
            SetOpacity(opacity * part);
            Shadow("btn_line_sh", 11, x, y, b.w + 8, b.h + 8);
            CursorLine("btn_line", x, y, b.w + 8, b.h + 8, 11);
        }
        SetOpacity(opacity);
    }
};
