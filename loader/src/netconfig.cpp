/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "netconfig.hpp"
#include "qext.hpp"
#include "wifi.hpp"

#include <shared/logging.hpp>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

    constexpr int kSavedMax = 32;
    constexpr int kFoundMax = 32;
    constexpr u32 kStatusAge = 30; /* reads of the status before the system is asked again */

    /* The security of a network, as the menu names it. */
    enum Security {
        SecurityNone = 0,
        SecurityWep = 1,
        SecurityWpa = 3,
        SecurityWpa2 = 4,
        SecurityUnsupported = 9,
    };

    /* Each call holds its own reference to nifm's session, so that one the system has closed is
       opened again by the next. */
    struct Nifm {
        const bool open;
        Nifm()
            : open(R_SUCCEEDED(nifmInitialize(NifmServiceType_Admin))
                   || R_SUCCEEDED(nifmInitialize(NifmServiceType_System)))
        {
        }
        ~Nifm()
        {
            if (open)
                nifmExit();
        }
    };

    int SecurityOf(u32 authentication, u32 encryption)
    {
        if (encryption == NifmEncryption_None)
            return SecurityNone;
        if (encryption == NifmEncryption_Wep)
            return SecurityWep;
        if (authentication == NifmAuthentication_WpaPsk)
            return SecurityWpa;
        if (authentication == NifmAuthentication_Wpa2Psk)
            return SecurityWpa2;
        return SecurityUnsupported;
    }

    const char *SecurityName(int security)
    {
        switch (security) {
            case SecurityNone: return "None";
            case SecurityWep: return "WEP";
            case SecurityWpa: return "WPA-Personal";
            case SecurityWpa2: return "WPA2-Personal";
            default: return "";
        }
    }

    /* The system's own name for the wired profile it makes is not one to show. */
    void Rename(NifmNetworkProfileData &p)
    {
        if (strcmp(p.network_name, "default-ethernet") == 0)
            snprintf(p.network_name, sizeof(p.network_name), "Ethernet");
    }

    /* ---- the connection ---- */

    struct Connection {
        bool connected;
        bool wired;
        u32 bars;
        NifmNetworkProfileData profile;
        u32 ip, mask, gateway, dns1, dns2;
    };

    Connection s_now{};
    u32 s_nowAge = kStatusAge;

    const Connection &Now()
    {
        if (++s_nowAge < kStatusAge)
            return s_now;
        s_nowAge = 0;
        s_now = Connection{};
        const Nifm nifm;
        if (!nifm.open)
            return s_now;

        NifmInternetConnectionType type = NifmInternetConnectionType_WiFi;
        NifmInternetConnectionStatus status = NifmInternetConnectionStatus_ConnectingUnknown1;
        u32 bars = 0;
        const Result rcStatus = nifmGetInternetConnectionStatus(&type, &bars, &status);
        const Result rcProfile = nifmGetCurrentNetworkProfile(&s_now.profile);
        if (R_FAILED(rcProfile))
            s_now.profile = NifmNetworkProfileData{};
        const Result rcIp =
            nifmGetCurrentIpConfigInfo(&s_now.ip, &s_now.mask, &s_now.gateway, &s_now.dns1, &s_now.dns2);
        if (R_FAILED(rcIp))
            s_now.ip = s_now.mask = s_now.gateway = s_now.dns1 = s_now.dns2 = 0;

        /* "Connected" to nifm means the internet was reached. A network in use with an address
           counts as well: it is the one the list marks. */
        const bool online = R_SUCCEEDED(rcStatus) && status == NifmInternetConnectionStatus_Connected;
        s_now.connected = online || (R_SUCCEEDED(rcProfile) && s_now.ip != 0);
        s_now.wired = R_SUCCEEDED(rcProfile) ? s_now.profile.unk_x54 == NifmInternetConnectionType_Ethernet
                                             : type == NifmInternetConnectionType_Ethernet;
        s_now.bars = bars > 3 ? 3 : bars;
        Rename(s_now.profile);

        static Result lastStatus, lastProfile, lastIp;
        static int lastValue = -1;
        const int value = (int)status * 4 + (s_now.ip != 0) * 2 + s_now.connected;
        if (rcStatus != lastStatus || rcProfile != lastProfile || rcIp != lastIp || value != lastValue) {
            lastStatus = rcStatus;
            lastProfile = rcProfile;
            lastIp = rcIp;
            lastValue = value;
            logging::LogLine("[net] now: status rc=0x%X value=%d type=%d; profile rc=0x%X interface=%d; ip rc=0x%X set=%d",
                             (unsigned)rcStatus, (int)status, (int)type, (unsigned)rcProfile,
                             (int)s_now.profile.unk_x54, (unsigned)rcIp, s_now.ip != 0);
        }
        return s_now;
    }

    /* Network byte order: memory order is the dotted quad. */
    int PrintIp(char *out, unsigned cap, const void *address)
    {
        const u8 *b = static_cast<const u8 *>(address);
        return snprintf(out, cap, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    }

    /* A dotted quad as typed or as shown, leading zeros and all. */
    bool ParseIp(const char *text, u8 out[4])
    {
        unsigned part[4];
        char after;
        if (sscanf(text, "%3u.%3u.%3u.%3u%c", &part[0], &part[1], &part[2], &part[3], &after) != 4)
            return false;
        for (int i = 0; i < 4; i++) {
            if (part[i] > 255)
                return false;
            out[i] = (u8)part[i];
        }
        return true;
    }

    /* An address field, as netConnect writes it; one that is not set is all zeros. */
    void PadIp(char (&out)[16], const u8 a[4])
    {
        snprintf(out, sizeof(out), "%03u.%03u.%03u.%03u", a[0], a[1], a[2], a[3]);
    }

    /* ---- uuids ---- */

    void PrintUuid(char out[33], const Uuid &id)
    {
        for (int i = 0; i < 16; i++)
            snprintf(out + i * 2, 3, "%02x", id.uuid[i]);
    }

    bool ParseUuid(const char *text, Uuid &out)
    {
        if (!text || strlen(text) < 32)
            return false;
        for (int i = 0; i < 16; i++) {
            const char pair[3] = { text[i * 2], text[i * 2 + 1], 0 };
            char *end = nullptr;
            out.uuid[i] = (u8)strtoul(pair, &end, 16);
            if (end != pair + 2)
                return false;
        }
        return true;
    }

    /* ---- the lists ---- */

    NifmNetworkProfileBasicInfo s_saved[kSavedMax];
    int s_savedCount = 0;

    /* What the system has stored, beside what nifm lists, for when the two are thought to differ. */
    void LogStored()
    {
        SetSysNetworkSettings *stored = static_cast<SetSysNetworkSettings *>(calloc(kSavedMax, sizeof(*stored)));
        if (!stored)
            return;
        s32 count = 0;
        const Result rc = setsysGetNetworkSettings(&count, stored, kSavedMax);
        logging::LogLine("[net] stored in set:sys rc=0x%X count=%d", (unsigned)rc, (int)count);
        for (s32 i = 0; R_SUCCEEDED(rc) && i < count && i < kSavedMax; i++)
            logging::LogLine("[net]   stored %d: '%.63s' flags=0x%X wired=0x%X", (int)i, stored[i].name,
                             (unsigned)stored[i].connection_flags, (unsigned)stored[i].wired_flag);
        free(stored);
    }

    void ReadSaved()
    {
        s32 total = 0;
        s_savedCount = 0;
        const Nifm nifm;
        if (!nifm.open)
            return;
        const Result rc = nifmEnumerateNetworkProfiles(NifmNetworkProfileType_User, s_saved, kSavedMax, &total);
        static Result lastRc;
        static s32 lastTotal = -1;
        if (rc != lastRc || total != lastTotal) {
            lastRc = rc;
            lastTotal = total;
            logging::LogLine("[net] saved profiles rc=0x%X total=%d", (unsigned)rc, (int)total);
            for (s32 i = 0; R_SUCCEEDED(rc) && i < total && i < kSavedMax; i++)
                logging::LogLine("[net]   saved %d: '%.63s' connection=%d ssid=%d", (int)i, s_saved[i].network_name,
                                 (int)s_saved[i].connection_type, (int)s_saved[i].ssid_len);
            LogStored();
        }
        if (R_FAILED(rc))
            return;
        s_savedCount = total < 0 ? 0 : total < kSavedMax ? total : kSavedMax;
    }

    bool SameName(const NifmNetworkProfileBasicInfo &info, const char *ssid)
    {
        const size_t length = strlen(ssid);
        return info.ssid_len == length && memcmp(info.ssid, ssid, length) == 0;
    }

    /* One line of the saved list; false when it does not fit. */
    bool SavedLine(char *out, unsigned cap, unsigned &used, bool connected, bool wired, bool locked, char bars,
                   const Uuid &uuid, const char *name)
    {
        char id[33];
        PrintUuid(id, uuid);
        if (strcmp(name, "default-ethernet") == 0)
            name = "Ethernet";
        const int n = snprintf(out + used, cap - used, "%d%d%d%c%s\t%.63s\n", connected, wired, locked, bars, id, name);
        if (n < 0 || (unsigned)n >= cap - used) {
            out[used] = 0;
            return false;
        }
        used += n;
        return true;
    }

    /* "<connected><wired><locked><bars><uuid>\t<name>" a line; bars '-' when out of range. */
    int SavedText(char *out, unsigned cap)
    {
        static wifi::AccessPoint points[kFoundMax];
        const int found = wifi::ScanResults(points, kFoundMax);
        ReadSaved();

        const Connection &now = Now();
        unsigned used = 0;
        out[0] = 0;

        /* The network in use is listed even when its profile is not one the user saved. */
        bool listed = false;
        for (int i = 0; i < s_savedCount && !listed; i++)
            listed = memcmp(now.profile.uuid.uuid, s_saved[i].uuid.uuid, 16) == 0;
        if (now.connected && !listed && now.profile.network_name[0])
            SavedLine(out, cap, used, true, now.wired,
                      !now.wired && now.profile.wireless_setting_data.unk_x28 != NifmEncryption_None,
                      now.wired ? '-' : (char)('0' + now.bars), now.profile.uuid, now.profile.network_name);

        for (int i = 0; i < s_savedCount; i++) {
            const NifmNetworkProfileBasicInfo &info = s_saved[i];
            const bool wired = info.connection_type == NifmInternetConnectionType_Ethernet;
            const bool connected = now.connected && memcmp(now.profile.uuid.uuid, info.uuid.uuid, 16) == 0;

            char bars = '-';
            for (int k = 0; !wired && k < found; k++) {
                if (SameName(info, points[k].ssid)) {
                    bars = (char)('0' + points[k].bars);
                    break;
                }
            }
            if (connected && !wired)
                bars = (char)('0' + now.bars);

            /* A profile with no name goes by its SSID; the list cannot show a blank. */
            char name[0x40];
            if (info.network_name[0])
                snprintf(name, sizeof(name), "%.63s", info.network_name);
            else if (info.ssid_len)
                snprintf(name, sizeof(name), "%.*s", info.ssid_len < 0x20 ? info.ssid_len : 0x20, info.ssid);
            else
                snprintf(name, sizeof(name), "%s", wired ? "Wired Connection" : "Network");

            if (!SavedLine(out, cap, used, connected, wired, !wired && info.encryption != NifmEncryption_None, bars,
                           info.uuid, name))
                break;
        }
        return (int)used;
    }

    /* "<bars><security><ssid>" a line, without the networks that are saved. */
    int FoundText(char *out, unsigned cap)
    {
        static wifi::AccessPoint points[kFoundMax];
        const int found = wifi::ScanResults(points, kFoundMax);
        ReadSaved();

        unsigned used = 0;
        out[0] = 0;
        for (int i = 0; i < found; i++) {
            bool saved = false;
            for (int k = 0; k < s_savedCount && !saved; k++)
                saved = SameName(s_saved[k], points[i].ssid);
            if (saved)
                continue;

            const int security = points[i].supported
                                     ? SecurityOf(points[i].authentication, points[i].encryption)
                                     : SecurityUnsupported;
            const int n = snprintf(out + used, cap - used, "%c%d%s\n", '0' + points[i].bars, security, points[i].ssid);
            if (n < 0 || (unsigned)n >= cap - used) {
                out[used] = 0;
                break;
            }
            used += n;
        }
        return (int)used;
    }

    /* ---- the draft ---- */

    struct Draft {
        NifmNetworkProfileData profile;
        bool fresh; /* not saved yet */
        bool wired;
        int security;
        char ssid[0x21], password[0x41];
        bool passwordSet; /* typed since the draft was opened */
        int dnsMode;      /* Dns* */
        char ip[16], mask[16], gateway[16], dns1[16], dns2[16];
    };

    Draft s_draft{};

    /* What the DNS setting offers. 90DNS blocks Nintendo's servers; each instance backs up the other. */
    enum { DnsAutomatic, Dns90Us, Dns90Eu, DnsManual };
    constexpr u8 k90Us[4] = { 207, 246, 121, 77 }, k90Eu[4] = { 163, 172, 141, 219 };

    int DnsModeOf(const NifmIpSettingData &ip)
    {
        if (ip.dns_setting.is_automatic)
            return DnsAutomatic;
        const u8 *first = ip.dns_setting.primary_dns_server.addr, *second = ip.dns_setting.secondary_dns_server.addr;
        if (memcmp(first, k90Us, 4) == 0 && memcmp(second, k90Eu, 4) == 0)
            return Dns90Us;
        if (memcmp(first, k90Eu, 4) == 0 && memcmp(second, k90Us, 4) == 0)
            return Dns90Eu;
        return DnsManual;
    }

    /* The saved Wi-Fi password in the clear: from the profile, or from set:sys when the
       profile's copy is blanked or masked. Empty when neither has it. */
    void StoredPassword(const NifmNetworkProfileData &p, char (&out)[0x41])
    {
        memset(out, 0, sizeof(out));
        const u8 *held = p.wireless_setting_data.passphrase;
        const size_t length = held[0] < 0x40 ? held[0] : 0x40;
        bool masked = true, printable = length > 0;
        for (size_t i = 0; i < length; i++) {
            masked = masked && held[1 + i] == '*';
            printable = printable && held[1 + i] >= 0x20 && held[1 + i] < 0x7F;
        }
        if (printable && !masked) {
            memcpy(out, held + 1, length);
            return;
        }
        SetSysNetworkSettings *stored = static_cast<SetSysNetworkSettings *>(calloc(kSavedMax, sizeof(*stored)));
        if (!stored)
            return;
        s32 count = 0;
        if (R_SUCCEEDED(setsysGetNetworkSettings(&count, stored, kSavedMax))) {
            for (s32 i = 0; i < count && i < kSavedMax; i++) {
                if (memcmp(stored[i].uuid.uuid, p.uuid.uuid, sizeof(p.uuid.uuid)) == 0) {
                    const u32 n = stored[i].access_point_passphrase_len;
                    memcpy(out, stored[i].access_point_passphrase, n < 0x40 ? n : 0x40);
                    break;
                }
            }
        }
        free(stored);
    }

    int PasswordText(char *out, unsigned cap)
    {
        char password[0x41] = {};
        if (s_draft.passwordSet)
            snprintf(password, sizeof(password), "%s", s_draft.password);
        else
            StoredPassword(s_draft.profile, password);
        return snprintf(out, cap, "%s", password);
    }
    char s_saveError[32];

    void Defaults(NifmNetworkProfileData &p, bool wired)
    {
        p = NifmNetworkProfileData{};
        p.unk_x50 = NifmNetworkProfileType_User;
        p.unk_x54 = wired ? NifmInternetConnectionType_Ethernet : NifmInternetConnectionType_WiFi;
        p.unk_x58 = 1; /* connect automatically */
        p.unk_x59 = 1;
        p.ip_setting_data.ip_address_setting.is_automatic = 1;
        p.ip_setting_data.dns_setting.is_automatic = 1;
        p.ip_setting_data.mtu = 1400;
    }

    void AddressTexts()
    {
        const NifmIpSettingData &ip = s_draft.profile.ip_setting_data;
        const struct { char *out; const NifmIpV4Address *in; bool automatic; } list[] = {
            { s_draft.ip, &ip.ip_address_setting.current_addr, ip.ip_address_setting.is_automatic != 0 },
            { s_draft.mask, &ip.ip_address_setting.subnet_mask, ip.ip_address_setting.is_automatic != 0 },
            { s_draft.gateway, &ip.ip_address_setting.gateway, ip.ip_address_setting.is_automatic != 0 },
            { s_draft.dns1, &ip.dns_setting.primary_dns_server, ip.dns_setting.is_automatic != 0 },
            { s_draft.dns2, &ip.dns_setting.secondary_dns_server, ip.dns_setting.is_automatic != 0 },
        };
        for (const auto &a : list)
            PadIp(*reinterpret_cast<char (*)[16]>(a.out), a.in->addr);
    }

    void SetName(const char *ssid)
    {
        NifmWirelessSettingData &w = s_draft.profile.wireless_setting_data;
        const size_t length = strnlen(ssid, 0x20);
        memset(w.ssid, 0, sizeof(w.ssid));
        memcpy(w.ssid, ssid, length);
        w.ssid_len = (u8)length;
        snprintf(s_draft.ssid, sizeof(s_draft.ssid), "%.*s", (int)length, ssid);
    }

    /* "saved:<uuid>", "found:<security><ssid>", "manual" or "wired". */
    bool OpenDraft(const char *what)
    {
        s_draft = Draft{};
        s_saveError[0] = 0;
        NifmNetworkProfileData &p = s_draft.profile;

        if (strncmp(what, "saved:", 6) == 0) {
            Uuid id{};
            const Nifm nifm;
            if (!nifm.open || !ParseUuid(what + 6, id))
                return false;
            if (R_FAILED(nifmGetNetworkProfile(id, &p))) {
                /* The network in use may have a profile that cannot be looked up. */
                const Connection &now = Now();
                if (!now.connected || memcmp(now.profile.uuid.uuid, id.uuid, 16) != 0)
                    return false;
                p = now.profile;
            }
            Rename(p);
            s_draft.wired = p.unk_x54 == NifmInternetConnectionType_Ethernet;
            s_draft.security = SecurityOf(p.wireless_setting_data.unk_x24, p.wireless_setting_data.unk_x28);
            snprintf(s_draft.ssid, sizeof(s_draft.ssid), "%.*s", (int)p.wireless_setting_data.ssid_len,
                     p.wireless_setting_data.ssid);
        } else {
            s_draft.fresh = true;
            s_draft.wired = strcmp(what, "wired") == 0;
            Defaults(p, s_draft.wired);
            s_draft.security = SecurityNone;
            if (strncmp(what, "found:", 6) == 0 && what[6]) {
                s_draft.security = what[6] - '0';
                SetName(what + 7);
                snprintf(p.network_name, sizeof(p.network_name), "%s", s_draft.ssid);
            } else if (s_draft.wired) {
                snprintf(p.network_name, sizeof(p.network_name), "Wired Connection");
            }
        }
        AddressTexts();
        s_draft.dnsMode = DnsModeOf(p.ip_setting_data);
        return true;
    }

    int DraftText(char *out, unsigned cap)
    {
        const NifmNetworkProfileData &p = s_draft.profile;
        const NifmIpSettingData &ip = p.ip_setting_data;
        const NifmProxySetting &proxy = ip.proxy_setting;
        const int stars = s_draft.passwordSet ? (int)strlen(s_draft.password)
                                              : p.wireless_setting_data.passphrase[0];
        char mask[0x41] = {};
        memset(mask, '*', stars < 0x40 ? stars : 0x40);
        char proxyMask[0x21] = {};
        memset(proxyMask, '*', strnlen(proxy.password, sizeof(proxy.password)));

        return snprintf(out, cap,
                        "fresh=%d\nwired=%d\nname=%.63s\nssid=%s\nsecurity=%d\npassword=%s\nauto=%d\nhidden=%d\n"
                        "ipManual=%d\nip=%s\nmask=%s\ngateway=%s\ndnsMode=%d\ndns1=%s\ndns2=%s\n"
                        "proxy=%d\nserver=%.99s\nport=%u\nproxyAuth=%d\nuser=%.31s\nuserPassword=%s\nmtu=%u\n",
                        s_draft.fresh, s_draft.wired, p.network_name, s_draft.ssid, s_draft.security, mask,
                        p.unk_x58 != 0, p.wireless_setting_data.unk_x22 != 0,
                        !ip.ip_address_setting.is_automatic, s_draft.ip, s_draft.mask, s_draft.gateway,
                        s_draft.dnsMode, s_draft.dns1, s_draft.dns2,
                        proxy.enabled != 0, proxy.server, proxy.port, proxy.auto_auth_enabled != 0,
                        proxy.user, proxyMask, ip.mtu);
    }

    template <size_t N>
    void CopyText(char (&out)[N], const char *value)
    {
        memset(out, 0, N);
        snprintf(out, N, "%s", value);
    }

    /* "field=value" */
    bool EditDraft(const char *edit)
    {
        const char *value = strchr(edit, '=');
        if (!value)
            return false;
        char field[16];
        snprintf(field, sizeof(field), "%.*s", (int)(value - edit), edit);
        value++;

        NifmNetworkProfileData &p = s_draft.profile;
        NifmIpSettingData &ip = p.ip_setting_data;
        NifmProxySetting &proxy = ip.proxy_setting;
        const int number = atoi(value);

        if (strcmp(field, "name") == 0) {
            CopyText(p.network_name, value);
        } else if (strcmp(field, "ssid") == 0) {
            /* An unnamed network takes its SSID's name, as the two usually are one. */
            const bool follow = !p.network_name[0] || strcmp(p.network_name, s_draft.ssid) == 0;
            SetName(value);
            if (follow)
                CopyText(p.network_name, s_draft.ssid);
        } else if (strcmp(field, "security") == 0) {
            s_draft.security = number;
        } else if (strcmp(field, "password") == 0) {
            CopyText(s_draft.password, value);
            s_draft.passwordSet = true;
        } else if (strcmp(field, "auto") == 0) {
            p.unk_x58 = number != 0;
        } else if (strcmp(field, "hidden") == 0) {
            p.wireless_setting_data.unk_x22 = number != 0;
        } else if (strcmp(field, "ipManual") == 0) {
            ip.ip_address_setting.is_automatic = number == 0;
        } else if (strcmp(field, "ip") == 0) {
            CopyText(s_draft.ip, value);
        } else if (strcmp(field, "mask") == 0) {
            CopyText(s_draft.mask, value);
        } else if (strcmp(field, "gateway") == 0) {
            CopyText(s_draft.gateway, value);
        } else if (strcmp(field, "dnsMode") == 0) {
            if (number < DnsAutomatic || number > DnsManual)
                return false;
            s_draft.dnsMode = number;
            ip.dns_setting.is_automatic = number == DnsAutomatic;
            if (number == Dns90Us || number == Dns90Eu) {
                PadIp(s_draft.dns1, number == Dns90Us ? k90Us : k90Eu);
                PadIp(s_draft.dns2, number == Dns90Us ? k90Eu : k90Us);
            }
        } else if (strcmp(field, "dns1") == 0) {
            CopyText(s_draft.dns1, value);
        } else if (strcmp(field, "dns2") == 0) {
            CopyText(s_draft.dns2, value);
        } else if (strcmp(field, "proxy") == 0) {
            proxy.enabled = number != 0;
        } else if (strcmp(field, "server") == 0) {
            CopyText(proxy.server, value);
        } else if (strcmp(field, "port") == 0) {
            /* cleared reads as 0 */
            proxy.port = (u16)(number < 0 ? 0 : number > 0xFFFF ? 0xFFFF : number);
        } else if (strcmp(field, "proxyAuth") == 0) {
            proxy.auto_auth_enabled = number != 0;
        } else if (strcmp(field, "user") == 0) {
            CopyText(proxy.user, value);
        } else if (strcmp(field, "userPassword") == 0) {
            CopyText(proxy.password, value);
        } else if (strcmp(field, "mtu") == 0) {
            ip.mtu = (u16)(number < 576 ? 576 : number > 1500 ? 1500 : number);
        } else {
            return false;
        }
        return true;
    }

    /* ---- what the keyboard will accept, as netConnect checks it ---- */

    bool AllHex(const char *text)
    {
        for (; *text; text++)
            if (!isxdigit((unsigned char)*text))
                return false;
        return true;
    }

    SwkbdTextCheckResult Verdict(bool good, char *text, size_t size)
    {
        if (good)
            return SwkbdTextCheckResult_OK;
        /* The message replaces the text in the keyboard's buffer. */
        snprintf(text, size, "%s", "The information you entered is incorrect.");
        return SwkbdTextCheckResult_Bad;
    }

    SwkbdTextCheckResult CheckPassword(char *text, size_t size)
    {
        const size_t length = strlen(text);
        bool good = true;
        if (s_draft.security == SecurityWpa || s_draft.security == SecurityWpa2)
            good = length == 64 ? AllHex(text) : length >= 8 && length <= 63;
        else if (s_draft.security == SecurityWep)
            good = length == 5 || length == 13 || ((length == 10 || length == 26) && AllHex(text));
        return Verdict(good, text, size);
    }

    SwkbdTextCheckResult CheckSsid(char *text, size_t size)
    {
        return Verdict(text[0] != 0, text, size);
    }

    /* Empty is allowed: it clears the field. */
    SwkbdTextCheckResult CheckAddress(char *text, size_t size)
    {
        u8 address[4];
        return Verdict(!text[0] || ParseIp(text, address), text, size);
    }

    /* A host name: letters, digits, '-', '_' and single full stops, not leading. */
    SwkbdTextCheckResult CheckServer(char *text, size_t size)
    {
        bool good = text[0] != '.';
        for (size_t i = 0; good && text[i]; i++) {
            const char c = text[i];
            good = isalnum((unsigned char)c) || c == '-' || c == '_' || (c == '.' && text[i - 1] != '.');
        }
        return Verdict(good, text, size);
    }

    /* The keyboard for one field, set up as netConnect sets it up. Text fields show their prompt
       inside the box; number fields show it above the line. It is opened here and not by the
       menu, which cannot tell a cleared field from a cancelled one. */
    bool Type(const char *field)
    {
        struct Prompt {
            const char *field, *text;
            unsigned longest;
            bool numeric, fullStop, password, anyLanguage;
            SwkbdTextCheckCb check;
        };
        static constexpr Prompt kPrompts[] = {
            { "name", "Enter the name of the network", 63, false, false, false, true, nullptr },
            { "ssid", "Enter the SSID", 32, false, false, false, false, CheckSsid },
            { "password", "Enter your password", 64, false, false, true, false, CheckPassword },
            { "ip", "Enter the IP address (IPv4)", 15, true, true, false, false, CheckAddress },
            { "mask", "Enter the subnet mask", 15, true, true, false, false, CheckAddress },
            { "gateway", "Enter the gateway (IPv4)", 15, true, true, false, false, CheckAddress },
            { "dns1", "Enter the primary DNS (IPv4)", 15, true, true, false, false, CheckAddress },
            { "dns2", "Enter the secondary DNS (IPv4)", 15, true, true, false, false, CheckAddress },
            { "server", "Enter the proxy server", 99, false, false, false, false, CheckServer },
            { "port", "Enter the proxy port", 5, true, false, false, false, nullptr },
            { "user", "Enter the proxy user", 31, false, false, false, false, nullptr },
            { "userPassword", "Enter the proxy password", 31, false, false, true, false, nullptr },
            { "mtu", "Enter the MTU value", 4, true, false, false, false, nullptr },
        };
        for (const Prompt &p : kPrompts) {
            if (strcmp(p.field, field) != 0)
                continue;

            const NifmProxySetting &proxy = s_draft.profile.ip_setting_data.proxy_setting;
            char now[0x68] = {};
            if (strcmp(field, "name") == 0)
                snprintf(now, sizeof(now), "%.63s", s_draft.profile.network_name);
            else if (strcmp(field, "ssid") == 0)
                snprintf(now, sizeof(now), "%s", s_draft.ssid);
            else if (strcmp(field, "ip") == 0)
                snprintf(now, sizeof(now), "%s", s_draft.ip);
            else if (strcmp(field, "mask") == 0)
                snprintf(now, sizeof(now), "%s", s_draft.mask);
            else if (strcmp(field, "gateway") == 0)
                snprintf(now, sizeof(now), "%s", s_draft.gateway);
            else if (strcmp(field, "dns1") == 0)
                snprintf(now, sizeof(now), "%s", s_draft.dns1);
            else if (strcmp(field, "dns2") == 0)
                snprintf(now, sizeof(now), "%s", s_draft.dns2);
            else if (strcmp(field, "server") == 0)
                snprintf(now, sizeof(now), "%.99s", proxy.server);
            else if (strcmp(field, "port") == 0 && proxy.port)
                snprintf(now, sizeof(now), "%u", proxy.port);
            else if (strcmp(field, "user") == 0)
                snprintf(now, sizeof(now), "%.31s", proxy.user);
            else if (strcmp(field, "mtu") == 0)
                snprintf(now, sizeof(now), "%u", s_draft.profile.ip_setting_data.mtu);

            /* The Wi-Fi password prompt names the network it is for. */
            char guide[0x80];
            if (strcmp(field, "password") == 0 && s_draft.ssid[0])
                snprintf(guide, sizeof(guide), "%s\n%s", s_draft.ssid, p.text);
            else
                snprintf(guide, sizeof(guide), "%s", p.text);

            SwkbdOptions options{};
            if (p.numeric)
                options.headerText = p.text;
            else
                options.guideText = guide;
            options.fullStop = p.fullStop;
            options.anyLanguage = p.anyLanguage;
            options.textCheck = reinterpret_cast<void *>(p.check);
            options.initialText = now;
            options.maxLength = p.longest;
            options.blurBackground = 1;
            options.password = p.password;
            options.numeric = p.numeric;
            options.allowEmpty = 1;

            /* A field of zeros is typed into from empty. */
            if (strcmp(now, "000.000.000.000") == 0)
                now[0] = 0;

            char typed[0x68] = {};
            if (qext_swkbd_show_ex(&options, typed, sizeof(typed)) < 0)
                return false; /* cancelled */
            char address[16];
            u8 quad[4] = {};
            if (p.fullStop && (!typed[0] || ParseIp(typed, quad))) {
                PadIp(address, quad);
                snprintf(typed, sizeof(typed), "%s", address);
            }
            char edit[0x80];
            snprintf(edit, sizeof(edit), "%s=%s", field, typed);
            return EditDraft(edit);
        }
        return false;
    }

    /* A dotted quad into the profile; empty is 0.0.0.0 only where it may be. */
    bool Address(const char *text, NifmIpV4Address &out, bool optional)
    {
        memset(out.addr, 0, sizeof(out.addr));
        u8 a[4] = {};
        if (text[0] && !ParseIp(text, a))
            return false;
        if (!(a[0] | a[1] | a[2] | a[3]))
            return optional;
        memcpy(out.addr, a, sizeof(a));
        return true;
    }

    /* Complete the draft's profile. False when what was entered cannot be saved. */
    bool Fill(NifmNetworkProfileData &p)
    {
        p = s_draft.profile;
        NifmIpSettingData &ip = p.ip_setting_data;
        NifmWirelessSettingData &w = p.wireless_setting_data;

        if (!ip.ip_address_setting.is_automatic
            && !(Address(s_draft.ip, ip.ip_address_setting.current_addr, false)
                 && Address(s_draft.mask, ip.ip_address_setting.subnet_mask, false)
                 && Address(s_draft.gateway, ip.ip_address_setting.gateway, false)))
            return false;
        if (!ip.dns_setting.is_automatic
            && !(Address(s_draft.dns1, ip.dns_setting.primary_dns_server, false)
                 && Address(s_draft.dns2, ip.dns_setting.secondary_dns_server, true)))
            return false;
        if (ip.proxy_setting.enabled && !ip.proxy_setting.server[0])
            return false;
        if (s_draft.wired)
            return true;
        if (!w.ssid_len || !p.network_name[0])
            return false;

        /* A saved network keeps what it had unless its security or password was changed. */
        const bool secured = s_draft.security != SecurityNone;
        if (s_draft.security == SecurityNone) {
            w.unk_x24 = NifmAuthentication_Open;
            w.unk_x28 = NifmEncryption_None;
            memset(w.passphrase, 0, sizeof(w.passphrase));
        } else if (s_draft.security == SecurityWpa) {
            w.unk_x24 = NifmAuthentication_WpaPsk;
            w.unk_x28 = NifmEncryption_Aes;
        } else if (s_draft.security == SecurityWpa2) {
            w.unk_x24 = NifmAuthentication_Wpa2Psk;
            w.unk_x28 = NifmEncryption_Aes;
        } else if (s_draft.fresh) {
            return false;
        }
        /* Saving must not lose a password the profile came without. */
        if (secured && !s_draft.passwordSet && !s_draft.fresh) {
            char kept[0x41];
            StoredPassword(s_draft.profile, kept);
            if (kept[0]) {
                memset(w.passphrase, 0, sizeof(w.passphrase));
                w.passphrase[0] = (u8)strlen(kept);
                memcpy(&w.passphrase[1], kept, w.passphrase[0]);
            }
        }
        if (secured && s_draft.passwordSet) {
            const size_t length = strlen(s_draft.password);
            if (length < 5 || length > 0x40)
                return false;
            memset(w.passphrase, 0, sizeof(w.passphrase));
            w.passphrase[0] = (u8)length;
            memcpy(&w.passphrase[1], s_draft.password, length);
        }
        return !secured || w.passphrase[0] != 0;
    }

    /* The uuid of the saved profile, for the menu to connect with. */
    char s_savedId[33];

    bool SaveDraft()
    {
        static NifmNetworkProfileData profile;
        s_savedId[0] = 0;
        snprintf(s_saveError, sizeof(s_saveError), "input");
        const Nifm nifm;
        if (!nifm.open || !Fill(profile))
            return false;

        const Uuid before = profile.uuid;
        Uuid saved{};
        const Result rc = nifmSetNetworkProfile(&profile, &saved);
        logging::LogLine("[net] SetNetworkProfile rc=0x%X", (unsigned)rc);
        if (R_FAILED(rc)) {
            snprintf(s_saveError, sizeof(s_saveError), "system");
            return false;
        }
        /* A changed profile that came back under a new uuid replaces the old one. */
        if (!s_draft.fresh && memcmp(saved.uuid, before.uuid, 16) != 0)
            serviceDispatchIn(nifmGetServiceSession_GeneralService(), 10, before);

        s_draft.profile = profile;
        s_draft.profile.uuid = saved;
        s_draft.fresh = false;
        s_saveError[0] = 0;
        PrintUuid(s_savedId, saved);
        s_nowAge = kStatusAge;
        return true;
    }

} // namespace

