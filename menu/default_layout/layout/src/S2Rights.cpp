/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Rights.hpp"
#include "S2Dialog.hpp"
#include "S2Scene.hpp"
#include "S2Users.hpp"
#include "MenuHost.hpp"
#include <string.h>
#include "Frames.hpp"

namespace S2Rights {

    namespace {

        /* rights::Step of the loader. */
        enum Step { Stop = 0, Start = 1, Running = 2, FirstWork = 3, LastWork = 6, Screen = 7, ChooseUser = 27, Download = 100 /* ours */ };

        /* Steps with a dialog. Buttons: "play" starts it, "check" shows the system's screen,
           "download" gets the software, the others end it. */
        const struct {
            int step;
            const char *name;
        } kDialogs[] = {
            { 3, "AlcLaunchRightsCheckRights" },
            { 4, "AlcLaunchRightsCheckOnlineLicenseRights" },
            { 5, "AlcGetControlDataCheck" },
            { 6, "AlcCmnWait" },
            { 8, "AlcCmnError" },
            { 9, "AlcLaunchRightsSystemUpdateRequiredToCheckRights" },
            { 10, "AlcLaunchRightsUndelivered" },
            { 11, "AlcLaunchRightsRightsLimitExceeded" },
            { 12, "AlcLaunchRightsRightsNoOnlineLicense" },
            { 13, "AlcLaunchRightsRightsNoRights3" },
            { 14, "AlcLaunchRightsLendingRights" },
            { 15, "AlcLaunchRightsNoVgcMain" },
            { 16, "AlcLaunchRightsNoRightsAoc" },
            { 17, "AlcLaunchRightsAppRightsCategoryOffline" },
            { 18, "AlcLaunchRightsSystemUpdateRequiredToCheckRightsAoC" },
            { 19, "AlcLaunchRightsLendingRightsAoC" },
            { 20, "AlcLaunchRightsLendingRightsUpg" },
            { 21, "AlcLaunchRightsAoCRightsNoOnlineLicense" },
            { 22, "AlcLaunchRightsUpgAoCRightsNoOnlineLicense" },
            { 23, "AlcLaunchRightsUpgRightsNoOnlineLicense" },
            { 24, "AlcLaunchRightsNoRightsAocTop" },
            { 25, "AlcDownloadLostMain" },
            { 26, "HomeCannotLaunch" },
            { Download, "AlcRequestUpdatePrepare" },
        };

        constexpr int kTaskUpdate = 0; /* update::Task of the loader; it also downloads software that is gone */
        constexpr int kJobRunning = 1, kJobFailed = 4;

        constexpr unsigned kLeastFrames = 60; /* the dialog of a check stays at least this long */

        enum State {
            StateIdle,
            StateWork,    /* the loader works, a dialog says so */
            StateCancel,  /* waits for it to end */
            StateAsk,     /* a dialog waits for a button */
            StateRequest, /* asks for the download as soon as the last job has ended */
            StateDownload, /* waits until the download is on its way */
            StateFailed,  /* waits for the dialog to close, then says why there is no download */
            StateClosing, /* waits for the dialog to close, then does s_after */
            StateUser,    /* the user selection is up */
        };

        const MenuHostApi *s_host = NULL;
        State s_state = StateIdle;
        Frames s_frame = 0; /* since the state began */
        unsigned long long s_title = 0;
        int s_after = Stop;

        void Go(State state)
        {
            s_state = state;
            s_frame = 0;
        }

        bool Open(int step)
        {
            for (const auto &dialog : kDialogs) {
                if (dialog.step == step) {
                    return S2Dialog::Open(s_host, dialog.name);
                }
            }
            return false;
        }

        void StartTitle(unsigned long long held)
        {
            S2Scene::Start(s_host, s_title, held);
        }

        /// @brief Do this step once no dialog is in the way.
        void After(int step)
        {
            s_after = step;
            S2Dialog::Close();
            Go(StateClosing);
        }

