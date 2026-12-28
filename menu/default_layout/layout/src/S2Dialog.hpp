/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include <switch.h>

struct MenuHostApi;
struct LayoutTouch;

/// Dialogs (stock CmnDlgBase), described by dialogs.json and drawn over everything.
namespace S2Dialog {

    /// @brief Read <packDir>/assets/layouts/dialogs.json and its picture.
    bool Load(const char *packDir);
    void Unload(const MenuHostApi *host);

    /// @brief Open a dialog of the layout. While another one is on screen it closes first.
    /// @return False when it cannot be shown.
    bool Open(const MenuHostApi *host, const char *name);

    /// What the dialogs with a progress bar show below it.
    enum Status { StatusNone, StatusPaused, StatusTime };

    /// @brief Set the progress bar, for the open dialog and the ones after it.
    /// @param minutes Time left, for StatusTime.
    void SetProgress(float percent, Status status, int minutes);

    /// Where the connecting dialog is (stock NetDlgCntTest): joining the network, then testing the internet.
    enum NetStage { NetJoining, NetTesting, NetSuccess, NetJoinFailed, NetTestFailed, NetNeedsSignIn };

    /// @brief Start over, before opening the dialog. A wired connection has no access point.
    void ResetNetwork(bool wired);

    /// @brief Move on. Once a result is in, the Cancel button becomes OK.
    void SetNetwork(NetStage stage);

    /// @brief Set the title whose icon the dialogs with one show.
    void SetTitle(u64 titleId);

    /// @brief The text of the dialogs that are marked "dynamic" in the layout.
    void SetMessage(const char *text);

    /// @brief Whether the check button of the current dialog is on.
    bool Checked();

    /// @brief Another dialog follows the one that closes now: keep the background dark until it opens.
    void Expect();

    /// @brief Close with the animation, after the opening one has ended.
    void Close();

    /// @brief Remove it at once, without an animation.
    void Drop();

    /// @brief True until the closing animation has ended; input belongs to the dialog.
    bool IsActive();

    /// @brief True while a dialog is open or about to open, so not during the last closing animation.
    bool IsOpen();

    void Draw(const MenuHostApi *host);

    /// @return Name of a button, once, when it was pressed; the dialog then closes by itself.
    const char *Input(const MenuHostApi *host, unsigned long long down, const LayoutTouch *touches, int touchCount);

} /* namespace S2Dialog */
