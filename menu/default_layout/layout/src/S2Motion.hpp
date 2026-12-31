/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <math.h>
#include "Frames.hpp"

/// The animator of the stock scroller, for every list of the settings pages. The HOME Menu and the settings
/// applet share it (tools/s2-rip/TOUCH_FINDINGS.md).
namespace S2Motion {

    enum Ease { EaseLinear, EaseOut, EaseOutSoft };

    /// from + (to - from) * ease(frame / frames).
    /// lo and hi are the list's ends: a run that reaches one stops there, on the same curve.
    struct Motion { float from, to; Frames frame; int frames; Ease ease; float lo = -1e9f, hi = 1e9f; void (*bump)() = nullptr; };

    /// How a cursor move scrolls: a press, a held repeat, a touch.
    struct Follow { int frames; Ease ease; };
    constexpr Follow kPress = { 7, EaseOutSoft }, kRepeat = { 4, EaseLinear }, kTouch = { 7, EaseOut };

    constexpr float kDragStart = 20.0f; /* design units a finger moves before it scrolls */
    constexpr int kTouchSamples = 5;    /* stock reads a fling from this many */
    constexpr float kFlingStart = 5.0f; /* travel over those that runs on */
    constexpr int kFlingFrames = 40;

    inline void Start(Motion &m, float from, float to, int frames, Ease ease)
    {
        m = { from, to, 0, fabsf(to - from) < 0.5f ? 0 : frames, ease };
    }

    inline void Step(Motion &m, float &at)
    {
        if (m.frame >= m.frames) {
            return;
        }
        const float t = (float)++m.frame / (float)m.frames, u = t - 1.0f;
        const float e = m.ease == EaseLinear ? t : m.ease == EaseOut ? 1.0f + u * u * u : 1.0f - u * u;
        at = m.from + (m.to - m.from) * e;
        if (at <= m.lo || at >= m.hi) {
            at = at <= m.lo ? m.lo : m.hi;
            m.frame = m.frames;
            if (m.bump) {
                m.bump();
            }
        }
    }

    /// @brief Where a list goes so that [top, top + h) is inside its lock area.
    inline float Lock(float at, float top, float h, float view, float margin)
    {
        if (top - at < margin) {
            return top - margin;
        }
        if (top + h - at > view - margin) {
            return top + h - view + margin;
        }
        return at;
    }

    /// @brief How far a list runs on after the finger (0x71009ac7e0): the faster, the further past it.
    /// @param travel The finger's travel over its last kTouchSamples positions, down the screen or across it.
    /// @param most The travel that counts at most: 768 down, 1024 across.
    inline float Fling(float travel, float most = 768.0f)
    {
        const float d = travel > most ? most : travel < -most ? -most : travel;
        const float ratio = d / most;
        return d * (1.0f + 9.0f * ratio * ratio);
    }

} /* namespace S2Motion */
