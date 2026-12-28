/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "wifi.hpp"

#include "la.hpp"

#include <shared/logging.hpp>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <unistd.h>

namespace {

    constexpr size_t kSsidMax = 0x20;
    constexpr size_t kPassphraseMax = 0x40;
    constexpr size_t kHostMax = 0xFF;
    constexpr u64 kPollIntervalNs = 1000000000ULL;
    constexpr u32 kMaxPolls = 30;
    constexpr int kTestTimeoutSec = 5;
    constexpr u32 kThreadStackSize = 0x20000;
    constexpr int kThreadPriority = 0x2C;

    enum class JobKind {
        None,
        ConnectNew,
        ConnectSaved,
        Test,
        ConnectProfile,
        Scan,
    };

    struct JobParams {
        JobKind kind = JobKind::None;
        char ssid[kSsidMax + 1] = {};
        char passphrase[kPassphraseMax + 1] = {};
        char host[kHostMax + 1] = {};
        unsigned char uuid[16] = {};
    };

    alignas(0x1000) u8 s_threadStack[kThreadStackSize];
    Thread s_thread;
    bool s_threadLive = false;
    JobParams s_params;
    std::atomic<int> s_state{ wifi::JobState_Idle };
    std::atomic<u32> s_result{ 0 };

    /* Opens nifm once for one call. Admin is needed to save profiles, so it
       is tried first; the loader runs as qlaunch and normally gets it. */
    struct NifmSession {
        Result rc;
        bool open;

        NifmSession() : rc(0), open(false)
        {
            rc = nifmInitialize(NifmServiceType_Admin);
            if (R_FAILED(rc))
                rc = nifmInitialize(NifmServiceType_System);
            if (R_FAILED(rc))
                rc = nifmInitialize(NifmServiceType_User);
            open = R_SUCCEEDED(rc);
        }

        ~NifmSession()
        {
            if (open)
                nifmExit();
        }
    };

    /* The sockets exist once, so their users take turns. */
    Mutex s_socketLock;

    /* The buffers come out of the heap: only as large as a few packets need. */
    constexpr SocketInitConfig kSmallSockets = {
        .tcp_tx_buf_size = 0x4000,
        .tcp_rx_buf_size = 0x4000,
        .tcp_tx_buf_max_size = 0,
        .tcp_rx_buf_max_size = 0,
        .udp_tx_buf_size = 0x1000,
        .udp_rx_buf_size = 0x1000,
        .sb_efficiency = 1,
        .num_bsd_sessions = 1,
        .bsd_service_type = BsdServiceType_Auto,
    };

    struct SocketSession {
        Result rc;

        SocketSession() : rc(0)
        {
            mutexLock(&s_socketLock);
            rc = socketInitialize(&kSmallSockets);
        }
        ~SocketSession()
        {
            if (R_SUCCEEDED(rc))
                socketExit();
            mutexUnlock(&s_socketLock);
        }
    };

    Result NoConnection()
    {
        return MAKERESULT(Module_Libnx, LibnxError_Timeout);
    }

    /* What nifm wants shown after a failed connect, kept past the request it came from. */
    u8 s_signInArgs[0x1000];
    u32 s_signInSize = 0;
    u32 s_signInApplet = 0;
    std::atomic<bool> s_signIn{ false };
    std::atomic<bool> s_cancel{ false }; /* the running connect is to stop */

    /* As nn::nifm::HandleNetworkRequestResult: the request names the applet and its input. */
    void NoteSignIn(NifmRequest *req)
    {
        ColorSetId theme = ColorSetId_Light;
        if (R_SUCCEEDED(setsysInitialize())) {
            setsysGetColorSetId(&theme);
            setsysExit();
        }
        u32 applet = 0, mode = 0, size = 0;
        const Result rc = nifmRequestGetAppletInfo(req, (u32)theme, s_signInArgs, sizeof(s_signInArgs),
                                                   &applet, &mode, &size);
        logging::LogLine("[wifi] applet info rc=0x%X applet=0x%X size=0x%X", (unsigned)rc, (unsigned)applet,
                         (unsigned)size);
        if (R_SUCCEEDED(rc) && applet == AppletId_LibraryAppletWifiWebAuth && size <= sizeof(s_signInArgs)) {
            s_signInApplet = applet;
            s_signInSize = size;
            s_signIn.store(true);
        }
    }

