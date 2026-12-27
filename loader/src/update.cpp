/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "update.hpp"
#include "erase.hpp"
#include "qext.hpp"
#include "titles.hpp"
#include <atomic>
#include <cstring>
#include <shared/logging.hpp>

namespace {

    constexpr size_t kStackSize = 0x8000;
    constexpr int kPriority = 0x2C;
    constexpr u64 kPollNs = 50'000'000;

    /* ns results that are answers, not errors. */
    constexpr Result kAlreadyUpToDate = MAKERESULT(16, 120);
    constexpr Result kAlreadyUpdating = MAKERESULT(16, 130);

    /* NsApplicationView::flags, named after what qlaunch does with them. */
    constexpr u32 kHasRecordOnly = BIT(4);
    constexpr u32 kDownloading = BIT(5);
    constexpr u32 kGameCard = BIT(6);
    constexpr u32 kCardInserted = BIT(7);
    constexpr u32 kHasProgram = BIT(8);
    constexpr u32 kInstalled = BIT(10);
    constexpr u32 kApplying = BIT(17);
    constexpr u32 kWaitCommit = 0x8104C000;
    constexpr u8 kCommitNeedsSystem = 5; /* low byte of unk_x24 */

    /* NsApplicationView: one block for the download, one for installing it. */
    struct Transfer {
        s64 done, total;
        s32 unknown;
        u8 error;   /* 0 is none */
        u8 running; /* 0 while it waits */
        u8 first;   /* 1 at the front of the queue; only for downloads */
        u8 padding;
        s64 nsLeft;
    };
    static_assert(sizeof(Transfer) == 0x20);
    static_assert(offsetof(NsApplicationView, unk_x30) - offsetof(NsApplicationView, unk_x10) == sizeof(Transfer));

    constexpr s64 kNsPerMinute = 60'000'000'000;
    constexpr s64 kMaxNsLeft = 0x476B081E7FFF; /* qlaunch shows no time beyond this */

    /* IApplicationManagerInterface commands libnx does not have. */
    constexpr u32 kCmdPrioritizeTask = 2354;
    constexpr u32 kCmdListCancellable = 2369;
    constexpr s32 kMaxCancellable = 256;

    alignas(0x1000) u8 s_stack[kStackSize];
    Thread s_thread;
    bool s_threadLive = false;

    u64 s_tid = 0;
    update::Task s_task = update::Task_Update;
    u64 s_others[kMaxCancellable];
    std::atomic<int> s_job{ update::Job_Idle };
    std::atomic<bool> s_cancel{ false };

    /* Set by the job, read once it has ended. */
    NifmRequest s_request;
    bool s_requestOpen = false;
    bool s_offline = false; /* the connection itself failed */
    Result s_error = 0;
    ErrorContext s_context;

    bool View(u64 tid, NsApplicationView &view)
    {
        return !titles::IsVirtual(tid) && R_SUCCEEDED(nsGetApplicationView(&view, &tid, 1));
    }

    Transfer TransferOf(const NsApplicationView &view)
    {
        Transfer out;
        std::memcpy(&out, view.flags & kDownloading ? view.unk_x10 : view.unk_x30, sizeof(out));
        return out;
    }

    float PercentOf(const Transfer &transfer)
    {
        if (transfer.total <= 0)
            return 0.0f;
        const float percent = (float)transfer.done * 100.0f / (float)transfer.total;
        return percent < 0.0f ? 0.0f : (percent > 100.0f ? 100.0f : percent);
    }

    /* The request keeps the connection up while the job needs it. */
    Result Connect()
    {
        Result rc = nifmCreateRequest(&s_request, true);
        if (R_FAILED(rc))
            return rc;
        s_requestOpen = true;

        rc = nifmRequestSubmit(&s_request);
        while (R_SUCCEEDED(rc) && !s_cancel) {
            NifmRequestState state = NifmRequestState_Invalid;
            rc = nifmGetRequestState(&s_request, &state);
            if (R_FAILED(rc) || state == NifmRequestState_Available)
                return rc;
            if (state != NifmRequestState_OnHold)
                return nifmGetResult(&s_request);
            svcSleepThread(kPollNs);
        }
        return rc;
    }

    void Disconnect()
    {
        if (s_requestOpen)
            nifmRequestClose(&s_request);
        s_requestOpen = false;
    }

    /* Waits for a system task; false when the job was cancelled first. */
    template <typename Task>
    bool Wait(Task &task, Result (*wait)(Task *, u64))
    {
        while (!s_cancel) {
            if (R_SUCCEEDED(wait(&task, kPollNs)))
                return true;
        }
        return false;
    }

    /* Same as qlaunch: rights bought before the release are fetched first, and a failure is ignored. */
    void FetchPrepurchased()
    {
        AsyncResult task{};
        if (R_SUCCEEDED(nsRequestDownloadApplicationPrepurchasedRights(&task, s_tid))) {
            Wait(task, asyncResultWait);
            asyncResultClose(&task);
        }
    }

