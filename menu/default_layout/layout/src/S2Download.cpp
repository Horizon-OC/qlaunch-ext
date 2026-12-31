/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Download.hpp"
#include "S2Dialog.hpp"
#include "S2Rights.hpp"
#include "MenuHost.hpp"
#include <string.h>
#include "Frames.hpp"

namespace S2Download {

    namespace {

        /* update::Task and update::Job of the loader. */
        constexpr int kTaskFirst = 1, kTaskCancel = 2, kTaskCancelAll = 3, kTaskFindOthers = 4;
        constexpr int kJobRunning = 1, kJobFailed = 4, kJobSeveral = 6;

        constexpr unsigned kRefreshFrames = 30;
        constexpr unsigned kDoneFrames = 60;     /* 100 % stays this long */
        constexpr unsigned kPauseFrames = 120;   /* a download that only starts is not "Paused" yet */
        constexpr unsigned kPatienceFrames = 18; /* until "Checking download progress..." */

        enum Step {
            StepIdle,
            StepOffline,    /* "Not connected to the internet." */
            StepTransfer,   /* progress bar of the download or of the installation */
            StepRecheck,    /* waits for the dialog to close, then looks again */
            StepLaunch,     /* the same, then starts the title */
            StepOption,
            StepFirst,      /* moves the download to the front */
            StepFindOthers,
            StepConfirm,
            StepCancel,     /* cancels */
            StepFailed,     /* waits for the dialog to close, then shows the error */
            StepCanceled,
        };

        const MenuHostApi *s_host = NULL;
        Step s_step = StepIdle;
        Frames s_frame = 0; /* since the step began */
        unsigned long long s_title = 0;
        QextDownload s_view = {};
        Frames s_doneFrame = 0; /* since the download was done, 0 before */
        int s_task = 0;
        bool s_started = false; /* the job runs */

        void Go(Step step)
        {
            s_step = step;
            s_frame = 0;
        }

        void Show(Step step, const char *dialog)
        {
            if (S2Dialog::Open(s_host, dialog)) {
                Go(step);
            } else {
                Go(StepIdle);
                S2Dialog::Close();
            }
        }

        void StartTask(Step step, int task)
        {
            s_task = task;
            s_started = false;
            Go(step);
        }

        /// @brief State of the task: running until it could be started and has ended.
        int TaskState()
        {
            if (!s_started) {
                s_started = s_host->qextUpdateStart(s_title, s_task) == 0;
                return kJobRunning;
            }
            return s_host->qextUpdateJob();
        }

        void ShowProgress()
        {
            S2Dialog::Status status = S2Dialog::StatusNone;
            if (s_view.running) {
                status = s_view.minutesLeft > 0 ? S2Dialog::StatusTime : S2Dialog::StatusNone;
            } else if (s_frame >= kPauseFrames || (!s_view.first && !s_view.installing) || s_host->clockNetType() <= 0) {
                status = S2Dialog::StatusPaused;
            }
            S2Dialog::SetProgress(s_view.percent, status, s_view.minutesLeft);
        }

        bool Refresh()
        {
            return s_host->qextDownloadDetails(s_title, &s_view) != 0;
        }

        void ShowTransfer()
        {
            Go(StepTransfer);
            s_doneFrame = 0;
            ShowProgress();
            if (s_view.installing) {
                Show(StepTransfer, "AlcDownloadApplicationInstallPatch");
            } else if (s_host->qextDownloadLaunchable(s_title)) {
                Show(StepTransfer, s_view.first ? "AlcDownloadApplicationDownloadingFirst2" : "AlcDownloadApplicationDownloading2");
            } else {
                Show(StepTransfer, s_view.first ? "AlcDownloadApplicationDownloadingFirst" : "AlcDownloadApplicationDownloading");
            }
        }

        /// @brief Start the title, if it is still there.
        void Launch(unsigned long long held)
        {
            Go(StepIdle);
            for (int i = 0; i < s_host->rowCount(); i++) {
                if (s_host->rowAt(i)->tid == s_title) {
                    s_host->appSetSelection(i);
                    S2Rights::Launch(s_host, s_title, held);
                    return;
                }
            }
        }

        /// @brief Look at the title again: more to wait for, or ready to start.
        void Recheck(unsigned long long held)
        {
            if (!Refresh()) {
                Launch(held);
            } else if (s_view.failed || s_view.waiting) {
                Go(StepIdle);
            } else {
                ShowTransfer();
            }
        }