    /* Submits a request and waits for it to become Available. */
    Result SubmitAndPoll(NifmRequest *req)
    {
        s_signIn.store(false);
        Result rc = nifmRequestSubmit(req);
        if (R_FAILED(rc))
            return rc;

        NifmRequestState state = NifmRequestState_Invalid;
        for (u32 i = 0; i < kMaxPolls; i++) {
            if (s_cancel.load()) {
                nifmRequestCancel(req);
                return NoConnection();
            }

            rc = nifmGetRequestState(req, &state);
            if (R_FAILED(rc))
                return rc;

            if (state == NifmRequestState_Available)
                return 0;

            /* Back to not submitted: it has failed, and waiting will not change that. */
            if (state == NifmRequestState_Unknown1 && i > 0)
                break;

            svcSleepThread(kPollIntervalNs);
        }

        logging::LogLine("[wifi] request not available: state=%d result=0x%X", (int)state,
                         (unsigned)nifmGetResult(req));
        NoteSignIn(req);
        nifmRequestCancel(req);
        return NoConnection();
    }

    Result ConnectNew(const char *ssid, const char *passphrase)
    {
        size_t ssidLen = strlen(ssid);
        size_t passLen = strlen(passphrase);
        if (ssidLen == 0 || ssidLen > kSsidMax || passLen == 0 || passLen > kPassphraseMax)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        NifmNetworkProfileData profile{};
        snprintf(profile.network_name, sizeof(profile.network_name), "%s", ssid);

        profile.unk_x50 = NifmNetworkProfileType_User;
        profile.unk_x54 = 1;
        profile.unk_x58 = 1;
        profile.unk_x59 = 1;

        profile.wireless_setting_data.ssid_len = (u8)ssidLen;
        memcpy(profile.wireless_setting_data.ssid, ssid, ssidLen);
        profile.wireless_setting_data.unk_x24 = (u32)NifmAuthentication_Wpa2Psk;
        profile.wireless_setting_data.unk_x28 = (u32)NifmEncryption_Aes;
        profile.wireless_setting_data.passphrase[0] = (u8)passLen;
        memcpy(&profile.wireless_setting_data.passphrase[1], passphrase, passLen);

        profile.ip_setting_data.ip_address_setting.is_automatic = 1;
        profile.ip_setting_data.dns_setting.is_automatic = 1;
        profile.ip_setting_data.proxy_setting.enabled = 0;
        profile.ip_setting_data.mtu = 1400;

        Uuid uuid{};
        Result rc = nifmSetNetworkProfile(&profile, &uuid);
        if (R_FAILED(rc))
            return rc;

        NifmRequest req{};
        rc = nifmCreateRequest(&req, true);
        if (R_FAILED(rc))
            return rc;

        rc = nifmRequestSetNetworkProfileId(&req, uuid);
        if (R_SUCCEEDED(rc))
            rc = SubmitAndPoll(&req);

        nifmRequestClose(&req);
        return rc;
    }

    Result ConnectSaved()
    {
        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        NifmRequest req{};
        Result rc = nifmCreateRequest(&req, true);
        if (R_FAILED(rc))
            return rc;

        rc = SubmitAndPoll(&req);
        nifmRequestClose(&req);
        return rc;
    }

