/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "qext.hpp"
#include "app.hpp"
#include "folders.hpp"
#include "la.hpp"
#include "titles.hpp"
#include "rights.hpp"
#include "update.hpp"
#include "plugins/vtitles.hpp"
#include "album.hpp"
#include "erase.hpp"
#include "sys.hpp"
#include "sysinfo.hpp"
#include "setsysapi.hpp"
#include "wifi.hpp"
#include <qlaunch/nro.h>
#include <shared/logging.hpp>

namespace {
    u64 g_launchedTid = 0;

    AccountUid PickUser()
    {
        AccountUid uid{};
        if (R_SUCCEEDED(accountGetLastOpenedUser(&uid)) && accountUidIsValid(&uid))
            return uid;
        AccountUid list[8] = {};
        s32 total = 0;
        if (R_SUCCEEDED(accountListAllUsers(list, 8, &total))) {
            for (s32 i = 0; i < total && i < 8; i++) {
                if (accountUidIsValid(&list[i]))
                    return list[i];
            }
        }
        AccountUid empty{};
        return empty;
    }

} // namespace

extern "C" int qext_refresh_titles(void) { return titles::Refresh(); }
extern "C" int qext_title_count(void) { return titles::Count(); }
extern "C" u64 qext_title_id(int i) { return titles::Id(i); }
extern "C" int qext_title_name(int i, char *o, unsigned c) { return titles::Name(i, o, c); }
extern "C" int qext_title_icon_size(int i) { return titles::IconSize(i); }
extern "C" int qext_title_icon(int i, void *o, unsigned c) { return titles::Icon(i, o, c); }
extern "C" int qext_title_version(int i, char *o, unsigned c) { return titles::Version(i, o, c); }
extern "C" int qext_title_publisher(int i, char *o, unsigned c) { return titles::Publisher(i, o, c); }
extern "C" int qext_title_ejected(int i) { return titles::Ejected(i); }
extern "C" int qext_title_gamecard(int i) { return titles::OnGameCard(i); }
extern "C" int qext_title_mark(int i) { return titles::MarkAt(i); }
extern "C" int qext_title_is_virtual(u64 tid) { return titles::IsVirtual(tid); }
extern "C" int qext_title_rename(u64 tid, const char *name) { return titles::Rename(tid, name); }
extern "C" int qext_title_original_name(int i, char *o, unsigned c) { return titles::OriginalName(i, o, c); }
int qext_titles_changed(void) { return titles::TitlesChanged(); }

extern "C" int qext_update_state(u64 tid) { return update::StateOf(tid); }
extern "C" float qext_update_progress(u64 tid) { return update::Progress(tid); }
extern "C" int qext_update_start(u64 tid, int task) { return update::Start(tid, (update::Task)task); }
extern "C" int qext_update_job(void) { return update::JobNow(); }
extern "C" void qext_update_cancel(void) { update::Cancel(); }
extern "C" int qext_update_error(void) { return update::ShowError(); }
extern "C" int qext_download_details(u64 tid, QextDownload *out) { return update::Details(tid, *out) ? 1 : 0; }
extern "C" int qext_download_launchable(u64 tid) { return update::IsLaunchable(tid) ? 1 : 0; }

extern "C" int qext_rights_begin(u64 tid) { return rights::Begin(tid); }
extern "C" int qext_rights_run(void) { return rights::Run(); }
extern "C" int qext_rights_poll(void) { return rights::Poll(); }
extern "C" void qext_rights_cancel(void) { rights::Cancel(); }
extern "C" int qext_rights_screen(void) { return rights::Screen(); }
extern "C" int qext_user_needed(u64 tid) { return rights::UserNeeded(tid); }
extern "C" int qext_user_choose(u64 tid, int index) { return rights::ChooseUser(tid, index); }
extern "C" void qext_user_create(void) { rights::CreateUser(); }
extern "C" int qext_account_name(AccountUid u, char *o, unsigned c) { return sysinfo::AccountName(u, o, c); }

