/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

struct MenuHostApi;

/// Closing the suspended software, after asking (CmnCloseApplication). Its dialogs are in dialogs.json.
/// Whoever opens it owns the dialogs meanwhile: it calls S2Dialog::Input and passes the button on.
namespace S2Close {

    enum State {
        StateRunning,
        StateClosed,   /* the software has ended and no dialog is left */
        StateCanceled, /* no dialog is left, the software stays */
    };

    /// @brief Ask. Without the dialog it closes the software right away.
    void Open(const MenuHostApi *host);

    /// @brief One frame.
    /// @param button What S2Dialog::Input returned.
    State Step(const char *button);

} /* namespace S2Close */
