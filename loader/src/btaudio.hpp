/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <switch.h>

/* Bluetooth audio (btm:sys, 13.0.0+), reached through the settings calls with keys starting "bt".
 *
 * Get  btState       bit 0: Bluetooth is off; bit 1: three or more wireless controllers
 *      btBusy        a connection is being made
 * Set  btSearch      1: look for devices, 0: stop
 * Text btPaired, btFound   one "C<12 hex digits><name>" per line; C is 1 when connected
 * SetText btConnect, btDisconnect, btRemove   the 12 hex digits */
namespace btaudio {

    /* The one btm:sys session, opened on first use and never closed. btm queues a message every time a
     * session closes and aborts when 20 are waiting, which polling reaches while it is connecting. */
    bool Open();

    bool Get(const char *key, int *out);
    bool Set(const char *key, int value);
    int Text(const char *key, char *out, unsigned cap);
    bool SetText(const char *key, const char *value);

} // namespace btaudio
