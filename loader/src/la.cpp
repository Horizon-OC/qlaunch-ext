/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "la.hpp"
#include "qext.hpp"
#include "sysinfo.hpp"
#include <cstdio>
#include <cstring>
#include <shared/logging.hpp>

namespace la {

namespace {

AppletHolder g_holder{};
bool g_fromOptions = false;

u32 ControllerVersion()
{
    if (hosversionAtLeast(11, 0, 0))
        return 0x8;
    if (hosversionAtLeast(8, 0, 0))
        return 0x7;
    if (hosversionAtLeast(6, 0, 0))
        return 0x5;
    if (hosversionAtLeast(3, 0, 0))
        return 0x4;
    return 0x3;
}

u32 ControllerArgSize()
{
    if (hosversionBefore(8, 0, 0))
        return sizeof(HidLaControllerSupportArgV3);
    return sizeof(HidLaControllerSupportArg);
}

Result Create(AppletId id, s32 version)
{
    if (IsActive()) {
        Result trc = Terminate();
        if (R_FAILED(trc))
            return trc;
    }
    g_fromOptions = false;
    qext_heap_release(); /* applets share our memory pool */
    Result rc = appletCreateLibraryApplet(&g_holder, id, LibAppletMode_AllForeground);
    if (R_FAILED(rc)) {
        logging::LogLine("[la] create %u rc=0x%X", (unsigned)id, rc);
        return rc;
    }

    if (version >= 0) {
        LibAppletArgs args;
        libappletArgsCreate(&args, (u32)version);
        libappletArgsSetPlayStartupSound(&args, true);
        rc = libappletArgsPush(&args, &g_holder);
        if (R_FAILED(rc)) {
            logging::LogLine("[la] args rc=0x%X", rc);
            appletHolderClose(&g_holder);
            return rc;
        }
    }
    return 0;
}

Result Launch()
{
    Result rc = appletHolderStart(&g_holder);
    if (R_FAILED(rc)) {
        logging::LogLine("[la] start rc=0x%X", rc);
        appletHolderClose(&g_holder);
        return rc;
    }
    return 0;
}

Result Send(const void *data, size_t size)
{
    return libappletPushInData(&g_holder, data, size);
}

void AddWebArg(WebCommonTLVStorage &storage, size_t &end, WebArgType type, const void *data, u16 size)
{
    WebArgTLV entry{};
    entry.type = (u16)type;
    entry.size = size;
    memcpy(storage.data + end, &entry, sizeof(entry));
    memcpy(storage.data + end + sizeof(entry), data, size);
    end += sizeof(entry) + size;

    WebArgHeader header;
    memcpy(&header, storage.data, sizeof(header));
    header.total_entries++;
    memcpy(storage.data, &header, sizeof(header));
}

/* The arguments qlaunch 20 gives. libnx sets those of older systems, with another start screen. */
void SetDocumentArgs(WebCommonTLVStorage &storage, u32 kind, WebArgType idType, u64 id, const char *path)
{
    memset(&storage, 0, sizeof(storage));
    WebArgHeader header{};
    header.shimKind = WebShimKind_Offline;
    memcpy(storage.data, &header, sizeof(header));
    size_t end = sizeof(header);

    const u32 stick = WebLeftStickMode_Cursor;
    AddWebArg(storage, end, WebArgType_LeftStickMode, &stick, sizeof(stick));
    AddWebArg(storage, end, WebArgType_DocumentKind, &kind, sizeof(kind));
    AddWebArg(storage, end, idType, &id, sizeof(id));

    static char document[0xC00];
    memset(document, 0, sizeof(document));
    strncpy(document, path, sizeof(document) - 1);
    AddWebArg(storage, end, WebArgType_DocumentPath, document, sizeof(document));

    WebBootFooterButtonEntry buttons[0x10] = {};
    buttons[0].id = WebFooterButtonId_Type1; /* hidden */
    AddWebArg(storage, end, WebArgType_BootFooterButton, buttons, sizeof(buttons));
}

} // namespace

bool IsActive()
{
    if (g_holder.StateChangedEvent.revent == INVALID_HANDLE)
        return false;
    if (!serviceIsActive(&g_holder.s))
        return false;
    return !appletHolderCheckFinished(&g_holder);
}

Result Terminate()
{
    /* Same 15s grace as uLaunch. */
    Result rc = appletHolderRequestExitOrTerminate(&g_holder, 15000000000ULL);
    if (R_FAILED(rc))
        logging::LogLine("[la] exit-or-terminate rc=0x%X", rc);
    appletHolderClose(&g_holder);
    return 0;
}

Result Start(AppletId id, s32 version)
{
    Result rc = Create(id, version);
    if (R_FAILED(rc))
        return rc;
    return Launch();
}

Result Start(AppletId id, s32 version, const void *a, size_t na)
{
    Result rc = Create(id, version);
    if (R_FAILED(rc))
        return rc;
    if (a && na) {
        rc = Send(a, na);
        if (R_FAILED(rc)) {
            appletHolderClose(&g_holder);
            return rc;
        }
    }
    return Launch();
}

Result Start(AppletId id, s32 version,
             const void *a, size_t na, const void *b, size_t nb)
{
    Result rc = Create(id, version);
    if (R_FAILED(rc))
        return rc;
    if (a && na) {
        rc = Send(a, na);
        if (R_FAILED(rc)) {
            appletHolderClose(&g_holder);
            return rc;
        }
    }
    if (b && nb) {
        rc = Send(b, nb);
        if (R_FAILED(rc)) {
            appletHolderClose(&g_holder);
            return rc;
        }
    }
    return Launch();
}

Result OpenAlbum()
{
    u8 arg = AlbumLaArg_ShowAllAlbumFilesForHomeMenu;
    logging::LogLine("[la] opening album");
    return Start(AppletId_LibraryAppletPhotoViewer, 0x10000, &arg, sizeof(arg));
}

Result OpenControllers()
{
    /* TODO: Reimplement controller applet */
    HidLaControllerSupportArgPrivate priv{};
    priv.private_size = sizeof(priv);
    priv.arg_size = ControllerArgSize();
    priv.flag0 = 0;
    priv.flag1 = 1;
    priv.mode = HidLaControllerSupportMode_ShowControllerSupport;
    priv.controller_support_caller = 0;
    if (R_FAILED(hidGetSupportedNpadStyleSet(&priv.npad_style_set)))
        priv.npad_style_set = 0;
    HidNpadJoyHoldType hold = HidNpadJoyHoldType_Horizontal;
    if (R_SUCCEEDED(hidGetNpadJoyHoldType(&hold)))
        priv.npad_joy_hold_type = hold;
    else
        priv.npad_joy_hold_type = HidNpadJoyHoldType_Horizontal;
    HidLaControllerSupportArg pub{};
    hidLaCreateControllerSupportArg(&pub);
    logging::LogLine("[la] opening controllers");
    return Start(AppletId_LibraryAppletController, (s32)ControllerVersion(),
                 &priv, sizeof(priv), &pub, ControllerArgSize());
}

/* Stock's button mapping screen is part of the controller applet. The arguments are the ones
   hidLaShowControllerKeyRemappingForSystem sends; that call would block this loop. */
Result OpenButtonMapping()
{
    if (hosversionBefore(11, 0, 0))
        return MAKERESULT(Module_Libnx, LibnxError_IncompatSysVer);
    HidLaControllerSupportArgPrivate priv{};
    priv.private_size = sizeof(priv);
    priv.arg_size = ControllerArgSize();
    priv.flag1 = 1;
    priv.mode = HidLaControllerSupportMode_ShowControllerKeyRemappingForSystem;
    priv.controller_support_caller = HidLaControllerSupportCaller_System;
    if (R_FAILED(hidGetSupportedNpadStyleSet(&priv.npad_style_set)))
        priv.npad_style_set = 0;
    HidNpadJoyHoldType hold = HidNpadJoyHoldType_Horizontal;
    if (R_SUCCEEDED(hidGetNpadJoyHoldType(&hold)))
        priv.npad_joy_hold_type = hold;
    else
        priv.npad_joy_hold_type = HidNpadJoyHoldType_Horizontal;
    HidLaControllerKeyRemappingArg arg;
    hidLaCreateControllerKeyRemappingArg(&arg);
    logging::LogLine("[la] opening button mapping");
    return Start(AppletId_LibraryAppletController, (s32)ControllerVersion(),
                 &priv, sizeof(priv), &arg, sizeof(arg));
}

/* The arguments are the ones hidLaShowControllerFirmwareUpdate sends, without blocking. */
Result OpenControllerUpdate()
{
    if (hosversionBefore(11, 0, 0))
        return MAKERESULT(Module_Libnx, LibnxError_IncompatSysVer);
    HidLaControllerSupportArgPrivate priv{};
    priv.private_size = sizeof(priv);
    priv.arg_size = sizeof(HidLaControllerFirmwareUpdateArg);
    priv.flag1 = 1;
    priv.mode = HidLaControllerSupportMode_ShowControllerFirmwareUpdate;
    priv.controller_support_caller = HidLaControllerSupportCaller_System;
    if (R_FAILED(hidGetSupportedNpadStyleSet(&priv.npad_style_set)))
        priv.npad_style_set = 0;
    HidNpadJoyHoldType hold = HidNpadJoyHoldType_Horizontal;
    if (R_SUCCEEDED(hidGetNpadJoyHoldType(&hold)))
        priv.npad_joy_hold_type = hold;
    else
        priv.npad_joy_hold_type = HidNpadJoyHoldType_Horizontal;
    HidLaControllerFirmwareUpdateArg arg;
    hidLaCreateControllerFirmwareUpdateArg(&arg);
    arg.enable_force_update = 0;
    logging::LogLine("[la] opening controller update");
    return Start(AppletId_LibraryAppletController, (s32)ControllerVersion(),
                 &priv, sizeof(priv), &arg, sizeof(arg));
}

Result OpenMiiEdit()
{
    /* TODO: Reimplement mii editor */
    s32 ver = hosversionAtLeast(10, 2, 0) ? 0x4 : 0x3;
    MiiLaAppletInput in{};
    in.version = ver;
    in.mode = MiiLaAppletMode_ShowMiiEdit;
    in.special_key_code = MiiSpecialKeyCode_Normal;
    logging::LogLine("[la] opening mii edit");
    return Start(AppletId_LibraryAppletMiiEdit, -1, &in, sizeof(in));
}

Result OpenMyPage(int userIndex)
{
    AccountUid users[8] = {};
    int total = sysinfo::AccountList(users, 8);
    if (userIndex < 0 || userIndex >= total || userIndex >= 8)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);

