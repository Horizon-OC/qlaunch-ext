/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "S2Document.hpp"

/// Data Management: the storage meters, Manage Software (stock's DtmManageAppList and
/// DtmManageAppDetail), Delete Save Data (DtmDeleteSaveData) and moving software between the system
/// memory and the card (DtmMoveApp). A page of kind "data" of
/// settings.json. Everything is read by name through the host (the "data" settings).
namespace S2DataMng {

    /* LSetMeterDataMng in SetCntDataMng: title, bar and free space; the colours' legend under two of them.
       The two are centred kMeterStep apart. */
    constexpr float kMeterWidth = 477.0f, kMeterStep = 548.0f;
    /* The Data Management page, measured on a capture: from the top of the meter's row to the middle of the
     * storage's name, to the middle of the legend, and the row's height. */
    constexpr float kMeterTitle = 22.0f, kLegendRow = 182.0f, kMeterBlock = 257.0f;

    /// @brief Ask what is on the storages. Takes a moment: it sums every title.
    void ReadStorage(const MenuHostApi *host);
    /// @brief LSetMeterDataMng of the system memory (0) or the microSD card (1).
    void DrawMeter(int storage, float x, float y, const S2Document::Ink &ink);
    /// @brief What the meter's colours stand for, centred on cx.
    void DrawLegend(float cx, float cy, const S2Document::Ink &ink);

    void SetStyle(const S2Document::Style &style);
    /// @brief Where the pictures of the move screen are.
    void SetPack(const char *packDir);
    /// @param name The document: "software", "saves" or "move".
    void Open(const MenuHostApi *host, S2Document::Area area, const char *name, const S2Kit::InOut &page);
    void Close();
    /// @brief Give back the icons' textures.
    void Unload(const MenuHostApi *host);

    const char *Title();
    /// @brief LDtmHeader1 of a title's page: its icon and name in place of the screen's title.
    /// @return False on a list, which keeps the text title.
    bool DrawHeader(float x, float y, S2Kit::Rgb ink);
    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float opacity, float dx);
    void Input(const MenuHostApi *host, const S2Document::Pad &pad);
    /// @return False when the page is to be left.
    bool Back();
    bool Takes();

    /// @return Whether something is being asked or deleted; input then belongs to Work.
    bool Working();
    void Work(const MenuHostApi *host, unsigned long long down, const LayoutTouch *touches, int touchCount);

} /* namespace S2DataMng */
