/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

struct MenuHostApi;
struct LayoutTouch;

/// System Settings (stock Set of the settings applet): categories on the left, their page on the right.
/// Described by settings.json; the values are read and written by name through the host.
namespace S2Settings {

    /// @brief Read <packDir>/assets/layouts/settings.json and its picture.
    bool Load(const char *packDir);
    void Unload(const MenuHostApi *host);

    /// @return False when it cannot be shown.
    bool Open(const MenuHostApi *host);

    /// @brief Remove it at once.
    void Close();

    /// @brief True until the closing animation has ended; input belongs to it.
    bool IsActive();

    /// @brief True while it is up and not on its way out.
    bool IsOpen();

    void Draw(const MenuHostApi *host);
    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount);

} /* namespace S2Settings */
