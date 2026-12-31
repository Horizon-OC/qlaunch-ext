/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "settings.hpp"
#include "legal.hpp"
#include "btaudio.hpp"
#include "netconfig.hpp"
#include "datamng.hpp"
#include "ntp.hpp"
#include "tzif.hpp"
#include <shared/logging.hpp>
#include "wifi.hpp"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

    /* Bits of the set:sys flag words (nn::settings::system); libnx only has the words. */
    constexpr u32 kNotifyRingtone = BIT(0), kNotifyDownload = BIT(1);
    constexpr u32 kSleepDuringMedia = BIT(0), kWakeOnPower = BIT(1);
    constexpr u32 kTvAllowsCec = BIT(2), kTvPreventsBurnIn = BIT(3);

    /* The sliders work in whole percent. */
    constexpr int kPercent = 100;

    /* A service that is opened for one call. libnx counts the references. */
    struct Session {
        void (*exit)(void);
        Result rc;
        Session(Result (*init)(void), void (*close)(void)) : exit(close), rc(init()) {}
        ~Session()
        {
            if (R_SUCCEEDED(rc))
                exit();
        }
        explicit operator bool() const { return R_SUCCEEDED(rc); }
    };

#define SETSYS Session setsys(setsysInitialize, setsysExit)
#define LBL Session lbl(lblInitialize, lblExit)

    /* ---- set:sys flags that are a plain on/off ---- */

    struct Flag {
        const char *key;
        Result (*get)(bool *);
        Result (*set)(bool);
    };
    /* "Important Information" stands for the agreement there. */
    bool Europe()
    {
        SetRegion region = SetRegion_USA;
        if (R_FAILED(setInitialize()))
            return false;
        const Result rc = setGetRegionCode(&region);
        setExit();
        return R_SUCCEEDED(rc) && (region == SetRegion_EUR || region == SetRegion_AUS);
    }

    const Flag kFlags[] = {
        { "lockScreen", setsysGetLockScreenFlag, setsysSetLockScreenFlag },
        { "batteryPercentage", setsysGetBatteryPercentageFlag, setsysSetBatteryPercentageFlag },
        { "autoUpdate", setsysGetAutoUpdateEnableFlag, setsysSetAutoUpdateEnableFlag },
        { "autoDownload", setsysGetAutomaticApplicationDownloadFlag, setsysSetAutomaticApplicationDownloadFlag },
        { "proWired", setsysGetUsbFullKeyEnableFlag, setsysSetUsbFullKeyEnableFlag },
    };

    /* ---- values inside a settings structure ---- */

    bool Notification(const char *key, u32 &bit)
    {
        bit = strcmp(key, "notifySound") == 0 ? kNotifyRingtone : strcmp(key, "notifyDownload") == 0 ? kNotifyDownload : 0;
        return bit != 0;
    }

    bool Sleep(const char *key, int *value, bool write)
    {
        SETSYS;
        SetSysSleepSettings s = {};
        if (!setsys || R_FAILED(setsysGetSleepSettings(&s)))
            return false;
        const bool media = strcmp(key, "sleepMedia") == 0, power = strcmp(key, "wakeOnPower") == 0;
        const bool handheld = strcmp(key, "sleepHandheld") == 0;
        if (media || power) {
            const u32 bit = media ? kSleepDuringMedia : kWakeOnPower;
            if (!write)
                *value = (s.flags & bit) != 0;
            else
                s.flags = *value ? s.flags | bit : s.flags & ~bit;
        } else {
            s32 &plan = handheld ? s.handheld_sleep_plan : s.console_sleep_plan;
            if (!write)
                *value = plan;
            else
                plan = *value;
        }
        return !write || R_SUCCEEDED(setsysSetSleepSettings(&s));
    }

    bool Tv(const char *key, int *value, bool write)
    {
        SETSYS;
        SetSysTvSettings tv = {};
        if (!setsys || R_FAILED(setsysGetTvSettings(&tv)))
            return false;
        const u32 bit = strcmp(key, "tvPowerLink") == 0 ? kTvAllowsCec
                      : strcmp(key, "tvBurnIn") == 0 ? kTvPreventsBurnIn : 0;
        if (bit) {
            if (!write)
                *value = (tv.flags & bit) != 0;
            else
                tv.flags = *value ? tv.flags | bit : tv.flags & ~bit;
        } else {
            s32 &field = strcmp(key, "tvResolution") == 0 ? tv.tv_resolution : tv.rgb_range;
            if (!write)
                *value = field;
            else
                field = *value;
        }
        return !write || R_SUCCEEDED(setsysSetTvSettings(&tv));
    }

    /* Zoom is am watching for HOME tapped twice; the overlay applet then does the zooming.
       As in stock, only am is told. */
    bool Zoom(int *value, bool write)
    {
        if (!write) {
            bool on = false;
            if (R_FAILED(appletGetHomeButtonDoubleClickEnabled(&on)))
                return false;
            *value = on;
            return true;
        }
        return R_SUCCEEDED(appletSetHomeButtonDoubleClickEnabled(*value != 0));
    }

    /* Change Display Colors: Default, Invert Colors, Grayscale. */
    constexpr s32 kCmuSaved[] = { 0, 1, 3 };    /* what set:sys holds */
    constexpr u32 kCmuDisplay[] = { 1, 2, 4 };  /* what vi takes */
    constexpr u32 kCmdSetDisplayCmuMode = 3209; /* ISystemDisplayService; libnx does not wrap it */

    bool DisplayColor(int *value, bool write)
    {
        SETSYS;
        SetSysTvSettings tv = {};
        if (!setsys || R_FAILED(setsysGetTvSettings(&tv)))
            return false;
        if (!write) {
            *value = tv.cmu_mode == kCmuSaved[1] ? 1 : tv.cmu_mode == kCmuSaved[2] ? 2 : 0;
            return true;
        }
        const u64 display = DefaultDisplayId();
        if (*value < 0 || *value > 2 || !display)
            return false;
        /* The screen first, as stock does: nothing is saved if vi refuses. */
        const struct { u32 mode; u32 pad; u64 display_id; } in = { kCmuDisplay[*value], 0, display };
        if (R_FAILED(serviceDispatchIn(viGetSession_ISystemDisplayService(), kCmdSetDisplayCmuMode, in)))
            return false;
        tv.cmu_mode = kCmuSaved[*value];
        return R_SUCCEEDED(setsysSetTvSettings(&tv));
    }

    /* The backlight service changes the screen at once; what it saves is what set:sys holds. */
    bool Brightness(const char *key, int *value, bool write)
    {
        LBL;
        if (!lbl)
            return false;
        if (strcmp(key, "autoBrightness") == 0) {
            if (!write) {
                bool on = false;
                if (R_FAILED(lblIsAutoBrightnessControlEnabled(&on)))
                    return false;
                *value = on;
                return true;
            }
            const Result rc = *value ? lblEnableAutoBrightnessControl() : lblDisableAutoBrightnessControl();
            return R_SUCCEEDED(rc) && R_SUCCEEDED(lblSaveCurrentSetting());
        }
        if (!write) {
            float level = 0.0f;
            if (R_FAILED(lblGetCurrentBrightnessSetting(&level)))
                return false;
            *value = (int)lroundf(level * kPercent);
            return true;
        }
        return R_SUCCEEDED(lblSetCurrentBrightnessSetting((float)*value / kPercent))
            && R_SUCCEEDED(lblApplyCurrentBrightnessSettingToBacklight()) && R_SUCCEEDED(lblSaveCurrentSetting());
    }

    /* ---- the radios and airplane mode ---- */

    /* What the Settings applet of stock keeps (set:sys 326 and 327, which libnx does not wrap): the
     * radios that stay on while airplane mode is on. */
    constexpr u32 kKeepBluetooth = BIT(0), kKeepWifi = BIT(1), kKeepNfc = BIT(2);
    constexpr u32 kKeepAll = kKeepBluetooth | kKeepWifi | kKeepNfc;
    constexpr u32 kCmdGetAirplaneRadios = 326, kCmdSetAirplaneRadios = 327;

    /* Stands in where set:sys does not know the commands; lasts until the menu restarts. */
    u32 s_keptRadios = 0;

    u32 KeptRadios()
    {
        SETSYS;
        u32 flags = 0;
        if (!setsys || R_FAILED(serviceDispatchOut(setsysGetServiceSession(), kCmdGetAirplaneRadios, flags)))
            return s_keptRadios;
        return flags;
    }

    void SetKeptRadios(u32 bits)
    {
        s_keptRadios = bits & kKeepAll;
        SETSYS;
        u32 flags = 0;
        /* Only write what could be read, and only the three radio bits. */
        if (!setsys || R_FAILED(serviceDispatchOut(setsysGetServiceSession(), kCmdGetAirplaneRadios, flags)))
            return;
        flags = (flags & ~kKeepAll) | s_keptRadios;
        serviceDispatchIn(setsysGetServiceSession(), kCmdSetAirplaneRadios, flags);
    }

    bool BluetoothOn(bool *on)
    {
        SETSYS;
        return setsys && R_SUCCEEDED(setsysGetBluetoothEnableFlag(on));
    }

    bool SetBluetooth(bool on)
    {
        SETSYS;
        if (!setsys || !btaudio::Open() || R_FAILED(on ? btmsysEnableRadio() : btmsysDisableRadio()))
            return false;
        return R_SUCCEEDED(setsysSetBluetoothEnableFlag(on));
    }

    bool NfcOn(bool *on)
    {
        SETSYS;
        return setsys && R_SUCCEEDED(setsysGetNfcEnableFlag(on));
    }

    bool SetNfc(bool on)
    {
        SETSYS;
        return setsys && R_SUCCEEDED(setsysSetNfcEnableFlag(on));
    }

    struct Radios {
        bool wifi, bluetooth, nfc;
        /* Stock: airplane mode is on while any of the three is off. */
        bool Airplane() const { return !(wifi && bluetooth && nfc); }
    };

    bool ReadRadios(Radios &r)
    {
        const int wifi = wifi::Enabled();
        r.wifi = wifi == 1;
        return wifi >= 0 && BluetoothOn(&r.bluetooth) && NfcOn(&r.nfc);
    }

    bool ApplyRadios(const Radios &from, const Radios &to)
    {
        bool ok = true;
        if (from.wifi != to.wifi)
            ok = R_SUCCEEDED(wifi::SetEnabled(to.wifi)) && ok;
        if (from.bluetooth != to.bluetooth)
            ok = SetBluetooth(to.bluetooth) && ok;
        if (from.nfc != to.nfc)
            ok = SetNfc(to.nfc) && ok;
        return ok;
    }

    /* libnx keeps the operation mode from applet messages, which the loader reads by itself; ask. */
    bool Docked()
    {
        u8 mode = 0;
        return R_SUCCEEDED(serviceDispatchOut(appletGetServiceSession_CommonStateGetter(), 5, mode))
            && mode == AppletOperationMode_Console;
    }

    /* Players' controllers that are not the ones on the rails, which all use Bluetooth. */
    bool WirelessControllers()
    {
        for (int i = HidNpadIdType_No1; i <= HidNpadIdType_No8; i++) {
            if (hidGetNpadStyleSet((HidNpadIdType)i) != 0)
                return true;
        }
        return false;
    }

    bool SetAirplane(bool on)
    {
        Radios now = {};
        if (!ReadRadios(now))
            return false;
        if (on == now.Airplane())
            return true;
        if (!on)
            return ApplyRadios(now, { true, true, true });
        u32 keep = KeptRadios();
        if ((keep & kKeepAll) == kKeepAll) {
            /* Nothing was chosen yet: all go off. Docked, the controllers keep Bluetooth. */
            keep &= ~(kKeepWifi | kKeepNfc);
            if (!Docked())
                keep &= ~kKeepBluetooth;
            SetKeptRadios(keep);
        }
        return ApplyRadios(now, { (keep & kKeepWifi) != 0, (keep & kKeepBluetooth) != 0, (keep & kKeepNfc) != 0 });
    }

    /* One radio by itself. In airplane mode the choice is kept for the next time. */
    bool SetRadio(u32 bit, bool on)
    {
        Radios now = {};
        if (!ReadRadios(now))
            return false;
        Radios next = now;
        (bit == kKeepWifi ? next.wifi : bit == kKeepBluetooth ? next.bluetooth : next.nfc) = on;
        if (!ApplyRadios(now, next))
            return false;
        if (now.Airplane()) {
            const u32 keep = KeptRadios();
            SetKeptRadios(on ? keep | bit : keep & ~bit);
        }
        return true;
    }

    /* ---- language, clock and time zone ---- */

    /* The clock and the time zone are written through time:a; the loader's own time:s may only
     * write the network clock. Command numbers are those of nn::time::sf::IStaticService. */
    constexpr u32 kCmdGetTimeZoneService = 3, kCmdGetLocalClock = 4;
    constexpr u32 kCmdIsAutoCorrection = 100, kCmdSetAutoCorrection = 101;
    constexpr u32 kCmdSetClockTime = 1, kCmdSetDeviceLocation = 1;

    /// @brief Send one command to an interface of time:a, or to time:a itself (object 0).
    template <typename T>
    bool TimeAdmin(u32 object, u32 command, const T &in)
    {
        Service admin = {};
        if (R_FAILED(smGetService(&admin, "time:a")))
            return false;
        Result rc = 0;
        if (object) {
            Service sub = {};
            rc = serviceDispatch(&admin, object, .out_num_objects = 1, .out_objects = &sub);
            if (R_SUCCEEDED(rc)) {
                rc = serviceDispatchIn(&sub, command, in);
                serviceClose(&sub);
            }
        } else {
            rc = serviceDispatchIn(&admin, command, in);
        }
        serviceClose(&admin);
        return R_SUCCEEDED(rc);
    }

    bool AutoClock(bool *on)
    {
        u8 value = 0;
        if (R_FAILED(serviceDispatchOut(timeGetServiceSession(), kCmdIsAutoCorrection, value)))
            return false;
        *on = value != 0;
        return true;
    }

    bool LanguageId(int *out)
    {
        Session set(setInitialize, setExit);
        u64 code = 0;
        SetLanguage language = SetLanguage_ENUS;
        if (!set || R_FAILED(setGetSystemLanguage(&code)) || R_FAILED(setMakeLanguage(code, &language)))
            return false;
        /* The two Chinese codes of old firmwares name the same languages as the new ones. */
        *out = language == SetLanguage_ZHCN ? SetLanguage_ZHHANS : language == SetLanguage_ZHTW ? SetLanguage_ZHHANT : language;
        return true;
    }

    /* Takes effect after a restart. */
    bool SetLanguageId(int language)
    {
        u64 code = 0;
        {
            Session set(setInitialize, setExit);
            if (!set || R_FAILED(setMakeLanguageCode((SetLanguage)language, &code)))
                return false;
        }
        SETSYS;
        return setsys && R_SUCCEEDED(setsysSetLanguageCode(code));
    }

    /// @brief "h:mm a.m." at a location. Worked out here from the console's own zone files: the
    /// network only ever gives the time in UTC.
    /// @brief Stock writes twelve hours and the month first where the region is The Americas.
    bool Americas()
    {
        Session set(setInitialize, setExit);
        SetRegion region = SetRegion_USA;
        return !set || R_FAILED(setGetRegionCode(&region)) || region == SetRegion_USA;
    }

    int FormatTime(char *out, unsigned cap, unsigned hour, unsigned minute, bool half)
    {
        if (!half)
            return snprintf(out, cap, "%u:%02u", hour, minute);
        return snprintf(out, cap, "%u:%02u %s", hour % 12 ? hour % 12 : 12, minute, hour < 12 ? "a.m." : "p.m.");
    }

    int ZoneTime(const char *location, char *out, unsigned cap)
    {
        /* The system data archive TimeZoneBinary; it stays mounted. */
        static bool mounted = false;
        if (!mounted) {
            const Result rc = romfsMountFromDataArchive(0x010000000000080E, NcmStorageId_BuiltInSystem, "tzdata");
            if (R_FAILED(rc)) {
                logging::LogLine("[time] cannot mount the zone files (0x%X)", rc);
                return -1;
            }
            mounted = true;
        }
        static u8 data[0x4000]; /* the largest is under 4 KB */
        char path[96];
        snprintf(path, sizeof(path), "tzdata:/zoneinfo/%s", location);
        FILE *file = fopen(path, "rb");
        if (!file)
            return -1;
        const size_t size = fread(data, 1, sizeof(data), file);
        fclose(file);
        u64 now = 0;
        s32 offset = 0;
        if (R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &now)) || !tzif::Offset(data, size, (s64)now, &offset))
            return -1;
        const unsigned minutes = (unsigned)((((s64)now + offset) / 60) % (24 * 60));
        return FormatTime(out, cap, minutes / 60, minutes % 60, Americas());
    }

    /// @brief The date and time of the console as "year month day hour minute".
    int ClockText(char *out, unsigned cap)
    {
        u64 now = 0;
        TimeCalendarTime t = {};
        TimeCalendarAdditionalInfo info = {};
        if (R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &now))
            || R_FAILED(timeToCalendarTimeWithMyRule(now, &t, &info)))
            return -1;
        return snprintf(out, cap, "%u %u %u %u %u", t.year, t.month, t.day, t.hour, t.minute);
    }

    bool SetClock(const char *value)
    {
        unsigned year = 0, month = 0, day = 0, hour = 0, minute = 0;
        if (sscanf(value, "%u %u %u %u %u", &year, &month, &day, &hour, &minute) != 5)
            return false;
        TimeCalendarTime t = {};
        t.year = (u16)year;
        t.month = (u8)month;
        t.day = (u8)day;
        t.hour = (u8)hour;
        t.minute = (u8)minute;
        u64 posix[2] = {};
        s32 count = 0;
        /* None when the time falls in the hour a daylight saving change skips. */
        if (R_FAILED(timeToPosixTimeWithMyRule(&t, posix, 2, &count)) || count < 1)
            return false;
        const s64 time = (s64)posix[0];
        return TimeAdmin(kCmdGetLocalClock, kCmdSetClockTime, time);
    }

} // namespace