extern "C" int qext_album_refresh(void) { return album::Refresh(); }
extern "C" int qext_album_count(void) { return album::Count(); }
extern "C" int qext_album_thumb_size(int i) { return album::ThumbSize(i); }
extern "C" int qext_album_thumb(int i, void *o, unsigned c) { return album::Thumb(i, o, c); }
extern "C" int qext_album_image_size(int i) { return album::ImageSize(i); }
extern "C" int qext_album_image(int i, void *o, unsigned c) { return album::Image(i, o, c); }
extern "C" int qext_album_label(int i, char *o, unsigned c) { return album::Label(i, o, c); }
extern "C" int qext_album_fileid(int i, CapsAlbumFileId *o) { return album::FileId(i, o); }
extern "C" int qext_album_is_movie(int i) { return album::IsMovie(i); }
extern "C" bool qext_album_movie_open(int i)
{
    return album::MovieOpen(i);
}
extern "C" u64 qext_album_movie_size() { return album::MovieSize(); }
extern "C" int qext_album_movie_read(u64 off, void *o, unsigned c) { return album::MovieRead(off, o, c); }
extern "C" void qext_album_movie_close() { album::MovieClose(); }

extern "C" Result qext_launch_title(u64 tid)
{
    if (!tid)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);

    Result rc = 0;
    if (vtitles::IsId(tid)) {
        u64 donor = 0;
        char nro[kNroPathSize];
        if (vtitles::DonorOf(tid, donor) && vtitles::NroOf(tid, nro, sizeof(nro)) >= 0) {
            rc = nro::Launch(donor, nro, nullptr);
        } else {
            nro::Disarm();
            if (app::IsActive()) {
                rc = app::Terminate();
                if (R_FAILED(rc))
                    logging::LogLine("[qext] terminate-before-vlaunch failed (rc=0x%X), continuing", rc);
            }
            rc = vtitles::Launch(tid);
        }
        if (R_SUCCEEDED(rc)) {
            titles::NoteLaunched(tid);
            g_launchedTid = tid;
        }
        return rc;
    }

    /* Nothing to start; do not close the running software for it either. */
    if (!update::HasProgram(tid))
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);

    /* Any other launch scrubs leftovers so donors boot raw. */
    nro::Disarm();

    if (app::IsActive()) {
        /* Asking is for the menu */
        rc = app::Terminate();
        if (R_FAILED(rc))
            logging::LogLine("[qext] terminate-before-launch failed (rc=0x%X), continuing", rc);
    }

    AccountUid uid{}, owner{};
    if (!rights::TakeUsers(tid, uid, owner))
        uid = PickUser();
    rc = app::Start(tid, false, uid, nullptr, 0, owner);
    if (R_SUCCEEDED(rc)) {
        titles::NoteLaunched(tid);
        g_launchedTid = tid;
    }
    return rc;
}

extern "C" Result qext_resume_game(void)
{
    if (!app::IsActive())
        return MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
    appletUnlockForeground();
    return app::SetForeground();
}

extern "C" Result qext_launch_applet(int kind)
{
    if (kind < 0 || kind >= la::kHomeAppletCount)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    return la::OpenHomeApplet((la::HomeApplet)kind);
}

extern "C" int qext_title_installed(u64 tid) { return update::IsInstalled(tid) ? 1 : 0; }
extern "C" Result qext_open_legal(u64 tid, int page) { return la::OpenLegalPage(tid, (la::LegalPage)page); }
extern "C" int qext_title_data(u64 tid) { return erase::InfoOf(tid); }
extern "C" Result qext_save_transfer(u64 tid) { return la::OpenSaveTransfer(tid); }

extern "C" Result qext_game_close(int force)
{
    if (!app::IsActive())
        return 0;
    return force ? app::Kill() : app::RequestExit();
}

