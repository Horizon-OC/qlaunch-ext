/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <switch.h>

struct MenuHostApi;
struct LayoutTouch;

/// The buttons of the Manage Software page (OptCntDelete). Their dialogs are in dialogs.json.
namespace S2Manage {

    enum Outcome {
        Busy,
        Done,     /* nothing more to do */
        Transfer, /* open the save data transfer now */
        Deleted,  /* the title is gone; the list is held (holdTitles) until the caller lets it go */
        Emptied,  /* its software is gone, the title stays; the list is held too */
    };

    /// @return False when the title has nothing that could be deleted or transferred.
    bool StartDelete(const MenuHostApi *host, u64 titleId);
    bool StartTransfer(const MenuHostApi *host, u64 titleId);
    /// @brief The two of Manage Software: the software alone, keeping the icon, or everything but saves.
    bool StartRemove(const MenuHostApi *host, u64 titleId, bool keepIcon);

    /// @brief True while it works or asks; input belongs to it.
    bool IsActive();

    /// @brief Stop at once. The caller removes the dialog. Software that is being deleted still goes.
    void Drop();

    /// @brief One frame.
    Outcome Input(const MenuHostApi *host, unsigned long long down, const LayoutTouch *touches, int touchCount);

} /* namespace S2Manage */
