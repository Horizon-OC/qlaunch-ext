/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "Json.hpp"
#include "S2Kit.hpp"

struct MenuHostApi;
struct LayoutTouch;

/// The pages System Settings opens over itself: the licence agreement, the serial numbers and the
/// wireless E-Label. Listed under "documents" of the content element in settings.json.
namespace S2Document {

    /// The colours of the settings page they open from.
    struct Ink { S2Kit::Rgb text, sub, rule, plate, focus, accent, toggleOff; };

    /// The motion and sounds of the settings page, so that the pages over it move the same way.
    struct Style {
        const S2Kit::InOut *cursor, *base, *toggle, *touch;
        const S2Kit::Curve *decide, *limitX, *limitY;
        float scrollMargin;
        const char *cursorClip, *repeatClip, *decideClip, *toggleClip, *radioClip, *cancelClip;
        const S2Kit::InOut *popup; /* as a popup comes and goes */
    };

    /// One frame of input. moves: down, and held directions when they repeat. tapped: a short touch ended at x, y (design units).
    struct Pad {
        unsigned long long down, moves, held;
        const LayoutTouch *touches;
        int touchCount;
        bool tapped;
        float x, y;
    };

    /// Where a page goes, in design units: everything between the header and the footer.
    struct Area { float y, h; };

    void Read(const JxDoc &d, int list);
    void SetStyle(const Style &style);

    /// @brief Fetch what a page shows.
    /// @return False when there is no such page or the console does not give its content.
    bool Open(const MenuHostApi *host, const char *name, Area area);

    /// @brief Free what the open page holds.
    void Close();

    /// @brief Also give back the texture of the picture pages.
    void Unload(const MenuHostApi *host);

    const char *Title();

    /// @brief Draw it where the content is: what passes the area's ends is left to the header and footer.
    /// @param opacity The one set for drawing, for the lines that have to fade by themselves.
    void Draw(const MenuHostApi *host, const Ink &ink, float opacity);

    /// @brief Scroll, or work the page. Leaving is the caller's.
    void Input(const MenuHostApi *host, const Pad &pad);

    /// @brief Leave a view of the open page that lies over its first one.
    /// @return False when the page is to be left.
    bool Back();

    /// @return Whether a page that took Back() to animate away has done so.
    bool Left();

    /// @brief What the open page lays over the whole screen.
    void DrawOver(const Ink &ink);

    /// @return Whether A does something on the open page.
    bool Takes();

    /// @return Whether X searches again on the open page.
    bool Searches();

} /* namespace S2Document */