extern "C" int qext_swkbd_show_ex(const SwkbdOptions *options, char *out, unsigned cap)
{
    if (!out || cap < 2)
        return -1;
    out[0] = 0;

    const char *initial = options ? options->initialText : 0;
    const char *header = options ? options->headerText : 0;
    unsigned minLength = options ? options->minLength : 0;
    unsigned maxLength = options ? options->maxLength : 0;
    /* TODO: make this a argument? */
    int blur = 1;
    (void)options; /* blurBackground is intentionally forced on. */
    constexpr unsigned kMaxCharacters = 127;
    char result[kMaxCharacters * 4 + 1] = {}; /* UTF-8 */

    if (maxLength == 0 || maxLength > kMaxCharacters)
        maxLength = kMaxCharacters;
    if (minLength > maxLength)
        return -1;

    SwkbdConfig config{};
    Result rc = swkbdCreate(&config, 0);
    if (R_FAILED(rc)) {
        logging::LogLine("[swkbd] Can't create swkbd (rc=0x%X)", rc);
        return -1;
    }

    swkbdConfigMakePresetDefault(&config);
    if (header && header[0])
        swkbdConfigSetHeaderText(&config, header);
    if (initial && initial[0])
        swkbdConfigSetInitialText(&config, initial);
    swkbdConfigSetStringLenMax(&config, maxLength);
    swkbdConfigSetStringLenMin(&config, minLength);
    swkbdConfigSetBlurBackground(&config, blur ? 1 : 0);

    qext_heap_release(); /* applets share our memory pool */
    appletUnlockForeground();
    rc = swkbdShow(&config, result, sizeof(result));
    swkbdClose(&config);

    if (R_FAILED(rc)) {
        logging::LogLine("[swkbd] Can't show swkbd (rc=0x%X)", rc);
        return -1;
    }

    if (result[0] == 0)
        return -1;

    size_t n = 0;
    while (n + 1 < cap && result[n]) {
        out[n] = result[n];
        n++;
    }
    out[n] = 0;
    return (int)n;
}

extern "C" Result qext_terminate_game(void)
{
    if (!app::IsActive())
        return 0;
    return app::Terminate();
}

extern "C" int qext_folder_count(void) { return folders::Count(); }
extern "C" u64 qext_folder_id(int i) { return folders::Id(i); }
extern "C" int qext_folder_name(int i, char *o, unsigned c) { return folders::Name(i, o, c); }
extern "C" int qext_folder_game_count(int i) { return folders::GameCount(i); }
extern "C" u64 qext_folder_game(int i, int g) { return folders::Game(i, g); }
extern "C" int qext_folder_of_game(u64 tid) { return folders::IndexOfGame(tid); }
extern "C" u64 qext_folder_create(const char *n, u64 tid) { return folders::Create(n, tid); }
extern "C" int qext_folder_rename(u64 id, const char *n) { return folders::Rename(id, n); }
extern "C" int qext_folder_delete(u64 id) { return folders::Delete(id); }
extern "C" int qext_folder_add(u64 id, u64 tid) { return folders::Add(id, tid); }
extern "C" int qext_folder_remove(u64 id, u64 tid) { return folders::Remove(id, tid); }
extern "C" int qext_folder_color(int i) { return folders::Color(i); }
extern "C" int qext_folder_set_color(u64 id, int color) { return folders::SetColor(id, color); }

extern "C" Result qext_sleep(void)
{
    sys::EnterSleep();
    return 0;
}

extern "C" void qext_display_size(int *w, int *h)
{
    extern int g_fbW;
    extern int g_fbH;
    if (w)
        *w = g_fbW;
    if (h)
        *h = g_fbH;
}

extern "C" int qext_game_running(void) { return app::IsActive() ? 1 : 0; }
extern "C" int qext_game_has_foreground(void) { return app::HasForeground() ? 1 : 0; }
/* acc ListOpenUsers: the users that the running software has open. libnx has no call for it. */
static Result open_users(AccountUid (&list)[ACC_USER_LIST_SIZE])
{
    Service account;
    Result rc = smGetService(&account, "acc:su"); /* the one stock uses */
    if (R_FAILED(rc))
        return rc;
    rc = serviceDispatch(&account, 3,
        .buffer_attrs = { SfBufferAttr_HipcPointer | SfBufferAttr_Out },
        .buffers = { { list, sizeof(list) } }, );
    serviceClose(&account);
    return rc;
}