    Result CheckUpdate(u8 &info)
    {
        AsyncValue task{};
        Result rc = nsRequestApplicationUpdateInfo(&task, s_tid);
        if (R_FAILED(rc))
            return rc;
        if (Wait(task, asyncValueWait)) {
            rc = asyncValueGet(&task, &info, sizeof(info));
            if (R_FAILED(rc))
                asyncValueGetErrorContext(&task, &s_context);
        }
        asyncValueClose(&task);
        return rc;
    }

    Result RequestUpdate()
    {
        AsyncResult task{};
        Result rc = nsRequestUpdateApplication2(&task, s_tid);
        if (R_FAILED(rc))
            return rc;
        if (Wait(task, asyncResultWait)) {
            rc = asyncResultGet(&task);
            if (R_FAILED(rc))
                asyncResultGetErrorContext(&task, &s_context);
        }
        asyncResultClose(&task);
        return rc;
    }

    int Fail(const char *step, Result rc)
    {
        logging::LogLine("[update] %016llX: %s rc=0x%X", (unsigned long long)s_tid, step, rc);
        s_error = rc;
        return update::Job_Failed;
    }

    Result PrioritizeTask(u64 tid)
    {
        Service manager;
        Result rc = nsGetApplicationManagerInterface(&manager);
        if (R_FAILED(rc))
            return rc;
        rc = serviceDispatch(&manager, kCmdPrioritizeTask,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
            .buffers = { { &tid, sizeof(tid) } });
        serviceClose(&manager);
        return rc;
    }

    /* Titles whose download can be cancelled; qlaunch sets `probe` when it only wants to know if there are several. */
    Result ListCancellable(u64 *out, s32 max, bool probe, s32 &count)
    {
        count = 0;
        Service manager;
        Result rc = nsGetApplicationManagerInterface(&manager);
        if (R_FAILED(rc))
            return rc;
        const u8 in = probe ? 1 : 0;
        rc = serviceDispatchInOut(&manager, kCmdListCancellable, in, count,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
            .buffers = { { out, (size_t)max * sizeof(u64) } });
        serviceClose(&manager);
        if (R_FAILED(rc))
            count = 0;
        return rc;
    }

    int RunTask()
    {
        Result rc = 0;
        s32 count = 0;
        switch (s_task) {
        case update::Task_First:
            rc = PrioritizeTask(s_tid);
            return R_FAILED(rc) ? Fail("prioritize", rc) : update::Job_Done;

        case update::Task_FindOthers:
            rc = ListCancellable(s_others, 2, true, count);
            if (R_FAILED(rc))
                return Fail("list downloads", rc);
            return count == 2 ? update::Job_Several : update::Job_Done;

        case update::Task_Delete:
        case update::Task_DeleteData:
            rc = erase::Run(s_tid, s_task == update::Task_DeleteData);
            return R_FAILED(rc) ? Fail("delete", rc) : update::Job_Done;

        default:
            rc = nsCancelApplicationDownload(s_tid);
            if (R_FAILED(rc))
                Fail("cancel", rc);
            if (s_task == update::Task_CancelAll) {
                const Result listed = ListCancellable(s_others, kMaxCancellable, false, count);
                if (R_FAILED(listed))
                    return Fail("list downloads", listed);
                for (s32 i = 0; i < count && i < kMaxCancellable; i++) {
                    const Result other = nsCancelApplicationDownload(s_others[i]);
                    if (R_FAILED(other))
                        logging::LogLine("[update] %016llX: cancel rc=0x%X", (unsigned long long)s_others[i], other);
                }
            }
            return R_FAILED(rc) ? update::Job_Failed : update::Job_Done;
        }
    }

    int RunUpdate()
    {
        Result rc = Connect();
        if (s_cancel)
            return update::Job_Idle;
        if (R_FAILED(rc)) {
            s_offline = true;
            return Fail("connect", rc);
        }

        FetchPrepurchased();
        u8 info = 0;
        rc = s_cancel ? 0 : CheckUpdate(info);
        if (s_cancel)
            return update::Job_Idle;
        if (R_FAILED(rc))
            return Fail("update info", rc);

        rc = info ? RequestUpdate() : kAlreadyUpToDate;
        if (s_cancel)
            return update::Job_Idle;
        if (rc == kAlreadyUpToDate) {
            nsWithdrawApplicationUpdateRequest(s_tid);
            return update::Job_Latest;
        }
        if (rc == kAlreadyUpdating)
            return update::Job_Started;
        if (R_FAILED(rc))
            return Fail("request", rc);

        nsWithdrawApplicationUpdateRequest(s_tid);
        nsTouchApplication(s_tid);
        logging::LogLine("[update] %016llX: started", (unsigned long long)s_tid);
        return update::Job_Started;
    }

    void Main(void *)
    {
        const int result = s_task == update::Task_Update ? RunUpdate() : RunTask();
        if (!s_offline)
            Disconnect(); /* ShowError needs a request that failed */
        s_job = result;
    }

