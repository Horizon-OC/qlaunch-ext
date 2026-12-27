/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

/* API that is given to menus for various tasks */

#pragma once
#include <switch.h>

#ifdef __cplusplus
extern "C" {
#endif

    /// @brief Refresh the cached title list from the loader.
    /// @return Title count, or < 0 on failure.
    int qext_refresh_titles(void);

    /// @brief Give the cached title count.
    /// @return Title count.
    int qext_title_count(void);

    /// @brief Give a title id by index.
    /// @param index Title index.
    /// @return Title id.
    u64 qext_title_id(int index);

    /// @brief Read a title name into a buffer.
    /// @param index Title index.
    /// @param out Output buffer.
    /// @param out_cap Buffer capacity.
    /// @return Bytes written, or < 0 on failure.
    int qext_title_name(int index, char *out, unsigned out_cap);

    /// @brief Give a title icon's byte size.
    /// @param index Title index.
    /// @return Byte size, or < 0 on failure.
    int qext_title_icon_size(int index);

    /// @brief Read a title icon into a buffer.
    /// @param index Title index.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes written, or < 0 on failure.
    int qext_title_icon(int index, void *out, unsigned cap);

    /// @brief Read a title display version into a buffer.
    /// @param index Title index.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes written, or < 0 when unknown.
    int qext_title_version(int index, char *out, unsigned cap);

    /// @brief Read a title publisher into a buffer.
    /// @param index Title index.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes written, or < 0 when unknown.
    int qext_title_publisher(int index, char *out, unsigned cap);

    /// @brief Whether a title's game card is ejected.
    /// @param index Title index.
    /// @return > 0 when ejected.
    int qext_title_ejected(int index);

    /// @brief Whether a title lives on a game card (inserted or not).
    /// @param index Title index.
    /// @return > 0 when on a game card.
    int qext_title_gamecard(int index);

    /// @brief Symbol before the title.
    /// @return 0 none, 1 virtual game card loaded, 2 not loaded, 3 attention, 4 data has to be downloaded.
    int qext_title_mark(int index);

    /// @brief Whether a title is virtual (plugin-provided, renamable).
    /// @param tid Title id.
    /// @return > 0 when virtual.
    int qext_title_is_virtual(u64 tid);

    /// @brief Rename any known title, virtual or not, persisting to titles.json.
    /// @param tid Title id.
    /// @param name New name (empty or blank names rejected).
    /// @return 0 on success, negative on failure.
    int qext_title_rename(u64 tid, const char *name);

    /// @brief Read a title's original name (NACP, or live provider name when virtual).
    /// Provider names are never overwritten by renames.
    /// @param index Title index.
    /// @param out Output buffer.
    /// @param out_cap Buffer capacity.
    /// @return Bytes written, or < 0 on failure.
    int qext_title_original_name(int index, char *out, unsigned out_cap);

    /* Album */

    /// @brief Refresh the cached album list.
    /// @return Entry count, or < 0 on failure.
    int qext_album_refresh(void);

    /// @brief Give the cached album count.
    /// @return Entry count.
    int qext_album_count(void);

    /// @brief Give an album thumbnail's byte size.
    /// @param index Album index.
    /// @return Byte size, or < 0 on failure.
    int qext_album_thumb_size(int index);

    /// @brief Read an album thumbnail into a buffer.
    /// @param index Album index.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes written, or < 0 on failure.
    int qext_album_thumb(int index, void *out, unsigned cap);

    /// @brief Give a full album image's byte size.
    /// @param index Album index.
    /// @return Byte size, or < 0 on failure.
    int qext_album_image_size(int index);

    /// @brief Read a full album image into a buffer.
    /// @param index Album index.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes written, or < 0 on failure.
    int qext_album_image(int index, void *out, unsigned cap);

    /// @brief Read an album entry label into a buffer.
    /// @param index Album index.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes written, or < 0 on failure.
    int qext_album_label(int index, char *out, unsigned cap);

    /// @brief Read an album entry's file id.
    /// @param index Album index.
    /// @param out Output file id.
    /// @return 0 on success, < 0 on failure.
    int qext_album_fileid(int index, CapsAlbumFileId *out);

    /// @brief Whether an album entry is a movie.
    /// @param index Album index.
    /// @return > 0 when the entry is a movie.
    int qext_album_is_movie(int index);

    /// @brief Open an album movie for streaming reads.
    /// @param index Album index.
    /// @return True on success.
    bool qext_album_movie_open(int index);

    /// @brief Give the open movie's byte size.
    /// @return Byte size, or 0 when none open.
    u64 qext_album_movie_size();

    /// @brief Read bytes from the open movie.
    /// @param offset Byte offset.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes read, or < 0 on failure.
    int qext_album_movie_read(u64 offset, void *out, unsigned cap);

    /// @brief Close the open movie.
    void qext_album_movie_close();

    enum {
        QEXT_HEAP_MINIMAL = 0,
        QEXT_HEAP_CAP = 1,
    };

    /// @brief Set the process heap profile (0 = minimal/floor, 1 = cap).
    /// @param profile Heap profile.
    /// @return 0 on success, libnx result code on failure.
    int qext_heap_set(int profile);

    /// @brief Launch a title by id.
    /// @param tid Title id.
    /// @return Libnx result code.
    Result qext_launch_title(u64 tid);

    /// @brief Resume the suspended game.
    /// @return Libnx result code.
    Result qext_resume_game(void);

    /// @brief Terminate the running game.
    /// @return Libnx result code.
    Result qext_terminate_game(void);

    /// @brief Put the console to sleep.
    /// @return Libnx result code.
    Result qext_sleep(void);

    /// @brief Launch a system applet by kind.
    /// @param kind Applet kind id.
    /// @return Libnx result code.
    Result qext_launch_applet(int kind);

    /* Software keyboard options for qext_swkbd_show_ex(). */
    typedef struct SwkbdOptions {
        const char *initialText; /* May be null or empty for blank. */
        const char *headerText;  /* May be null for no header. */
        unsigned minLength;      /* Minimum input length (0 = none). */
        unsigned maxLength;      /* Maximum input length (0 = internal cap). */
        int blurBackground;      /* Non-zero blurs the background behind the keyboard. */
    } SwkbdOptions;

    /// @brief Show the system keyboard; writes UTF-8 into the output buffer.
    /// @param options Keyboard options (may be null for blank defaults).
    /// @param outputBuffer Output UTF-8 buffer.
    /// @param outputCapacity Buffer capacity.
    /// @return Bytes written, or negative on cancel/failure.
    int qext_swkbd_show_ex(const SwkbdOptions *options, char *outputBuffer, unsigned outputCapacity);

    /// @brief Give the folder count.
    /// @return Folder count.
    int qext_folder_count(void);

    /// @brief Give a folder id by index.
    /// @param index Folder index.
    /// @return Folder id, or 0 when out of range.
    u64 qext_folder_id(int index);

    /// @brief Read a folder name into a buffer.
    /// @param index Folder index.
    /// @param out Output buffer.
    /// @param out_cap Buffer capacity.
    /// @return Bytes written, or negative on failure.
    int qext_folder_name(int index, char *out, unsigned out_cap);

    /// @brief Give a folder's game count.
    /// @param index Folder index.
    /// @return Game count, or negative on failure.
    int qext_folder_game_count(int index);

    /// @brief Give a member title id.
    /// @param index Folder index.
    /// @param game Member position.
    /// @return Title id, or 0 when out of range.
    u64 qext_folder_game(int index, int game);

    /// @brief Find the folder holding a game.
    /// @param tid Game title id.
    /// @return Folder index, or negative when in no folder.
    int qext_folder_of_game(u64 tid);

    /// @brief Create a folder holding one game.
    /// @param name Folder name.
    /// @param tid First game.
    /// @return Folder id, or 0 on failure.
    u64 qext_folder_create(const char *name, u64 tid);

    /// @brief Rename a folder.
    /// @param id Folder id.
    /// @param name New name.
    /// @return 0 on success, negative on failure.
    int qext_folder_rename(u64 id, const char *name);

    /// @brief Delete a folder, returning its games to the strip.
    /// @param id Folder id.
    /// @return 0 on success, negative on failure.
    int qext_folder_delete(u64 id);

    /// @brief Add a game to a folder.
    /// @param id Folder id.
    /// @param tid Game title id.
    /// @return 0 on success, negative on failure.
    int qext_folder_add(u64 id, u64 tid);

    /// @brief Remove a game from a folder.
    /// @param id Folder id.
    /// @param tid Game title id.
    /// @return 0 on success, negative on failure.
    int qext_folder_remove(u64 id, u64 tid);

    /// @brief Give a folder's palette index.
    /// @param index Folder index.
    /// @return Palette index, or negative on failure.
    int qext_folder_color(int index);

    /// @brief Set a folder's palette index.
    /// @param id Folder id.
    /// @param color Palette index.
    /// @return 0 on success, negative on failure.
    int qext_folder_set_color(u64 id, int color);

    /// @brief Give the display size in pixels.
    /// @param w Width output.
    /// @param h Height output.
    void qext_display_size(int *w, int *h);

    /// @brief Whether a game is currently running.
    /// @return Non-zero when running.
    int qext_game_running(void);

    /// @brief Whether the game holds the foreground.
    /// @return Non-zero when foregrounded.
    int qext_game_has_foreground(void);

    /// @brief Give the suspended title id.
    /// @return Title id, or 0 when none.
    u64 qext_suspended_title(void);

    /// @brief Users that the running software has open.
    /// @return How many were written.
    int qext_game_users(AccountUid *out, int max);

    /// @brief Last picture of the running software.
    /// @param out 1280x720 RGBA8.
    /// @param size 0x384000.
    Result qext_game_picture(void *out, unsigned size);

    /* System info (raw data; formatting stays menu-side) */

    /// @brief List user ids into out (up to cap).
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Total user count, or < 0 on failure.
    int qext_account_list(AccountUid *out, int cap);

    /// @brief Give a user's profile JPEG byte size.
    /// @param uid User id.
    /// @return Byte size, or < 0 when missing/unusable.
    int qext_account_image_size(AccountUid uid);

    /// @brief Copy a user's profile JPEG bytes.
    /// @param uid User id.
    /// @param out Output buffer.
    /// @param cap Buffer capacity.
    /// @return Bytes written (<0 on error).
    int qext_account_image(AccountUid uid, void *out, unsigned cap);

    /// @brief Read the user system clock.
    /// @param ts Output timestamp.
    /// @return Libnx result code.
    Result qext_time_now(u64 *ts);

    /// @brief Convert a timestamp to calendar time with the user rule.
    /// @param ts Input timestamp.
    /// @param cal Output calendar time.
    /// @param info Output additional info.
    /// @return Libnx result code.
    Result qext_time_calendar(u64 ts, TimeCalendarTime *cal,
                            TimeCalendarAdditionalInfo *info);

    /// @brief Give the battery charge percentage.
    /// @return 0-100, or < 0 when unknown.
    int qext_battery_percent(void);

    /// @brief Whether the battery is charging.
    /// @return 1 when charging, 0 when not, < 0 when unknown.
    int qext_battery_charging(void);

    /// @brief Give the WiFi signal level (radio only).
    /// @return 0 when not connected, 1-3 bars when connected,
    /// < 0 when unknown.
    int qext_wifi_signal(void);

    /* Connection type codes for qext_connection_type(). */
    enum {
        QEXT_NET_NONE = 0,     /* Not connected. */
        QEXT_NET_WIFI = 1,     /* WiFi connection is active. */
        QEXT_NET_ETHERNET = 2, /* Wired Ethernet connection is active. */
    };

    /// @brief Give the active connection type.
    /// @return QEXT_NET_* code, or < 0 when unknown.
    int qext_connection_type(void);

    /// @brief Whether airplane mode is on (wireless disabled).
    /// @return 1 when on, 0 when off, < 0 when unknown.
    int qext_airplane_mode(void);

    /// @brief Give the system color-set id, defaulting to light.
    /// @return The active color set.
    ColorSetId qext_colorset(void);

    /// @brief Test whether a user id is valid (non-empty).
    /// @param uid User id.
    /// @return Non-zero when valid.
    int qext_account_uid_valid(AccountUid uid);

    /* set:sys (typed libnx structs; bools are int 0/1). Result 0 = success. */
    Result qext_setsys_get_color_set(ColorSetId *out);
    Result qext_setsys_set_color_set(ColorSetId id);
    Result qext_setsys_get_lock_screen(int *out);
    Result qext_setsys_set_lock_screen(int on);
    Result qext_setsys_get_backlight(SetSysBacklightSettings *out);
    Result qext_setsys_set_backlight(const SetSysBacklightSettings *in);
    Result qext_setsys_get_tv(SetSysTvSettings *out);
    Result qext_setsys_set_tv(const SetSysTvSettings *in);
    Result qext_setsys_get_audio_volume(int device, SetSysAudioVolume *out);
    Result qext_setsys_set_audio_volume(int device, const SetSysAudioVolume *in);
    Result qext_setsys_get_notifications(SetSysNotificationSettings *out);
    Result qext_setsys_set_notifications(const SetSysNotificationSettings *in);
    Result qext_setsys_get_primary_album_storage(int *out);
    Result qext_setsys_set_primary_album_storage(int storage);
    Result qext_setsys_get_vibration_volume(float *out);
    Result qext_setsys_set_vibration_volume(float volume);
    Result qext_setsys_get_settings_item(const char *name, const char *key, void *out, size_t cap, u64 *sizeOut);

    /* Software updates over the internet. State: 0 can update, 1 has to be redownloaded, 2 downloading,
       3 installing; + 0x10 waits for the suspended software to close, + 0x20 needs a system update;
       -1 unknown. Start a job (-1 while the last one ends), then poll qext_update_job(): 0 idle,
       1 running, 2 already the latest, 3 download started, 4 failed, 5 done, 6 there are several.
       Tasks: 0 update, 1 download first, 2 cancel, 3 cancel all, 4 look for other downloads.
       qext_update_error() shows the system's screen for a failed job and returns 1 when the job is
       worth another try. */
    int qext_update_state(u64 tid);
    float qext_update_progress(u64 tid); /* percent, or -1 when nothing is being downloaded */
    int qext_update_start(u64 tid, int task);
    int qext_update_job(void);
    void qext_update_cancel(void);
    int qext_update_error(void);

    /* A running download; 0 when there is none. Launchable: 1 when the title can start meanwhile. */
    struct QextDownload;
    int qext_download_details(u64 tid, struct QextDownload *out);
    int qext_download_launchable(u64 tid);

    /* The check whether this system may play a title, before qext_launch_title. Every call but cancel
       returns what comes next: 0 nothing, 1 start it, 2 running, 3 to 6 work to run (3 rights and
       4 online license from the server, 5 information about the title, 6 repair), 7 a system screen
       (or the next decision) to show, 8 to 15 it cannot start (8 no reason given, 9 needs a system
       update, 10 not out yet, 11 played elsewhere, 12 no online license, 13 no rights, 14 card is
       lent, 15 no card), 16 to 24 it can start without part of its content (16 and 17 the server
       could not be asked: screen says why, 18 needs a system update, 19 content or 20 upgrade is
       lent, 21 content, 22 both or 23 upgrade has no online license, 24 no rights), 25 the software
       is not on the system.
       Call begin, then run for work and poll it, or screen (blocks) for 7, 16 and 17. */
    int qext_rights_begin(u64 tid);
    int qext_rights_run(void);
    int qext_rights_poll(void);
    void qext_rights_cancel(void);
    int qext_rights_screen(void);

    /* Who plays. needed: 0 no question, 1 ask, 2 ask with a way to skip. choose: the next step of the
       check for the user at this index of the list of all users, below 0 to skip. */
    int qext_user_needed(u64 tid);
    int qext_user_choose(u64 tid, int userIndex);

    /* The system's screen that adds a user. Blocks until it is closed. */
    void qext_user_create(void);

    /* A user's nickname (UTF-8). Returns its length, -1 without one. */
    int qext_account_name(AccountUid uid, char *out, unsigned cap);

    /// @brief Whether the software is on the system or on the inserted card.
    int qext_title_installed(u64 tid);
    /// @brief Open a document of a title in the system's page viewer.
    /// @param page 0 important information, 1 intellectual property notices, 2 support information.
    Result qext_open_legal(u64 tid, int page);
    /// @brief What a title has here: 1 data that can be deleted, + 2 its card is inserted, + 4 only a card
    ///        without a record, + 8 it keeps save data; -1 unknown. Tasks 5 and 6 of qext_update_start delete
    ///        it: 5 everything but save data, 6 the same but the title stays on the home menu.
    int qext_title_data(u64 tid);
    /// @brief Open the system's screen that transfers the save data of a title to a nearby system.
    Result qext_save_transfer(u64 tid);
    /// @brief Ask the running game to exit without waiting for it; force ends one that did not.
    Result qext_game_close(int force);

    /* WiFi. Start a job, then poll qext_wifi_job_state(): 0 idle, 1 running, 2 ok, 3 failed. */
    int qext_wifi_enabled(void);
    Result qext_wifi_set_enabled(int on);
    int qext_wifi_connect_start(const char *ssid, const char *passphrase);
    int qext_wifi_connect_saved_start(void);
    int qext_wifi_test_start(const char *host);
    int qext_wifi_job_state(void);
    Result qext_wifi_job_result(void);
    int qext_wifi_ip(char *out, unsigned cap);
    struct QextWifiSaved;
    struct QextWifiNetSettings;
    int qext_wifi_saved_list(struct QextWifiSaved *out, int max);
    Result qext_wifi_saved_settings(const unsigned char *uuid, struct QextWifiNetSettings *out);
    Result qext_wifi_set_ip(const unsigned char *uuid, int ipAuto, const char *ip, const char *mask,
                            const char *gateway, int dnsAuto, const char *dns1, const char *dns2);
    Result qext_wifi_set_proxy(const unsigned char *uuid, int enabled, const char *host, unsigned port);
    Result qext_wifi_remove(const unsigned char *uuid);
    struct QextWifiStatus;
    int qext_wifi_connect_profile_start(const unsigned char *uuid);
    Result qext_wifi_status(struct QextWifiStatus *out);
    int qext_wifi_scan_start(void);
    int qext_wifi_scan_state(void);
    unsigned qext_wifi_scan_count(void);
    int qext_wifi_scan_step(void);

#ifdef __cplusplus
}
/// @brief Whether the title list changed since last refresh.
/// @return Non-zero when changed.
int qext_titles_changed(void);
#endif

namespace logging {
    /// @brief Write a formatted line to the loader log.
    /// @param fmt printf-style format string.
    /// @param ... Format arguments.
    void LogLine(const char *fmt, ...);
}
