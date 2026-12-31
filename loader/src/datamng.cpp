/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "datamng.hpp"
#include <shared/logging.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

    constexpr int kMaxRecords = 512, kMaxSaves = 256;

    struct Save { u64 tid, id, size; AccountUid uid; u8 space; };

    /* NsApplicationOccupiedSize, which libnx leaves opaque. */
    struct Occupied { struct Entry { u8 storage; u8 pad[7]; u64 application, patch, addOn; } entries[4]; };
    static_assert(sizeof(Occupied) == sizeof(NsApplicationOccupiedSize));

    /* Save data of users and of the console, which is what stock's Delete Save Data deals in. */
    int ReadSaves(Save *out, int max, u64 only)
    {
        int count = 0;
        const FsSaveDataSpaceId spaces[] = { FsSaveDataSpaceId_User, FsSaveDataSpaceId_SdUser };
        for (const FsSaveDataSpaceId space : spaces) {
            FsSaveDataInfoReader reader;
            if (R_FAILED(fsOpenSaveDataInfoReader(&reader, space)))
                continue;
            FsSaveDataInfo infos[16];
            s64 got = 0;
            while (count < max && R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader, infos, 16, &got)) && got > 0) {
                for (s64 i = 0; i < got && count < max; i++) {
                    const FsSaveDataInfo &info = infos[i];
                    if (info.save_data_type != FsSaveDataType_Account && info.save_data_type != FsSaveDataType_Device)
                        continue;
                    if (!info.application_id || (only && info.application_id != only))
                        continue;
                    out[count++] = { info.application_id, info.save_data_id, info.size, info.uid,
                                     info.save_data_space_id };
                }
            }
            fsSaveDataInfoReaderClose(&reader);
        }
        return count;
    }

    /* Software, update data and add-on content of a title, in the system memory and on the card. */
    struct TitleSizes { u64 part[2][3]; };

    bool Sizes(u64 tid, TitleSizes &out)
    {
        NsApplicationOccupiedSize raw = {};
        out = {};
        if (R_FAILED(nsCalculateApplicationOccupiedSize(tid, &raw)))
            return false;
        Occupied occupied;
        memcpy(&occupied, &raw, sizeof(occupied));
        for (const Occupied::Entry &e : occupied.entries) {
            const int at = e.storage == NcmStorageId_BuiltInUser ? 0 : e.storage == NcmStorageId_SdCard ? 1 : -1;
            if (at < 0)
                continue;
            out.part[at][0] += e.application;
            out.part[at][1] += e.patch;
            out.part[at][2] += e.addOn;
        }
        return true;
    }

    u64 AlbumBytes(CapsAlbumStorage storage)
    {
        CapsAlbumUsage2 usage = {};
        if (R_FAILED(capsaGetAlbumUsage(storage, &usage)))
            return 0;
        u64 all = 0;
        for (const CapsAlbumContentsUsage &u : usage.usages)
            all += u.size > 0 ? (u64)u.size : 0;
        return all;
    }

    /* The meter of one storage. */
    struct Meter { u64 total, free, software, saves, album, other; };

    void Finish(Meter &m)
    {
        const u64 used = m.total > m.free ? m.total - m.free : 0;
        const u64 known = m.software + m.saves + m.album;
        m.other = used > known ? used - known : 0;
    }

    int Storage(char *out, unsigned cap)
    {
        Meter meters[2] = {};
        const NcmStorageId storages[2] = { NcmStorageId_BuiltInUser, NcmStorageId_SdCard };
        const bool card = R_SUCCEEDED(nsCheckSdCardMountStatus());
        for (int i = 0; i < (card ? 2 : 1); i++) {
            s64 total = 0, free = 0;
            if (R_FAILED(nsGetTotalSpaceSize(storages[i], &total)) || R_FAILED(nsGetFreeSpaceSize(storages[i], &free)))
                continue;
            meters[i].total = (u64)total;
            meters[i].free = (u64)free;
        }

        NsApplicationRecord *records = (NsApplicationRecord *)malloc(kMaxRecords * sizeof(NsApplicationRecord));
        s32 count = 0;
        if (records && R_SUCCEEDED(nsListApplicationRecord(records, kMaxRecords, 0, &count))) {
            for (s32 i = 0; i < count; i++) {
                TitleSizes sizes;
                if (!Sizes(records[i].application_id, sizes))
                    continue;
                for (int at = 0; at < 2; at++)
                    meters[at].software += sizes.part[at][0] + sizes.part[at][1] + sizes.part[at][2];
            }
        }
        free(records);

        Save *saves = (Save *)malloc(kMaxSaves * sizeof(Save));
        const int saveCount = saves ? ReadSaves(saves, kMaxSaves, 0) : 0;
        for (int i = 0; i < saveCount; i++)
            meters[saves[i].space == FsSaveDataSpaceId_SdUser ? 1 : 0].saves += saves[i].size;
        free(saves);

        meters[0].album = AlbumBytes(CapsAlbumStorage_Nand);
        if (card)
            meters[1].album = AlbumBytes(CapsAlbumStorage_Sd);

        int length = 0;
        for (Meter &m : meters) {
            if (m.total)
                Finish(m);
            else
                m = {};
            const int n = snprintf(out + length, cap - length, "%llu %llu %llu %llu %llu %llu ",
                                   (unsigned long long)m.total, (unsigned long long)m.free,
                                   (unsigned long long)m.software, (unsigned long long)m.saves,
                                   (unsigned long long)m.album, (unsigned long long)m.other);
            if (n < 0 || (unsigned)(length + n) >= cap)
                return -1;
            length += n;
        }
        return length;
    }

    /* Whole days since the title was last played, -1 when it never was. */
    int DaysSincePlayed(u64 tid)
    {
        PdmPlayStatistics stats = {};
        if (R_FAILED(pdmqryInitialize()))
            return -1;
        const Result rc = pdmqryQueryPlayStatisticsByApplicationId(tid, false, &stats);
        pdmqryExit();
        u64 now = 0;
        if (R_FAILED(rc) || !stats.last_timestamp_user || R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &now)))
            return -1;
        return now > stats.last_timestamp_user ? (int)((now - stats.last_timestamp_user) / 86400) : 0;
    }

    void TitleName(u64 tid, char *out, unsigned cap)
    {
        snprintf(out, cap, "%016llX", (unsigned long long)tid);
        NsApplicationControlData *data = (NsApplicationControlData *)malloc(sizeof(NsApplicationControlData));
        u64 size = 0;
        NacpLanguageEntry *entry = NULL;
        if (data && R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, tid, data,
                                                            sizeof(*data), &size))
            && R_SUCCEEDED(nacpGetLanguageEntry(&data->nacp, &entry)) && entry && entry->name[0])
            snprintf(out, cap, "%.*s", (int)sizeof(entry->name), entry->name);
        free(data);
    }

    int SaveTitles(char *out, unsigned cap)
    {
        Save *saves = (Save *)malloc(kMaxSaves * sizeof(Save));
        if (!saves)
            return -1;
        const int count = ReadSaves(saves, kMaxSaves, 0);
        unsigned length = 0;
        for (int i = 0; i < count; i++) {
            bool seen = false;
            for (int k = 0; k < i && !seen; k++)
                seen = saves[k].tid == saves[i].tid;
            if (seen)
                continue;
            u64 bytes = 0;
            for (int k = i; k < count; k++)
                bytes += saves[k].tid == saves[i].tid ? saves[k].size : 0;
            char name[200];
            TitleName(saves[i].tid, name, sizeof(name));
            const int n = snprintf(out + length, cap - length, "%016llX %llu %s\n",
                                   (unsigned long long)saves[i].tid, (unsigned long long)bytes, name);
            if (n < 0 || length + n >= cap) {
                out[length] = 0; /* what fits */
                break;
            }
            length += n;
        }
        free(saves);
        return (int)length;
    }

    int SaveUsers(u64 tid, char *out, unsigned cap)
    {
        Save saves[32];
        const int count = ReadSaves(saves, 32, tid);
        unsigned length = 0;
        for (int i = 0; i < count; i++) {
            char name[64] = "";
            if (accountUidIsValid(&saves[i].uid)) {
                AccountProfile profile;
                AccountProfileBase base = {};
                if (R_SUCCEEDED(accountGetProfile(&profile, saves[i].uid))) {
                    if (R_SUCCEEDED(accountProfileGet(&profile, NULL, &base)))
                        snprintf(name, sizeof(name), "%.*s", (int)sizeof(base.nickname), base.nickname);
                    accountProfileClose(&profile);
                }
            }
            const int n = snprintf(out + length, cap - length, "%llu %llu %llu %s\n",
                                   (unsigned long long)saves[i].uid.uid[0], (unsigned long long)saves[i].uid.uid[1],
                                   (unsigned long long)saves[i].size, name);
            if (n < 0 || length + n >= cap) {
                out[length] = 0;
                break;
            }
            length += n;
        }
        return (int)length;
    }

    bool DeleteSaves(const char *value)
    {
        char *end = NULL;
        const u64 tid = strtoull(value, &end, 16);
        if (!tid || !end || *end != ' ')
            return false;
        const bool all = strcmp(end + 1, "all") == 0;
        AccountUid uid = {};
        if (!all && sscanf(end + 1, "%lu %lu", &uid.uid[0], &uid.uid[1]) != 2)
            return false;
        Save saves[32];
        const int count = ReadSaves(saves, 32, tid);
        int deleted = 0;
        for (int i = 0; i < count; i++) {
            if (!all && (saves[i].uid.uid[0] != uid.uid[0] || saves[i].uid.uid[1] != uid.uid[1]))
                continue;
            const Result rc = fsDeleteSaveDataFileSystemBySaveDataSpaceId((FsSaveDataSpaceId)saves[i].space, saves[i].id);
            if (R_FAILED(rc)) {
                logging::LogLine("[data] %016llX: delete save rc=0x%X", (unsigned long long)tid, rc);
                return false;
            }
            deleted++;
        }
        return deleted > 0;
    }

    /* ---- moving between the system memory and the card ----
     * As stock's dataErase applet does it (firmware 10.0.0+): IApplicationManagerInterface command 1310, which
     * libnx does not wrap, with memory lent to ns for the copy. It returns an event and an object with the
     * methods of an AsyncResult: 0 the result, 1 cancel, 2 progress. */

    constexpr u32 kCmdMove = 1310, kCmdHasMovableEntity = 1312, kCmdCheckMove = 1314;
    constexpr size_t kMoveMemory = 0x400000;

    enum MoveState { MoveNone, MoveRunning, MoveDone, MoveFailed };

    struct Move {
        MoveState state = MoveNone;
        Service ns = {}, result = {};
        TransferMemory memory = {};
        Event event = {};
        u64 done = 0;
    } s_move;

    void MoveProgress()
    {
        struct { u64 done, total; } progress = {};
        if (R_SUCCEEDED(serviceDispatch(&s_move.result, 2,
                                        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                                        .buffers = { { &progress, sizeof(progress) } })))
            s_move.done = progress.done;
    }

    void MoveRelease()
    {
        eventClose(&s_move.event);
        serviceClose(&s_move.result);
        tmemClose(&s_move.memory);
        serviceClose(&s_move.ns);
        appletSetAutoSleepDisabled(false);
    }

    /* Take what has happened since the last look. */
    void MovePoll()
    {
        if (s_move.state != MoveRunning)
            return;
        MoveProgress();
        if (R_FAILED(eventWait(&s_move.event, 0)))
            return;
        const Result rc = serviceDispatch(&s_move.result, 0);
        if (R_FAILED(rc))
            logging::LogLine("[data] move rc=0x%X", rc);
        s_move.state = R_SUCCEEDED(rc) ? MoveDone : MoveFailed;
        MoveRelease();
    }

    bool StorageOf(const char *word, NcmStorageId &out)
    {
        if (strcmp(word, "sd") == 0)
            out = NcmStorageId_SdCard;
        else if (strcmp(word, "nand") == 0)
            out = NcmStorageId_BuiltInUser;
        else
            return false;
        return true;
    }

    int Movable(const char *value, char *out, unsigned cap)
    {
        char *end = NULL;
        const u64 tid = strtoull(value, &end, 16);
        NcmStorageId to;
        if (!tid || !end || *end != ':' || !StorageOf(end + 1, to) || !hosversionAtLeast(10, 0, 0))
            return -1;
        /* Stock's test (command 8, which libnx offers, fails with 0x210 on these firmwares): 1312 says whether
         * the title has anything to move, and 1314 refuses it with one family of results while it cannot be. */
        u8 has = 0;
        Result asked = 0, checked = 0;
        Service ns = {};
        asked = nsGetApplicationManagerInterface(&ns);
        if (R_SUCCEEDED(asked)) {
            asked = serviceDispatchInOut(&ns, kCmdHasMovableEntity, tid, has);
            checked = serviceDispatchIn(&ns, kCmdCheckMove, tid);
            serviceClose(&ns);
        }
        s64 size = 0;
        u8 from = NcmStorageId_Any;
        const Result estimated = nsEstimateSizeToMove(&from, 1, to, 0, tid, &size);
        logging::LogLine("[data] %016llX to %s: has rc=0x%X %d, check rc=0x%X, size rc=0x%X %lld",
                         (unsigned long long)tid, end + 1, asked, has, checked, estimated, (long long)size);
        const bool refused = ((checked | 0x200) & 0x3FFFFF) == 0x6F610;
        const bool movable = R_SUCCEEDED(asked) && (has & 1) && !refused && R_SUCCEEDED(estimated);
        return snprintf(out, cap, "%d %lld", movable ? 1 : 0, R_SUCCEEDED(estimated) ? (long long)size : 0LL);
    }

    bool MoveStart(const char *value)
    {
        char *end = NULL;
        const u64 tid = strtoull(value, &end, 16);
        NcmStorageId to;
        MovePoll();
        if (s_move.state == MoveRunning || !tid || !end || *end != ' ' || !StorageOf(end + 1, to)
            || !hosversionAtLeast(10, 0, 0))
            return false;

        s_move = {};
        Result rc = nsGetApplicationManagerInterface(&s_move.ns);
        if (R_SUCCEEDED(rc)) {
            rc = tmemCreate(&s_move.memory, kMoveMemory, Perm_None);
            if (R_SUCCEEDED(rc)) {
                /* Stock stops what is still fetching or applying data for the title first. */
                nsCancelApplicationDownload(tid);
                nsCancelApplicationApplyDelta(tid);

                const struct { u8 storage; u8 pad[3]; u32 flags; u64 tid, memorySize; } in = {
                    (u8)to, {}, 0, tid, kMoveMemory
                };
                const u8 from = NcmStorageId_Any;
                Handle event = INVALID_HANDLE;
                rc = serviceDispatchIn(&s_move.ns, kCmdMove, in,
                                       .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
                                       .buffers = { { &from, sizeof(from) } },
                                       .in_num_handles = 1,
                                       .in_handles = { s_move.memory.handle },
                                       .out_num_objects = 1,
                                       .out_objects = &s_move.result,
                                       .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
                                       .out_handles = &event);
                if (R_SUCCEEDED(rc)) {
                    eventLoadRemote(&s_move.event, event, false);
                    appletSetAutoSleepDisabled(true);
                    s_move.state = MoveRunning;
                    return true;
                }
                tmemClose(&s_move.memory);
            }
            serviceClose(&s_move.ns);
        }
        logging::LogLine("[data] %016llX: move start rc=0x%X", (unsigned long long)tid, rc);
        return false;
    }

    bool MoveCancel()
    {
        if (s_move.state != MoveRunning)
            return false;
        serviceDispatch(&s_move.result, 1);
        eventWait(&s_move.event, UINT64_MAX);
        MovePoll();
        return true;
    }

} // namespace

