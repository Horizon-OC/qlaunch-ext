/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "HostApi.hpp"
#include "LayoutApi.hpp"
#include "Gfx.hpp"
#include "Font.hpp"
#include "Theme.hpp"
#include "Icons.hpp"
#include "App.hpp"
#include "Clock.hpp"
#include "Sfx.hpp"
#include "Qext.hpp"
#include "Log.hpp"
#include "Avatars.hpp"
#include "PadIcon.hpp"
#include "Touch.hpp"
#include "Packs.hpp"
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace HostApi {

    namespace {

        void GfxPushPanelThunk(float positionX, float positionY, float width, float height, float cornerRadius,
                               float red, float green, float blue, float alpha)
        {
            Gfx::PushPanel(positionX, positionY, width, height, cornerRadius, red, green, blue, alpha);
        }

        unsigned GfxPushIconThunk(float positionX, float positionY, float width, float height,
                                  float cornerTopLeft, float cornerTopRight, float cornerBottomRight, float cornerBottomLeft,
                                  float red, float green, float blue, float border, int textureSlot,
                                  float leftU, float topV, float rightU, float bottomV, float edgeBlend, float alpha)
        {
            return Gfx::PushIcon(positionX, positionY, width, height,
                                 cornerTopLeft, cornerTopRight, cornerBottomRight, cornerBottomLeft,
                                 red, green, blue, border, textureSlot,
                                 leftU, topV, rightU, bottomV, edgeBlend, alpha);
        }

        void GfxPushQuadThunk(float positionX, float positionY, float width, float height,
                              float red, float green, float blue, float alpha)
        {
            Gfx::PushQuad(positionX, positionY, width, height, red, green, blue, alpha);
        }

        int GfxTexAllocThunk(void)
        {
            return Gfx::TexAlloc();
        }

        int GfxTexValidThunk(int textureSlot)
        {
            return Gfx::TexValid(textureSlot) ? 1 : 0;
        }

        void GfxTexFreeThunk(int textureSlot)
        {
            Gfx::TexFree(textureSlot);
        }

        int GfxTexUploadRgbaThunk(int textureSlot, const unsigned char *pixelData, int imageWidth, int imageHeight)
        {
            return Gfx::TexUpload(textureSlot, pixelData, imageWidth, imageHeight, Gfx::TexFormat::RGBA) ? 1 : 0;
        }

        void GfxIdentityRegisterThunk(const char *id, int persistent)
        {
            Gfx::IdentityRegister(id, persistent != 0);
        }

        void GfxIdentityBindThunk(const char *id, int slot)
        {
            Gfx::IdentityBind(id, slot);
        }

        void GfxIdentityPurgeThunk(const char *id)
        {
            Gfx::IdentityPurge(id);
        }

        void GfxIdentityUnregisterThunk(const char *id)
        {
            Gfx::IdentityUnregister(id);
        }

        float FontDrawThunk(const char *text, float positionX, float baselineY, float pixelSize,
                            float red, float green, float blue, float alpha)
        {
            return Font::Draw(text, positionX, baselineY, pixelSize, red, green, blue, alpha);
        }

        float FontMeasureThunk(const char *text, float pixelSize)
        {
            return Font::Measure(text, pixelSize);
        }

        void FontCenteredThunk(const char *text, float centerX, float baselineY, float pixelSize, float maxWidth,
                               float red, float green, float blue, float alpha)
        {
            Font::Centered(text, centerX, baselineY, pixelSize, maxWidth, red, green, blue, alpha);
        }

        int ThemeIsDarkThunk(void)
        {
            return Theme::IsDark() ? 1 : 0;
        }

        int IconsHudSlotThunk(int hudId)
        {
            return Icons::HudSlot(hudId);
        }

        float AppTimeThunk(void)
        {
            return App::Time();
        }

        const char *ClockTimeStrThunk(void)
        {
            return Clock::TimeStr();
        }

        unsigned ClockBattThunk(void)
        {
            return Clock::Batt();
        }

        int ClockChargingThunk(void)
        {
            return Clock::Charging();
        }

        int ClockWifiThunk(void)
        {
            return Clock::Wifi();
        }

        int ClockNetTypeThunk(void)
        {
            return Clock::NetType();
        }

        int ClockPlaneThunk(void)
        {
            return Clock::Plane();
        }

        void SfxPlayByNameThunk(const char *clipName)
        {
            Sfx::PlayByName(clipName);
        }

        int SfxPlayLinkThunk(const char *element, const char *event, float pitch)
        {
            return Sfx::PlayLink(element, event, pitch) ? 1 : 0;
        }

        void LogTextThunk(const char *text)
        {
            if (!text) {
                return;
            }

            Log::Line("%s", text);
        }

        int QextRefreshTitlesThunk(void)
        {
            return qext_refresh_titles();
        }

        int QextTitleCountThunk(void)
        {
            return qext_title_count();
        }

        unsigned long long QextTitleIdThunk(int titleIndex)
        {
            return qext_title_id(titleIndex);
        }

        int QextTitleNameThunk(int titleIndex, char *outputBuffer, unsigned outputCapacity)
        {
            return qext_title_name(titleIndex, outputBuffer, outputCapacity);
        }

        int QextTitleIconSizeThunk(int titleIndex)
        {
            return qext_title_icon_size(titleIndex);
        }

        int QextTitleIconThunk(int titleIndex, void *outputBuffer, unsigned bufferCapacity)
        {
            return qext_title_icon(titleIndex, outputBuffer, bufferCapacity);
        }

        int QextTitleEjectedThunk(int titleIndex)
        {
            return qext_title_ejected(titleIndex);
        }

        int QextAlbumRefreshThunk(void)
        {
            return qext_album_refresh();
        }

        int QextAlbumCountThunk(void)
        {
            return qext_album_count();
        }

        int QextAlbumThumbThunk(int albumIndex, void *outputBuffer, unsigned bufferCapacity)
        {
            return qext_album_thumb(albumIndex, outputBuffer, bufferCapacity);
        }

        int QextAlbumImageSizeThunk(int albumIndex)
        {
            return qext_album_image_size(albumIndex);
        }

        int QextAlbumImageThunk(int albumIndex, void *outputBuffer, unsigned bufferCapacity)
        {
            return qext_album_image(albumIndex, outputBuffer, bufferCapacity);
        }

        int QextAlbumIsMovieThunk(int albumIndex)
        {
            return qext_album_is_movie(albumIndex);
        }

        int QextLaunchTitleThunk(unsigned long long titleId)
        {
            return (int)qext_launch_title((u64)titleId);
        }

        int QextSleepThunk(void)
        {
            return (int)qext_sleep();
        }

        int QextLaunchAppletThunk(int appletKind)
        {
            return (int)qext_launch_applet(appletKind);
        }

        int QextGameRunningThunk(void)
        {
            return qext_game_running();
        }

        int QextGameHasForegroundThunk(void)
        {
            return qext_game_has_foreground();
        }

        unsigned long long QextSuspendedTitleThunk(void)
        {
            return qext_suspended_title();
        }

        int QextBatteryPercentThunk(void)
        {
            return qext_battery_percent();
        }

        int QextWifiSignalThunk(void)
        {
            return qext_wifi_signal();
        }

        int QextConnectionTypeThunk(void)
        {
            return qext_connection_type();
        }

        int QextAirplaneModeThunk(void)
        {
            return qext_airplane_mode();
        }

        int GfxTexLockThunk(int textureSlot, int width, int height, void **pixelsOut, int *pitchOut)
        {
            return Gfx::TexLock(textureSlot, width, height, pixelsOut, pitchOut) ? 1 : 0;
        }

        void GfxTexUnlockThunk(int textureSlot)
        {
            Gfx::TexUnlock(textureSlot);
        }

        void SfxVideoBeginThunk(void)
        {
            Sfx::VideoBegin();
        }

        void SfxVideoEndThunk(void)
        {
            Sfx::VideoEnd();
        }

        void SfxVideoPushThunk(const short *pcmFrames, unsigned frameCount)
        {
            Sfx::VideoPush(pcmFrames, frameCount);
        }

        void SfxVideoSeekToThunk(double positionSeconds)
        {
            Sfx::VideoSeekTo(positionSeconds);
        }

        double SfxVideoBufferedThunk(void)
        {
            return Sfx::VideoBuffered();
        }

        void SfxVideoSetPausedThunk(int paused)
        {
            Sfx::VideoSetPaused(paused != 0);
        }

        int QextAlbumMovieOpenThunk(int albumIndex)
        {
            return qext_album_movie_open(albumIndex) ? 1 : 0;
        }

        unsigned long long QextAlbumMovieSizeThunk(void)
        {
            return qext_album_movie_size();
        }

        int QextAlbumMovieReadThunk(unsigned long long offset, void *outputBuffer, unsigned bufferCapacity)
        {
            return qext_album_movie_read((u64)offset, outputBuffer, bufferCapacity);
        }

        void QextAlbumMovieCloseThunk(void)
        {
            qext_album_movie_close();
        }

        int QextHeapSetThunk(int heapProfile)
        {
            return qext_heap_set(heapProfile);
        }

        /* Loader qext heap/arena exports (resolved at load). */
        extern "C" int qext_heap_set_size(unsigned size_mb);
        extern "C" unsigned qext_heap_release(void);
        extern "C" unsigned long qext_arena_free_bytes(void);
        extern "C" unsigned long qext_arena_size(void);
        extern "C" unsigned qext_heap_size_mb(void);

        int QextHeapSetSizeThunk(unsigned sizeMb)
        {
            return qext_heap_set_size(sizeMb);
        }

        unsigned QextHeapReleaseThunk(void)
        {
            return qext_heap_release();
        }

        unsigned long QextArenaFreeBytesThunk(void)
        {
            return qext_arena_free_bytes();
        }

        unsigned long QextArenaSizeThunk(void)
        {
            return qext_arena_size();
        }

        unsigned QextSetsysGetColorSetThunk(ColorSetId *out) { return (unsigned)qext_setsys_get_color_set(out); }
        unsigned QextSetsysSetColorSetThunk(ColorSetId id) { return (unsigned)qext_setsys_set_color_set(id); }
        unsigned QextSetsysGetLockScreenThunk(int *out) { return (unsigned)qext_setsys_get_lock_screen(out); }
        unsigned QextSetsysSetLockScreenThunk(int on) { return (unsigned)qext_setsys_set_lock_screen(on); }
        unsigned QextSetsysGetBacklightThunk(SetSysBacklightSettings *out) { return (unsigned)qext_setsys_get_backlight(out); }
        unsigned QextSetsysSetBacklightThunk(const SetSysBacklightSettings *in) { return (unsigned)qext_setsys_set_backlight(in); }
        unsigned QextSetsysGetTvThunk(SetSysTvSettings *out) { return (unsigned)qext_setsys_get_tv(out); }
        unsigned QextSetsysSetTvThunk(const SetSysTvSettings *in) { return (unsigned)qext_setsys_set_tv(in); }
        unsigned QextSetsysGetAudioVolumeThunk(int device, SetSysAudioVolume *out)
        {
            return (unsigned)qext_setsys_get_audio_volume(device, out);
        }
        unsigned QextSetsysSetAudioVolumeThunk(int device, const SetSysAudioVolume *in)
        {
            return (unsigned)qext_setsys_set_audio_volume(device, in);
        }
        unsigned QextSetsysGetNotificationsThunk(SetSysNotificationSettings *out)
        {
            return (unsigned)qext_setsys_get_notifications(out);
        }
        unsigned QextSetsysSetNotificationsThunk(const SetSysNotificationSettings *in)
        {
            return (unsigned)qext_setsys_set_notifications(in);
        }
        unsigned QextSetsysGetPrimaryAlbumStorageThunk(int *out)
        {
            return (unsigned)qext_setsys_get_primary_album_storage(out);
        }
        unsigned QextSetsysSetPrimaryAlbumStorageThunk(int storage)
        {
            return (unsigned)qext_setsys_set_primary_album_storage(storage);
        }
        unsigned QextSetsysGetVibrationVolumeThunk(float *out) { return (unsigned)qext_setsys_get_vibration_volume(out); }
        unsigned QextSetsysSetVibrationVolumeThunk(float volume) { return (unsigned)qext_setsys_set_vibration_volume(volume); }
        unsigned QextSetsysGetSettingsItemThunk(const char *name, const char *key, void *out,
                                                unsigned long cap, unsigned long long *sizeOut)
        {
            return (unsigned)qext_setsys_get_settings_item(name, key, out, (size_t)cap, (u64 *)sizeOut);
        }
        int QextWifiEnabledThunk(void) { return qext_wifi_enabled(); }
        unsigned QextWifiSetEnabledThunk(int on) { return (unsigned)qext_wifi_set_enabled(on); }
        int QextWifiConnectStartThunk(const char *ssid, const char *passphrase)
        {
            return qext_wifi_connect_start(ssid, passphrase);
        }
        int QextWifiConnectSavedStartThunk(void) { return qext_wifi_connect_saved_start(); }
        int QextWifiTestStartThunk(const char *host) { return qext_wifi_test_start(host); }
        int QextWifiJobStateThunk(void) { return qext_wifi_job_state(); }
        unsigned QextWifiJobResultThunk(void) { return (unsigned)qext_wifi_job_result(); }
        int QextWifiIpThunk(char *out, unsigned cap) { return qext_wifi_ip(out, cap); }
        int QextWifiSavedListThunk(QextWifiSaved *out, int max) { return qext_wifi_saved_list(out, max); }
        unsigned QextWifiSavedSettingsThunk(const unsigned char *uuid, QextWifiNetSettings *out)
        {
            return (unsigned)qext_wifi_saved_settings(uuid, out);
        }
        unsigned QextWifiSetIpThunk(const unsigned char *uuid, int ipAuto, const char *ip, const char *mask,
                                    const char *gateway, int dnsAuto, const char *dns1, const char *dns2)
        {
            return (unsigned)qext_wifi_set_ip(uuid, ipAuto, ip, mask, gateway, dnsAuto, dns1, dns2);
        }
        unsigned QextWifiSetProxyThunk(const unsigned char *uuid, int enabled, const char *host, unsigned port)
        {
            return (unsigned)qext_wifi_set_proxy(uuid, enabled, host, port);
        }
        unsigned QextWifiRemoveThunk(const unsigned char *uuid) { return (unsigned)qext_wifi_remove(uuid); }
        int QextWifiConnectProfileStartThunk(const unsigned char *uuid)
        {
            return qext_wifi_connect_profile_start(uuid);
        }
        unsigned QextWifiStatusThunk(QextWifiStatus *out) { return (unsigned)qext_wifi_status(out); }
        int QextWifiScanStartThunk(void) { return qext_wifi_scan_start(); }
        int QextWifiScanStateThunk(void) { return qext_wifi_scan_state(); }
        unsigned QextWifiScanCountThunk(void) { return qext_wifi_scan_count(); }
        int QextWifiScanStepThunk(void) { return qext_wifi_scan_step(); }
        int QextSwkbdShowThunk(const char *initialText, const char *headerText, unsigned maxLength,
                               char *out, unsigned cap)
        {
            SwkbdOptions options{};
            options.initialText = initialText;
            options.headerText = headerText;
            options.maxLength = maxLength;
            options.blurBackground = 1;
            return qext_swkbd_show_ex(&options, out, cap);
        }

        int QextTitleVersionThunk(int titleIndex, char *outputBuffer, unsigned outputCapacity)
        {
            return qext_title_version(titleIndex, outputBuffer, outputCapacity);
        }

        int QextTitlePublisherThunk(int titleIndex, char *outputBuffer, unsigned outputCapacity)
        {
            return qext_title_publisher(titleIndex, outputBuffer, outputCapacity);
        }

        int QextTitleRenameThunk(unsigned long long titleId, const char *name)
        {
            return qext_title_rename(titleId, name);
        }

        int IconsSmallThunk(unsigned long long titleId, int size)
        {
            return Icons::Small(titleId, size);
        }

        int QextUpdateStateThunk(unsigned long long titleId) { return qext_update_state(titleId); }
        float QextUpdateProgressThunk(unsigned long long titleId) { return qext_update_progress(titleId); }
        int QextUpdateStartThunk(unsigned long long titleId, int task) { return qext_update_start(titleId, task); }
        int QextUpdateJobThunk(void) { return qext_update_job(); }
        void QextUpdateCancelThunk(void) { qext_update_cancel(); }
        int QextUpdateErrorThunk(void) { return qext_update_error(); }
        int QextDownloadDetailsThunk(unsigned long long titleId, QextDownload *out) { return qext_download_details(titleId, out); }
        int QextDownloadLaunchableThunk(unsigned long long titleId) { return qext_download_launchable(titleId); }
        int QextTitleInstalledThunk(unsigned long long titleId) { return qext_title_installed(titleId); }
        unsigned QextOpenLegalThunk(unsigned long long titleId, int page) { return qext_open_legal(titleId, page); }
        int QextRightsBeginThunk(unsigned long long titleId) { return qext_rights_begin(titleId); }
        int QextRightsRunThunk(void) { return qext_rights_run(); }
        int QextRightsPollThunk(void) { return qext_rights_poll(); }
        void QextRightsCancelThunk(void) { qext_rights_cancel(); }
        int QextRightsScreenThunk(void) { return qext_rights_screen(); }
        int QextTitleDataThunk(unsigned long long titleId) { return qext_title_data(titleId); }
        unsigned QextSaveTransferThunk(unsigned long long titleId) { return qext_save_transfer(titleId); }
        unsigned QextGameCloseThunk(int force) { return qext_game_close(force); }
        void HoldTitlesThunk(int mode) { App::HoldTitles(mode); }
        const char *AvatarNameThunk(int avatarIndex) { return Avatars::Name(avatarIndex); }
        int AvatarPictureThunk(int avatarIndex) { return Avatars::Picture(avatarIndex); }
        int QextUserNeededThunk(unsigned long long titleId) { return qext_user_needed(titleId); }
        int QextUserChooseThunk(unsigned long long titleId, int userIndex) { return qext_user_choose(titleId, userIndex); }
        void QextUserCreateThunk(void)
        {
            qext_user_create();
            Avatars::Refresh();
        }
        int PlayerCountThunk(void) { return Avatars::PlayerCount(); }
        int PlayerSlotThunk(int playerIndex) { return Avatars::PlayerSlot(playerIndex); }
        int GamePictureThunk(void) { return App::Picture(); }

        int GfxTexUploadR8Thunk(int textureSlot, const unsigned char *coverage, int imageWidth, int imageHeight)
        {
            return Gfx::TexUpload(textureSlot, coverage, imageWidth, imageHeight, Gfx::TexFormat::R8) ? 1 : 0;
        }

        unsigned QextHeapSizeMbThunk(void)
        {
            return qext_heap_size_mb();
        }

        int RowCountThunk(void)
        {
            return App::RowCount();
        }

        const AppRow *RowAtThunk(int rowIndex)
        {
            return &App::Row(rowIndex);
        }

        int AppSelectionThunk(void)
        {
            return App::Sel();
        }

        void AppSetSelectionThunk(int selection)
        {
            App::SetSel(selection);
        }

        int AppActivateThunk(unsigned long long heldButtons)
        {
            (void)heldButtons;
            return App::Activate() ? 1 : 0;
        }

        int PromptOpenGameThunk(unsigned long long heldButtons, unsigned long long launchTid)
        {
            (void)heldButtons;
            (void)launchTid;
            return 0;
        }

        const char *ClockAmPmThunk(void)
        {
            return Clock::AmPm();
        }

        int AvatarCountThunk(void)
        {
            return Avatars::Count();
        }

        int AvatarSlotThunk(int avatarIndex)
        {
            return Avatars::Slot(avatarIndex);
        }

        unsigned PadGlyphThunk(void)
        {
            return PadIcon::Glyph();
        }

        unsigned FontNextThunk(const char **textCursor)
        {
            return Font::Next(textCursor);
        }

        void RefreshTitlesThunk(void)
        {
            App::RefreshTitles();
        }

        int TakeTapThunk(float *xOut, float *yOut)
        {
            return Touch::TakeTap(xOut, yOut) ? 1 : 0;
        }

        /// @brief Maximum pack asset read (8MB covers fonts and PNG art).
        constexpr unsigned kPackAssetMax = 8u * 1024u * 1024u;

        int PackAssetSizeThunk(const char *assetName)
        {
            if (!assetName || !assetName[0]) {
                return -1;
            }

            unsigned assetSize = 0;
            unsigned char *assetData = Packs::ReadAsset(Packs::ActiveDir(), assetName,
                                                       kPackAssetMax, &assetSize);

            if (!assetData) {
                return -1;
            }

            free(assetData);
            return (int)assetSize;
        }

        int PackAssetReadThunk(const char *assetName, void *outputBuffer, unsigned bufferCapacity)
        {
            if (!assetName || !assetName[0] || !outputBuffer || bufferCapacity == 0) {
                return -1;
            }

            unsigned assetSize = 0;
            unsigned char *assetData = Packs::ReadAsset(Packs::ActiveDir(), assetName,
                                                       bufferCapacity, &assetSize);

            if (!assetData) {
                return -1;
            }

            memcpy(outputBuffer, assetData, assetSize);
            free(assetData);
            return (int)assetSize;
        }

        static const MenuHostApi s_hostApi = {
            kLayoutApiVersion,
            GfxPushPanelThunk,
            GfxPushIconThunk,
            GfxPushQuadThunk,
            GfxTexAllocThunk,
            GfxTexValidThunk,
            GfxTexFreeThunk,
            GfxTexUploadRgbaThunk,
            FontDrawThunk,
            FontMeasureThunk,
            FontCenteredThunk,
            ThemeIsDarkThunk,
            IconsHudSlotThunk,
            AppTimeThunk,
            ClockTimeStrThunk,
            ClockBattThunk,
            ClockChargingThunk,
            ClockWifiThunk,
            ClockNetTypeThunk,
            ClockPlaneThunk,
            SfxPlayByNameThunk,
            LogTextThunk,
            QextRefreshTitlesThunk,
            QextTitleCountThunk,
            QextTitleIdThunk,
            QextTitleNameThunk,
            QextTitleIconSizeThunk,
            QextTitleIconThunk,
            QextTitleEjectedThunk,
            QextAlbumRefreshThunk,
            QextAlbumCountThunk,
            QextAlbumThumbThunk,
            QextAlbumImageSizeThunk,
            QextAlbumImageThunk,
            QextAlbumIsMovieThunk,
            QextLaunchTitleThunk,
            QextSleepThunk,
            QextLaunchAppletThunk,
            QextGameRunningThunk,
            QextGameHasForegroundThunk,
            QextSuspendedTitleThunk,
            QextBatteryPercentThunk,
            QextWifiSignalThunk,
            QextConnectionTypeThunk,
            QextAirplaneModeThunk,
            GfxTexLockThunk,
            GfxTexUnlockThunk,
            SfxVideoBeginThunk,
            SfxVideoEndThunk,
            SfxVideoPushThunk,
            SfxVideoSeekToThunk,
            SfxVideoBufferedThunk,
            SfxVideoSetPausedThunk,
            QextAlbumMovieOpenThunk,
            QextAlbumMovieSizeThunk,
            QextAlbumMovieReadThunk,
            QextAlbumMovieCloseThunk,
            QextHeapSetThunk,
            RowCountThunk,
            RowAtThunk,
            AppSelectionThunk,
            AppSetSelectionThunk,
            ClockAmPmThunk,
            AvatarCountThunk,
            AvatarSlotThunk,
            PadGlyphThunk,
            FontNextThunk,
            RefreshTitlesThunk,
            AppActivateThunk,
            PromptOpenGameThunk,
            TakeTapThunk,
            PackAssetSizeThunk,
            PackAssetReadThunk,
            GfxIdentityRegisterThunk,
            GfxIdentityBindThunk,
            GfxIdentityPurgeThunk,
            GfxIdentityUnregisterThunk,
            QextHeapSetSizeThunk,
            QextHeapReleaseThunk,
            QextArenaFreeBytesThunk,
            QextArenaSizeThunk,
            QextHeapSizeMbThunk,
            QextSetsysGetColorSetThunk,
            QextSetsysSetColorSetThunk,
            QextSetsysGetLockScreenThunk,
            QextSetsysSetLockScreenThunk,
            QextSetsysGetBacklightThunk,
            QextSetsysSetBacklightThunk,
            QextSetsysGetTvThunk,
            QextSetsysSetTvThunk,
            QextSetsysGetAudioVolumeThunk,
            QextSetsysSetAudioVolumeThunk,
            QextSetsysGetNotificationsThunk,
            QextSetsysSetNotificationsThunk,
            QextSetsysGetPrimaryAlbumStorageThunk,
            QextSetsysSetPrimaryAlbumStorageThunk,
            QextSetsysGetVibrationVolumeThunk,
            QextSetsysSetVibrationVolumeThunk,
            QextSetsysGetSettingsItemThunk,
            QextWifiEnabledThunk,
            QextWifiSetEnabledThunk,
            QextWifiConnectStartThunk,
            QextWifiConnectSavedStartThunk,
            QextWifiTestStartThunk,
            QextWifiJobStateThunk,
            QextWifiJobResultThunk,
            QextWifiIpThunk,
            QextWifiSavedListThunk,
            QextWifiSavedSettingsThunk,
            QextWifiSetIpThunk,
            QextWifiSetProxyThunk,
            QextWifiRemoveThunk,
            QextSwkbdShowThunk,
            QextWifiConnectProfileStartThunk,
            QextWifiStatusThunk,
            QextWifiScanStartThunk,
            QextWifiScanStateThunk,
            QextWifiScanCountThunk,
            QextWifiScanStepThunk,
            SfxPlayLinkThunk,
            QextTitleVersionThunk,
            QextTitlePublisherThunk,
            QextTitleRenameThunk,
            IconsSmallThunk,
            GfxTexUploadR8Thunk,
            QextUpdateStateThunk,
            QextUpdateProgressThunk,
            QextUpdateStartThunk,
            QextUpdateJobThunk,
            QextUpdateCancelThunk,
            QextUpdateErrorThunk,
            QextDownloadDetailsThunk,
            QextDownloadLaunchableThunk,
            QextTitleInstalledThunk,
            QextOpenLegalThunk,
            QextRightsBeginThunk,
            QextRightsRunThunk,
            QextRightsPollThunk,
            QextRightsCancelThunk,
            QextRightsScreenThunk,
            QextTitleDataThunk,
            QextSaveTransferThunk,
            QextGameCloseThunk,
            HoldTitlesThunk,
            PlayerCountThunk,
            PlayerSlotThunk,
            GamePictureThunk,
            AvatarNameThunk,
            AvatarPictureThunk,
            QextUserNeededThunk,
            QextUserChooseThunk,
            QextUserCreateThunk,
        };

    } // namespace

    /// @brief Give the menu host API table.
    /// @return Host table with all menu functions plus qext.
    const MenuHostApi *GetHostApi()
    {
        return &s_hostApi;
    }

} /* namespace HostApi */
