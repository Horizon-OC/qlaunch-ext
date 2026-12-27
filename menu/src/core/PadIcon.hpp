/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#pragma once

namespace PadIcon {
    /// @brief Poll connected styles into the cached pad icon.
    void Tick();

    /// @brief Give the glyph for the current controller type.
    /// @return Glyph codepoint.
    unsigned Glyph();

} // namespace PadIcon
