/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

struct MenuHostApi;
struct LayoutTouch;

/// What qlaunch does between choosing a title and starting it (AppAlcLaunchRights): checks whether
/// this system may play it, over the internet when it has to. Its dialogs are in dialogs.json.
namespace S2Rights {

    /// @brief Start the selected title, after the check. Titles that need no check start right away.
    void Launch(const MenuHostApi *host, unsigned long long titleId, unsigned long long held);

    /// @brief Ask who plays, then start the title. For titles that need a user and have none yet.
    void AskUser(const MenuHostApi *host, unsigned long long titleId);

    /// @brief True while it checks or asks; input belongs to it.
    bool IsActive();

    /// @brief Stop at once. The caller removes the dialog.
    void Drop();

    /// @brief One frame.
    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount);

} /* namespace S2Rights */
