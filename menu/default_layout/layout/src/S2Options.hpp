/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <switch.h>

struct MenuHostApi;
struct LayoutTouch;

/// The options of one title (stock Opt.buil), drawn over the home screen.
namespace S2Options {

    /// @brief Read <packDir>/assets/layouts/options.json and its picture.
    bool Load(const char *packDir);
    void Unload(const MenuHostApi *host);

    /// @brief Open for a title.
    /// @return False when the screen cannot be drawn.
    bool Open(const MenuHostApi *host, u64 titleId);

    /// @brief Close without an animation.
    void Close();

    /// @brief True from Open until the closing animation has ended; input belongs to this screen.
    bool IsActive();

    /// @brief True while the screen is on top, so not during the closing animation.
    bool IsOpen();

    void Draw(const MenuHostApi *host);
    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount);

} /* namespace S2Options */
