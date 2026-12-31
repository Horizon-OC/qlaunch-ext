/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Close.hpp"
#include "S2Dialog.hpp"
#include "MenuHost.hpp"
#include <string.h>
#include "Frames.hpp"

namespace S2Close {

    namespace {

        constexpr int kSaves = 8;                  /* erase::Info of the loader */
        constexpr unsigned kPatienceFrames = 900;  /* 15 s, then it is forced to end */

        enum Step { StepAsk, StepWait, StepClosed, StepCanceled };

        const MenuHostApi *s_host = NULL;
        Step s_step = StepCanceled;
        Frames s_frame = 0; /* since the software was asked to exit */

        void Request()
        {
            S2Dialog::Open(s_host, "CmnCloseAppClosing");
            s_host->qextGameClose(0);
            s_step = StepWait;
            s_frame = 0;
        }

    } // namespace

    void Open(const MenuHostApi *host)
    {
        s_host = host;
        const u64 title = host->qextSuspendedTitle();
        const int data = host->qextTitleData(title);
        S2Dialog::SetTitle(title);
        s_step = StepAsk;
        if (!S2Dialog::Open(host, data >= 0 && !(data & kSaves) ? "CmnCloseAppConfirm" : "CmnCloseAppConfirmCaution")) {
            Request();
        }
    }

    State Step(const char *button)
    {
        if (s_step == StepAsk && button) {
            if (strcmp(button, "close") == 0) {
                Request();
            } else {
                s_step = StepCanceled;
            }
        } else if (s_step == StepWait) {
            if (!s_host->qextGameRunning()) {
                S2Dialog::Close();
                s_step = StepClosed;
            } else if ((++s_frame).Passed((float)kPatienceFrames)) {
                s_host->qextGameClose(1);
            }
        }
        if (S2Dialog::IsActive() || s_step == StepAsk || s_step == StepWait) {
            return StateRunning;
        }
        return s_step == StepClosed ? StateClosed : StateCanceled;
    }

} /* namespace S2Close */
