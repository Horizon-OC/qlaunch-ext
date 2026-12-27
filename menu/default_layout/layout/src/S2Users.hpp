/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

struct MenuHostApi;
struct LayoutTouch;

/// Who plays (stock ActSelectPlayer of the player selection applet), described by users.json.
namespace S2Users {

    /* What Input gives; 0 and up is the index of the chosen user. */
    enum Result { AddUser = -4, Waiting = -3, Cancelled = -2, Skipped = -1 };

    /// @brief Read <packDir>/assets/layouts/users.json and its picture.
    bool Load(const char *packDir);
    void Unload(const MenuHostApi *host);

    /// @brief Bring the sheet up.
    /// @param canSkip Offer "Skip": the software starts without a user.
    /// @return False when it cannot be shown.
    bool Open(const MenuHostApi *host, bool canSkip);

    /// @brief True until the closing animation has ended; input belongs to it.
    bool IsActive();

    /// @brief Remove it at once.
    void Drop();

    void Draw(const MenuHostApi *host);

    /// @brief One frame.
    /// @return The answer, once, after the sheet has left the screen. AddUser leaves the sheet up: make the
    ///         user, and it shows the new list.
    int Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
              const LayoutTouch *touches, int touchCount);

} /* namespace S2Users */
