/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* What the legal pages of System Settings show, read from where the stock menu reads it. */

#pragma once
#include <switch.h>

namespace legal {

    /// @brief One of "eula", "eulaTitle", "elabel" (a PNG, not a string), "batteryLot", "serialL",
    /// "serialR", "serialPad".
    /// @return Its length, or -1 when there is no such thing or the key is unknown. A controller that
    /// is there but does not tell its number gives 0.
    int Read(const char *key, char *out, unsigned cap);

} // namespace legal