    /* Same arguments as friendsLaShowMyProfileForHomeMenu, without blocking. */
    static FriendsLaArg arg; /* 4 KB: keep it off the stack */
    memset(&arg, 0, sizeof(arg));
    arg.hdr.type = FriendsLaArgType_ShowMyProfile;
    arg.hdr.uid = users[userIndex];
    logging::LogLine("[la] opening my page %d", userIndex);
    if (hosversionAtLeast(9, 0, 0))
        return Start(AppletId_LibraryAppletMyPage, 0x10000, &arg, sizeof(arg));

    FriendsLaArgV1 old = {};
    old.hdr = arg.hdr;
    return Start(AppletId_LibraryAppletMyPage, 1, &old, sizeof(old));
}

Result OpenHomeApplet(HomeApplet which)
{
    /* The profile pages are a range; the entries after it are not users. */
    if (which >= HomeApplet::MyPage && which < HomeApplet::ButtonMapping)
        return OpenMyPage((int)which - (int)HomeApplet::MyPage);

    switch (which) {
    case HomeApplet::Album:
        return OpenAlbum();
    case HomeApplet::Controllers:
        return OpenControllers();
    case HomeApplet::ButtonMapping:
        return OpenButtonMapping();
    case HomeApplet::ControllerUpdate:
        return OpenControllerUpdate();
    case HomeApplet::MiiEdit:
        return OpenMiiEdit();
    default:
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    }
}

