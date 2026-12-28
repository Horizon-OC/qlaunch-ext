/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

/* "Synchronize Clock Using the Internet" done as QuickNTP does it: an NTP server is asked and its
 * answer written to the network system clock, which the user clock then follows. Nothing is asked
 * of Nintendo's servers. */
namespace ntp {

    /* Sync on a worker thread, waiting a while for a connection. Does nothing when the switch is off
     * or a sync is already running. */
    void Request();

} // namespace ntp
