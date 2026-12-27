/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

struct MenuHostApi;
struct LayoutTouch;

/// What qlaunch asks when a title that is being downloaded or updated gets started
/// (AppAlcDownloadApplication). Its dialogs are in dialogs.json.
namespace S2Download {

    /// @brief Ask first when the title is being downloaded or updated.
    /// @return False when nothing runs, so the title can start right away.
    bool Open(const MenuHostApi *host, unsigned long long titleId);

    /// @brief True while it asks; input belongs to it.
    bool IsActive();

    /// @brief Stop at once. The caller removes the dialog.
    void Drop();

    /// @brief One frame. Starts the title once the user chose that, or once the download is done.
    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount);

} /* namespace S2Download */