namespace settings {

    bool Get(const char *key, int *out)
    {
        if (strncmp(key, "bt", 2) == 0)
            return btaudio::Get(key, out);
        if (strncmp(key, "inet", 4) == 0)
            return netconfig::Get(key, out);
        for (const Flag &f : kFlags) {
            if (strcmp(key, f.key) == 0) {
                SETSYS;
                bool on = false;
                if (!setsys || R_FAILED(f.get(&on)))
                    return false;
                *out = on;
                return true;
            }
        }
        if (strcmp(key, "languageId") == 0)
            return LanguageId(out);
        if (strcmp(key, "netClock") == 0) {
            bool on = false;
            if (!AutoClock(&on))
                return false;
            *out = on;
            return true;
        }
        if (strcmp(key, "regionEurope") == 0) {
            *out = Europe();
            return true;
        }
        u32 bit = 0;
        if (Notification(key, bit)) {
            SETSYS;
            SetSysNotificationSettings n = {};
            if (!setsys || R_FAILED(setsysGetNotificationSettings(&n)))
                return false;
            *out = (n.flags & bit) != 0;
            return true;
        }
        if (strcmp(key, "sleepHandheld") == 0 || strcmp(key, "sleepTv") == 0 || strcmp(key, "sleepMedia") == 0
            || strcmp(key, "wakeOnPower") == 0)
            return Sleep(key, out, false);
        if (strcmp(key, "tvResolution") == 0 || strcmp(key, "rgbRange") == 0 || strcmp(key, "tvPowerLink") == 0
            || strcmp(key, "tvBurnIn") == 0)
            return Tv(key, out, false);
        if (strcmp(key, "displayColor") == 0)
            return DisplayColor(out, false);
        if (strcmp(key, "zoom") == 0)
            return Zoom(out, false);
        if (strcmp(key, "brightness") == 0 || strcmp(key, "autoBrightness") == 0)
            return Brightness(key, out, false);
        if (strcmp(key, "pairedControllers") == 0) {
            Session btm(btmsysInitialize, btmsysExit);
            u8 count = 0;
            if (!btm || R_FAILED(btmsysGetPairedGamepadCount(&count)))
                return false;
            *out = count;
            return true;
        }
        if (strcmp(key, "handheldPads") == 0) {
            *out = hidGetNpadStyleSet(HidNpadIdType_Handheld) != 0;
            return true;
        }
        if (strcmp(key, "docked") == 0) {
            const bool docked = Docked();
            bool bluetooth = true;
            /* Stock turns Bluetooth on when the console is docked. */
            if (docked && BluetoothOn(&bluetooth) && !bluetooth)
                SetBluetooth(true);
            *out = docked;
            return true;
        }
        if (strcmp(key, "airplaneState") == 0 || strcmp(key, "airplaneNotice") == 0 || strcmp(key, "bluetoothNotice") == 0) {
            Radios radios = {};
            if (!ReadRadios(radios))
                return false;
            const bool docked = Docked();
            if (strcmp(key, "airplaneState") == 0) {
                /* 0: off; 1: on; 2: off, and it cannot be turned on. */
                *out = radios.Airplane() ? 1 : docked ? 2 : 0;
            } else if (strcmp(key, "airplaneNotice") == 0) {
                const u32 keep = KeptRadios();
                const bool drops = (keep & kKeepAll) == kKeepAll || !(keep & kKeepBluetooth);
                *out = !radios.Airplane() && radios.bluetooth && drops && !docked && WirelessControllers();
            } else {
                /* 1: controllers will disconnect; 2: it stays on. */
                *out = !radios.bluetooth ? 0 : docked ? 2 : WirelessControllers() ? 1 : 0;
            }
            return true;
        }
        if (strcmp(key, "airplane") == 0 || strcmp(key, "bluetooth") == 0 || strcmp(key, "nfc") == 0) {
            Radios radios = {};
            if (!ReadRadios(radios))
                return false;
            *out = key[0] == 'a' ? radios.Airplane() : key[0] == 'b' ? radios.bluetooth : radios.nfc;
            return true;
        }
        if (strcmp(key, "wifi") == 0) {
            const int on = wifi::Enabled();
            if (on < 0)
                return false;
            *out = on;
            return true;
        }
        SETSYS;
        if (!setsys)
            return false;
        if (strcmp(key, "skipUserSelect") == 0) {
            SetSysAccountSettings a = {};
            if (R_FAILED(setsysGetAccountSettings(&a)))
                return false;
            *out = (a.settings.flags & SetSysUserSelectorFlag_SkipsIfSingleUser) != 0;
            return true;
        }
        if (strcmp(key, "keyboardLayout") == 0) {
            SetKeyboardLayout layout = SetKeyboardLayout_EnglishUs;
            if (R_FAILED(setsysGetKeyboardLayout(&layout)))
                return false;
            *out = (int)layout;
            return true;
        }
        if (strcmp(key, "theme") == 0) {
            ColorSetId id = ColorSetId_Light;
            if (R_FAILED(setsysGetColorSetId(&id)))
                return false;
            *out = id == ColorSetId_Dark;
            return true;
        }
        if (strcmp(key, "vibration") == 0) {
            float volume = 0.0f;
            if (R_FAILED(setsysGetVibrationMasterVolume(&volume)))
                return false;
            *out = volume > 0.0f;
            return true;
        }
        if (strcmp(key, "errorReport") == 0) {
            SetSysErrorReportSharePermission p = SetSysErrorReportSharePermission_NotConfirmed;
            if (R_FAILED(setsysGetErrorReportSharePermission(&p)))
                return false;
            *out = p == SetSysErrorReportSharePermission_Granted;
            return true;
        }
        return false;
    }