    /* Set the profile id on a request, then submit and wait. */
    Result ConnectProfileNow(const unsigned char *uuid)
    {
        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        Uuid id{};
        memcpy(id.uuid, uuid, sizeof(id.uuid));

        NifmRequest req{};
        Result rc = nifmCreateRequest(&req, true);
        if (R_FAILED(rc))
            return rc;

        rc = nifmRequestSetNetworkProfileId(&req, id);
        if (R_SUCCEEDED(rc))
            rc = SubmitAndPoll(&req);

        nifmRequestClose(&req);
        return rc;
    }

    /* Whether a TCP connection opens in time. */
    bool Opens(const sockaddr *address, socklen_t length)
    {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
            return false;
        timeval timeout{};
        timeout.tv_sec = kTestTimeoutSec;
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
        const bool open = connect(fd, address, length) == 0;
        close(fd);
        return open;
    }

    Result TestReachable(const char *host)
    {
        SocketSession sock;
        if (R_FAILED(sock.rc))
            return sock.rc;

        addrinfo hints{};
        addrinfo *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;

        if (getaddrinfo(host, "80", &hints, &res) != 0 || res == nullptr)
            return NoConnection();
        const bool reachable = Opens(res->ai_addr, res->ai_addrlen);
        freeaddrinfo(res);
        return reachable ? 0 : NoConnection();
    }

    constexpr char kNtpServer[] = "pool.ntp.org";
    constexpr int kNtpTimeoutSec = 3;
    constexpr u32 kNtpToUnix = 2208988800u; /* 1900 to 1970 */

    bool QueryNtp(u64 *posix)
    {
        NifmInternetConnectionType type{};
        NifmInternetConnectionStatus status{};
        u32 bars = 0;
        {
            NifmSession nifm;
            if (!nifm.open || R_FAILED(nifmGetInternetConnectionStatus(&type, &bars, &status))
                || status != NifmInternetConnectionStatus_Connected)
                return false;
        }

        SocketSession sock;
        if (R_FAILED(sock.rc))
            return false;

        addrinfo hints{};
        addrinfo *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(kNtpServer, "123", &hints, &res) != 0 || res == nullptr)
            return false;

