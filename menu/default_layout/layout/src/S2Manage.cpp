/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Manage.hpp"
#include "S2Close.hpp"
#include "S2Dialog.hpp"
#include "MenuHost.hpp"
#include <string.h>

namespace S2Manage {

    namespace {

        /* erase::Info, update::Task and update::Job of the loader. */
        constexpr int kData = 1, kCardInserted = 2, kCardOnly = 4;
        constexpr int kTaskDelete = 5, kTaskDeleteData = 6;
        constexpr int kJobRunning = 1, kJobFailed = 4;

        /* MenuHostApi::holdTitles */
        constexpr int kFollow = 0, kHold = 1, kHoldAndNoHome = 2;

        enum Step {
            StepIdle,
            StepClose,   /* closes the running software first */
            StepReady,   /* nothing runs: the transfer can open */
            StepNotice,  /* a dialog that only informs */
            StepConfirm,
            StepDelete,
            StepFailed,  /* waits for the dialog to close, then shows the error */
            StepDeleted, /* says so, and ends when that dialog has closed */
        };

        const MenuHostApi *s_host = NULL;
        Step s_step = StepIdle;
        u64 s_title = 0;
        bool s_transfer = false; /* what comes after StepClose */
        int s_task = 0;
        bool s_started = false;  /* the job runs */
        bool s_hadData = false;
        bool s_held = false;     /* this module holds the title list */
        int s_remove = 0;        /* from Manage Software: 1 keeps the icon, 2 does not; 0 asks which */

        void Hold(int mode)
        {
            s_held = mode != kFollow;
            s_host->holdTitles(mode);
        }

        void Show(Step step, const char *dialog)
        {
            s_step = S2Dialog::Open(s_host, dialog) ? step : StepIdle;
        }

        void Confirm()
        {
            const int data = s_host->qextTitleData(s_title);
            s_hadData = data > 0 && (data & kData);
            if (data < 0) {
                s_step = StepIdle;
            } else if (data & kCardInserted) {
                Show(StepNotice, "OptEjectCardBeforeApplicationDelete");
            } else if (s_remove) {
                S2Dialog::SetTitle(s_title);
                Show(StepConfirm, s_remove == 1 ? "DataArchive" : "DataDeleteAll");
            } else {
                S2Dialog::SetTitle(s_title);
                Show(StepConfirm, !s_hadData ? "OptConfirmApplicationIconDelete"
                                  : data & kCardOnly ? "OptConfirmApplicationDeleteCardOnly" : "OptConfirmApplicationDelete");
            }
        }

        void Press(const char *button)
        {
            if (s_step == StepConfirm && strcmp(button, "delete") == 0) {
                const bool keep = s_remove ? s_remove == 1 : S2Dialog::Checked();
                s_task = keep ? kTaskDeleteData : kTaskDelete;
                s_started = false;
                Hold(kHoldAndNoHome);
                S2Dialog::Open(s_host, s_remove == 1 ? "DataArchiving"
                                       : s_remove == 2 ? "DataDeleting" : "OptWaitingApplicationDelete");
                s_step = StepDelete;
            } else if (s_step == StepConfirm || s_step == StepNotice) {
                s_step = StepIdle;
            }
        }

        void StepJob()
        {
            if (!s_started) {
                /* A job that was cancelled before can need a moment to end. */
                s_started = s_host->qextUpdateStart(s_title, s_task) == 0;
                return;
            }
            const int job = s_host->qextUpdateJob();
            if (job == kJobRunning) {
                return;
            }
            if (job == kJobFailed) {
                Hold(kFollow);
                S2Dialog::Close();
                s_step = StepFailed;
            } else {
                Hold(kHold);
                S2Dialog::Open(s_host, s_remove == 1 ? "DataArchived"
                                       : s_hadData ? "OptApplicationDeleteEnd" : "OptApplicationIconDeleteEnd");
                s_step = StepDeleted;
            }
        }

        bool Start(const MenuHostApi *host, u64 titleId, bool transfer)
        {
            s_host = host;
            s_title = titleId;
            s_transfer = transfer;
            if (host->qextTitleData(titleId) < 0) {
                return false;
            }
            /* A transfer needs all software closed, deleting only this one. */
            if (host->qextGameRunning() && (transfer || host->qextSuspendedTitle() == titleId)) {
                s_step = StepClose;
                S2Close::Open(host);
            } else if (transfer) {
                s_step = StepReady;
            } else {
                Confirm();
            }
            return true;
        }

    } // namespace

    bool StartDelete(const MenuHostApi *host, u64 titleId)
    {
        s_remove = 0;
        return Start(host, titleId, false);
    }

    bool StartTransfer(const MenuHostApi *host, u64 titleId)
    {
        s_remove = 0;
        return Start(host, titleId, true);
    }

    bool IsActive()
    {
        return s_step != StepIdle;
    }

    void Drop()
    {
        if (s_held) {
            Hold(kFollow);
        }
        s_step = StepIdle;
    }

    Outcome Input(const MenuHostApi *host, unsigned long long down, const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        const char *button = S2Dialog::Input(host, down, touches, touchCount);
        if (s_step == StepClose) {
            const S2Close::State state = S2Close::Step(button);
            if (state == S2Close::StateRunning) {
                return Busy;
            }
            s_step = StepIdle;
            if (state == S2Close::StateClosed && s_transfer) {
                return Transfer;
            }
            if (state == S2Close::StateClosed) {
                Confirm();
            }
            return s_step == StepIdle ? Done : Busy;
        }
        if (s_step == StepReady) {
            s_step = StepIdle;
            return Transfer;
        }
        if (button) {
            Press(button);
        } else if (s_step == StepDelete) {
            StepJob();
        } else if (s_step == StepFailed && !S2Dialog::IsActive()) {
            s_step = StepIdle;
            host->qextUpdateError();
        } else if (s_step == StepDeleted && !S2Dialog::IsActive()) {
            s_step = StepIdle;
            s_held = false; /* the caller's now */
            return s_task == kTaskDeleteData && s_hadData ? Emptied : Deleted;
        }
        return s_step == StepIdle ? Done : Busy;
    }

    bool StartRemove(const MenuHostApi *host, u64 titleId, bool keepIcon)
    {
        s_remove = keepIcon ? 1 : 2;
        return Start(host, titleId, false);
    }

} /* namespace S2Manage */
