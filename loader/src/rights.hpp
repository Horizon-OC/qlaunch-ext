/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#pragma once
#include <switch.h>

/* The check qlaunch makes before it starts a title (AppAlcLaunchRights): whether this system may
   play it now, and if not, asking Nintendo's server for the right to. Without that right the system
   closes the title right after it started. */
namespace rights {

/* What comes next. The menu shows the dialog that belongs to it. */
enum Step : int {
    Step_Stop = 0,
    Step_Launch = 1,
    Step_Running = 2,

    /* Work for Run(). */
    Step_CheckRights = 3,  /* asks the server */
    Step_CheckLicense = 4, /* the same, for the online license of a virtual game card */
    Step_CheckInfo = 5,    /* fetches what kind of title it is */
    Step_Resolve = 6,      /* repairs rights that contradict each other */

    Step_Screen = 7, /* a system screen, or the next decision: call Screen() */

    /* It cannot start. */
    Step_CannotStart = 8,
    Step_NeedSystem = 9,
    Step_Undelivered = 10,
    Step_LimitExceeded = 11,
    Step_NoLicense = 12,
    Step_NoRights = 13,
    Step_Lent = 14,
    Step_NoCard = 15,

    /* It can start, but without a part of its content. */
    Step_ContentOffline = 16, /* the server could not be asked; Screen() says why */
    Step_InfoOffline = 17,    /* the same, for Step_CheckInfo */
    Step_ContentNeedSystem = 18,
    Step_ContentLent = 19,
    Step_UpgradeLent = 20,
    Step_ContentNoLicense = 21,
    Step_ContentUpgradeNoLicense = 22,
    Step_UpgradeNoLicense = 23,
    Step_ContentNoRights = 24,

    Step_NotInstalled = 25, /* it cannot start: the software is not on the system */
    Step_NoDonor = 26,      /* homebrew, and there is no title to start it under */
    Step_ChooseUser = 27,   /* the menu asks who plays, then calls ChooseUser() */
};

/// @brief This system may play the title now, whoever plays, without asking the server.
bool IsAvailable(u64 tid);
/// @brief Look at the rights the system has. Step_ChooseUser when they depend on who plays.
int Begin(u64 tid);
/// @brief Start the work of the last step.
int Run();
/// @brief Step_Running, or what comes next.
int Poll();
/// @brief Ends the work soon; Poll() then says Step_Stop.
void Cancel();
/// @brief Show what the last step needs from the system. Blocks.
int Screen();

/// @brief The title starts now: who starts it, from the check of it. False when nobody was asked for.
/// @param owner The only user who may play it; empty when everyone may.
bool TakeUsers(u64 tid, AccountUid &user, AccountUid &owner);

/// @brief Whether the menu has to ask who plays before the title starts.
/// @return 0 no, 1 ask, 2 ask and allow skipping. The only user of a system is chosen without asking.
int UserNeeded(u64 tid);
/// @brief The answer of the menu; may show the system's Nintendo Account screen.
/// @param userIndex Index into the list of all users; below 0 skips.
/// @return The next step; Step_Launch starts the title.
int ChooseUser(u64 tid, int userIndex);
/// @brief Show the system's screen that adds a user. Blocks.
void CreateUser();

} // namespace rights
