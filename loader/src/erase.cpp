/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "erase.hpp"
#include "app.hpp"
#include "titles.hpp"
#include <shared/logging.hpp>

namespace {

    /* NsApplicationView::flags */
    constexpr u32 kHasRecord = BIT(4);
    constexpr u32 kDownloading = BIT(5);
    constexpr u32 kGameCard = BIT(6);
    constexpr u32 kCardInserted = BIT(7);
    constexpr u32 kWaitCommit = 0x8104C000;
    constexpr u8 kCommitNeedsSystem = 5; /* low byte of unk_x24 */

    /* IApplicationManagerInterface commands libnx does not have. */
    constexpr u32 kCmdFinishDelete = 4053;
    constexpr u32 kCmdCleanUpAfterDelete = 1313;

    /* bcat:u, which libnx does not have. */
    constexpr u32 kCmdCreateBcatService = 0;
    constexpr u32 kCmdUnregisterTask = 30201;
    constexpr u32 kCmdBlockTask = 30202;
    constexpr u32 kCmdUnblockTask = 30203;

    constexpr int kMaxSaves = 256; /* of one kind; only so that a failing delete cannot loop forever */

    bool View(u64 tid, NsApplicationView &view)
    {
        return !titles::IsVirtual(tid) && R_SUCCEEDED(nsGetApplicationView(&view, &tid, 1));
    }

    /* Find a save of the title. `found` stays false when there is none. */
    Result FindSave(u64 tid, FsSaveDataSpaceId space, FsSaveDataType type, FsSaveDataInfo &out, bool &found)
    {
        found = false;
        FsSaveDataInfoReader reader;
        Result rc = fsOpenSaveDataInfoReader(&reader, space);
        if (R_FAILED(rc))
            return rc;
        FsSaveDataInfo infos[32];
        s64 count = 0;
        while (!found && R_SUCCEEDED(rc = fsSaveDataInfoReaderRead(&reader, infos, 32, &count)) && count > 0) {
            for (s64 i = 0; i < count && !found; i++) {
                if (infos[i].application_id == tid && infos[i].save_data_type == type) {
                    out = infos[i];
                    found = true;
                }
            }
        }
        fsSaveDataInfoReaderClose(&reader);
        return rc;
    }

    bool HasSave(u64 tid, FsSaveDataSpaceId space, FsSaveDataType type)
    {
        FsSaveDataInfo info;
        bool found = false;
        FindSave(tid, space, type, info, found);
        return found;
    }

    bool HasSdCard()
    {
        return R_SUCCEEDED(nsCheckSdCardMountStatus());
    }

    bool HasData(u64 tid, const NsApplicationView &view)
    {
        bool installed = false;
        if (R_SUCCEEDED(nsIsAnyApplicationEntityInstalled(tid, &installed)) && installed)
            return true;
        if (HasSave(tid, FsSaveDataSpaceId_User, FsSaveDataType_Bcat) || HasSave(tid, FsSaveDataSpaceId_User, FsSaveDataType_Cache))
            return true;
        if (HasSdCard() && HasSave(tid, FsSaveDataSpaceId_SdUser, FsSaveDataType_Cache))
            return true;
        return (view.flags & kDownloading) || ((view.flags & kWaitCommit) && (view.unk_x24 & 0xFF) == kCommitNeedsSystem);
    }

    /* The news a title gets in the background. Its task must not write while its storage goes. */
    Result DeleteDeliveryCache(u64 tid, u64 save)
    {
        Service creator{}, bcat{};
        Result rc = smGetService(&creator, "bcat:u");
        if (R_FAILED(rc))
            return rc;
        const u64 pid = 0;
        rc = serviceDispatchIn(&creator, kCmdCreateBcatService, pid,
            .in_send_pid = true, .out_num_objects = 1, .out_objects = &bcat);
        serviceClose(&creator);
        if (R_FAILED(rc))
            return rc;

        rc = serviceDispatchIn(&bcat, kCmdBlockTask, tid);
        if (R_SUCCEEDED(rc)) {
            rc = fsDeleteSaveDataFileSystemBySaveDataSpaceId(FsSaveDataSpaceId_User, save);
            if (R_SUCCEEDED(rc))
                rc = serviceDispatchIn(&bcat, kCmdUnregisterTask, tid);
            const Result unblocked = serviceDispatchIn(&bcat, kCmdUnblockTask, tid);
            if (R_FAILED(unblocked))
                logging::LogLine("[erase] unblock task rc=0x%X", unblocked);
        }
        serviceClose(&bcat);
        return rc;
    }

    Result DeleteSaves(u64 tid, FsSaveDataSpaceId space, FsSaveDataType type)
    {
        for (int i = 0; i < kMaxSaves; i++) {
            FsSaveDataInfo info;
            bool found = false;
            Result rc = FindSave(tid, space, type, info, found);
            if (R_FAILED(rc) || !found)
                return rc;
            rc = type == FsSaveDataType_Bcat ? DeleteDeliveryCache(tid, info.save_data_id)
                                             : nsDeleteSaveData((FsSaveDataSpaceId)info.save_data_space_id, info.save_data_id);
            if (R_FAILED(rc)) {
                logging::LogLine("[erase] %016llX: save of type %d rc=0x%X", (unsigned long long)tid, (int)type, rc);
                return rc;
            }
        }
        return 0;
    }

    void CleanUp()
    {
        Service manager;
        Result rc = nsGetApplicationManagerInterface(&manager);
        if (R_SUCCEEDED(rc)) {
            rc = serviceDispatch(&manager, kCmdFinishDelete);
            serviceDispatch(&manager, kCmdCleanUpAfterDelete); /* qlaunch ignores its result */
            serviceClose(&manager);
        }
        if (R_FAILED(rc))
            logging::LogLine("[erase] clean up rc=0x%X", rc);
    }

} // namespace

namespace erase {

    int InfoOf(u64 tid)
    {
        NsApplicationView view{};
        if (!View(tid, view))
            return -1;
        const bool card = view.flags & kGameCard;
        return (HasData(tid, view) ? Info_Data : 0) | (card && (view.flags & kCardInserted) ? Info_CardInserted : 0)
            | (card && !(view.flags & kHasRecord) ? Info_CardOnly : 0) | (app::KeepsSaves(tid) ? Info_Saves : 0);
    }

    Result Run(u64 tid, bool keepIcon)
    {
        NsApplicationView view{};
        if (!View(tid, view))
            return MAKERESULT(Module_Libnx, LibnxError_NotFound);
        const bool entityOnly = keepIcon && HasData(tid, view);

        Result rc = DeleteSaves(tid, FsSaveDataSpaceId_User, FsSaveDataType_Bcat);
        if (R_SUCCEEDED(rc))
            rc = DeleteSaves(tid, FsSaveDataSpaceId_User, FsSaveDataType_Cache);
        if (R_SUCCEEDED(rc) && HasSdCard())
            rc = DeleteSaves(tid, FsSaveDataSpaceId_SdUser, FsSaveDataType_Cache);
        if (R_FAILED(rc))
            return rc;

        rc = entityOnly ? nsDeleteApplicationEntity(tid) : nsDeleteApplicationCompletely(tid);
        logging::LogLine("[erase] %016llX: %s rc=0x%X", (unsigned long long)tid, entityOnly ? "software" : "everything", rc);
        if (R_SUCCEEDED(rc) && !entityOnly)
            CleanUp();
        return rc;
    }

} // namespace erase