        bool ok = false;
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (fd >= 0) {
            timeval timeout{};
            timeout.tv_sec = kNtpTimeoutSec;
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
            u8 packet[48] = {0x23}; /* no leap warning, version 4, client */
            /* Connected, so that only the server's datagrams are received. */
            if (connect(fd, res->ai_addr, res->ai_addrlen) == 0
                && send(fd, packet, sizeof(packet), 0) == (ssize_t)sizeof(packet)
                && recv(fd, packet, sizeof(packet), 0) == (ssize_t)sizeof(packet)) {
                /* A server reply (mode 4) from a synchronised server (stratum 1 to 15). */
                u32 seconds = 0;
                memcpy(&seconds, packet + 40, sizeof(seconds)); /* transmit timestamp */
                seconds = __builtin_bswap32(seconds);
                if ((packet[0] & 7) == 4 && packet[1] >= 1 && packet[1] <= 15 && seconds > kNtpToUnix) {
                    *posix = seconds - kNtpToUnix;
                    ok = true;
                }
            }
            close(fd);
        }
        freeaddrinfo(res);
        return ok;
    }

    constexpr size_t kScanBufferMax = 64 * 0x34; /* whole entries */
    constexpr u64 kScanWaitNs = 8000000000ULL;

    /* Steps of ScanNow, kept so a failure says where it stopped. */
    enum ScanStep {
        ScanStep_None,
        ScanStep_Create,
        ScanStep_Submit,
        ScanStep_Event,
        ScanStep_Wait,
        ScanStep_Result,
        ScanStep_Data,
    };

    /* IGeneralService cmd 47 returns 0x34 byte entries (layout from netConnect's converter):
       0x00 name length, 0x01 name, 0x2C signal bars, 0x30 authentication, 0x31 encryption,
       0x33 supported. */
    constexpr size_t kScanEntrySize = 0x34;
    constexpr int kAccessPointMax = 32;

    u8 s_scanBuf[kScanBufferMax];
    wifi::AccessPoint s_points[kAccessPointMax];
    std::atomic<int> s_pointCount{ 0 };
    std::atomic<u32> s_scanCount{ 0 };
    std::atomic<int> s_scanStep{ ScanStep_None };

    /* Names once each per security, hidden ones left out, strongest first. */
    void ParseScan(u32 count)
    {
        const u32 entries = sizeof(s_scanBuf) / kScanEntrySize;
        if (count > entries)
            count = entries;

        int n = 0;
        for (u32 i = 0; i < count; i++) {
            const u8 *e = s_scanBuf + i * kScanEntrySize;
            const size_t length = e[0];
            if (length == 0 || length > kSsidMax || e[1] == 0 || (length == 1 && e[1] == ' '))
                continue;

            wifi::AccessPoint point{};
            memcpy(point.ssid, e + 1, length);
            point.bars = e[0x2C] > 3 ? 3 : e[0x2C];
            point.authentication = e[0x30];
            point.encryption = e[0x31];
            point.supported = e[0x33] != 0;

            int at = 0;
            while (at < n && !(strcmp(s_points[at].ssid, point.ssid) == 0
                               && s_points[at].authentication == point.authentication
                               && s_points[at].encryption == point.encryption))
                at++;
            if (at < n) {
                if (point.bars > s_points[at].bars)
                    s_points[at].bars = point.bars;
            } else if (n < kAccessPointMax) {
                s_points[n++] = point;
            }
        }

        for (int i = 1; i < n; i++) {
            const wifi::AccessPoint point = s_points[i];
            int at = i;
            for (; at > 0 && s_points[at - 1].bars < point.bars; at--)
                s_points[at] = s_points[at - 1];
            s_points[at] = point;
        }
        s_pointCount.store(n);
    }

    /* Scan over nifm IPC (libnx has no scan API):
         IGeneralService cmd 2   CreateScanRequest -> IScanRequest
         IScanRequest    0       Submit
                         3       GetSystemEventReadableHandle (copy handle)
                         2       GetResult, after the event signals
         IGeneralService cmd 47  GetScanData (19.0.0+): in u32 0, out u32 count, out buffer
       Waits on the event rather than polling, so it returns as soon as the scan
       is done (kScanWaitNs caps the wait). */
    Result ScanNow()
    {
        s_scanStep.store(ScanStep_None);

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        Service *gen = nifmGetServiceSession_GeneralService();
        Service scan{};
        s_scanStep.store(ScanStep_Create);
        Result rc = serviceDispatch(gen, 2, .out_num_objects = 1, .out_objects = &scan);
        logging::LogLine("[wifi] scan create rc=0x%X", (unsigned)rc);
        if (R_FAILED(rc))
            return rc;

        s_scanStep.store(ScanStep_Submit);
        rc = serviceDispatch(&scan, 0);
        logging::LogLine("[wifi] scan submit rc=0x%X", (unsigned)rc);

        if (R_SUCCEEDED(rc)) {
            Handle evHandle = 0;
            s_scanStep.store(ScanStep_Event);
            rc = serviceDispatch(&scan, 3,
                                 .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
                                 .out_handles = &evHandle);
            logging::LogLine("[wifi] scan event rc=0x%X handle=0x%X", (unsigned)rc, (unsigned)evHandle);

            if (R_SUCCEEDED(rc)) {
                Event ev{};
                eventLoadRemote(&ev, evHandle, true);
                s_scanStep.store(ScanStep_Wait);
                rc = eventWait(&ev, kScanWaitNs);
                eventClose(&ev);
                logging::LogLine("[wifi] scan wait rc=0x%X", (unsigned)rc);
            }
        }

        /* While the system is busy connecting, the scan can outlast the wait. What it has found so
           far is still there to be read, so a timeout goes on to the data. */
        const bool timedOut = s_scanStep.load() == ScanStep_Wait && R_VALUE(rc) == KERNELRESULT(TimedOut);
        if (R_SUCCEEDED(rc)) {
            s_scanStep.store(ScanStep_Result);
            rc = serviceDispatch(&scan, 2);
            logging::LogLine("[wifi] scan result rc=0x%X", (unsigned)rc);
        }
        serviceClose(&scan);
        if (R_FAILED(rc) && !timedOut)
            return rc;

        s_scanStep.store(ScanStep_Data);
        u32 count = 0;
        memset(s_scanBuf, 0, sizeof(s_scanBuf));
        const u32 flags = 0; /* netConnect passes 0; without it nifm closes the session */
        rc = serviceDispatchInOut(gen, 47, flags, count,
                                .buffer_attrs = { SfBufferAttr_Out | SfBufferAttr_HipcMapAlias },
                                .buffers = { { s_scanBuf, sizeof(s_scanBuf) } });
        logging::LogLine("[wifi] scan data rc=0x%X count=%u", (unsigned)rc, (unsigned)count);
        if (R_FAILED(rc))
            return rc;

        if (timedOut && !count)
            return KERNELRESULT(TimedOut); /* nothing yet: the menu asks again */
        s_scanCount.store(count);
        ParseScan(count);
        s_scanStep.store(ScanStep_None);
        return 0;
    }

    void JobMain(void *)
    {
        Result rc = 0;

        switch (s_params.kind) {
            case JobKind::ConnectNew:
                rc = ConnectNew(s_params.ssid, s_params.passphrase);
                break;
            case JobKind::ConnectSaved:
                rc = ConnectSaved();
                break;
            case JobKind::Test:
                rc = TestReachable(s_params.host);
                break;
            case JobKind::ConnectProfile:
                rc = ConnectProfileNow(s_params.uuid);
                break;
            case JobKind::Scan:
                rc = ScanNow();
                break;
            case JobKind::None:
                rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
                break;
        }

        s_result.store(rc);
        s_state.store(R_SUCCEEDED(rc) ? wifi::JobState_Ok : wifi::JobState_Failed);
    }

    /* Starts one job on the worker. Returns 0 when started, -1 when busy
       or when the thread could not start. */
    int StartJob(JobKind kind, const char *ssid, const char *passphrase, const char *host,
                 const unsigned char *uuid = nullptr)
    {
        if (s_state.load() == wifi::JobState_Running)
            return -1;

        if (s_threadLive) {
            threadWaitForExit(&s_thread);
            threadClose(&s_thread);
            s_threadLive = false;
        }

        s_cancel.store(false);
        s_params = JobParams{};
        s_params.kind = kind;
        if (uuid)
            memcpy(s_params.uuid, uuid, sizeof(s_params.uuid));
        if (ssid)
            snprintf(s_params.ssid, sizeof(s_params.ssid), "%s", ssid);
        if (passphrase)
            snprintf(s_params.passphrase, sizeof(s_params.passphrase), "%s", passphrase);
        if (host)
            snprintf(s_params.host, sizeof(s_params.host), "%s", host);

        s_result.store(0);
        s_state.store(wifi::JobState_Running);

        Result rc = threadCreate(&s_thread, JobMain, nullptr, s_threadStack, kThreadStackSize,
                                 kThreadPriority, -2);
        if (R_SUCCEEDED(rc)) {
            rc = threadStart(&s_thread);
            if (R_FAILED(rc))
                threadClose(&s_thread);
        }

        if (R_FAILED(rc)) {
            s_result.store(rc);
            s_state.store(wifi::JobState_Failed);
            return -1;
        }

        s_threadLive = true;
        return 0;
    }

    constexpr int kSavedMax = 32;

    /* Dotted quad to network-order bytes. Empty or null is invalid. */
    bool ParseIp(const char *text, u8 out[4])
    {
        return text && text[0] && inet_pton(AF_INET, text, out) == 1;
    }

    /* Empty or null gives 0.0.0.0; any other text must parse. */
    bool ParseOptionalIp(const char *text, u8 out[4])
    {
        memset(out, 0, 4);
        if (!text || !text[0])
            return true;
        return inet_pton(AF_INET, text, out) == 1;
    }

    /* Same byte order as Ip(): memory order is the dotted quad. */
    void FormatIp(const NifmIpV4Address &addr, char *out, size_t cap)
    {
        snprintf(out, cap, "%u.%u.%u.%u", addr.addr[0], addr.addr[1], addr.addr[2], addr.addr[3]);
    }

    /* IGeneralService cmd 10, RemoveNetworkProfile. Needs an open nifm session. */
    Result RemoveRaw(const Uuid &id)
    {
        return serviceDispatchIn(nifmGetServiceSession_GeneralService(), 10, id);
    }

    /* Saves p and returns the result. If the system gave back a different
       uuid, the edit made a new profile, so the old one is removed. */
    Result SaveProfile(NifmNetworkProfileData *p, const Uuid &orig)
    {
        Uuid newId{};
        Result rc = nifmSetNetworkProfile(p, &newId);
        logging::LogLine("[wifi] SetNetworkProfile rc=0x%X ssidLen=%u passLen=%u ipAuto=%u dnsAuto=%u proxy=%u",
                         (unsigned)rc, (unsigned)p->wireless_setting_data.ssid_len,
                         (unsigned)p->wireless_setting_data.passphrase[0],
                         (unsigned)p->ip_setting_data.ip_address_setting.is_automatic,
                         (unsigned)p->ip_setting_data.dns_setting.is_automatic,
                         (unsigned)p->ip_setting_data.proxy_setting.enabled);
        if (R_FAILED(rc))
            return rc;
        if (memcmp(newId.uuid, orig.uuid, sizeof(orig.uuid)) != 0)
            return RemoveRaw(orig);
        return 0;
    }

} // namespace

