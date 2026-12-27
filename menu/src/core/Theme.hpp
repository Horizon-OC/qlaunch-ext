/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

/// The system's light or dark setting. Colours belong to the layout files.
namespace Theme {
    /// @brief Read the system setting.
    /// @return True when it changed.
    bool Refresh();

    /// @brief Whether the dark theme is on, as of the last Refresh().
    bool IsDark();
} /* namespace Theme */