    bool Set(const char *key, int value)
    {
        if (strncmp(key, "bt", 2) == 0)
            return btaudio::Set(key, value);
        if (strncmp(key, "inet", 4) == 0)
            return netconfig::Set(key, value);
        for (const Flag &f : kFlags) {
            if (strcmp(key, f.key) == 0) {
                SETSYS;
                return setsys && R_SUCCEEDED(f.set(value != 0));
            }
        }
        if (strcmp(key, "clearPairings") == 0) {
            Session btm(btmsysInitialize, btmsysExit);
            const Result rc = btm ? btmsysClearGamepadPairingDatabase() : btm.rc;
            logging::LogLine("[settings] clear pairings rc=0x%X", rc);
            return R_SUCCEEDED(rc);
        }
        if (strcmp(key, "languageId") == 0)
            return SetLanguageId(value);
        if (strcmp(key, "netClock") == 0) {
            const u8 on = value != 0;
            if (!TimeAdmin(0, kCmdSetAutoCorrection, on))
                return false;
            ntp::Request();
            return true;
        }
        if (strcmp(key, "restart") == 0) {
            appletStartRebootSequence();
            return true;
        }
        u32 bit = 0;
        if (Notification(key, bit)) {
            SETSYS;
            SetSysNotificationSettings n = {};
            if (!setsys || R_FAILED(setsysGetNotificationSettings(&n)))
                return false;
            n.flags = value ? n.flags | bit : n.flags & ~bit;
            return R_SUCCEEDED(setsysSetNotificationSettings(&n));
        }
        if (strcmp(key, "sleepHandheld") == 0 || strcmp(key, "sleepTv") == 0 || strcmp(key, "sleepMedia") == 0
            || strcmp(key, "wakeOnPower") == 0)
            return Sleep(key, &value, true);
        if (strcmp(key, "tvResolution") == 0 || strcmp(key, "rgbRange") == 0 || strcmp(key, "tvPowerLink") == 0
            || strcmp(key, "tvBurnIn") == 0)
            return Tv(key, &value, true);
        if (strcmp(key, "displayColor") == 0)
            return DisplayColor(&value, true);
        if (strcmp(key, "zoom") == 0)
            return Zoom(&value, true);
        if (strcmp(key, "brightness") == 0 || strcmp(key, "autoBrightness") == 0)
            return Brightness(key, &value, true);
        if (strcmp(key, "airplane") == 0)
            return SetAirplane(value != 0);
        if (strcmp(key, "wifi") == 0)
            return SetRadio(kKeepWifi, value != 0);
        if (strcmp(key, "bluetooth") == 0)
            return SetRadio(kKeepBluetooth, value != 0);
        if (strcmp(key, "nfc") == 0)
            return SetRadio(kKeepNfc, value != 0);
        SETSYS;
        if (!setsys)
            return false;
        if (strcmp(key, "skipUserSelect") == 0) {
            SetSysAccountSettings a = {};
            if (R_FAILED(setsysGetAccountSettings(&a)))
                return false;
            const u32 bit = SetSysUserSelectorFlag_SkipsIfSingleUser;
            a.settings.flags = value ? a.settings.flags | bit : a.settings.flags & ~bit;
            return R_SUCCEEDED(setsysSetAccountSettings(a));
        }
        if (strcmp(key, "keyboardLayout") == 0)
            return R_SUCCEEDED(setsysSetKeyboardLayout((SetKeyboardLayout)value));
        if (strcmp(key, "theme") == 0)
            return R_SUCCEEDED(setsysSetColorSetId(value ? ColorSetId_Dark : ColorSetId_Light));
        if (strcmp(key, "vibration") == 0)
            return R_SUCCEEDED(setsysSetVibrationMasterVolume(value ? 1.0f : 0.0f));
        if (strcmp(key, "errorReport") == 0)
            return R_SUCCEEDED(setsysSetErrorReportSharePermission(
                value ? SetSysErrorReportSharePermission_Granted : SetSysErrorReportSharePermission_Denied));
        return false;
    }

