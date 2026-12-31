/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#pragma once
#include <switch.h>

#ifdef __cplusplus
extern "C" {
#endif

int qext_refresh_titles(void);
int qext_title_count(void);
u64 qext_title_id(int index);
int qext_title_name(int index, char *out, unsigned out_cap);
int qext_title_icon_size(int index);
int qext_title_icon(int index, void *out, unsigned cap);
int qext_title_icon_by_id(unsigned long long title_id, void *out, unsigned cap);
int qext_title_version(int index, char *out, unsigned cap);
int qext_title_publisher(int index, char *out, unsigned cap);
int qext_title_is_virtual(u64 tid);
int qext_title_rename(u64 tid, const char *name);
int qext_title_original_name(int index, char *out, unsigned cap);

/* A download, or the installation after it. */
typedef struct QextDownload {
    int installing;  /* the download is done and being applied */
    int failed;
    int waiting;     /* downloaded; the suspended software must close first */
    int running;     /* 0 while it waits */
    int first;       /* at the front of the queue */
    int minutesLeft; /* 0 when unknown */
    float percent;
} QextDownload;

/* Software updates. Values are update::State, update::Task and update::Job (update.hpp). */
int qext_update_state(u64 tid);
float qext_update_progress(u64 tid);
int qext_update_start(u64 tid, int task);
int qext_update_job(void);
void qext_update_cancel(void);
int qext_update_error(void);
int qext_download_details(u64 tid, QextDownload *out);
int qext_download_launchable(u64 tid);

/* The check before a title starts. Values are rights::Step (rights.hpp). */
int qext_rights_begin(u64 tid);
int qext_rights_run(void);
int qext_rights_poll(void);
void qext_rights_cancel(void);
int qext_rights_screen(void);
/* Who plays. needed: 0 no question, 1 ask, 2 ask with a way to skip. choose: the next step of the check. */
int qext_user_needed(u64 tid);
int qext_user_choose(u64 tid, int userIndex);
void qext_user_create(void);
/* System settings by name (settings.hpp). get and set return 1 when it worked, text a length or -1. */
int qext_setting_get(const char *key, int *out);
int qext_setting_set(const char *key, int value);
int qext_setting_text(const char *key, char *out, unsigned cap);
int qext_setting_set_text(const char *key, const char *value);
/* Stick and motion calibration (shared/calibration_ops.h). 0 when the step worked. */
int qext_calibrate(int op, int pad, int arg, int out[2]);
int qext_account_name(AccountUid uid, char *out, unsigned cap);

int qext_title_installed(u64 tid);
/* Open a document of a title: la::LegalPage. */
Result qext_open_legal(u64 tid, int page);
/* erase::Info bits, or -1. */
int qext_title_data(u64 tid);
Result qext_save_transfer(u64 tid);
/* Ask the running game to exit, or force it; does not wait. */
Result qext_game_close(int force);

int qext_album_refresh(void);
int qext_album_count(void);
int qext_album_thumb_size(int index);
int qext_album_thumb(int index, void *out, unsigned cap);
int qext_album_image_size(int index);
int qext_album_image(int index, void *out, unsigned cap);
int qext_album_label(int index, char *out, unsigned cap);
int qext_album_fileid(int index, CapsAlbumFileId *out);

int qext_folder_count(void);
u64 qext_folder_id(int index);
int qext_folder_name(int index, char *out, unsigned cap);
int qext_folder_game_count(int index);
u64 qext_folder_game(int index, int game);
int qext_folder_of_game(u64 tid);
u64 qext_folder_create(const char *name, u64 tid);
int qext_folder_rename(u64 id, const char *name);
int qext_folder_delete(u64 id);
int qext_folder_add(u64 id, u64 tid);
int qext_folder_remove(u64 id, u64 tid);
int qext_folder_color(int index);
int qext_folder_set_color(u64 id, int color);

Result qext_launch_title(u64 tid);
Result qext_resume_game(void);
Result qext_terminate_game(void);
Result qext_sleep(void);
/* Open a home-menu applet: 0 album, 1 controllers, 2 mii editor. */
Result qext_launch_applet(int kind);

typedef struct SwkbdOptions {
    const char *initialText; /* May be null or empty for blank. */
    const char *headerText;  /* May be null for no header. */
    unsigned minLength;      /* Minimum input length (0 = none). */
    unsigned maxLength;      /* Maximum input length (0 = internal cap). */
    int blurBackground;      /* Non-zero blurs the background behind the keyboard. */
    int password;            /* Non-zero hides what is typed. */
    int numeric;             /* Non-zero shows the number pad, with a full stop. */
    int allowEmpty;          /* Non-zero: confirming nothing returns 0 instead of -1. */
    const char *guideText;   /* If set, the text is typed in a box with this shown in it. */
    int fullStop;            /* Non-zero adds a full stop to the number pad. */
    int anyLanguage;         /* Non-zero offers every keyboard, with word prediction. */
    void *textCheck;         /* SwkbdTextCheckCb that must accept what was typed. */
} SwkbdOptions;

int qext_swkbd_show_ex(const SwkbdOptions *options, char *out, unsigned cap);
int qext_heap_set(int profile);
unsigned qext_heap_release(void); /* give unused heap back; resulting size in MB */
void qext_display_size(int *w, int *h);
int qext_game_running(void);
int qext_game_has_foreground(void);
u64 qext_suspended_title(void);
int qext_game_users(AccountUid *out, int max);
Result qext_game_picture(void *out, unsigned size);

/* set:sys. Each call opens its own session. Values are typed as the libnx
   structs; bool flags use int (0 or 1). */

/* WiFi (nifm). Jobs run on a worker thread: start, then poll job_state.
   job_state: 0 idle, 1 running, 2 ok, 3 failed. start: 0 started, -1 busy or invalid. */
int qext_wifi_enabled(void);
Result qext_wifi_set_enabled(int on);
int qext_wifi_connect_start(const char *ssid, const char *passphrase);
int qext_wifi_connect_saved_start(void);
int qext_wifi_test_start(const char *host);
int qext_wifi_job_state(void);
Result qext_wifi_job_result(void);
int qext_wifi_ip(char *out, unsigned cap);

/* Saved (User) Wi-Fi profiles. Layouts must match MenuHost.hpp. */
typedef struct QextWifiSaved {
    unsigned char uuid[16];
    char name[0x41];
    char ssid[0x21];
    unsigned int authentication; /* NifmAuthentication */
    unsigned int encryption;     /* NifmEncryption */
    unsigned int interfaceType;  /* NifmInternetConnectionType: 1 Wi-Fi, 2 Ethernet */
} QextWifiSaved;

/* Current connection. connectionType: 1 Wi-Fi, 2 Ethernet. strength: 0-3 (Wi-Fi). */
typedef struct QextWifiStatus {
    int connected;
    int connectionType;
    unsigned int strength;
    unsigned char uuid[16];
} QextWifiStatus;

typedef struct QextWifiNetSettings {
    int ipAuto;
    char ip[16];
    char mask[16];
    char gateway[16];
    int dnsAuto;
    char dns1[16];
    char dns2[16];
    int proxyEnabled;
    unsigned int proxyPort;
    char proxyHost[0x65];
} QextWifiNetSettings;

/* Saved profiles: list returns the count written (or -1). Settings and edits
   take the 16-byte profile uuid. Edits are read-modify-write of the profile. */
int qext_wifi_saved_list(QextWifiSaved *out, int max);
Result qext_wifi_saved_settings(const unsigned char *uuid, QextWifiNetSettings *out);
Result qext_wifi_set_ip(const unsigned char *uuid, int ipAuto, const char *ip, const char *mask,
                        const char *gateway, int dnsAuto, const char *dns1, const char *dns2);
Result qext_wifi_set_proxy(const unsigned char *uuid, int enabled, const char *host, unsigned port);
Result qext_wifi_remove(const unsigned char *uuid);
/* Connect to a saved profile (worker job; poll qext_wifi_job_state). */
int qext_wifi_connect_profile_start(const unsigned char *uuid);
/* Connection status and the connected profile's uuid. */
Result qext_wifi_status(QextWifiStatus *out);
/* Raw scan (worker job). State is JobState_* or 0 when the last job was not a scan. */
int qext_wifi_scan_start(void);
int qext_wifi_scan_state(void);
unsigned qext_wifi_scan_count(void);
int qext_wifi_scan_step(void);

#ifdef __cplusplus
}
#endif