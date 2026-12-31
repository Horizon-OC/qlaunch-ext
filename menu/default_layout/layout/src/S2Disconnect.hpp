/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "Json.hpp"
#include "S2Document.hpp"

/// Stock's SetControllerDisconnect: X is held on a ring (LSetKeyMeter) to clear every controller
/// pairing. S2Document shows it as the document of kind "disconnect".
namespace S2Disconnect {

    void Read(const JxDoc &d, int obj);

    void Open(const MenuHostApi *host);

    /// @brief True once the pairings are cleared: stock goes back to the settings.
    bool Left();

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float dx);
    void Input(const MenuHostApi *host, const S2Document::Pad &pad);

} /* namespace S2Disconnect */
