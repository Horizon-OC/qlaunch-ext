/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#pragma once

namespace Avatars {
    /// @brief Refresh cached avatar images from accounts.
    void Refresh();

    /// @brief Number of cached avatars.
    /// @return Avatar count.
    int Count();

    /// @brief Look up the icon slot for an avatar.
    /// @param i Avatar index.
    /// @return HUD icon slot, or <= 0 when missing.
    int Slot(int i);

    /// @brief Look up who plays the running software, at most 4 users.
    void RefreshPlayers();
    int PlayerCount();

    /// @brief Round picture of a player, 48 pixels.
    /// @return Texture slot, or -1 without a picture.
    int PlayerSlot(int index);

    /// @brief The nickname of an avatar's user; empty when unknown.
    const char *Name(int i);

    /// @brief The 120 pixel round picture of an avatar's user; -1 without one.
    int Picture(int i);
} // namespace Avatars
