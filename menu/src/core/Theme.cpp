/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "Theme.hpp"
#include "Qext.hpp"

namespace Theme {

    namespace {
        bool s_dark = false;
    } // namespace

    bool Refresh()
    {
        const bool was = s_dark;
        s_dark = qext_colorset() == ColorSetId_Dark;
        return s_dark != was;
    }

    bool IsDark()
    {
        return s_dark;
    }

} /* namespace Theme */
