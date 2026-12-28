/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "Json.hpp"
#include "S2Document.hpp"

/// Stock's SetDateMain, SetTimeZone and SetDateTime: the Date and Time page with its time zone
/// list and its date spinner. S2Document shows it as the document of kind "date".
namespace S2DateTime {

    void Read(const JxDoc &d, int obj);
    void Unload();

    /// @return The name stock gives the group of cities a location is in, or the location itself.
    const char *ZoneLabel(const char *location);

    void Open(const MenuHostApi *host, S2Document::Area area);
    void SetStyle(const S2Document::Style &style);
    const char *Title();

    /// @brief Leave the view over the first one, or animate the first one away.
    /// @return False when there is nothing to animate.
    bool Back();

    /// @return Whether the first view is gone after Back().
    bool Left();

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float opacity);
    void Input(const MenuHostApi *host, const S2Document::Pad &pad);

} /* namespace S2DateTime */
