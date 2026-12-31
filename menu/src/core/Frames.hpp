/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <math.h>
#include <type_traits>

/// Delta time. Stock's animations count frames of a 60 Hz screen, so time is measured in those:
/// a loop at 120 Hz is half a frame, at 90 Hz two thirds. The layout takes the step from the host
/// before each input and draw.
namespace FrameClock {

    inline float g_step = 1.0f;

    inline float Step() { return g_step; }
    inline void SetStep(float step) { g_step = step; }

} /* namespace FrameClock */

/// Time passed, in frames. ++ adds what this loop took. There is no == and no %, which a fraction
/// would step over: use >=, Passed or Every.
struct Frames {
    double at; /* a float stops counting after a few days */

    Frames(double value = 0.0) : at(value) {}
    operator float() const { return (float)at; }

    Frames &operator++()
    {
        at += FrameClock::Step();
        return *this;
    }
    float operator++(int)
    {
        const float was = (float)at;
        ++*this;
        return was;
    }
    Frames &operator+=(float by)
    {
        at += by;
        return *this;
    }

    /// @brief Whether the last step reached a mark.
    bool Passed(float mark) const { return at >= mark - kSlack && at - FrameClock::Step() < mark - kSlack; }

    /// @brief Whether the last step reached another period, counted from `from`.
    bool Every(float period, float from = 0.0f) const
    {
        return floor((at - from + kSlack) / period) != floor((at - from - FrameClock::Step() + kSlack) / period);
    }

    static constexpr double kSlack = 0.001; /* steps of two thirds add up a hair short */
};

template <class T> std::enable_if_t<std::is_arithmetic_v<T>, bool> operator==(const Frames &, T) = delete;
template <class T> std::enable_if_t<std::is_arithmetic_v<T>, bool> operator!=(const Frames &, T) = delete;
template <class T> std::enable_if_t<std::is_arithmetic_v<T>, bool> operator==(T, const Frames &) = delete;
template <class T> std::enable_if_t<std::is_arithmetic_v<T>, bool> operator!=(T, const Frames &) = delete;