namespace datamng {

    bool Moving()
    {
        MovePoll();
        return s_move.state == MoveRunning;
    }

    int Text(const char *key, char *out, unsigned cap)
    {
        if (strcmp(key, "dataStorage") == 0)
            return Storage(out, cap);
        if (strncmp(key, "dataSize:", 9) == 0) {
            const u64 tid = strtoull(key + 9, NULL, 16);
            TitleSizes sizes;
            if (!Sizes(tid, sizes))
                return -1;
            const u64 *a = sizes.part[0], *b = sizes.part[1];
            return snprintf(out, cap, "%llu %llu %llu %llu %llu %llu %d", (unsigned long long)a[0],
                            (unsigned long long)a[1], (unsigned long long)a[2], (unsigned long long)b[0],
                            (unsigned long long)b[1], (unsigned long long)b[2], DaysSincePlayed(tid));
        }
        if (strcmp(key, "dataSaves") == 0)
            return SaveTitles(out, cap);
        if (strncmp(key, "dataUsers:", 10) == 0)
            return SaveUsers(strtoull(key + 10, NULL, 16), out, cap);
        if (strncmp(key, "dataMovable:", 12) == 0)
            return Movable(key + 12, out, cap);
        if (strcmp(key, "dataMoveState") == 0) {
            MovePoll();
            return snprintf(out, cap, "%d %llu", (int)s_move.state, (unsigned long long)s_move.done);
        }
        return -1;
    }

    bool SetText(const char *key, const char *value)
    {
        if (strcmp(key, "dataMove") == 0)
            return MoveStart(value);
        if (strcmp(key, "dataMoveCancel") == 0)
            return MoveCancel();
        return strcmp(key, "dataDeleteSave") == 0 && DeleteSaves(value);
    }

} // namespace datamng