    int Text(const char *key, char *out, unsigned cap)
    {
        if (!out || !cap)
            return -1;
        out[0] = 0;
        if (strncmp(key, "bt", 2) == 0)
            return btaudio::Text(key, out, cap);
        if (strncmp(key, "inet", 4) == 0)
            return netconfig::Text(key, out, cap);
        if (strncmp(key, "data", 4) == 0)
            return datamng::Text(key, out, cap);
        if (strcmp(key, "ip") == 0)
            return wifi::Ip(out, cap) < 0 ? -1 : (int)strlen(out);
        if (strcmp(key, "mac") == 0) {
            Session cal(setcalInitialize, setcalExit);
            SetCalMacAddress mac = {};
            if (!cal || R_FAILED(setcalGetWirelessLanMacAddress(&mac)))
                return -1;
            return snprintf(out, cap, "%02X-%02X-%02X-%02X-%02X-%02X", mac.addr[0], mac.addr[1], mac.addr[2],
                            mac.addr[3], mac.addr[4], mac.addr[5]);
        }
        if (strcmp(key, "dateTime") == 0) {
            u64 now = 0;
            TimeCalendarTime t = {};
            TimeCalendarAdditionalInfo info = {};
            if (R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &now))
                || R_FAILED(timeToCalendarTimeWithMyRule(now, &t, &info)))
                return -1;
            char time[16];
            SetRegion region = SetRegion_USA;
            {
                Session set(setInitialize, setExit);
                if (set && R_FAILED(setGetRegionCode(&region)))
                    region = SetRegion_USA;
            }
            const bool us = region == SetRegion_USA;
            FormatTime(time, sizeof(time), t.hour, t.minute, us);
            if (us)
                return snprintf(out, cap, "%u/%u/%04u %s", t.month, t.day, t.year, time);
            if (region == SetRegion_EUR || region == SetRegion_AUS)
                return snprintf(out, cap, "%u/%u/%04u %s", t.day, t.month, t.year, time);
            return snprintf(out, cap, "%04u/%u/%u %s", t.year, t.month, t.day, time);
        }
        if (strcmp(key, "language") == 0) {
            /* The names each language gives itself, in SetLanguage order. */
            static const char *const kNames[] = {
                "日本語", "English (US)", "Français", "Deutsch", "Italiano", "Español (España)", "简体中文", "한국어",
                "Nederlands", "Português", "Русский", "繁體中文", "English (UK)", "Français (Canada)",
                "Español (Latinoamérica)", "简体中文", "繁體中文", "Português (Brasil)",
            };
            Session set(setInitialize, setExit);
            u64 code = 0;
            SetLanguage language = SetLanguage_ENUS;
            if (!set || R_FAILED(setGetSystemLanguage(&code)) || R_FAILED(setMakeLanguage(code, &language))
                || (unsigned)language >= sizeof(kNames) / sizeof(kNames[0]))
                return -1;
            return snprintf(out, cap, "%s", kNames[language]);
        }
        if (strcmp(key, "region") == 0) {
            static const char *const kNames[] = {
                "Japan", "The Americas", "Europe", "Australia / New Zealand", "Hong Kong / Taiwan / Korea", "China",
            };
            Session set(setInitialize, setExit);
            SetRegion region = SetRegion_USA;
            if (!set || R_FAILED(setGetRegionCode(&region)) || (unsigned)region >= sizeof(kNames) / sizeof(kNames[0]))
                return -1;
            return snprintf(out, cap, "%s", kNames[region]);
        }
        if (strcmp(key, "clock") == 0)
            return ClockText(out, cap);
        if (strncmp(key, "zoneTime:", 9) == 0)
            return ZoneTime(key + 9, out, cap);
        if (strcmp(key, "timeZone") == 0) {
            TimeLocationName zone = {};
            if (R_FAILED(timeGetDeviceLocationName(&zone)))
                return -1;
            return snprintf(out, cap, "%.*s", (int)sizeof(zone.name), zone.name);
        }
        const int other = legal::Read(key, out, cap);
        if (other >= 0)
            return other;
        SETSYS;
        if (!setsys)
            return -1;
        if (strcmp(key, "nickname") == 0) {
            SetSysDeviceNickName name = {};
            if (R_FAILED(setsysGetDeviceNickname(&name)))
                return -1;
            return snprintf(out, cap, "%.*s", (int)sizeof(name.nickname), name.nickname);
        }
        if (strcmp(key, "serial") == 0) {
            SetSysSerialNumber serial = {};
            if (R_FAILED(setsysGetSerialNumber(&serial)))
                return -1;
            return snprintf(out, cap, "%.*s", (int)sizeof(serial.number), serial.number);
        }
        if (strcmp(key, "version") == 0) {
            SetSysFirmwareVersion fw = {};
            if (R_FAILED(setsysGetFirmwareVersion(&fw)))
                return -1;
            return snprintf(out, cap, "%s", fw.display_version);
        }
        return -1;
    }

    bool SetText(const char *key, const char *value)
    {
        if (!value || !value[0])
            return false;
        if (strncmp(key, "bt", 2) == 0)
            return btaudio::SetText(key, value);
        if (strncmp(key, "inet", 4) == 0)
            return netconfig::SetText(key, value);
        if (strncmp(key, "data", 4) == 0)
            return datamng::SetText(key, value);
        if (strcmp(key, "clock") == 0)
            return SetClock(value);
        if (strcmp(key, "timeZone") == 0) {
            TimeLocationName zone = {};
            snprintf(zone.name, sizeof(zone.name), "%s", value);
            return TimeAdmin(kCmdGetTimeZoneService, kCmdSetDeviceLocation, zone);
        }
        if (strcmp(key, "nickname") != 0)
            return false;
        SETSYS;
        SetSysDeviceNickName name = {};
        snprintf(name.nickname, sizeof(name.nickname), "%s", value);
        return setsys && R_SUCCEEDED(setsysSetDeviceNickname(&name));
    }

} // namespace settings