extern "C" int qext_game_users(AccountUid *out, int max)
{
    if (!out || max <= 0 || !app::IsActive())
        return 0;
    AccountUid list[ACC_USER_LIST_SIZE] = {};
    const Result rc = open_users(list);
    int count = 0;
    for (const AccountUid &uid : list) {
        if (R_SUCCEEDED(rc) && accountUidIsValid(&uid) && count < max)
            out[count++] = uid;
    }
    const int open = count;
    const AccountUid user = app::User();
    if (count == 0 && accountUidIsValid(&user))
        out[count++] = user;
    logging::LogLine("[qext] playing users: %d open (rc=0x%X), %d shown", open, rc, count);
    return count;
}

/* The last picture of the running software: 1280x720 RGBA8, 0x384000 bytes. */
extern "C" Result qext_game_picture(void *out, unsigned size)
{
    if (!out || !app::IsActive())
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    bool valid = false;
    Result rc = appletGetLastApplicationCaptureImageEx(out, size, &valid);
    if (R_SUCCEEDED(rc) && !valid)
        rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);
    if (R_FAILED(rc))
        logging::LogLine("[qext] no picture of the software (rc=0x%X)", rc);
    return rc;
}
/* Reports the tapped identity, so a suspended forwarder matches its
   virtual tile (not its donor's real tile) and vice versa. */
extern "C" u64 qext_suspended_title(void) { return app::IsActive() ? g_launchedTid : 0; }

extern "C" int qext_account_list(AccountUid *o, int c) { return sysinfo::AccountList(o, c); }
extern "C" int qext_account_image_size(AccountUid u) { return sysinfo::AccountImageSize(u); }
extern "C" int qext_account_image(AccountUid u, void *o, unsigned c) { return sysinfo::AccountImage(u, o, c); }
extern "C" Result qext_time_now(u64 *t) { return sysinfo::TimeNow(t); }
extern "C" Result qext_time_calendar(u64 ts, TimeCalendarTime *c, TimeCalendarAdditionalInfo *i) { return sysinfo::TimeCalendar(ts, c, i); }
extern "C" int qext_battery_percent(void) { return sysinfo::BatteryPercent(); }
extern "C" int qext_battery_charging(void) { return sysinfo::BatteryCharging(); }
extern "C" int qext_wifi_signal(void) { return sysinfo::WifiSignal(); }
extern "C" int qext_airplane_mode(void) { return sysinfo::AirplaneMode(); }
extern "C" int qext_connection_type(void) { return sysinfo::ConnectionType(); }
extern "C" ColorSetId qext_colorset(void) { return sysinfo::ColorSet(); }
extern "C" int qext_account_uid_valid(AccountUid u) { return sysinfo::AccountUidValid(u); }

