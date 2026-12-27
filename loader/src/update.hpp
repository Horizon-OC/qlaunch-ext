/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* Jobs on the software of a title. Software updates over the internet, in the order qlaunch does it: connect,
   ask for the update info, request the update. The system downloads and
   installs it by itself afterwards; StateOf() and Details() follow that. */

#pragma once
#include <switch.h>
#include "qext.hpp"

namespace update {

    /* What the Software Update page of a title shows. */
    enum State {
        State_Update      = 0, /* can ask for an update */
        State_Redownload  = 1, /* has to be downloaded again */
        State_Downloading = 2,
        State_Applying    = 3,
        State_Mask        = 0xF,
        State_WaitCommit  = 0x10, /* downloaded; the suspended software must close first */
        State_NeedSystem  = 0x20, /* needs a system update first */
    };

    enum Job {
        Job_Idle    = 0,
        Job_Running = 1,
        Job_Latest  = 2, /* nothing newer */
        Job_Started = 3, /* the system is downloading */
        Job_Failed  = 4, /* ShowError tells why */
        Job_Done    = 5,
        Job_Several = 6, /* Task_FindOthers: more than one download can be cancelled */
    };

    /* What a job does. */
    enum Task {
        Task_Update     = 0, /* look for an update and request it */
        Task_First      = 1, /* move the download to the front of the queue */
        Task_Cancel     = 2, /* cancel the download */
        Task_CancelAll  = 3, /* cancel it and every other one */
        Task_FindOthers = 4, /* are there other downloads to cancel? */
        Task_Delete     = 5, /* delete the software and its place on the home menu */
        Task_DeleteData = 6, /* delete the software only */
    };

    /* State_* of a title, or -1 (virtual titles, unknown titles). */
    int StateOf(u64 tid);

    /* The software is on the system or on the inserted card. */
    bool IsInstalled(u64 tid);
    /* There is a program to start: on the system, on the inserted card, or enough of a download. */
    bool HasProgram(u64 tid);

    /* Percent of a download, or of installing it; -1 when neither runs. */
    float Progress(u64 tid);

    /* What the download dialog of a title shows. False when nothing runs. */
    bool Details(u64 tid, QextDownload &out);

    /* The title can start although it is being downloaded. */
    bool IsLaunchable(u64 tid);

    /* Run a task on a worker thread.
       Returns 0 when started, -1 while the last job still runs. */
    int Start(u64 tid, Task task);

    int JobNow();

    /* Stop the running job. It ends as Job_Idle, a little later. */
    void Cancel();

    /* Show the system's own screen for a failed job and wait for it. Returns 1
       when it fixed the internet connection, so the job is worth another try. */
    int ShowError();

} // namespace update
