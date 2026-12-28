/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <math.h>

/// The animator of the stock scroller, for every list of the settings pages.
namespace S2Motion {

    enum Ease { EaseLinear, EaseOut, EaseOutSoft };

    /// from + (to - from) * ease(frame / frames).
    struct Motion { float from, to; int frame, frames; Ease ease; };

    /// How a cursor move scrolls: a press, a held repeat, a touch.
    struct Follow { int frames; Ease ease; };
    constexpr Follow kPress = { 7, EaseOutSoft }, kRepeat = { 4, EaseLinear }, kTouch = { 7, EaseOut };

    constexpr float kDragStart = 20.0f; /* design units a finger moves before it scrolls */
    constexpr int kTouchSamples = 5;    /* stock reads a fling from this many */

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

    /// @brief How far a list runs on after the finger, and for how many frames.
    /// @param samples The finger's last kTouchSamples positions, a ring written count times.
    inline float Fling(const float *samples, int count, int &frames)
    {
        const int n = count < kTouchSamples ? count : kTouchSamples;
        float dx = samples[(count - 1) % kTouchSamples] - samples[(count - n) % kTouchSamples];
        dx = dx > 1024.0f ? 1024.0f : dx < -1024.0f ? -1024.0f : dx;
        const float ratio = fabsf(dx) / 1024.0f;
        float v = dx * (1.0f + 9.0f * ratio * ratio);
        v = v > 384.0f ? 384.0f : v < -384.0f ? -384.0f : v;
        frames = (int)(fabsf(v) / 60.0f) + 8;
        return v;
    }

} /* namespace S2Motion */
