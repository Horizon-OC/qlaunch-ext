/* qlaunch-ext layout module host (C) 2026 Souldbminer */
/* Licensed under the GPLv2                             */
#pragma once
#include <switch.h>

/// Loads <pack>/layout.dnro, which draws and drives the screens.
namespace LayoutMod {
    /// @brief Load and boot the pack's layout module.
    /// @param packDir Theme pack directory.
    /// @return True when the module is running.
    bool Boot(const char *packDir);

    /// @brief Shut down and unload the module.
    void Shutdown();

    /// @brief Go back to the home screen.
    void Home();

    /// @brief The menu is back in front after software was.
    void Return();

    /// @brief Draw the current screen.
    void Draw();

    /// @brief Hand one frame of buttons and touches to the current screen.
    void Input(u64 buttonsDown, u64 buttonsHeld);
} /* namespace LayoutMod */
