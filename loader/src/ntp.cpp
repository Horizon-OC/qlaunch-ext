/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "ntp.hpp"
#include "wifi.hpp"
#include <shared/logging.hpp>
#include <atomic>

namespace ntp {
namespace {

    constexpr size_t kStackSize = 0x8000;
    constexpr int kPriority = 0x2C;
    constexpr int kAttempts = 12; /* after boot or wake the connection takes a while */
    constexpr u64 kRetryNs = 5'000'000'000ULL;
    constexpr u32 kCmdIsAutoCorrection = 100; /* nn::time::sf::IStaticService */

    alignas(0x1000) u8 s_stack[kStackSize];
    Thread s_thread;
    bool s_live = false;
    std::atomic<bool> s_running{false};

    bool Wanted()
    {
        u8 on = 0;
        return R_SUCCEEDED(serviceDispatchOut(timeGetServiceSession(), kCmdIsAutoCorrection, on)) && on != 0;
    }

    void Main(void *)
    {
        for (int i = 0; i < kAttempts && Wanted(); i++) {
            u64 now = 0;
            if (wifi::NtpTime(&now)) {
                const Result rc = timeSetCurrentTime(TimeType_NetworkSystemClock, now);
                logging::LogLine("[ntp] network clock set to %llu (rc=0x%X)", (unsigned long long)now, rc);
                break;
            }
            svcSleepThread(kRetryNs);
        }
        s_running.store(false);
    }

} // namespace

void Request()
{
    if (s_running.load() || !Wanted())
        return;
    if (s_live) {
        threadWaitForExit(&s_thread);
        threadClose(&s_thread);
        s_live = false;
    }
    s_running.store(true);
    if (R_SUCCEEDED(threadCreate(&s_thread, Main, nullptr, s_stack, sizeof(s_stack), kPriority, -2))) {
        if (R_SUCCEEDED(threadStart(&s_thread))) {
            s_live = true;
            return;
        }
        threadClose(&s_thread);
    }
    s_running.store(false);
}

} // namespace ntp
