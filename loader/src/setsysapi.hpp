/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* Typed wrappers around set:sys for menus. Each call opens its own
   session, so they work after the loader's startup setsysExit(). */

#pragma once
#include <switch.h>

namespace setsysapi {

    /* Color set (system light/dark theme). */
    Result GetColorSet(ColorSetId *out);
    Result SetColorSet(ColorSetId id);

    /* Lock screen after sleep. */
    Result GetLockScreen(bool *out);
    Result SetLockScreen(bool on);

    /* Screen brightness and auto-brightness. */
    Result GetBacklight(SetSysBacklightSettings *out);
    Result SetBacklight(const SetSysBacklightSettings *in);

    /* TV / display output (resolution, RGB range, HDR flags, ...). */
    Result GetTv(SetSysTvSettings *out);
    Result SetTv(const SetSysTvSettings *in);

    /* Per-device volume. device: 0 console, 1 headphone, 2 tv. volume: 0-15. */
    Result GetAudioVolume(int device, SetSysAudioVolume *out);
    Result SetAudioVolume(int device, const SetSysAudioVolume *in);

    /* Notification flags, volume and quiet hours. */
    Result GetNotifications(SetSysNotificationSettings *out);
    Result SetNotifications(const SetSysNotificationSettings *in);

    /* Primary album storage: 0 NAND, 1 SD card. */
    Result GetPrimaryAlbumStorage(int *out);
    Result SetPrimaryAlbumStorage(int storage);

    /* Master vibration volume (0.0-1.0). */
    Result GetVibrationVolume(float *out);
    Result SetVibrationVolume(float volume);

    /* Generic read of a named settings item (for example "eula", "item key"). */
    Result GetSettingsItem(const char *name, const char *key, void *out, size_t cap, u64 *sizeOut);

} // namespace setsysapi
