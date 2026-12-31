/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/// @file S2Calibrate.hpp
/// @brief Calibrate Control Sticks and Calibrate Motion Controls, as documents of System Settings.
///
/// The steps are those of Switch 1's own screens; the pictures, text and positions are stock's.

#pragma once

#include "S2Document.hpp"

namespace S2Calibrate {

    /// @brief The theme the pictures come from.
    void Load(const char *packDir);

    /// @brief Read a document of kind "calibration"; which of the three it is, for Open.
    int Read(const JxDoc &d, int obj);

    /// @return False when it may not start; a dialog then says why.
    bool Open(const MenuHostApi *host, int which);

    /// @brief Whether a motion calibration has ended and its page is to be left.
    bool Left();

    /// @brief Leave, cancelling a calibration that is under way.
    void Close(const MenuHostApi *host);

    void Unload(const MenuHostApi *host);

    /// @brief A frame's work that can open a dialog; call before the page draws.
    void Tick(const MenuHostApi *host);

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float dx);

    void Input(const MenuHostApi *host, const S2Document::Pad &pad);

    /// @brief Go back a step. False when the document itself is to close.
    bool Back(const MenuHostApi *host);

    /// @brief The button of a dialog this opened.
    bool Answer(const MenuHostApi *host, const char *button);

    /// @brief The footer's keys beside Back, rightmost first; null past the last.
    const char *Key(int index, unsigned long long &button, const char *&glyph);

} /* namespace S2Calibrate */
