/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* The console's time zone files (TZif, RFC 8536), read without the time service. */
namespace tzif {

    /* Seconds east of UTC at a time (seconds since 1970). False when the data cannot be read. */
    bool Offset(const uint8_t *data, size_t size, int64_t time, int32_t *offset);

} // namespace tzif
