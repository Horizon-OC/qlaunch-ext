#pragma once
#include <switch.h>

#ifdef __cplusplus
extern "C" {
#endif

    constexpr int kAppNameMax = 192;

    /// @brief Saved Wi-Fi profile (layout matches the loader's QextWifiSaved).
    typedef struct QextWifiSaved {
        unsigned char uuid[16];
        char name[0x41];
        char ssid[0x21];
        unsigned int authentication;
        unsigned int encryption;
        unsigned int interfaceType;
    } QextWifiSaved;

    /// @brief Current connection (layout matches the loader's QextWifiStatus).
    typedef struct QextWifiStatus {
        int connected;
        int connectionType;
        unsigned int strength;
        unsigned char uuid[16];
    } QextWifiStatus;

    /// @brief A download, or the installation after it (matches the loader's QextDownload).
    typedef struct QextDownload {
        int installing;  /* the download is done and being applied */
        int failed;
        int waiting;     /* downloaded; the suspended software must close first */
        int running;     /* 0 while it waits */
        int first;       /* at the front of the queue */
        int minutesLeft; /* 0 when unknown */
        float percent;
    } QextDownload;

    /// @brief IP, DNS and proxy settings of a saved profile (matches the loader).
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

    /// @brief One title of the home row.
    struct AppRow {
        u64 tid;
        int iconSlot;    /* icon texture, or -1 while it loads */
        bool onGameCard; /* game card title */
        bool ejected;    /* its card is not inserted */
        char name[kAppNameMax];
        int mark;        /* v9: symbol before the title, see qext_title_mark */
    };

    struct MenuHostApi {
        int version;
        void (*gfxPushPanel)(float positionX, float positionY, float width, float height, float cornerRadius,
                             float red, float green, float blue, float alpha);
        unsigned (*gfxPushIcon)(float positionX, float positionY, float width, float height,
                                float cornerTopLeft, float cornerTopRight, float cornerBottomRight, float cornerBottomLeft,
                                float red, float green, float blue, float border, int textureSlot,
                                float leftU, float topV, float rightU, float bottomV, float edgeBlend, float alpha);
        void (*gfxPushQuad)(float positionX, float positionY, float width, float height,
                            float red, float green, float blue, float alpha);
        int (*gfxTexAlloc)(void);
        int (*gfxTexValid)(int textureSlot);
        void (*gfxTexFree)(int textureSlot);
        int (*gfxTexUploadRgba)(int textureSlot, const unsigned char *pixelData, int imageWidth, int imageHeight);
        float (*fontDraw)(const char *text, float positionX, float baselineY, float pixelSize,
                          float red, float green, float blue, float alpha);
        float (*fontMeasure)(const char *text, float pixelSize);
        void (*fontCentered)(const char *text, float centerX, float baselineY, float pixelSize, float maxWidth,
                             float red, float green, float blue, float alpha);
        int (*themeIsDark)(void);
        int (*iconsHudSlot)(int hudId);
        float (*appTime)(void);
        const char *(*clockTimeStr)(void);
        unsigned (*clockBatt)(void);
        int (*clockCharging)(void);
        int (*clockWifi)(void);
        int (*clockNetType)(void);
        int (*clockPlane)(void);
        void (*sfxPlayByName)(const char *clipName);
        void (*logText)(const char *text);
        int (*qextRefreshTitles)(void);
        int (*qextTitleCount)(void);
        unsigned long long (*qextTitleId)(int titleIndex);
        int (*qextTitleName)(int titleIndex, char *outputBuffer, unsigned outputCapacity);
        int (*qextTitleIconSize)(int titleIndex);
        int (*qextTitleIcon)(int titleIndex, void *outputBuffer, unsigned bufferCapacity);
        int (*qextTitleEjected)(int titleIndex);
        int (*qextAlbumRefresh)(void);
        int (*qextAlbumCount)(void);
        int (*qextAlbumThumb)(int albumIndex, void *outputBuffer, unsigned bufferCapacity);
        int (*qextAlbumImageSize)(int albumIndex);
        int (*qextAlbumImage)(int albumIndex, void *outputBuffer, unsigned bufferCapacity);
        int (*qextAlbumIsMovie)(int albumIndex);
        int (*qextLaunchTitle)(unsigned long long titleId);
        int (*qextSleep)(void);
        int (*qextLaunchApplet)(int appletKind);
        int (*qextGameRunning)(void);
        int (*qextGameHasForeground)(void);
        unsigned long long (*qextSuspendedTitle)(void);
        int (*qextBatteryPercent)(void);
        int (*qextWifiSignal)(void);
        int (*qextConnectionType)(void);
        int (*qextAirplaneMode)(void);
        int (*gfxTexLock)(int textureSlot, int width, int height, void **pixelsOut, int *pitchOut);
        void (*gfxTexUnlock)(int textureSlot);
        void (*sfxVideoBegin)(void);
        void (*sfxVideoEnd)(void);
        void (*sfxVideoPush)(const short *pcmFrames, unsigned frameCount);
        void (*sfxVideoSeekTo)(double positionSeconds);
        double (*sfxVideoBuffered)(void);
        void (*sfxVideoSetPaused)(int paused);
        int (*qextAlbumMovieOpen)(int albumIndex);
        unsigned long long (*qextAlbumMovieSize)(void);
        int (*qextAlbumMovieRead)(unsigned long long offset, void *outputBuffer, unsigned bufferCapacity);
        void (*qextAlbumMovieClose)(void);
        int (*qextHeapSet)(int heapProfile);
        int (*rowCount)(void);
        const AppRow* (*rowAt)(int rowIndex);
        int (*appSelection)(void);
        void (*appSetSelection)(int selection);
        const char* (*clockAmPm)(void);
        int (*avatarCount)(void);
        int (*avatarSlot)(int avatarIndex);
        unsigned (*padGlyph)(void);
        unsigned (*fontNext)(const char**);
        void (*refreshTitles)(void);
        int (*appActivate)(unsigned long long heldButtons);
        int (*promptOpenGame)(unsigned long long heldButtons, unsigned long long launchTid); /* gone; does nothing */
        int (*takeTap)(float *xOut, float *yOut);
        int (*packAssetSize)(const char *assetName);
        int (*packAssetRead)(const char *assetName, void *outputBuffer, unsigned bufferCapacity);
        void (*gfxIdentityRegister)(const char *id, int persistent);
        void (*gfxIdentityBind)(const char *id, int slot);
        void (*gfxIdentityPurge)(const char *id);
        void (*gfxIdentityUnregister)(const char *id);
        /* Arena/heap management (append-only). */
        int (*qextHeapSetSize)(unsigned sizeMb);
        unsigned (*qextHeapRelease)(void);
        unsigned long (*qextArenaFreeBytes)(void);
        unsigned long (*qextArenaSize)(void);
        unsigned (*qextHeapSizeMb)(void);
        /* WiFi (append-only). Result 0 = success. */
        int (*qextWifiEnabled)(void);
        unsigned (*qextWifiSetEnabled)(int on);
        int (*qextWifiConnectStart)(const char *ssid, const char *passphrase);
        int (*qextWifiConnectSavedStart)(void);
        int (*qextWifiTestStart)(const char *host);
        int (*qextWifiJobState)(void);
        unsigned (*qextWifiJobResult)(void);
        int (*qextWifiIp)(char *out, unsigned cap);
        int (*qextWifiSavedList)(QextWifiSaved *out, int max);
        unsigned (*qextWifiSavedSettings)(const unsigned char *uuid, QextWifiNetSettings *out);
        unsigned (*qextWifiSetIp)(const unsigned char *uuid, int ipAuto, const char *ip, const char *mask,
                                  const char *gateway, int dnsAuto, const char *dns1, const char *dns2);
        unsigned (*qextWifiSetProxy)(const unsigned char *uuid, int enabled, const char *host, unsigned port);
        unsigned (*qextWifiRemove)(const unsigned char *uuid);
        /* Software keyboard: writes UTF-8 to out. Returns bytes, or negative on cancel. */
        int (*qextSwkbdShow)(const char *initialText, const char *headerText, unsigned maxLength,
                             char *out, unsigned cap);
        int (*qextWifiConnectProfileStart)(const unsigned char *uuid);
        unsigned (*qextWifiStatus)(QextWifiStatus *out);
        int (*qextWifiScanStart)(void);
        int (*qextWifiScanState)(void);
        unsigned (*qextWifiScanCount)(void);
        int (*qextWifiScanStep)(void);
        /* v2 (append-only): plays the S2 link-table sound for element/event; delay in frames.
           Returns 1 when a link matched, 0 otherwise (callers fall back to sfxPlayByName). */
        int (*sfxPlayLink)(const char *element, const char *event, float pitch);
        /* v3 (append-only): software details for the options screen. */
        int (*qextTitleVersion)(int titleIndex, char *outputBuffer, unsigned outputCapacity);
        int (*qextTitlePublisher)(int titleIndex, char *outputBuffer, unsigned outputCapacity);
        int (*qextTitleRename)(unsigned long long titleId, const char *name); /* 0 on success */
        /* Icon shrunk to size x size framebuffer pixels: texture slot, or -1. The last two are kept. */
        int (*iconsSmall)(unsigned long long titleId, int size);
        /* v4 (append-only): upload 8-bit coverage as white with alpha, without a full-size copy; at most 1024 wide. */
        int (*gfxTexUploadR8)(int textureSlot, const unsigned char *coverage, int imageWidth, int imageHeight);
        /* v5 (append-only): software updates; the values are described in Qext.hpp. */
        int (*qextUpdateState)(unsigned long long titleId);
        float (*qextUpdateProgress)(unsigned long long titleId);
        int (*qextUpdateStart)(unsigned long long titleId, int task);
        int (*qextUpdateJob)(void);
        void (*qextUpdateCancel)(void);
        int (*qextUpdateError)(void);
        /* v6 (append-only): the download dialog; qextUpdateStart got its task. */
        int (*qextDownloadDetails)(unsigned long long titleId, QextDownload *out);
        int (*qextDownloadLaunchable)(unsigned long long titleId);
        /* v7 (append-only): the documents of a title. Page: 0 important, 1 IP notices, 2 support. */
        int (*qextTitleInstalled)(unsigned long long titleId);
        unsigned (*qextOpenLegal)(unsigned long long titleId, int page); /* 0 on success */
        /* v8 (append-only): the check before a title starts; the values are described in Qext.hpp. */
        int (*qextRightsBegin)(unsigned long long titleId);
        int (*qextRightsRun)(void);
        int (*qextRightsPoll)(void);
        void (*qextRightsCancel)(void);
        int (*qextRightsScreen)(void);
        /* v10 (append-only): deleting software, save data transfer, closing software; the values are described in Qext.hpp. */
        int (*qextTitleData)(unsigned long long titleId);
        unsigned (*qextSaveTransfer)(unsigned long long titleId); /* 0 on success */
        unsigned (*qextGameClose)(int force);
        /* Keep the title list as it is while titles come and go: 0 follow it again (it catches up in
           the next frame), 1 keep it, 2 keep it and ignore the HOME button. */
        void (*holdTitles)(int mode);
        /* v11 (append-only): the running software. appActivate now only starts or resumes the selected title
           and gives 1 when that worked; its sound and what is on screen are the layout's. */
        int (*playerCount)(void);          /* users it has open, at most 4 */
        int (*playerSlot)(int playerIndex); /* their round pictures, 48 pixels; -1 without one */
        int (*gamePicture)(void);          /* its last picture, 1280x720; -1 without one */
        /* v12 (append-only) */
        const char *(*avatarName)(int avatarIndex);         /* the user's nickname; empty when unknown */
        /* v13 (append-only): the user selection; the values are described in Qext.hpp. */
        int (*avatarPicture)(int avatarIndex);              /* round, 120 pixels; -1 without one */
        int (*qextUserNeeded)(unsigned long long titleId);
        int (*qextUserChoose)(unsigned long long titleId, int userIndex);
        /* v14 (append-only) */
        void (*qextUserCreate)(void); /* the system's "add user" screen; the avatars follow. Blocks. */
        /* v15 (append-only): system settings by name; get and set give 1 when they worked, text a length or -1. */
        int (*settingGet)(const char *key, int *out);
        int (*settingSet)(const char *key, int value);
        int (*settingText)(const char *key, char *out, unsigned cap);
        int (*settingSetText)(const char *key, const char *value);
        /* fontDraw, cut to the columns between clipL and clipR. */
        float (*fontDrawClipped)(const char *text, float positionX, float baselineY, float pixelSize,
                                 float red, float green, float blue, float alpha, float clipL, float clipR);
        /* v16 (append-only): a title's JPEG icon by its ID, listed or not; a length or -1. */
        int (*titleIconById)(unsigned long long titleId, void *outputBuffer, unsigned bufferCapacity);
        /* v17 (append-only): sfxPlayByName, from -1 (left) to 1 (right). */
        void (*sfxPlayAt)(const char *clipName, float pan);
        /* v18 (append-only): fade out a playing clip over so many menu frames. */
        void (*sfxStop)(const char *clipName, int fadeFrames);
        /* v19 (append-only): stick and motion calibration (shared/calibration_ops.h). 0 when it worked. */
        int (*calibrate)(int op, int pad, int arg, int out[2]);
        /* v20 (append-only): turn the picture gfxPushIcon just returned, degrees anticlockwise about a point. */
        void (*gfxTurnIcon)(unsigned quad, float degrees, float pivotX, float pivotY);
        /* v21 (append-only): how long this loop took, in frames of a 60 Hz screen (Frames.hpp). */
        float (*frameStep)(void);
    };

#ifdef __cplusplus
}
#endif