    void Join()
    {
        if (s_threadLive) {
            threadWaitForExit(&s_thread);
            threadClose(&s_thread);
            s_threadLive = false;
        }
        Disconnect();
    }

} // namespace

namespace update {

    int StateOf(u64 tid)
    {
        NsApplicationView view{};
        if (!View(tid, view))
            return -1;

        const u32 flags = view.flags;
        const bool waiting = flags & kWaitCommit;
        const bool needSystem = waiting && (view.unk_x24 & 0xFF) == kCommitNeedsSystem;

        int state = State_Update;
        if (flags & kDownloading)
            state = State_Downloading;
        else if (flags & kApplying)
            state = State_Applying;
        else if ((flags & kHasRecordOnly) && !(flags & (kGameCard | kInstalled)) && !needSystem)
            state = State_Redownload;
        return state | (waiting ? State_WaitCommit : 0) | (needSystem ? State_NeedSystem : 0);
    }

    bool IsInstalled(u64 tid)
    {
        NsApplicationView view{};
        return View(tid, view) && (view.flags & kInstalled);
    }

    bool HasProgram(u64 tid)
    {
        NsApplicationView view{};
        if (!View(tid, view))
            return false;
        if ((view.flags & kGameCard) && (view.flags & kCardInserted))
            return true;
        const bool has = (view.flags & kHasProgram) && (view.flags & (kInstalled | kDownloading));
        if (!has)
            logging::LogLine("[update] %016llX: not on the system, view 0x%X", (unsigned long long)tid, view.flags);
        return has;
    }

    float Progress(u64 tid)
    {
        NsApplicationView view{};
        if (!View(tid, view) || !(view.flags & (kDownloading | kApplying)))
            return -1.0f;

        return PercentOf(TransferOf(view));
    }

    bool Details(u64 tid, QextDownload &out)
    {
        out = {};
        NsApplicationView view{};
        if (!View(tid, view) || !(view.flags & (kDownloading | kApplying)))
            return false;

        const Transfer transfer = TransferOf(view);
        out.installing = !(view.flags & kDownloading);
        /* While installing only 2 and 3 are errors. */
        out.failed = out.installing ? transfer.error == 2 || transfer.error == 3 : transfer.error != 0;
        out.waiting = (view.flags & kWaitCommit) != 0;
        out.running = transfer.running != 0;
        out.first = !out.installing && transfer.first == 1;
        out.percent = PercentOf(transfer);
        out.minutesLeft = transfer.nsLeft > 0 && transfer.nsLeft <= kMaxNsLeft
            ? (int)((transfer.nsLeft + kNsPerMinute - 1) / kNsPerMinute) : 0;
        if (out.failed || out.waiting)
            logging::LogLine("[update] %016llX: no progress screen, flags 0x%X error %u",
                             (unsigned long long)tid, view.flags, transfer.error);
        return true;
    }

    bool IsLaunchable(u64 tid)
    {
        NsApplicationView view{};
        if (!View(tid, view) || !(view.flags & kHasProgram) || (view.flags & kApplying))
            return false;
        const Result rc = nsCheckApplicationLaunchVersion(tid);
        /* 2016-0172 to 0175 do not stop qlaunch either. */
        return R_SUCCEEDED(rc) || (R_MODULE(rc) == 16 && R_DESCRIPTION(rc) >= 172 && R_DESCRIPTION(rc) <= 175);
    }

    int Start(u64 tid, Task task)
    {
        if (s_job == Job_Running)
            return -1;
        Join();

        s_tid = tid;
        s_task = task;
        s_cancel = false;
        s_offline = false;
        s_error = 0;
        s_context = {};
        s_job = Job_Running;

        Result rc = threadCreate(&s_thread, Main, nullptr, s_stack, sizeof(s_stack), kPriority, -2);
        if (R_SUCCEEDED(rc)) {
            s_threadLive = true;
            rc = threadStart(&s_thread);
            if (R_FAILED(rc)) {
                threadClose(&s_thread);
                s_threadLive = false;
            }
        }
        if (R_FAILED(rc))
            s_job = Fail("thread", rc);
        return 0;
    }

    int JobNow()
    {
        return s_job;
    }

    void Cancel()
    {
        s_cancel = true;
    }

    int ShowError()
    {
        if (s_job != Job_Failed)
            return 0;

        qext_heap_release(); /* applets share our memory pool */
        appletUnlockForeground();
        int retry = 0;
        if (s_offline && s_requestOpen) {
            const Result rc = nifmLaHandleNetworkRequestResult(&s_request);
            logging::LogLine("[update] connection screen rc=0x%X", rc);
            retry = R_SUCCEEDED(rc) ? 1 : 0;
        } else {
            errorResultShow(s_error, true, s_context.type != ErrorContextType_None ? &s_context : nullptr);
        }
        Join();
        s_job = Job_Idle;
        return retry;
    }

} // namespace update