extern "C" Result qext_setsys_get_color_set(ColorSetId *o) { return setsysapi::GetColorSet(o); }
extern "C" Result qext_setsys_set_color_set(ColorSetId id) { return setsysapi::SetColorSet(id); }
extern "C" Result qext_setsys_get_lock_screen(int *o)
{
    if (!o)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    bool on = false;
    Result rc = setsysapi::GetLockScreen(&on);
    if (R_SUCCEEDED(rc))
        *o = on ? 1 : 0;
    return rc;
}
extern "C" Result qext_setsys_set_lock_screen(int on) { return setsysapi::SetLockScreen(on != 0); }
extern "C" Result qext_setsys_get_backlight(SetSysBacklightSettings *o) { return setsysapi::GetBacklight(o); }
extern "C" Result qext_setsys_set_backlight(const SetSysBacklightSettings *i) { return setsysapi::SetBacklight(i); }
extern "C" Result qext_setsys_get_tv(SetSysTvSettings *o) { return setsysapi::GetTv(o); }
extern "C" Result qext_setsys_set_tv(const SetSysTvSettings *i) { return setsysapi::SetTv(i); }
extern "C" Result qext_setsys_get_audio_volume(int d, SetSysAudioVolume *o) { return setsysapi::GetAudioVolume(d, o); }
extern "C" Result qext_setsys_set_audio_volume(int d, const SetSysAudioVolume *i) { return setsysapi::SetAudioVolume(d, i); }
extern "C" Result qext_setsys_get_notifications(SetSysNotificationSettings *o) { return setsysapi::GetNotifications(o); }
extern "C" Result qext_setsys_set_notifications(const SetSysNotificationSettings *i) { return setsysapi::SetNotifications(i); }
extern "C" Result qext_setsys_get_primary_album_storage(int *o) { return setsysapi::GetPrimaryAlbumStorage(o); }
extern "C" Result qext_setsys_set_primary_album_storage(int s) { return setsysapi::SetPrimaryAlbumStorage(s); }
extern "C" Result qext_setsys_get_vibration_volume(float *o) { return setsysapi::GetVibrationVolume(o); }
extern "C" Result qext_setsys_set_vibration_volume(float v) { return setsysapi::SetVibrationVolume(v); }
extern "C" Result qext_setsys_get_settings_item(const char *n, const char *k, void *o, size_t c, u64 *s)
{
    return setsysapi::GetSettingsItem(n, k, o, c, s);
}

extern "C" int qext_wifi_enabled(void) { return wifi::Enabled(); }
extern "C" Result qext_wifi_set_enabled(int on) { return wifi::SetEnabled(on != 0); }
extern "C" int qext_wifi_connect_start(const char *ssid, const char *pass) { return wifi::ConnectStart(ssid, pass); }
extern "C" int qext_wifi_connect_saved_start(void) { return wifi::ConnectSavedStart(); }
extern "C" int qext_wifi_test_start(const char *host) { return wifi::TestStart(host); }
extern "C" int qext_wifi_job_state(void) { return wifi::JobStateNow(); }
extern "C" Result qext_wifi_job_result(void) { return wifi::JobResult(); }
extern "C" int qext_wifi_ip(char *o, unsigned c) { return wifi::Ip(o, c); }
extern "C" int qext_wifi_saved_list(QextWifiSaved *out, int max) { return wifi::SavedList(out, max); }
extern "C" Result qext_wifi_saved_settings(const unsigned char *uuid, QextWifiNetSettings *out)
{
    return wifi::SavedSettings(uuid, out);
}
extern "C" Result qext_wifi_set_ip(const unsigned char *uuid, int ipAuto, const char *ip, const char *mask,
                                   const char *gateway, int dnsAuto, const char *dns1, const char *dns2)
{
    return wifi::SetIp(uuid, ipAuto, ip, mask, gateway, dnsAuto, dns1, dns2);
}
extern "C" Result qext_wifi_set_proxy(const unsigned char *uuid, int enabled, const char *host, unsigned port)
{
    return wifi::SetProxy(uuid, enabled, host, port);
}
extern "C" Result qext_wifi_remove(const unsigned char *uuid) { return wifi::Remove(uuid); }
extern "C" int qext_wifi_connect_profile_start(const unsigned char *uuid)
{
    return wifi::ConnectProfileStart(uuid);
}
extern "C" Result qext_wifi_status(QextWifiStatus *out) { return wifi::Status(out); }
extern "C" int qext_wifi_scan_start(void) { return wifi::ScanStart(); }
extern "C" int qext_wifi_scan_state(void) { return wifi::ScanStateNow(); }
extern "C" unsigned qext_wifi_scan_count(void) { return wifi::ScanEntryCount(); }
extern "C" int qext_wifi_scan_step(void) { return wifi::ScanStepNow(); }
