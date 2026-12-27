/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "setsysapi.hpp"

namespace {

    /* Opens set:sys for one call. Init is refcounted by libnx, so this is
       safe even while the loader holds its own session. */
    struct SetsysSession {
        Result rc;

        SetsysSession() : rc(setsysInitialize()) {}
        ~SetsysSession()
        {
            if (R_SUCCEEDED(rc))
                setsysExit();
        }
    };

    constexpr int kAudioDeviceCount = 3;
    constexpr u8 kAudioVolumeMax = 15;

} // namespace

namespace setsysapi {

    Result GetColorSet(ColorSetId *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetColorSetId(out);
    }

    Result SetColorSet(ColorSetId id)
    {
        if (id != ColorSetId_Light && id != ColorSetId_Dark)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetColorSetId(id);
    }

    Result GetLockScreen(bool *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetLockScreenFlag(out);
    }

    Result SetLockScreen(bool on)
    {
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetLockScreenFlag(on);
    }

    Result GetBacklight(SetSysBacklightSettings *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetBacklightSettings(out);
    }

    Result SetBacklight(const SetSysBacklightSettings *in)
    {
        if (!in)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetBacklightSettings(in);
    }

    Result GetTv(SetSysTvSettings *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetTvSettings(out);
    }

    Result SetTv(const SetSysTvSettings *in)
    {
        if (!in)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetTvSettings(in);
    }

    Result GetAudioVolume(int device, SetSysAudioVolume *out)
    {
        if (!out || device < 0 || device >= kAudioDeviceCount)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetAudioVolume((SetSysAudioDevice)device, out);
    }

    Result SetAudioVolume(int device, const SetSysAudioVolume *in)
    {
        if (!in || device < 0 || device >= kAudioDeviceCount || in->volume > kAudioVolumeMax)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetAudioVolume((SetSysAudioDevice)device, in);
    }

    Result GetNotifications(SetSysNotificationSettings *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetNotificationSettings(out);
    }

    Result SetNotifications(const SetSysNotificationSettings *in)
    {
        if (!in)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetNotificationSettings(in);
    }

    Result GetPrimaryAlbumStorage(int *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        SetSysPrimaryAlbumStorage storage = SetSysPrimaryAlbumStorage_Nand;
        Result rc = setsysGetPrimaryAlbumStorage(&storage);
        if (R_SUCCEEDED(rc))
            *out = (int)storage;
        return rc;
    }

    Result SetPrimaryAlbumStorage(int storage)
    {
        if (storage != SetSysPrimaryAlbumStorage_Nand && storage != SetSysPrimaryAlbumStorage_SdCard)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetPrimaryAlbumStorage((SetSysPrimaryAlbumStorage)storage);
    }

    Result GetVibrationVolume(float *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetVibrationMasterVolume(out);
    }

    Result SetVibrationVolume(float volume)
    {
        if (!(volume >= 0.0f && volume <= 1.0f))
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysSetVibrationMasterVolume(volume);
    }

    Result GetSettingsItem(const char *name, const char *key, void *out, size_t cap, u64 *sizeOut)
    {
        if (!name || !key || !out || !sizeOut || cap == 0)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        SetsysSession s;
        if (R_FAILED(s.rc))
            return s.rc;
        return setsysGetSettingsItemValue(name, key, out, cap, sizeOut);
    }

} // namespace setsysapi
