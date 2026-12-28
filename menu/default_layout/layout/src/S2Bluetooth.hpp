/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "Json.hpp"
#include "S2Document.hpp"

/// Stock's SetCntBtAudio and SetBtAudioPairing: the paired devices with what can be done to them
/// (the list itself is a page of settings.json), and the pairing page, the document of kind "btpair".
namespace S2Bluetooth {

    /// What the popup of a device offers.
    enum Choice { ChoiceConnect, ChoiceRemove, kChoices };

    /* ---- the paired devices ---- */

    void ReadPaired(const MenuHostApi *host);
    int PairedCount();
    const char *PairedName(int index);
    bool Connected(int index);

    /// @brief Act on a choice of a device's popup.
    void Choose(const MenuHostApi *host, int index, Choice choice);

    /// @return Whether the pairing page may open; when not, a dialog says why.
    bool MayPair(const MenuHostApi *host);

    /* ---- what runs over the pages: connecting, removing and their dialogs ---- */

    /// @brief Once a frame.
    void Tick(const MenuHostApi *host);

    /// @return Whether the open dialog is one of these.
    bool Busy();

    /// @brief A button of that dialog was pressed.
    /// @return True when the applet that manages the controllers is to open.
    bool Answer(const MenuHostApi *host, const char *button);

    /// @return Once after the paired devices may have changed.
    bool TakeChanged();

    void Reset();

    /* ---- the pairing page ---- */

    void Read(const JxDoc &d, int obj);
    void SetStyle(const S2Document::Style &style);
    void OpenPair(const MenuHostApi *host, S2Document::Area area);
    /// @brief Stop looking.
    void ClosePair(const MenuHostApi *host);
    void DrawPair(const MenuHostApi *host, const S2Document::Ink &ink, float opacity, float dx);
    void InputPair(const MenuHostApi *host, const S2Document::Pad &pad);

    /// @return Whether A chooses a device.
    bool PairTakes();

    /// @return Whether X searches again.
    bool PairSearches();

    /// @return Once, when the page is done: a device is connected, or none was found.
    bool TakeDone();

} /* namespace S2Bluetooth */
