/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "btaudio.hpp"
#include <shared/logging.hpp>
#include <stdio.h>
#include <string.h>

namespace btaudio {
namespace {

    constexpr s32 kMaxDevices = 15;

    bool s_searching = false;

    bool Same(const BtdrvAddress &a, const BtdrvAddress &b)
    {
        return memcmp(a.address, b.address, sizeof(a.address)) == 0;
    }

    void Hex(const BtdrvAddress &a, char *out)
    {
        for (int i = 0; i < 6; i++)
            snprintf(out + i * 2, 3, "%02X", a.address[i]);
    }

    bool Parse(const char *text, BtdrvAddress *out)
    {
        unsigned v[6] = {};
        if (sscanf(text, "%2x%2x%2x%2x%2x%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
            return false;
        for (int i = 0; i < 6; i++)
            out->address[i] = (u8)v[i];
        return true;
    }

    /* Joy-Con used as a pair are two controllers; the ones on the rails of a handheld are none. */
    int WirelessControllers()
    {
        int n = 0;
        for (int i = HidNpadIdType_No1; i <= HidNpadIdType_No8; i++) {
            const u32 style = hidGetNpadStyleSet((HidNpadIdType)i);
            if (style != 0)
                n += (style & HidNpadStyleTag_NpadJoyDual) ? 2 : 1;
        }
        return n;
    }

    int List(bool found, char *out, unsigned cap)
    {
        if (!Open())
            return -1;
        static BtmAudioDevice devices[kMaxDevices], connected[kMaxDevices];
        s32 count = 0, linked = 0;
        const Result rc = found ? btmsysGetDiscoveredAudioDevice(devices, kMaxDevices, &count)
                                : btmsysGetPairedAudioDevices(devices, kMaxDevices, &count);
        if (R_FAILED(rc))
            return -1;
        if (R_FAILED(btmsysGetConnectedAudioDevices(connected, kMaxDevices, &linked)))
            linked = 0;
        unsigned n = 0;
        out[0] = 0;
        for (s32 i = 0; i < count && i < kMaxDevices; i++) {
            char address[13];
            Hex(devices[i].addr, address);
            bool on = false;
            for (s32 k = 0; k < linked && k < kMaxDevices; k++)
                on = on || Same(connected[k].addr, devices[i].addr);
            devices[i].name[sizeof(devices[i].name) - 1] = 0;
            for (char *c = devices[i].name; *c; c++)
                *c = *c == '\n' || *c == '\r' ? ' ' : *c;
            const int len = snprintf(out + n, cap - n, "%d%s%s\n", on ? 1 : 0, address,
                                     devices[i].name[0] ? devices[i].name : address);
            if (len < 0 || n + (unsigned)len >= cap)
                break;
            n += (unsigned)len;
        }
        out[n] = 0;
        return (int)n;
    }

} // namespace

bool Open()
{
    static bool s_open = false;
    if (!s_open)
        s_open = R_SUCCEEDED(btmsysInitialize());
    return s_open;
}

bool Get(const char *key, int *out)
{
    if (strcmp(key, "btState") == 0) {
        bool on = false;
        if (R_FAILED(setsysInitialize()))
            return false;
        const Result rc = setsysGetBluetoothEnableFlag(&on);
        setsysExit();
        if (R_FAILED(rc))
            return false;
        *out = (on ? 0 : 1) | (WirelessControllers() >= 3 ? 2 : 0);
        return true;
    }
    if (strcmp(key, "btBusy") == 0) {
        bool busy = false;
        if (!Open() || R_FAILED(btmsysIsConnectingAudioDevice(&busy)))
            return false;
        *out = busy;
        return true;
    }
    return false;
}

bool Set(const char *key, int value)
{
    if (strcmp(key, "btSearch") != 0)
        return false;
    if (value) {
        if (!Open())
            return false;
        const Result rc = btmsysStartAudioDeviceDiscovery();
        s_searching = s_searching || R_SUCCEEDED(rc);
        if (R_FAILED(rc))
            logging::LogLine("[bt] discovery did not start (0x%X)", rc);
        return R_SUCCEEDED(rc);
    }
    if (s_searching) {
        btmsysStopAudioDeviceDiscovery();
        s_searching = false;
    }
    return true;
}

int Text(const char *key, char *out, unsigned cap)
{
    if (strcmp(key, "btPaired") == 0)
        return List(false, out, cap);
    if (strcmp(key, "btFound") == 0)
        return List(true, out, cap);
    return -1;
}

bool SetText(const char *key, const char *value)
{
    BtdrvAddress address = {};
    if (!Open() || !Parse(value, &address))
        return false;
    Result rc = 0;
    if (strcmp(key, "btConnect") == 0)
        rc = btmsysConnectAudioDevice(address);
    else if (strcmp(key, "btDisconnect") == 0)
        rc = btmsysDisconnectAudioDevice(address);
    else if (strcmp(key, "btRemove") == 0)
        rc = btmsysRemoveAudioDevicePairing(address);
    else
        return false;
    if (R_FAILED(rc))
        logging::LogLine("[bt] %s failed (0x%X)", key, rc);
    return R_SUCCEEDED(rc);
}

} // namespace btaudio
