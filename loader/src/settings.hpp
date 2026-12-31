/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* System settings by name, for the settings screen. A layout file names them ("key"), so a
   value is a plain number; what the numbers mean is written next to each row there. */

#pragma once
#include <switch.h>

/* main.cpp: the open default display, 0 if there is none. */
u64 DefaultDisplayId();

namespace settings {

    /// @return False when the name is unknown or the system refuses; out is left alone then.
    bool Get(const char *key, int *out);

    /// @return False when the name is unknown, read only, or the system refuses.
    bool Set(const char *key, int value);

    /// @brief A setting that is a text.
    /// @return Its length, or -1.
    int Text(const char *key, char *out, unsigned cap);

    /// @return False when the name is unknown, read only, or the system refuses.
    bool SetText(const char *key, const char *value);

} // namespace settings
