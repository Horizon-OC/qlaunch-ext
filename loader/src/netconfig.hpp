/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* The Internet settings by name, for the settings screen (every key starts with "inet"):
   the connection's status, the saved and found networks, and one network's settings being
   edited (the draft). Texts with several values are "field=value" or one entry a line. */

#pragma once
#include <switch.h>

namespace netconfig {

    bool Get(const char *key, int *out);
    bool Set(const char *key, int value);
    int Text(const char *key, char *out, unsigned cap);
    bool SetText(const char *key, const char *value);

} // namespace netconfig