namespace wifi {

    int Enabled()
    {
        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return -1;

        bool enabled = false;
        Result rc = nifmIsWirelessCommunicationEnabled(&enabled);
        if (R_FAILED(rc))
            return -1;
        return enabled ? 1 : 0;
    }

    Result SetEnabled(bool on)
    {
        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;
        return nifmSetWirelessCommunicationEnabled(on);
    }

    int ConnectStart(const char *ssid, const char *passphrase)
    {
        if (!ssid || !passphrase)
            return -1;
        return StartJob(JobKind::ConnectNew, ssid, passphrase, nullptr);
    }

    int ConnectSavedStart()
    {
        return StartJob(JobKind::ConnectSaved, nullptr, nullptr, nullptr);
    }

    int TestStart(const char *host)
    {
        if (!host || host[0] == 0 || strlen(host) > kHostMax)
            return -1;
        return StartJob(JobKind::Test, nullptr, nullptr, host);
    }

    int ConnectProfileStart(const unsigned char *uuid)
    {
        if (!uuid)
            return -1;
        return StartJob(JobKind::ConnectProfile, nullptr, nullptr, nullptr, uuid);
    }

    bool NeedsSignIn() { return s_signIn.load(); }

    Result SignIn()
    {
        if (!s_signIn.load())
            return MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        s_signIn.store(false);
        const Result rc = la::Start((AppletId)s_signInApplet, 0, s_signInArgs, s_signInSize);
        logging::LogLine("[wifi] sign-in applet rc=0x%X", (unsigned)rc);
        return rc;
    }