Result OpenLegalPage(u64 tid, LegalPage which)
{
    static const char *const kNames[kLegalPageCount] = { "important", "ipnotices", "support" };
    if ((int)which < 0 || (int)which >= kLegalPageCount)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);

    SetRegion region = SetRegion_JPN;
    if (R_FAILED(setGetRegionCode(&region)) || (int)region < 0 || region > SetRegion_HTK)
        region = SetRegion_JPN; /* same as qlaunch */
    char path[0x100];
    snprintf(path, sizeof(path), "%s.htdocs/index.html?r=%d", kNames[(int)which], (int)region);

    static WebCommonConfig config; /* 8 KB: keep it off the stack */
    Result rc = webOfflineCreate(&config, WebDocumentKind_ApplicationLegalInformation, tid, path);
    if (R_FAILED(rc)) {
        logging::LogLine("[la] legal page rc=0x%X", rc);
        return rc;
    }
    if (hosversionAtLeast(20, 0, 0))
        SetDocumentArgs(config.arg, WebDocumentKind_ApplicationLegalInformation, WebArgType_ApplicationId, tid, path);

    logging::LogLine("[la] opening %s of %016llX", path, (unsigned long long)tid);
    rc = Start(config.appletid, (s32)config.version, &config.arg, sizeof(config.arg));
    g_fromOptions = R_SUCCEEDED(rc);
    return rc;
}

