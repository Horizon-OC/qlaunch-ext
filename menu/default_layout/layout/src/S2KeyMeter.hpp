/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "S2Kit.hpp"

struct MenuHostApi;
struct LayoutTouch;

/// Stock's LSetKeyMeter: a key inside a ring that fills while it is held, its label at the ring's foot.
namespace S2KeyMeter {

    constexpr float kRadius = 105.0f; /* its panes are 210 across */
    constexpr int kKeySize = 92, kLabelSize = 28;

    /// One meter's ring. Its texture slot is kept: freed slot numbers are never used again.
    struct Meter { int slot = -1; float share = -1.0f; };

    /// @brief Read the two tracks of stock's "DecideKey", which P_Effect follows.
    void Read(const JxDoc &d, int obj);

    /// @brief Draw one centred on a design point.
    /// @param share How much of the hold is taken, 0 to 1.
    /// @param burst Frames since the hold was finished; negative while it is not.
    void Draw(const MenuHostApi *host, Meter &meter, float x, float y, float share, float burst,
              const char *glyph, int keySize, const char *label, int labelSize,
              S2Kit::Rgb accent, S2Kit::Rgb ink);

    /// @brief Whether a finger is on the meter at a design point.
    bool Hit(const LayoutTouch &touch, float x, float y);

    /* Its sounds: a hold begins, is given up part way, or is taken. */
    void Start(const MenuHostApi *host);
    void Cancel(const MenuHostApi *host);
    void Finish(const MenuHostApi *host);

} /* namespace S2KeyMeter */