        void ShowUsers()
        {
            Go(StateIdle);
            if (S2Users::Open(s_host, s_host->qextUserNeeded(s_title) == 2)) {
                Go(StateUser);
            }
        }

        void Do(int step, unsigned long long held)
        {
            /* System screens block; one can lead to the next. */
            while (step == Screen) {
                step = s_host->qextRightsScreen();
            }
            Go(StateIdle);
            if (step == ChooseUser) {
                ShowUsers();
            } else if (step == Start) {
                StartTitle(held);
            } else if (step == Download) {
                Open(step);
                Go(StateRequest);
            } else if (step >= FirstWork && step <= LastWork) {
                Go(StateWork);
                Open(step); /* it works without its dialog too */
                s_host->qextRightsRun();
            } else if (step != Stop && Open(step)) {
                Go(StateAsk);
            }
        }

        void Press(const char *button)
        {
            if (s_state == StateWork) {
                s_host->qextRightsCancel();
                Go(StateCancel);
            } else if (s_state == StateRequest || s_state == StateDownload) {
                s_host->qextUpdateCancel();
                Go(StateIdle);
            } else if (s_state == StateAsk) {
                s_after = strcmp(button, "play") == 0 ? Start
                          : strcmp(button, "check") == 0 ? Screen
                          : strcmp(button, "download") == 0 ? Download : Stop;
                Go(StateClosing);
            }
        }

    } // namespace

    void Launch(const MenuHostApi *host, unsigned long long titleId, unsigned long long held)
    {
        s_host = host;
        s_title = titleId;
        Do(host->qextRightsBegin(titleId), held);
    }

    void AskUser(const MenuHostApi *host, unsigned long long titleId)
    {
        s_host = host;
        s_title = titleId;
        ShowUsers();
    }

    bool IsActive()
    {
        return s_state != StateIdle;
    }

    void Drop()
    {
        if (s_state == StateWork) {
            s_host->qextRightsCancel();
        } else if (s_state == StateRequest || s_state == StateDownload) {
            s_host->qextUpdateCancel();
        }
        S2Users::Drop();
        s_state = StateIdle;
    }

    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        s_frame++;
        if (s_state == StateUser) { /* before the dialogs, which would take its taps */
            const int user = S2Users::Input(host, down, held, touches, touchCount);
            if (user == S2Users::AddUser) {
                host->qextUserCreate(); /* the sheet then shows the new list */
            } else if (user == S2Users::Cancelled) {
                Go(StateIdle);
            } else if (user != S2Users::Waiting) {
                Do(host->qextUserChoose(s_title, user), held);
            }
            return;
        }
        const char *button = S2Dialog::Input(host, down, touches, touchCount);
        if (button) {
            Press(button);
            return;
        }

        switch (s_state) {
        case StateWork: {
            const int step = host->qextRightsPoll();
            if (step == Running || s_frame <= kLeastFrames) {
                break;
            }
            if (step == Start || step == Stop || step == Screen) {
                After(step);
            } else {
                Do(step, held); /* its dialog takes the place of this one */
            }
            break;
        }
        case StateCancel:
            if (host->qextRightsPoll() != Running && !S2Dialog::IsActive()) {
                Go(StateIdle);
            }
            break;
        case StateRequest:
            if (host->qextUpdateStart(s_title, kTaskUpdate) == 0) {
                Go(StateDownload);
            }
            break;
        case StateDownload: {
            const int job = host->qextUpdateJob();
            if (job == kJobFailed) {
                S2Dialog::Close();
                Go(StateFailed);
            } else if (job != kJobRunning) {
                After(Stop);
            }
            break;
        }
        case StateFailed:
            if (!S2Dialog::IsActive()) {
                /* 1: the connection works now, so ask again. */
                Do(host->qextUpdateError() == 1 ? Download : Stop, held);
            }
            break;
        case StateClosing:
            if (!S2Dialog::IsActive()) {
                Do(s_after, held);
            }
            break;
        default:
            break;
        }
    }

} /* namespace S2Rights */
