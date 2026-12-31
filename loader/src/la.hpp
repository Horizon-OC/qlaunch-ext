/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#pragma once
#include <switch.h>

namespace la {

enum class HomeApplet : int {
    Album = 0,
    Controllers = 1,
    MiiEdit = 2,
    /* MyPage + n opens the profile page of the n-th user. */
    MyPage = 3,
    /* After the eight profile pages. */
    ButtonMapping = 11,
    /* The controller applet's firmware update. */
    ControllerUpdate = 12,
};
constexpr int kHomeAppletCount = 13;

bool IsActive();
Result Terminate();
Result Start(AppletId id, s32 version);
Result Start(AppletId id, s32 version, const void *a, size_t na);
Result Start(AppletId id, s32 version,
             const void *a, size_t na, const void *b, size_t nb);

Result OpenAlbum();
Result OpenControllers();
Result OpenButtonMapping();
Result OpenControllerUpdate();
Result OpenMiiEdit();
Result OpenMyPage(int userIndex);
Result OpenHomeApplet(HomeApplet which);

/* Documents that come with a title. */
enum class LegalPage : int {
    Important = 0,
    IpNotices = 1,
    Support = 2,
};
constexpr int kLegalPageCount = 3;
Result OpenLegalPage(u64 tid, LegalPage which);
/* The console's own Intellectual Property Notices. */
Result OpenSystemNotices();

/* Transfer the save data of a title to a nearby system. Always fails: Switch 1 has no applet for it. */
Result OpenSaveTransfer(u64 tid);

/* The last applet was opened from the options of a title, so HOME leaves those too. */
bool FromOptions();

} // namespace la
