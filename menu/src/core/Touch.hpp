/* qlaunch-ext touchscreen polling (C) 2026 Souldbminer */
/* Licensed under the GPLv2                          */
#pragma once
#include <switch.h>

namespace Touch {

    /// @brief Maximum fingers tracked per frame.
    constexpr int kTouchMaxFingers = 8;

    /// @brief Finger phase inside a frame.
    constexpr int kTouchDown = 0;
    constexpr int kTouchHeld = 1;
    constexpr int kTouchUp = 2;

    /// @brief One finger in design space (1920x1080).
    struct TouchPoint {
        float x;
        float y;
        int fingerId;
        int phase;
    };

    /// @brief Raw touch frame, refreshed by Poll().
    struct TouchFrame {
        TouchPoint points[kTouchMaxFingers];
        int count;
    };

    /// @brief Open the touchscreen channel (safe to call once at boot).
    /// @return True when polling may be used.
    bool Init();

    /// @brief Sample the touchscreen into the current frame (call once per frame).
    void Poll();

    /// @brief Give the latest polled frame.
    /// @return Frame valid until the next Poll().
    const TouchFrame &Frame();

    /// @brief Consume the oldest queued tap, if any.
    /// Taps queue in Poll() and expire after 0.5s, so one touch fires
    /// exactly once no matter which layer consumes it.
    /// @param xOut Tap X in design space.
    /// @param yOut Tap Y in design space.
    /// @return True when a tap was consumed.
    bool TakeTap(float *xOut, float *yOut);

    /// @brief Reset the touch state machine (modal transitions).
    /// Drops queued taps and releases tracked fingers so a touch that
    /// opened a modal can never act inside it.
    void Disarm();
} /* namespace Touch */
