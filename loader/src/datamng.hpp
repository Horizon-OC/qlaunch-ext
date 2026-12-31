/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* What System Settings > Data Management shows, given by name through the "data" settings. */

#pragma once
#include <switch.h>

namespace datamng {

    /*  dataStorage          "total free software saves album other" for the system memory, then the
                             same six for the microSD card (all 0 without one), in bytes.
        dataSize:<tid>       "a p d a p d days": bytes of software, update data and add-ons in the system memory,
                             then on the card; days since it was played or -1.
        dataSaves            a line "tid bytes name" for each title that has save data.
        dataUsers:<tid>      a line "uid0 uid1 bytes name" for each user's save data of it; 0 0 for
                             the save data of the console. */
    int Text(const char *key, char *out, unsigned cap);

    /*  dataMovable:<tid>:<sd|nand>  "movable size": whether the title's data can be moved there, and the bytes
                             that would be written.
        dataMoveState        "state done": 0 nothing, 1 moving, 2 moved, 3 failed, and the bytes moved so far. */

    /*  dataDeleteSave       "tid uid0 uid1" or "tid all"
        dataMove             "tid sd|nand": start moving a title's data, one title at a time.
        dataMoveCancel       stop the move that is running. */
    bool SetText(const char *key, const char *value);

    /* Whether a title is being moved: the console must not sleep or leave the menu then. */
    bool Moving();

} // namespace datamng
