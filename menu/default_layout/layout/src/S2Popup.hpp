/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "Json.hpp"
#include "S2Kit.hpp"

/// The one dropdown of the settings screens (stock UiCommonPopupMenu): a list of values over a button, or of
/// commands beside it. Its looks and motion are "popup" in common.json.
namespace S2Popup {

    constexpr int kMaxEntries = 8;

    /* Who opened it, and so who takes its answer. */
    enum Owner { OwnerSettings, OwnerNetwork };

    /* What Input gives; 0 and up is the chosen entry. */
    enum Result { Nothing = -1, Cancelled = -2 };

    struct Request {
        const char *texts[kMaxEntries];
        int count;
        int cursor;                  /* the entry the cursor starts on */
        int chosen;                  /* the value in use, or -1 */
        bool commands;               /* things to do, not values: no radio marks */
        float top, height, right;    /* the button it belongs to, design units */
    };

    /// @brief Read the common document; the sheet with the colours is current.
    void Read(const JxDoc &d);
    /// @brief Of a list of commands; a list of values has the radio buttons' own.
    void SetSounds(const char *cursor, const char *limit);

    void Open(Owner owner, const Request &request);

    /// @brief Gone at once.
    void Reset();

    /// @return Whether it is up for this owner and takes its input.
    bool IsOpen(Owner owner);
    /// @return Whether it is up or on its way out.
    bool Busy(Owner owner);

    /// @brief One frame of its input. A choice or a cancel starts it on its way out.
    int Input(unsigned long long down, unsigned long long moves, bool tapped, float x, float y);

    void Tick();

    /// @brief Draw it, over everything on the screen.
    void Draw();

    /// @return How much of the ring on its button shows: all while it is up, then fading.
    float Ring(Owner owner);
    void DrawRing(const S2Kit::Box &button, float opacity);

} /* namespace S2Popup */
