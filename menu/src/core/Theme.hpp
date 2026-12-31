/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

/// The theme on screen. The system only knows light and dark; "Basic Black" is dark with a flag
/// of our own. Colours belong to the layout files.
namespace Theme {
    /// As the themes page and the layouts number them.
    enum Mode { Light, Dark, Black };

    /// @brief Read the system setting.
    /// @return True when the theme changed.
    bool Refresh();

    /// @brief The theme, as of the last Refresh().
    Mode Current();

    /// @brief Whether the theme has dark colours (Basic Dark or Basic Black), as of the last Refresh().
    bool IsDark();

    /// @brief Whether dark is shown as Basic Black.
    bool BlackChosen();

    /// @brief Keep that choice on the SD card.
    void ChooseBlack(bool black);
} /* namespace Theme */
