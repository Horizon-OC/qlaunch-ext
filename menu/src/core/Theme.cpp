/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "Theme.hpp"
#include "Qext.hpp"
#include <stdio.h>

namespace Theme {

    namespace {
        constexpr char kBlackFlag[] = "sdmc:/qlaunch-ext/NekoMenu/black.flag"; /* there: chosen */

        Mode s_mode = Light;
        int s_black = -1; /* unread */
    } // namespace

    bool BlackChosen()
    {
        if (s_black < 0) {
            FILE *f = fopen(kBlackFlag, "rb");
            s_black = f != NULL;
            if (f) {
                fclose(f);
            }
        }
        return s_black != 0;
    }

    void ChooseBlack(bool black)
    {
        if (black == BlackChosen()) {
            return;
        }
        s_black = black;
        if (!black) {
            remove(kBlackFlag);
        } else if (FILE *f = fopen(kBlackFlag, "wb")) {
            fclose(f);
        }
    }

    bool Refresh()
    {
        const Mode was = s_mode;
        s_mode = qext_colorset() != ColorSetId_Dark ? Light : BlackChosen() ? Black : Dark;
        return s_mode != was;
    }

    Mode Current()
    {
        return s_mode;
    }

    bool IsDark()
    {
        return s_mode != Light;
    }

} /* namespace Theme */
