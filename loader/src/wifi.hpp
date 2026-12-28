/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* WiFi control over nifm for menus. Connect and test run on a worker
   thread: start one, then poll JobState() until it leaves Running. */

#pragma once
#include <switch.h>
#include "qext.hpp"

namespace wifi {

    enum JobState {
        JobState_Idle    = 0,
        JobState_Running = 1,
        JobState_Ok      = 2,
        JobState_Failed  = 3,
    };

    /* Wireless radio on (1), off (0), or -1 on error. */
    int Enabled();

    /* Turn the wireless radio on or off. */
    Result SetEnabled(bool on);

    /* Save a WPA2-PSK profile for ssid and connect to it (blocking up to
       about 30 s on the worker). Empty passphrase is rejected. */
    int ConnectStart(const char *ssid, const char *passphrase);

    /* Connect to the saved profile the system would pick. */
    int ConnectSavedStart();

    /* Open a TCP connection to host:80 (blocking up to 5 s on the worker). */
    int TestStart(const char *host);

    /* Current job state (JobState_*). */
    int JobStateNow();

    /* Give up on a connect that is running. */
    void Cancel();

    /* Result of the last finished job (0 on success). */
    Result JobResult();

    /* Ask an NTP server for the time, as seconds since 1970 (blocking up to a few seconds).
       False without a connection or an answer. */
    bool NtpTime(u64 *posix);

    /* Writes the current IPv4 address as "a.b.c.d".
       Returns the length written, 0 when there is no address, or -1 on error. */
    int Ip(char *out, unsigned cap);

    /* Start a connect job for a saved profile (blocking up to about 30 s on the worker). */
    int ConnectProfileStart(const unsigned char *uuid);

    /* The last connect failed because the network wants a sign-in in the browser. */
    bool NeedsSignIn();

    /* Open the system's sign-in applet for it. */
    Result SignIn();

    /* Current connection status and connected profile uuid. */
    Result Status(QextWifiStatus *out);

    /* Saved User profiles into out (up to max). Returns the count, or -1. */
    int SavedList(QextWifiSaved *out, int max);

    /* Read a saved profile's IP, DNS and proxy settings. */
    Result SavedSettings(const unsigned char *uuid, QextWifiNetSettings *out);

    /* Set a profile's IP (automatic or manual) and DNS (automatic or manual).
       Manual values must be dotted quads; dns2 may be empty (0.0.0.0). */
    Result SetIp(const unsigned char *uuid, int ipAuto, const char *ip, const char *mask,
                 const char *gateway, int dnsAuto, const char *dns1, const char *dns2);

    /* Enable or disable the profile's proxy. host is required when enabled. */
    Result SetProxy(const unsigned char *uuid, int enabled, const char *host, unsigned port);

    /* Delete a saved profile (IGeneralService cmd 10, RemoveNetworkProfile). */
    Result Remove(const unsigned char *uuid);

    /* Start a raw scan job on the worker. Returns 0, or -1 when busy. */
    int ScanStart();

    /* JobState_* of the last scan, or JobState_Idle when the last job was not a scan. */
    int ScanStateNow();

    /* Entry count the system reported for the last successful scan. */
    unsigned ScanEntryCount();

    /* One access point of the last scan, strongest first, one per name and security. */
    struct AccessPoint {
        char ssid[0x21];
        u8 bars;           /* 0-3 */
        u8 authentication; /* NifmAuthentication */
        u8 encryption;     /* NifmEncryption */
        bool supported;
    };

    /* The last scan's access points into out (up to max). Returns the count; 0 while scanning. */
    int ScanResults(AccessPoint *out, int max);

    /* Step the last scan stopped at (ScanStep_*), or 0 when it did not fail. */
    int ScanStepNow();

} // namespace wifi