    int ScanResults(AccessPoint *out, int max)
    {
        if (ScanStateNow() == JobState_Running)
            return 0;
        const int n = s_pointCount.load() < max ? s_pointCount.load() : max;
        for (int i = 0; out && i < n; i++)
            out[i] = s_points[i];
        return out ? n : 0;
    }

    int ScanStart()
    {
        return StartJob(JobKind::Scan, nullptr, nullptr, nullptr);
    }

    /* JobState of the last scan, or JobState_Idle when the last job was not a scan. */
    int ScanStateNow()
    {
        return s_params.kind == JobKind::Scan ? s_state.load() : JobState_Idle;
    }

    /* Step the last scan stopped at (ScanStep_*), or 0 when it did not fail. */
    int ScanStepNow()
    {
        return s_scanStep.load();
    }

    /* Entry count the system reported for the last successful scan. */
    unsigned ScanEntryCount()
    {
        return s_scanCount.load();
    }

    Result Status(QextWifiStatus *out)
    {
        if (!out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        memset(out, 0, sizeof(*out));

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        NifmInternetConnectionType type = NifmInternetConnectionType_WiFi;
        u32 strength = 0;
        NifmInternetConnectionStatus status = NifmInternetConnectionStatus_ConnectingUnknown1;
        Result rc = nifmGetInternetConnectionStatus(&type, &strength, &status);
        if (R_FAILED(rc))
            return rc;

        out->connectionType = (int)type;
        out->strength = (unsigned int)strength;
        out->connected = (status == NifmInternetConnectionStatus_Connected) ? 1 : 0;

        if (out->connected) {
            NifmNetworkProfileData profile{};
            if (R_SUCCEEDED(nifmGetCurrentNetworkProfile(&profile)))
                memcpy(out->uuid, profile.uuid.uuid, sizeof(out->uuid));
        }
        return 0;
    }

    void Cancel() { s_cancel.store(true); }

    int JobStateNow()
    {
        return s_state.load();
    }

    Result JobResult()
    {
        return s_result.load();
    }

    int SavedList(QextWifiSaved *out, int max)
    {
        if (!out || max <= 0)
            return -1;

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return -1;

        int cap = max < kSavedMax ? max : kSavedMax;
        NifmNetworkProfileBasicInfo info[kSavedMax];
        s32 total = 0;
        if (R_FAILED(nifmEnumerateNetworkProfiles(NifmNetworkProfileType_User, info, cap, &total)))
            return -1;

        int count = total < cap ? total : cap;
        if (count < 0)
            count = 0;

        for (int i = 0; i < count; i++) {
            QextWifiSaved &dst = out[i];
            memcpy(dst.uuid, info[i].uuid.uuid, sizeof(dst.uuid));
            snprintf(dst.name, sizeof(dst.name), "%s", info[i].network_name);

            size_t ssidLen = info[i].ssid_len < sizeof(info[i].ssid) ? info[i].ssid_len : sizeof(info[i].ssid);
            memcpy(dst.ssid, info[i].ssid, ssidLen);
            dst.ssid[ssidLen] = 0;

            dst.authentication = (unsigned int)info[i].authentication;
            dst.encryption = (unsigned int)info[i].encryption;
            dst.interfaceType = (unsigned int)info[i].connection_type;
        }

        return count;
    }

    Result SavedSettings(const unsigned char *uuid, QextWifiNetSettings *out)
    {
        if (!uuid || !out)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        Uuid id{};
        memcpy(id.uuid, uuid, sizeof(id.uuid));

        NifmNetworkProfileData profile{};
        Result rc = nifmGetNetworkProfile(id, &profile);
        if (R_FAILED(rc))
            return rc;

        const NifmIpSettingData &ip = profile.ip_setting_data;
        memset(out, 0, sizeof(*out));

        out->ipAuto = ip.ip_address_setting.is_automatic ? 1 : 0;
        FormatIp(ip.ip_address_setting.current_addr, out->ip, sizeof(out->ip));
        FormatIp(ip.ip_address_setting.subnet_mask, out->mask, sizeof(out->mask));
        FormatIp(ip.ip_address_setting.gateway, out->gateway, sizeof(out->gateway));

        out->dnsAuto = ip.dns_setting.is_automatic ? 1 : 0;
        FormatIp(ip.dns_setting.primary_dns_server, out->dns1, sizeof(out->dns1));
        FormatIp(ip.dns_setting.secondary_dns_server, out->dns2, sizeof(out->dns2));

        out->proxyEnabled = ip.proxy_setting.enabled ? 1 : 0;
        out->proxyPort = ip.proxy_setting.port;
        snprintf(out->proxyHost, sizeof(out->proxyHost), "%s", ip.proxy_setting.server);
        return 0;
    }

    Result SetIp(const unsigned char *uuid, int ipAuto, const char *ip, const char *mask,
                 const char *gateway, int dnsAuto, const char *dns1, const char *dns2)
    {
        if (!uuid)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);

        u8 ipB[4] = {}, maskB[4] = {}, gwB[4] = {}, dns1B[4] = {}, dns2B[4] = {};
        if (!ipAuto && !(ParseIp(ip, ipB) && ParseIp(mask, maskB) && ParseIp(gateway, gwB)))
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        if (!dnsAuto && !(ParseIp(dns1, dns1B) && ParseOptionalIp(dns2, dns2B)))
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        Uuid id{};
        memcpy(id.uuid, uuid, sizeof(id.uuid));

        NifmNetworkProfileData profile{};
        Result rc = nifmGetNetworkProfile(id, &profile);
        if (R_FAILED(rc))
            return rc;

        NifmIpSettingData &ipd = profile.ip_setting_data;
        ipd.ip_address_setting.is_automatic = ipAuto ? 1 : 0;
        if (!ipAuto) {
            memcpy(ipd.ip_address_setting.current_addr.addr, ipB, 4);
            memcpy(ipd.ip_address_setting.subnet_mask.addr, maskB, 4);
            memcpy(ipd.ip_address_setting.gateway.addr, gwB, 4);
        }

        ipd.dns_setting.is_automatic = dnsAuto ? 1 : 0;
        if (!dnsAuto) {
            memcpy(ipd.dns_setting.primary_dns_server.addr, dns1B, 4);
            memcpy(ipd.dns_setting.secondary_dns_server.addr, dns2B, 4);
        }

        return SaveProfile(&profile, id);
    }

