/* qlaunch-ext layout module API (C) 2026 Souldbminer */
/* Licensed under the GPLv2                          */
#pragma once

#ifndef QLAUNCH_HOOK
#define QLAUNCH_HOOK __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

    /// @brief Version of these exports and of MenuHostApi. Bump it when either changes.
    constexpr int kLayoutApiVersion = 20;

    /// @brief Touch phases, matching Touch::kTouchDown/Held/Up.
    constexpr int kLayoutTouchDown = 0;
    constexpr int kLayoutTouchHeld = 1;
    constexpr int kLayoutTouchUp = 2;

    /// @brief One tracked finger, in 1920x1080 design units.
    struct LayoutTouch {
        float x;
        float y;
        int fingerId;
        int phase;
    };

    struct MenuHostApi;

    /// @brief Give kLayoutApiVersion.
    QLAUNCH_HOOK int LayoutApiVersion(void);

    /// @brief Load the layout's screens.
    /// @param hostApi Host table (never null, valid until LayoutShutdown).
    /// @param packDir Theme pack directory.
    /// @return 0 to stay loaded.
    QLAUNCH_HOOK int LayoutBoot(const struct MenuHostApi *hostApi, const char *packDir);

    /// @brief Draw the current screen.
    QLAUNCH_HOOK void LayoutDraw(const struct MenuHostApi *hostApi);

    /// @brief Handle one frame of input.
    /// @param buttonsDown Buttons pressed this frame.
    /// @param buttonsHeld Buttons held.
    /// @param touches Touch points (may be null when untouched).
    /// @param touchCount Touch point count.
    QLAUNCH_HOOK void LayoutInput(const struct MenuHostApi *hostApi, unsigned long long buttonsDown,
                                  unsigned long long buttonsHeld, const struct LayoutTouch *touches,
                                  int touchCount);

    /// @brief HOME was pressed: go back to the home screen at once.
    QLAUNCH_HOOK void LayoutHome(const struct MenuHostApi *hostApi);

    /// @brief The menu is back in front after appActivate gave the screen to software. That software may have ended.
    QLAUNCH_HOOK void LayoutReturn(const struct MenuHostApi *hostApi);

    /// @brief Shut down before the module is unloaded.
    QLAUNCH_HOOK void LayoutShutdown(const struct MenuHostApi *hostApi);

#ifdef __cplusplus
} /* extern C */
#endif