namespace netconfig {

    bool Get(const char *key, int *out)
    {
        if (strcmp(key, "inetConnected") == 0)
            *out = Now().connected;
        else if (strcmp(key, "inetWireless") == 0)
            *out = Now().connected && !Now().wired;
        else if (strcmp(key, "inetJob") == 0)
            *out = wifi::JobStateNow();
        else if (strcmp(key, "inetScan") == 0)
            *out = wifi::ScanStateNow();
        else if (strcmp(key, "inetSignIn") == 0)
            *out = wifi::NeedsSignIn();
        else if (strcmp(key, "inetRadio") == 0)
            *out = wifi::Enabled() != 0; /* a failed query is not "off" */
        else
            return false;
        return true;
    }

    bool Set(const char *key, int value)
    {
        if (strcmp(key, "inetScan") == 0)
            return value && wifi::ScanStart() == 0;
        /* The test reaches a host that is not Nintendo's, so it is safe on any NAND. */
        if (strcmp(key, "inetTest") == 0) {
            s_nowAge = kStatusAge;
            return value && wifi::TestStart("google.com") == 0;
        }
        if (strcmp(key, "inetCancel") == 0) {
            wifi::Cancel();
            return value != 0;
        }
        if (strcmp(key, "inetSignIn") == 0)
            return value && R_SUCCEEDED(wifi::SignIn());
        if (strcmp(key, "inetSave") == 0)
            return value && SaveDraft();
        return false;
    }