    Result SetProxy(const unsigned char *uuid, int enabled, const char *host, unsigned port)
    {
        if (!uuid || port > 0xFFFF)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        if (enabled && (!host || !host[0] || strlen(host) > 0x63))
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        Uuid id{};
        memcpy(id.uuid, uuid, sizeof(id.uuid));

        NifmNetworkProfileData profile{};
        Result rc = nifmGetNetworkProfile(id, &profile);
        if (R_FAILED(rc))
            return rc;

        NifmProxySetting &proxy = profile.ip_setting_data.proxy_setting;
        proxy.enabled = enabled ? 1 : 0;
        proxy.port = (u16)port;
        memset(proxy.server, 0, sizeof(proxy.server));
        if (host)
            snprintf(proxy.server, sizeof(proxy.server), "%s", host);

        return SaveProfile(&profile, id);
    }

    Result Remove(const unsigned char *uuid)
    {
        if (!uuid)
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return nifm.rc;

        Uuid id{};
        memcpy(id.uuid, uuid, sizeof(id.uuid));
        return RemoveRaw(id);
    }

    bool NtpTime(u64 *posix) { return QueryNtp(posix); }

    int Ip(char *out, unsigned cap)
    {
        if (!out || cap < 16)
            return -1;

        NifmSession nifm;
        if (R_FAILED(nifm.rc))
            return -1;

        u32 addr = 0;
        if (R_FAILED(nifmGetCurrentIpAddress(&addr)))
            return -1;
        if (addr == 0) {
            out[0] = 0;
            return 0;
        }

        /* addr holds network-order bytes, so its memory order is the dotted quad. */
        const unsigned char *b = reinterpret_cast<const unsigned char *>(&addr);
        int len = snprintf(out, cap, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
        return len < 0 ? -1 : len;
    }

} // namespace wifi
