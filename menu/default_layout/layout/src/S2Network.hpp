/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "S2Document.hpp"

/// Stock's NetWifi, NetWifiDetail and NetTest: the saved and found networks, one network's settings,
/// and the connection test. A page of kind "net" (the list) or "nettest" (the test) of settings.json.
/// Everything is read and done by name through the host (the "inet" settings).
namespace S2Network {

    void SetStyle(const S2Document::Style &style);

    /// @param page How one view gives way to another: as the page itself comes and goes, sliding by shift.
    void Open(const MenuHostApi *host, S2Document::Area area, bool test, const S2Kit::InOut &page, float shift);
    void Close();

    const char *Title();
    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float opacity, float dx);
    /// @brief The popup of a network or a choice, over the whole screen.
    void DrawOver(const S2Document::Ink &ink);
    void Input(const MenuHostApi *host, const S2Document::Pad &pad);

    /// @return False when the page is to be left.
    bool Back();

    bool Takes();
    bool Searches();

    /// @brief Whether the cursor is on a password, which Y shows.
    bool ViewsPassword();

    /// @return Whether the open dialog is one of these.
    bool Busy();
    /// @brief A button of that dialog was pressed.
    void Answer(const MenuHostApi *host, const char *button);

} /* namespace S2Network */