    int Text(const char *key, char *out, unsigned cap)
    {
        if (!out || cap < 2)
            return -1;
        out[0] = 0;
        if (strcmp(key, "inetSaved") == 0)
            return SavedText(out, cap);
        if (strcmp(key, "inetFound") == 0)
            return FoundText(out, cap);
        if (strcmp(key, "inetDraft") == 0)
            return DraftText(out, cap);
        if (strcmp(key, "inetPassword") == 0)
            return PasswordText(out, cap);
        if (strcmp(key, "inetProxyPassword") == 0)
            return snprintf(out, cap, "%.31s", s_draft.profile.ip_setting_data.proxy_setting.password);
        if (strcmp(key, "inetSavedId") == 0)
            return snprintf(out, cap, "%s", s_savedId);
        if (strcmp(key, "inetSaveError") == 0)
            return snprintf(out, cap, "%s", s_saveError);

        const Connection &now = Now();
        if (strcmp(key, "inetStatus") == 0)
            return snprintf(out, cap, "%s", !now.connected ? "Not Connected" : now.wired ? "Wired Connection" : "Wi-Fi Connection");
        if (!now.connected)
            return -1;
        if (strcmp(key, "inetName") == 0)
            return snprintf(out, cap, "%.63s", now.profile.network_name);
        if (strcmp(key, "inetSsid") == 0)
            return now.wired ? -1 : snprintf(out, cap, "%.*s", (int)now.profile.wireless_setting_data.ssid_len,
                                             now.profile.wireless_setting_data.ssid);
        if (strcmp(key, "inetSecurity") == 0)
            return now.wired ? -1 : snprintf(out, cap, "%s", SecurityName(SecurityOf(now.profile.wireless_setting_data.unk_x24,
                                                                                    now.profile.wireless_setting_data.unk_x28)));
        if (strcmp(key, "inetBars") == 0)
            return now.wired ? -1 : snprintf(out, cap, "%u", now.bars);

        const struct { const char *key; const u32 *address; } addresses[] = {
            { "inetIp", &now.ip }, { "inetMask", &now.mask }, { "inetGateway", &now.gateway },
            { "inetDns1", &now.dns1 }, { "inetDns2", &now.dns2 },
        };
        for (const auto &a : addresses) {
            if (strcmp(key, a.key) == 0)
                return PrintIp(out, cap, a.address);
        }
        return -1;
    }

    bool SetText(const char *key, const char *value)
    {
        if (strcmp(key, "inetOpen") == 0)
            return OpenDraft(value);
        if (strcmp(key, "inetDraft") == 0)
            return EditDraft(value);
        /* The value is the field. A number outside its range is refused by EditDraft. */
        if (strcmp(key, "inetType") == 0)
            return Type(value);

        Uuid id{};
        if (!ParseUuid(value, id))
            return false;
        if (strcmp(key, "inetConnect") == 0) {
            s_nowAge = kStatusAge;
            return wifi::ConnectProfileStart(id.uuid) == 0;
        }
        if (strcmp(key, "inetRemove") == 0) {
            s_nowAge = kStatusAge;
            return R_SUCCEEDED(wifi::Remove(id.uuid));
        }
        return false;
    }

} // namespace netconfig
