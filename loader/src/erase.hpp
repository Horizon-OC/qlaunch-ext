/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* What a title has on this system, and deleting it like qlaunch does. */

#pragma once
#include <switch.h>

namespace erase {

    enum Info {
        Info_Data         = 1, /* software, or something else that is deleted with it */
        Info_CardInserted = 2, /* its game card is in the slot */
        Info_CardOnly     = 4, /* a game card title that never had a record of its own */
        Info_Saves        = 8, /* it keeps save data */
    };

    /* Info bits of a title, or -1 (virtual titles, unknown titles). */
    int InfoOf(u64 tid);

    /* Delete the software and everything but its save data. Blocks.
       keepIcon: leave the title on the home menu, when it has data. */
    Result Run(u64 tid, bool keepIcon);

} // namespace erase