Result OpenSystemNotices()
{
    constexpr u64 kData = 0x0100000000000804ull;
    char path[0x40] = "legallines.htdocs/index.html";
    SetSysProductModel model = SetSysProductModel_Invalid;
    if (R_SUCCEEDED(setsysInitialize())) {
        setsysGetProductModel(&model);
        setsysExit();
    }
    if (model == SetSysProductModel_Hoag)
        strcat(path, "?no_hdmi=1"); /* as qlaunch: the Lite has no HDMI to name */

    static WebCommonConfig config;
    Result rc = webOfflineCreate(&config, WebDocumentKind_SystemDataPage, kData, path);
    if (R_FAILED(rc)) {
        logging::LogLine("[la] notices rc=0x%X", rc);
        return rc;
    }
    if (hosversionAtLeast(20, 0, 0)) {
        SetDocumentArgs(config.arg, WebDocumentKind_SystemDataPage, WebArgType_SystemDataId, kData, path);
    } else {
        webConfigSetLeftStickMode(&config, WebLeftStickMode_Cursor);
        webConfigSetBootFooterButtonVisible(&config, WebFooterButtonId_Type1, false);
    }

    rc = Start(config.appletid, (s32)config.version, &config.arg, sizeof(config.arg));
    g_fromOptions = false;
    return rc;
}

Result OpenSaveTransfer(u64 tid)
{
    /* Switch 2 opens its settings applet (0x26, 040000000000100E). Switch 1 has none: there the
       transfer is a part of the qlaunch that this replaces. */
    logging::LogLine("[la] no save transfer on this system (%016llX)", (unsigned long long)tid);
    return MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

bool FromOptions()
{
    return g_fromOptions;
}

} // namespace la

extern "C" Result __real_appletHolderStart(AppletHolder *holder);

extern "C" Result __wrap_appletHolderStart(AppletHolder *holder)
{
    const Result rc = appletTakeScreenShotOfOwnLayer(true, AppletCaptureSharedBuffer_CallerApplet);
    if (R_FAILED(rc))
        logging::LogLine("[la] background capture rc=0x%X", rc);
    return __real_appletHolderStart(holder);
}
