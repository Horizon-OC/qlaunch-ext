/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */
#pragma once
#include <switch.h>
#include "MenuHost.hpp"

constexpr int kAppMaxTitles = 256;

/// The menu core: the title list, launching, and the per-frame pump. What is on
/// screen and how input moves through it belongs to the layout module.
namespace App {
    /// @brief Boot the menu: gfx, font, layout, sound, input.
    /// @param win Native window handle.
    /// @return True on success.
    bool Boot(NWindow *win);

    /// @brief Main per-frame pump: input, draw, audio.
    void Loop();

    /// @brief Shut down subsystems and mark input dead.
    void Shutdown();

    /// @brief Handle foregrounding: refresh caches, tell the layout when software was in front.
    void OnOpen();

    /// @brief Handle a content reload.
    void OnReload();

    /// @brief Handle a HOME press: close what is open, select the first title.
    void OnHome();

    /// @brief Handle the power button (currently a no-op hook).
    void OnPower();

    /// @brief Refresh the title cache and re-sync icons.
    void RefreshTitles();

    /// @brief Keep the title list while titles come and go (MenuHostApi::holdTitles).
    void HoldTitles(int mode);

    /// @brief Number of titles.
    int RowCount();

    /// @brief Title by index (clamped).
    const AppRow &Row(int index);

    /// @brief Selected title.
    int Sel();

    /// @brief Set the selected title.
    void SetSel(int index);

    /// @brief Start or resume the selected title, unless its card is missing or other software is running.
    /// Sound and screen are up to the layout.
    /// @return True when it is in front now.
    bool Activate();

    /// @brief Last picture of the running software, 1280x720.
    /// @return Texture slot, or -1 without one.
    int Picture();

    /// @brief Menu time in seconds (60 Hz ticks).
    float Time();
} /* namespace App */