        /// @brief Back to the progress after a detour.
        void Return()
        {
            if (Refresh() && !s_view.failed && !s_view.waiting) {
                ShowTransfer();
            } else {
                S2Dialog::Close();
                Go(StepRecheck);
            }
        }

        void WatchTransfer()
        {
            if (s_doneFrame > 0) {
                if (++s_doneFrame > kDoneFrames) {
                    S2Dialog::Close();
                    Go(StepRecheck);
                }
                return;
            }
            if (!s_frame.Every((float)kRefreshFrames)) {
                return;
            }
            const int installing = s_view.installing;
            const bool runs = Refresh();
            if (runs && s_view.failed) {
                S2Dialog::Close();
                Go(StepIdle);
            } else if (runs && s_view.installing == installing && !s_view.waiting) {
                ShowProgress();
            } else {
                S2Dialog::SetProgress(100.0f, S2Dialog::StatusNone, 0);
                s_doneFrame = 1;
            }
        }

        void Press(const char *button)
        {
            auto is = [&](const char *name) { return strcmp(button, name) == 0; };
            switch (s_step) {
            case StepOffline:
                Return();
                break;
            case StepTransfer:
                if (is("options")) {
                    Show(StepOption, s_view.first ? "AlcDownloadApplicationOptionFirst" : "AlcDownloadApplicationOption");
                } else if (is("play")) {
                    /* The download can have ended meanwhile, and be installing now. */
                    if (Refresh() && s_view.installing && !s_view.failed) {
                        ShowTransfer();
                    } else {
                        Go(StepLaunch);
                    }
                } else {
                    Go(StepIdle);
                }
                break;
            case StepOption:
                if (is("first")) {
                    S2Dialog::Open(s_host, "AlcCmnWaitButtonNone");
                    StartTask(StepFirst, kTaskFirst);
                } else if (is("stop")) {
                    S2Dialog::Expect();
                    StartTask(StepFindOthers, kTaskFindOthers);
                } else {
                    Return();
                }
                break;
            case StepConfirm:
                if (is("ok")) {
                    const int task = S2Dialog::Checked() ? kTaskCancelAll : kTaskCancel;
                    S2Dialog::Open(s_host, "AlcCmnWaitButtonNone");
                    StartTask(StepCancel, task);
                } else {
                    Return();
                }
                break;
            default:
                Go(StepIdle);
                break;
            }
        }

    } // namespace

    bool Open(const MenuHostApi *host, unsigned long long titleId)
    {
        s_host = host;
        s_title = titleId;
        Go(StepIdle);
        if (!Refresh() || s_view.failed || s_view.waiting) {
            return false;
        }
        if (!s_view.installing && host->clockNetType() <= 0) {
            Show(StepOffline, "AlcDownloadApplicationSearchAp");
        } else {
            ShowTransfer();
        }
        return s_step != StepIdle;
    }

    bool IsActive()
    {
        return s_step != StepIdle || S2Dialog::IsActive();
    }

    void Drop()
    {
        s_step = StepIdle;
    }

    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        s_frame++;
        const char *button = S2Dialog::Input(host, down, touches, touchCount);
        if (button) {
            Press(button);
            return;
        }

        const bool closed = !S2Dialog::IsActive();
        switch (s_step) {
        case StepTransfer:
            WatchTransfer();
            break;
        case StepRecheck:
            if (closed) {
                Recheck(held);
            }
            break;
        case StepLaunch:
            if (closed) {
                Launch(held);
            }
            break;
        case StepFirst:
            if (TaskState() != kJobRunning) {
                Return();
            }
            break;
        case StepFindOthers: {
            const int state = TaskState();
            if (state != kJobRunning) {
                Show(StepConfirm, state == kJobSeveral ? "AlcDownloadApplicationCancelDownloadMulti"
                                                       : "AlcDownloadApplicationCancelDownload");
            } else if (s_frame.Passed((float)kPatienceFrames)) {
                S2Dialog::Open(host, "AlcDownloadApplicationWaitCheckDlTask");
            }
            break;
        }
        case StepCancel: {
            const int state = TaskState();
            if (state == kJobFailed) {
                S2Dialog::Close();
                Go(StepFailed);
            } else if (state != kJobRunning) {
                Show(StepCanceled, s_task == kTaskCancelAll ? "AlcDownloadApplicationDownloadCanceledAll"
                                                            : "AlcDownloadApplicationDownloadCanceled");
            }
            break;
        }
        case StepFailed:
            if (closed) {
                Go(StepIdle);
                host->qextUpdateError();
            }
            break;
        default:
            break;
        }
    }

} /* namespace S2Download */
