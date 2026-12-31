/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2DataMng.hpp"
#include "S2Close.hpp"
#include "S2Cursor.hpp"
#include "S2Dialog.hpp"
#include "S2Manage.hpp"
#include "S2Motion.hpp"
#include "S2List.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include "../../../src/third_party/stb_image.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2DataMng {

    using namespace S2Kit;
    using namespace S2Motion;

    namespace {

        constexpr int kMaxEntries = 256, kMaxUsers = 9, kIcons = 10, kIconSide = 86; /* 128 design units */
        constexpr int kNameSize = 32, kCaptionSize = 25, kValueSize = 28, kButtonSize = 32, kSizeSize = 32,
                      kTitleSize = 40, kTotalSize = 48, kUnitSize = 36, kBreakSize = 24, kLegendSize = 26, kSideUnit = 26,
                      kNoneSize = 26, kRowSizeText = 26, kNumberSize = 78;

        /* Stock's frame (DtmBgHeaderGameIcon), in design units. The list column and the panel beside it. */
        constexpr float kListX = 144.0f, kListW = 1000.0f, kDividerX = 1287.0f;
        constexpr float kSideX = 1326.0f, kSideTop = 211.0f, kSideStep = 150.0f; /* from one storage's name to the next */
        constexpr float kTotalRight = 1804.0f, kTotalBottom = 948.0f;
        /* LDtmBtnListData between LCmnHeaderMargin and FooterMarginSlideList. */
        constexpr float kRowH = 176.0f, kListMargin = 64.0f, kIconBox = 128.0f, kTextX = 168.0f, kTextW = 816.0f;
        /* In a row: the middles of the name, the line under it, the storages' amounts and the total. */
        constexpr float kNameY = 49.0f, kPlayedY = 92.0f, kBreakY = 133.0f, kTotalY = 124.0f;
        constexpr float kPairNameY = 69.0f, kPairSizeY = 112.0f; /* without the line between */
        /* DtmManageAppDetail: the version, then buttons with their asides. */
        constexpr float kTop = 32.0f, kVersionH = 38.0f, kVersionGap = 30.0f, kButtonH = 112.0f;
        constexpr float kAsideGap = 12.0f, kAfterAside = 48.0f, kAsideW = 952.0f, kBottom = 64.0f;
        /* DtmDeleteSaveData. */
        constexpr float kUsersTop = 64.0f, kUserH = 128.0f, kUsersMargin = 82.0f;
        /* DtmMoveApp: LDtmBtnMoveMode (its 106 picture and 16) between N_Top and N_Btm, the aside; then the
           LDtmBtnListCheckData rows, and in the panel the meters, P_Arw between them and L_BtnDelete. */
        constexpr float kModeTop = 64.0f, kModeH = 122.0f, kModeAsideGap = 12.0f, kModeTextX = 214.0f;
        constexpr float kModeX = 136.0f, kModeW = 1016.0f, kArrowSide = 80.0f;
        constexpr float kPictureW = 154.0f, kPictureH = 106.0f, kCheckBox = 48.0f, kArrowStep = 80.0f;
        constexpr float kMoveW = 440.0f, kMoveH = 84.0f, kMoveCentre = 854.0f;
        constexpr int kButtonId = 100000, kAsideSize = 25, kListed = 5;

        struct Storage { unsigned long long total, free, software, saves, album, other; };
        Storage s_storage[2];

        struct Entry {
            unsigned long long tid, system, card;
            unsigned long long part[2][3]; /* software, update data, add-ons: system memory, card */
            int index;  /* in the host's title list, or -1 */
            int days;   /* since it was played, or -1 */
            /* After an icon that could not be read or uploaded: how often, and when to try again. */
            unsigned char iconFails;
            unsigned iconRetry;
            /* Moving: by where to, 0 the system memory, 1 the card. */
            bool movable[2], checked;
            unsigned long long moveSize[2];
            char name[96];
        };
        struct User { unsigned long long uid[2], bytes; char name[40]; };

        enum View { ViewList, ViewSoftware, ViewUsers, ViewMode, ViewMove, ViewQuick };
        enum Step { StepIdle, StepRemove, StepClose, StepConfirm, StepDelete, StepNotice,
                    StepMoveAsk, StepMoveStart, StepMoving, StepMoveNotice,
                    StepQuickAsk, StepQuickDelete, StepQuickNotice };

        const MenuHostApi *s_host = NULL;
        S2Document::Style s_style = {};
        S2Document::Area s_area = {};
        S2Cursor s_cursor;
        bool s_saves = false, s_move = false, s_quick = false;
        /* Quick Archive: the row being deleted, and whether its job has been taken. */
        int s_deleting = -1;
        bool s_started = false;
        /* The host's update job (S2Manage's too): delete the software and keep its icon and save data. */
        constexpr int kTaskArchive = 6, kJobRunning = 1, kJobFailed = 4, kHoldList = 2, kInfoData = 1, kInfoCardIn = 2;
        View s_view = ViewList;

        /* Moving: where to, the titles listed, and the one being moved. */
        int s_dest = 1, s_rows[kMaxEntries], s_rowCount = 0;
        bool s_onButton = false;
        int s_moving = -1;
        Frames s_moveFrames = 0;
        unsigned long long s_moveTotal = 0, s_moveBefore = 0;

        char s_pack[192] = "";
        int s_pictures[6] = { -1, -1, -1, -1, -1, -1 };
        bool s_picturesRead = false;

        Entry s_entries[kMaxEntries];
        int s_count = 0, s_at = 0; /* the title whose page is open */
        User s_users[kMaxUsers];
        int s_userCount = 0;
        int s_focus = 0, s_listFocus = 0;

        float s_scroll = 0.0f, s_listScroll = 0.0f, s_dx = 0.0f, s_opacity = 1.0f;
        Motion s_motion = {};
        S2Kit::InOut s_page = {};
        Frames s_viewFrame = 0;
        Frames s_waitFrame = 0; /* runs from when the screen opens */

        S2List::Drag s_drag;   /* a finger on the list */
        S2List::Glide s_glide; /* a held direction over it */

        Step s_step = StepIdle;
        int s_target = 0; /* the user row to delete, -1 for all */

        /* Icons: a few textures, each holding the title last drawn in it. */
        struct Icon { int slot; unsigned long long tid; unsigned used; };
        Icon s_icons[kIcons];
        bool s_iconsReady = false;
        unsigned s_tick = 0; /* loops, not time: one icon load a loop, and which was used last */

        /* ---- what the console has ---- */

        void Size(unsigned long long bytes, char *out, unsigned cap)
        {
            const double mb = (double)bytes / (1024.0 * 1024.0);
            const bool gb = mb >= 1024.0;
            const double v = gb ? mb / 1024.0 : mb;
            snprintf(out, cap, v >= 100.0 ? "%.0f %s" : "%.1f %s", v, gb ? "GB" : "MB");
        }

        const char *Played(int days)
        {
            return days < 0     ? "Not played"
                   : days < 7   ? "Last played less than a week ago"
                   : days < 30  ? "Last played over a week ago"
                   : days < 90  ? "Last played over a month ago"
                   : days < 180 ? "Last played over three months ago"
                   : days < 365 ? "Last played over six months ago"
                                : "Last played over a year ago";
        }

        int TitleIndex(unsigned long long tid)
        {
            const int count = s_host->qextTitleCount();
            for (int i = 0; i < count; i++) {
                if (s_host->qextTitleId(i) == tid) {
                    return i;
                }
            }
            return -1;
        }

        void ReadSoftware()
        {
            s_count = 0;
            const int count = s_host->qextTitleCount();
            for (int i = 0; i < count && s_count < kMaxEntries; i++) {
                Entry e = {};
                e.tid = s_host->qextTitleId(i);
                e.index = i;
                char key[32], text[160];
                snprintf(key, sizeof(key), "dataSize:%016llX", e.tid);
                if (s_host->qextTitleData(e.tid) < 0 || s_host->settingText(key, text, sizeof(text)) <= 0
                    || sscanf(text, "%llu %llu %llu %llu %llu %llu %d", &e.part[0][0], &e.part[0][1], &e.part[0][2],
                              &e.part[1][0], &e.part[1][1], &e.part[1][2], &e.days) != 7) {
                    continue;
                }
                e.system = e.part[0][0] + e.part[0][1] + e.part[0][2];
                e.card = e.part[1][0] + e.part[1][1] + e.part[1][2];
                if (!(e.system + e.card)) {
                    continue;
                }
                if (s_host->qextTitleName(i, e.name, sizeof(e.name)) < 0) {
                    e.name[0] = 0;
                }
                s_entries[s_count++] = e;
            }
        }

        void ReadSaveTitles()
        {
            static char text[24 * 1024];
            s_count = 0;
            if (s_host->settingText("dataSaves", text, sizeof(text)) <= 0) {
                return;
            }
            for (char *line = strtok(text, "\n"); line && s_count < kMaxEntries; line = strtok(NULL, "\n")) {
                Entry e = {};
                int at = 0;
                if (sscanf(line, "%llx %llu %n", &e.tid, &e.system, &at) != 2) {
                    continue;
                }
                e.index = TitleIndex(e.tid);
                if (e.index < 0 || s_host->qextTitleName(e.index, e.name, sizeof(e.name)) < 0) {
                    snprintf(e.name, sizeof(e.name), "%s", line + at);
                }
                s_entries[s_count++] = e;
            }
        }

        void ReadUsers(unsigned long long tid)
        {
            char key[32], text[1024];
            s_userCount = 0;
            snprintf(key, sizeof(key), "dataUsers:%016llX", tid);
            if (s_host->settingText(key, text, sizeof(text)) <= 0) {
                return;
            }
            for (char *line = strtok(text, "\n"); line && s_userCount < kMaxUsers; line = strtok(NULL, "\n")) {
                User u = {};
                int at = 0;
                if (sscanf(line, "%llu %llu %llu %n", &u.uid[0], &u.uid[1], &u.bytes, &at) != 3) {
                    continue;
                }
                snprintf(u.name, sizeof(u.name), "%s", line + at);
                s_users[s_userCount++] = u;
            }
        }

        /* ---- icons ---- */

        /// @return The texture with the title's icon, or -1.
        int IconOf(Entry &e)
        {
            if (!s_iconsReady) {
                for (Icon &icon : s_icons) {
                    icon = { -1, 0, 0 };
                }
                s_iconsReady = true;
            }
            Icon *oldest = &s_icons[0];
            for (Icon &icon : s_icons) {
                if (icon.tid == e.tid && icon.slot >= 0) {
                    icon.used = s_tick;
                    return icon.slot;
                }
                if (icon.used < oldest->used) {
                    oldest = &icon;
                }
            }
            /* One a frame, so that a fast scroll does not stall. */
            static unsigned loaded = 0;
            if (s_tick < e.iconRetry || loaded == s_tick) {
                return -1;
            }
            loaded = s_tick;
            /* Waits longer each time, so that a row that keeps failing leaves the turns to the others. */
            const auto failed = [&e]() {
                e.iconRetry = s_tick + (30u << (e.iconFails < 5 ? e.iconFails++ : 5));
                return -1;
            };
            /* By ID, not by list position: deleted software with save data is not in the list. */
            constexpr unsigned kJpegMax = 0x40000;
            unsigned char *jpeg = (unsigned char *)malloc(kJpegMax);
            int w = 0, h = 0, channels = 0;
            unsigned char *full = NULL;
            if (jpeg) {
                int size = s_host->titleIconById(e.tid, jpeg, kJpegMax);
                if (size <= 0 && e.index >= 0) {
                    size = s_host->qextTitleIcon(e.index, jpeg, kJpegMax); /* a plugin's title */
                }
                if (size > 0) {
                    full = stbi_load_from_memory(jpeg, size, &w, &h, &channels, 4);
                }
            }
            free(jpeg);
            if (!full) {
                return failed();
            }
            static unsigned char small[kIconSide * kIconSide * 4];
            for (int y = 0; y < kIconSide; y++) {
                for (int x = 0; x < kIconSide; x++) {
                    const int x0 = x * w / kIconSide, x1 = (x + 1) * w / kIconSide;
                    const int y0 = y * h / kIconSide, y1 = (y + 1) * h / kIconSide;
                    for (int c = 0; c < 4; c++) {
                        unsigned sum = 0, n = 0;
                        for (int sy = y0; sy < y1; sy++) {
                            for (int sx = x0; sx < x1; sx++) {
                                sum += full[(sy * w + sx) * 4 + c];
                                n++;
                            }
                        }
                        small[(y * kIconSide + x) * 4 + c] = (unsigned char)(n ? sum / n : 0);
                    }
                }
            }
            stbi_image_free(full);
            if (oldest->slot < 0) {
                oldest->slot = s_host->gfxTexAlloc();
            }
            if (oldest->slot < 0 || !s_host->gfxTexUploadRgba(oldest->slot, small, kIconSide, kIconSide)) {
                return failed();
            }
            e.iconFails = 0;
            oldest->tid = e.tid;
            oldest->used = s_tick;
            return oldest->slot;
        }

        /* ---- the rows ---- */

        /// @brief A title's name, cut at its box; the stock scrolling text while moving is set.
        void Name(int size, const char *name, float x, float cy, float box, Rgb c, bool moving)
        {
            const float base = cy + TextDrop(size), width = UiWidth(size, name);
            if (width <= box) {
                UiText(size, name, x, base, c);
                return;
            }
            /* Wait 60 frames, scroll by the width plus 2.6 em, repeat. */
            const float gap = 2.6f * (float)size, speed = 3.0f * logf((float)size / 25.0f + 1.0f);
            const float frame = moving ? fmodf((float)s_cursor.frame, 60.0f + (width + gap) / speed) - 60.0f : 0.0f;
            ScrollText(size, name, x, base, box, frame > 0.0f ? frame * speed : 0.0f, gap, c);
        }

        /// @brief The two screens of rows with check boxes, a button beside them.
        bool Checks() { return s_view == ViewMove || s_view == ViewQuick; }

        const char *const kQuickAside = "Save data for the software won't be deleted. To pick up where you left off, "
                                        "redownload the software.";

        /// @brief The room above the first row: DtmArchiveApp's header there takes two lines.
        float ListTop()
        {
            return s_view == ViewQuick ? Paragraph(kCaptionSize, kQuickAside, 0.0f, 0.0f, kAsideW, {}, false) + 40.0f
                                       : kListMargin;
        }

        int Rows()
        {
            if (s_view == ViewMode) {
                return 2;
            }
            if (Checks()) {
                return s_rowCount; /* the button is beside them */
            }
            if (s_view == ViewSoftware) {
                return 2;
            }
            if (s_view == ViewUsers) {
                return s_userCount + (s_userCount > 1 ? 1 : 0);
            }
            return s_count;
        }

        /// @brief The user a row of the users' page is for; -1: all of them.
        int UserOf(int row) { return row < s_userCount ? row : -1; }

        /* The two buttons of a title's page, each with its aside under it. */
        const char *const kSoftwareText[2] = { "Archive Software", "Delete Software" };
        const char *const kSoftwareAside[2] = {
            "The software will be deleted to free storage space. You can redownload the software by selecting the icon "
            "on the HOME Menu. Remaining user data can be deleted from Manage Save Data / Screenshots and Videos from "
            "within Data Management.",
            "Save data will not be deleted. To use the software again, you will need to redownload it.",
        };

        float AsideHeight(int row)
        {
            return Paragraph(kCaptionSize, kSoftwareAside[row], 0.0f, 0.0f, kAsideW, {}, false);
        }

        /// @brief A row's top in the page, before scrolling. Users come first, then "all of them".
        float Top(int row)
        {
            if (s_view == ViewList || Checks()) {
                return ListTop() + (float)row * kRowH;
            }
            if (s_view == ViewMode) {
                return kModeTop + (float)row * kModeH;
            }
            if (s_view == ViewSoftware) {
                float y = kTop + kVersionH + kVersionGap;
                for (int i = 0; i < row; i++) {
                    y += kButtonH + kAsideGap + AsideHeight(i) + kAfterAside;
                }
                return y;
            }
            return kUsersTop + (float)row * kUserH + (s_userCount > 1 && row == s_userCount ? kUsersMargin : 0.0f);
        }

        float Height()
        {
            return s_view == ViewList || Checks()           ? kRowH
                   : s_view == ViewSoftware                  ? kButtonH
                   : s_view == ViewMode                      ? kModeH
                                                             : kUserH;
        }

        const char *const kMoveAside =
            "You can't move software while it's being played or downloaded, and some data can't be moved at all, like "
            "save data and some updates. Some update data may be saved somewhere other than where the data is moved.";

        float Total()
        {
            const int rows = Rows();
            if (!rows) {
                return 0.0f;
            }
            float below = s_view == ViewSoftware ? kAsideGap + AsideHeight(rows - 1) : 0.0f;
            if (s_view == ViewMode) {
                below = kModeAsideGap + Paragraph(kAsideSize, kMoveAside, 0.0f, 0.0f, kAsideW, {}, false);
            }
            const bool list = s_view == ViewList || Checks();
            return Top(rows - 1) + Height() + below + (list ? kListMargin : kBottom);
        }

        float MaxScroll() { return Total() > s_area.h ? Total() - s_area.h : 0.0f; }
        float Within(float scroll) { return scroll < 0.0f ? 0.0f : scroll > MaxScroll() ? MaxScroll() : scroll; }

        Box RowBox(int row)
        {
            const bool mode = s_view == ViewMode;
            return Snap((mode ? kModeX : kListX) + s_dx, s_area.y + Top(row) - s_scroll, mode ? kModeW : kListW,
                        Height());
        }

        void Show(int row, const Follow &how)
        {
            const float at = s_motion.frame < s_motion.frames ? s_motion.to : s_scroll;
            const float to = row <= 0               ? 0.0f
                             : row == Rows() - 1    ? MaxScroll()
                                                    : S2List::Follow(at, Top(row), Height(), s_area.h, MaxScroll(), &how == &kTouch);
            if (to != at) {
                S2Motion::Start(s_motion, s_scroll, to, how.frames, how.ease);
            }
        }

        void Go(View view, int focus, float scroll)
        {
            s_view = view;
            s_focus = focus < Rows() ? focus : Rows() - 1;
            s_focus = s_focus < 0 ? 0 : s_focus;
            s_scroll = Within(scroll);
            s_motion = {};
            s_cursor.Reset();
            s_viewFrame = 0;
            s_drag.Reset();
            s_glide.Stop();
        }

        /* ---- moving ---- */

        unsigned long long Held(const Entry &e, int storage) { return storage ? e.card : e.system; }

        void ReadMovable()
        {
            ReadSoftware();
            for (int i = 0; i < s_count; i++) {
                Entry &e = s_entries[i];
                for (int to = 0; to < 2; to++) {
                    char key[40], text[64];
                    int movable = 0;
                    snprintf(key, sizeof(key), "dataMovable:%016llX:%s", e.tid, to ? "sd" : "nand");
                    if (s_storage[1].total && Held(e, 1 - to)
                        && s_host->settingText(key, text, sizeof(text)) > 0
                        && sscanf(text, "%d %llu", &movable, &e.moveSize[to]) == 2) {
                        if (e.moveSize[to] > Held(e, 1 - to)) { /* as stock: never more than is there */
                            e.moveSize[to] = Held(e, 1 - to);
                        }
                        e.movable[to] = movable != 0 && e.moveSize[to] != 0;
                    }
                }
            }
        }

        unsigned long long Selected()
        {
            unsigned long long bytes = 0;
            for (int i = 0; i < s_rowCount; i++) {
                const Entry &e = s_entries[s_rows[i]];
                bytes += e.checked ? e.moveSize[s_dest] : 0;
            }
            return bytes;
        }

        int SelectedCount()
        {
            int count = 0;
            for (int i = 0; i < s_rowCount; i++) {
                count += s_entries[s_rows[i]].checked ? 1 : 0;
            }
            return count;
        }

        /// @return Why a title cannot be picked, or NULL.
        const char *Blocked(const Entry &e)
        {
            QextDownload download;
            if (s_view == ViewQuick) { /* what cannot be deleted is not listed */
                return s_host->qextDownloadDetails && s_host->qextDownloadDetails(e.tid, &download) ? "Downloading..."
                                                                                                 : NULL;
            }
            if (s_host->qextGameRunning() && s_host->qextSuspendedTitle() == e.tid) {
                return "Can't move software while it's in use";
            }
            if (s_host->qextDownloadDetails && s_host->qextDownloadDetails(e.tid, &download)) {
                return "Downloading...";
            }
            if (!e.movable[s_dest]) {
                return "No movable data";
            }
            if (!e.checked && e.moveSize[s_dest] + Selected() > s_storage[s_dest].free) {
                return "Not enough free space";
            }
            return NULL;
        }

        bool Offers(int to)
        {
            for (int i = 0; i < s_count; i++) {
                if (s_entries[i].movable[to]) {
                    return true;
                }
            }
            return false;
        }

        /// @brief The page that picks which way to move.
        void ToMode()
        {
            ReadStorage(s_host);
            ReadMovable();
            s_onButton = false;
            Go(ViewMode, s_dest ? 0 : 1, 0.0f);
        }

        void ToMove(int dest)
        {
            s_dest = dest;
            s_rowCount = 0;
            for (int i = 0; i < s_count; i++) {
                s_entries[i].checked = false;
                if (Held(s_entries[i], 1 - dest)) {
                    s_rows[s_rowCount++] = i;
                }
            }
            s_onButton = false;
            Go(ViewMove, 0, 0.0f);
        }

        /// @brief What the checked titles hold in one storage.
        unsigned long long Freed(int storage)
        {
            unsigned long long bytes = 0;
            for (int i = 0; i < s_rowCount; i++) {
                const Entry &e = s_entries[s_rows[i]];
                bytes += e.checked ? Held(e, storage) : 0;
            }
            return bytes;
        }

        /// @brief Quick Archive (DtmArchiveApp): the software that has data here and can be fetched again.
        void ToQuick()
        {
            ReadStorage(s_host);
            ReadSoftware();
            s_rowCount = 0;
            for (int i = 0; i < s_count; i++) {
                const Entry &e = s_entries[i];
                const int data = s_host->qextTitleData(e.tid);
                const bool running = s_host->qextGameRunning() && s_host->qextSuspendedTitle() == e.tid;
                s_entries[i].checked = false;
                if (data >= 0 && (data & kInfoData) && !(data & kInfoCardIn) && !running) {
                    s_rows[s_rowCount++] = i;
                }
            }
            s_onButton = false;
            s_view = ViewQuick;
            Go(ViewQuick, 0, 0.0f);
        }

        void ToList()
        {
            if (s_quick) {
                ToQuick();
                return;
            }
            if (s_move) {
                ToMode();
                return;
            }
            if (s_saves) {
                ReadSaveTitles();
            } else {
                ReadSoftware();
            }
            s_view = ViewList;
            Go(ViewList, s_listFocus, s_listScroll);
        }

        /* ---- asking and deleting ---- */

        void Say(const char *dialog, Step step)
        {
            s_step = S2Dialog::Open(s_host, dialog) ? step : StepIdle;
        }

        void AskMove()
        {
            if (!SelectedCount()) {
                Play("Cmn_Btn_Decide_Invalid");
                return;
            }
            s_cursor.Light(kButtonId);
            Play(s_style.decideClip);
            char text[640];
            int length = snprintf(text, sizeof(text), "The following selected %s will be moved.",
                                  SelectedCount() > 1 ? "titles" : "title"),
                listed = 0;
            for (int i = 0; i < s_rowCount && length < (int)sizeof(text) - 120; i++) {
                const Entry &e = s_entries[s_rows[i]];
                if (e.checked && listed < kListed) {
                    length += snprintf(text + length, sizeof(text) - length, "\n%.80s", e.name);
                    listed++;
                }
            }
            if (SelectedCount() > listed) {
                snprintf(text + length, sizeof(text) - length, "\nand %d more", SelectedCount() - listed);
            }
            S2Dialog::SetMessage(text);
            Say("DataMoveConfirm", StepMoveAsk);
        }

        void AskQuick()
        {
            if (!SelectedCount()) {
                Play("Cmn_Btn_Decide_Invalid");
                return;
            }
            s_cursor.Light(kButtonId);
            Play(s_style.decideClip);
            char text[640];
            int length = snprintf(text, sizeof(text), "Delete the following selected %s to free up space?",
                                  SelectedCount() > 1 ? "titles" : "title"),
                listed = 0;
            for (int i = 0; i < s_rowCount && length < (int)sizeof(text) - 120; i++) {
                const Entry &e = s_entries[s_rows[i]];
                if (e.checked && listed < kListed) {
                    length += snprintf(text + length, sizeof(text) - length, "\n%.80s", e.name);
                    listed++;
                }
            }
            if (SelectedCount() > listed) {
                snprintf(text + length, sizeof(text) - length, "\nand %d more", SelectedCount() - listed);
            }
            S2Dialog::SetMessage(text);
            Say("DataQuickConfirm", StepQuickAsk);
        }

        /// @brief Take the next checked title after s_deleting. @return False when there is none.
        bool NextQuick()
        {
            s_started = false;
            while (++s_deleting < s_rowCount) {
                if (s_entries[s_rows[s_deleting]].checked) {
                    return true;
                }
            }
            return false;
        }

        void QuickOver(const char *dialog)
        {
            s_host->holdTitles(0);
            s_host->refreshTitles();
            S2Dialog::Open(s_host, dialog);
            s_step = StepQuickNotice;
        }

        void StepQuick()
        {
            if (!s_started) {
                /* A job that was cancelled before can need a moment to end. */
                s_started = s_host->qextUpdateStart(s_entries[s_rows[s_deleting]].tid, kTaskArchive) == 0;
                return;
            }
            const int job = s_host->qextUpdateJob();
            if (job == kJobRunning) {
                return;
            }
            if (job == kJobFailed) {
                QuickOver("DataQuickFailed");
            } else if (!NextQuick()) {
                QuickOver("DataQuickDeleted");
            }
        }

        void Check(int row)
        {
            Entry &e = s_entries[s_rows[row]];
            if (!e.checked && Blocked(e)) {
                Play("Cmn_Btn_Decide_Invalid");
                return;
            }
            e.checked = !e.checked;
            s_cursor.Light(row);
            Play(e.checked ? "Cmn_CheckBtn_Check" : "Cmn_CheckBtn_Uncheck");
        }

        void Use(int row)
        {
            if (row < 0 || row >= Rows()) {
                return;
            }
            if (Checks()) {
                Check(row);
                return;
            }
            if (s_view == ViewMode) {
                const int dest = row ? 0 : 1;
                if (!Offers(dest)) {
                    Play("Cmn_Btn_Decide_Invalid");
                    return;
                }
                Play(s_style.decideClip);
                ToMove(dest);
                return;
            }
            s_cursor.Light(row);
            Play(s_style.decideClip);
            if (s_view == ViewList) {
                s_at = row;
                s_listFocus = row;
                s_listScroll = s_scroll;
                if (s_saves) {
                    ReadUsers(s_entries[row].tid);
                }
                s_view = s_saves ? ViewUsers : ViewSoftware;
                Go(s_view, 0, 0.0f);
            } else if (s_view == ViewSoftware) {
                if (S2Manage::StartRemove(s_host, s_entries[s_at].tid, row == 0)) {
                    s_step = StepRemove;
                }
            } else {
                s_target = UserOf(row);
                if (s_host->qextGameRunning() && s_host->qextSuspendedTitle() == s_entries[s_at].tid) {
                    s_step = StepClose;
                    S2Close::Open(s_host);
                } else {
                    Say("DataSaveDelete", StepConfirm);
                }
            }
        }

        /// @brief Start the next picked title after s_moving. @return False when there is none.
        bool NextMove(bool &failed)
        {
            failed = false;
            for (int i = s_moving + 1; i < s_rowCount; i++) {
                const Entry &e = s_entries[s_rows[i]];
                if (!e.checked) {
                    continue;
                }
                char value[40];
                s_moving = i;
                snprintf(value, sizeof(value), "%016llX %s", e.tid, s_dest ? "sd" : "nand");
                failed = !s_host->settingSetText("dataMove", value);
                return !failed;
            }
            return false;
        }

        void MoveOver(const char *dialog)
        {
            S2Dialog::Open(s_host, dialog);
            s_step = StepMoveNotice;
        }

        /// @brief Follow the move that runs: the bar, the time left, and the next title.
        void StepMove(const char *button)
        {
            if (button && strcmp(button, "cancel") == 0) {
                s_host->settingSetText("dataMoveCancel", "1");
                s_step = StepMoveNotice; /* the dialog closes by itself */
                return;
            }
            char text[64];
            int state = 0;
            unsigned long long done = 0;
            if (s_host->settingText("dataMoveState", text, sizeof(text)) <= 0
                || sscanf(text, "%d %llu", &state, &done) != 2 || state == 0 || state == 3) {
                MoveOver("DataMoveFailed");
                return;
            }
            const unsigned long long size = s_entries[s_rows[s_moving]].moveSize[s_dest];
            const unsigned long long moved = s_moveBefore + (state == 2 || done > size ? size : done);
            const double share = s_moveTotal ? (double)moved / (double)s_moveTotal : 0.0;
            /* The time left, once the pace shows: three seconds in. */
            const float frames = ++s_moveFrames;
            const int minutes = frames > 180 && moved ? (int)ceil((1.0 - share) / share * (double)frames / 3600.0) : 0;
            S2Dialog::SetProgress((float)(100.0 * share), minutes ? S2Dialog::StatusTime : S2Dialog::StatusNone, minutes);
            if (state == 2) {
                s_moveBefore += size;
                bool failed = false;
                if (!NextMove(failed)) {
                    MoveOver(failed ? "DataMoveFailed" : "DataMoved");
                }
            }
        }

        bool Delete()
        {
            char value[64];
            if (s_target < 0) {
                snprintf(value, sizeof(value), "%016llX all", s_entries[s_at].tid);
            } else {
                snprintf(value, sizeof(value), "%016llX %llu %llu", s_entries[s_at].tid, s_users[s_target].uid[0],
                         s_users[s_target].uid[1]);
            }
            return s_host->settingSetText("dataDeleteSave", value) != 0;
        }

    } // namespace

    void ReadStorage(const MenuHostApi *host)
    {
        char text[320];
        memset(s_storage, 0, sizeof(s_storage));
        Storage *a = &s_storage[0], *b = &s_storage[1];
        if (host->settingText("dataStorage", text, sizeof(text)) > 0) {
            sscanf(text, "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", &a->total, &a->free,
                   &a->software, &a->saves, &a->album, &a->other, &b->total, &b->free, &b->software, &b->saves,
                   &b->album, &b->other);
        }
    }

    namespace {

        /* A meter hangs from the middle of its storage's name; what follows is measured on captures, and differs
         * by two or three units between the page's meters and the side's. */
        struct MeterShape { float bar, free; };
        constexpr MeterShape kOnPage = { 33.0f, 86.0f }, kAtSide = { 30.0f, 83.0f };

        /// @brief A size with its unit smaller, both on one baseline, ending at `right`.
        void Figure(unsigned long long bytes, float right, float cy, int number, int unit, Rgb c)
        {
            const double gb = (double)bytes / (1024.0 * 1024.0 * 1024.0);
            const bool small = gb < 1.0;
            const double v = small ? gb * 1024.0 : gb;
            char text[24];
            snprintf(text, sizeof(text), v >= 100.0 ? "%.0f" : "%.1f", v);
            const char *name = small ? "MB" : "GB";
            const float base = cy + TextDrop(number), unitLeft = right - UiWidth(unit, name);
            UiText(unit, name, unitLeft, base, c);
            UiText(number, text, unitLeft - 9.0f - UiWidth(number, text), base, c);
        }

        void MeterHead(int storage, float x, float y, Rgb ink)
        {
            UiLine(kValueSize, storage ? "microSD Card" : "System Memory", x + 1.0f, y, ink);
        }

        void MeterData(int storage, float x, float y, const MeterShape &shape, Rgb ink)
        {
            const Storage &s = s_storage[storage];
            const float cy = y + shape.free;
            if (!s.total) {
                const char *none = "Not inserted";
                UiLine(kNoneSize, none, x + (kMeterWidth - UiWidth(kNoneSize, none)) * 0.5f, cy, Col("FgInvalid"));
                return;
            }
            UiLine(kValueSize, "Free Space", x + 1.0f, cy, ink);
            Figure(s.free, x + kMeterWidth - 4.0f, cy, kSizeSize, kSideUnit, ink);
        }

        /* P_MeterBase is an outline with round ends; the fills are cut from one pill inside it (their scissor
         * panes), so only the bar's own ends are round, and P_MeterEdge parts one colour from the next. */
        constexpr int kBarHeight = 14, kBarInset = 3; /* framebuffer: the outline and the clear pixel inside it */

        Box FrameBox(float x, float y, const MeterShape &shape)
        {
            Box b = Snap(x, y + shape.bar, kMeterWidth, 22.0f);
            b.h = kBarHeight; /* the same wherever the bar falls between pixels, so the gap stays even */
            return b;
        }

        void Frame(float x, float y, const MeterShape &shape, Rgb ink)
        {
            const Box b = FrameBox(x, y, shape);
            Nine("bar_rim", b.x, b.y, b.w, b.h, ink);
        }

        /// @return The pixel a share of the storage ends at, inside the outline.
        int At(const Box &frame, double share) { return frame.x + kBarInset + (int)lround(share * (frame.w - 2 * kBarInset)); }

        /// @brief The fill from one share of the storage to another; any share at all shows, as stock's
        /// lowest meter frame does.
        void Segment(float x, float y, const MeterShape &shape, double from, double to, Rgb c)
        {
            const Box f = FrameBox(x, y, shape);
            const int left = At(f, from), right = to > from && At(f, to) <= left ? left + 1 : At(f, to);
            if (right > left) {
                NineSpan("bar_fill", f.x + kBarInset, f.y + kBarInset, f.w - 2 * kBarInset, f.h - 2 * kBarInset,
                         left - f.x - kBarInset, right - f.x - kBarInset, c);
            }
        }

        /// @brief The divider at the end of a fill.
        void Edge(float x, float y, const MeterShape &shape, double share)
        {
            const Box f = FrameBox(x, y, shape);
            if (share > 0.0 && share < 1.0) {
                Fill(At(f, share) - 1, f.y + kBarInset, 1, f.h - 2 * kBarInset, Col("Bg"));
            }
        }

        /// @brief LCmnMeterDataMngSide: what is used, the end of it that is the open title's in the
        /// accent colour, and under it what that is made of.
        /// @return Its height.
        float DrawSide(int storage, float x, float y, unsigned long long mine, const unsigned long long *part,
                       const S2Document::Ink &ink, unsigned long long freed = 0)
        {
            const Storage &s = s_storage[storage];
            MeterHead(storage, x, y, ink.text);
            if (s.total) {
                const unsigned long long used = s.total > s.free ? s.total - s.free : 0;
                const double all = (double)used / (double)s.total;
                const double rest = (double)(used > mine ? used - mine : 0) / (double)s.total;
                Segment(x, y, kAtSide, 0.0, rest, ink.text);
                if (mine) {
                    /* LCmnMeterDataMngSide's "Wait": the back fill breathes, and only the open title's
                     * part of it is left uncovered to show that. */
                    const Curve &wait = *s_style.meterWait;
                    const int loop = (int)LastFrame(wait);
                    SetOpacity(s_opacity * Eval(wait, (float)(loop > 0 ? fmodf(s_waitFrame, (float)loop) : 0.0f), 1.0f));
                    Segment(x, y, kAtSide, rest, all, ink.accent);
                    SetOpacity(s_opacity);
                    Edge(x, y, kAtSide, rest);
                }
            }
            Frame(x, y, kAtSide, ink.text);
            s_storage[storage].free += freed; /* the free space as it would be afterwards */
            MeterData(storage, x, y, kAtSide, ink.text);
            s_storage[storage].free -= freed;
            float h = kSideStep;
            const char *const names[3] = { "Software", "Update Data", "Downloadable Content" };
            for (int i = 0; part && s.total && i < 3; i++) {
                if (!part[i]) {
                    continue;
                }
                char size[24];
                Size(part[i], size, sizeof(size));
                const float cy = y + h - 22.0f;
                UiLine(kRowSizeText, names[i], x + 1.0f, cy, ink.accent);
                UiLine(kRowSizeText, size, x + kMeterWidth - 4.0f - UiWidth(kRowSizeText, size), cy, ink.accent);
                h += 46.0f;
            }
            return h;
        }

    } // namespace

    void DrawMeter(int storage, float x, float y, const S2Document::Ink &ink)
    {
        const Storage &s = s_storage[storage];
        MeterHead(storage, x, y, ink.text);
        MeterData(storage, x, y, kOnPage, ink.text);
        if (!s.total) {
            Frame(x, y, kOnPage, ink.text);
            return;
        }
        const unsigned long long parts[4] = { s.software, s.saves, s.album, s.other };
        const char *const colors[4] = { "SetMeter_00", "SetMeter_01", "SetMeter_02", "SetMeter_03" };
        double ends[4] = {};
        unsigned long long before = 0;
        for (int i = 0; i < 4; i++) {
            const double from = (double)before / (double)s.total;
            before += parts[i];
            ends[i] = (double)before / (double)s.total;
            if (parts[i]) {
                Segment(x, y, kOnPage, from, ends[i], Col(colors[i]));
            }
        }
        for (int i = 0; i < 4; i++) {
            if (parts[i]) {
                Edge(x, y, kOnPage, ends[i]);
            }
        }
        Frame(x, y, kOnPage, ink.text);
    }

    void DrawLegend(float x, float cy, const S2Document::Ink &ink)
    {
        const char *const texts[4] = { "Software Data", "Save Data", "Album Data", "Other" };
        const char *const colors[4] = { "SetMeter_00", "SetMeter_01", "SetMeter_02", "SetMeter_03" };
        for (int i = 0; i < 4; i++) {
            const Box b = Snap(x, cy - 13.0f, 26.0f, 26.0f);
            Fill(b.x, b.y, b.w, b.h, Col(colors[i]));
            UiLine(kLegendSize, texts[i], x + 35.0f, cy, ink.text);
            x += 35.0f + UiWidth(kLegendSize, texts[i]) + 32.0f;
        }
    }

    void SetStyle(const S2Document::Style &style) { s_style = style; }

    void SetPack(const char *packDir)
    {
        snprintf(s_pack, sizeof(s_pack), "%s", packDir);
        s_picturesRead = false;
    }

    void Open(const MenuHostApi *host, S2Document::Area area, const char *name, const S2Kit::InOut &page)
    {
        s_host = host;
        s_area = area;
        s_saves = strcmp(name, "saves") == 0;
        s_move = strcmp(name, "move") == 0;
        s_quick = strcmp(name, "archive") == 0;
        s_dest = 1;
        s_onButton = false;
        s_page = page;
        s_step = StepIdle;
        s_waitFrame = 0;
        s_listFocus = 0;
        s_listScroll = 0.0f;
        ReadStorage(host);
        ToList();
    }

    void Close()
    {
        if (s_step == StepRemove) {
            S2Manage::Drop();
        }
        s_step = StepIdle;
    }

    void Unload(const MenuHostApi *host)
    {
        for (Icon &icon : s_icons) {
            if (s_iconsReady && icon.slot >= 0) {
                host->gfxTexFree(icon.slot);
            }
            icon = { -1, 0, 0 };
        }
        s_iconsReady = false;
        for (int &slot : s_pictures) {
            if (slot >= 0) {
                host->gfxTexFree(slot);
            }
            slot = -1;
        }
        s_picturesRead = false;
    }

    const char *Title()
    {
        if (s_view == ViewMode) {
            return "Move System / microSD Card Data";
        }
        if (s_view == ViewQuick) {
            return "Select software to delete";
        }
        if (s_view == ViewMove) {
            return s_dest ? "Select software to move to the microSD card"
                          : "Select software to move to the system memory";
        }
        return s_saves ? "Delete Save Data" : "Manage Software";
    }

    bool DrawHeader(float x, float y, Rgb ink)
    {
        if (s_view == ViewList || s_view == ViewMode || Checks()) {
            return false;
        }
        Entry &e = s_entries[s_at];
        const Box b = Snap(x, y - 45.0f, 82.0f, 82.0f);
        const int slot = IconOf(e);
        if (slot >= 0) {
            Picture(slot, b.x, b.y, b.w, b.h);
        } else {
            Fill(b.x, b.y, b.w, b.h, Col("FgLine"));
        }
        Name(kTitleSize, e.name, x + 106.0f, y, 1560.0f, ink, true);
        return true;
    }

    namespace {

        /* The stock pictures IconDataMoveTo{Sd,Nand} and their arrows, coverage in the alpha channel. */
        void ReadPictures()
        {
            static const char *const kFiles[6] = { "move_sd",       "move_sd_arw", "move_nand",
                                                  "move_nand_arw", "move_down",   "move_up" };
            if (s_picturesRead) {
                return;
            }
            s_picturesRead = true;
            for (int i = 0; i < 6; i++) {
                char path[256];
                snprintf(path, sizeof(path), "%s/assets/layouts/%s.png", s_pack, kFiles[i]);
                int w = 0, h = 0, channels = 0;
                unsigned char file[24 * 1024];
                size_t size = 0;
                if (FILE *f = fopen(path, "rb")) {
                    size = fread(file, 1, sizeof(file), f);
                    fclose(f);
                }
                unsigned char *pixels = size ? stbi_load_from_memory(file, (int)size, &w, &h, &channels, 4) : NULL;
                if (!pixels) {
                    continue;
                }
                const int slot = s_pictures[i] >= 0 ? s_pictures[i] : s_host->gfxTexAlloc();
                if (slot >= 0 && s_host->gfxTexUploadRgba(slot, pixels, w, h)) {
                    s_pictures[i] = slot;
                }
                stbi_image_free(pixels);
            }
        }

        void DrawMode(const S2Document::Ink &ink)
        {
            ReadPictures();
            const float x = kModeX + s_dx;
            for (int pass = 0; pass < 2; pass++) {
                for (int i = 0; i < 2; i++) {
                    const float y = s_area.y + Top(i) - s_scroll;
                    if (pass) {
                        s_cursor.Over(s_style, RowBox(i), i, s_focus, s_opacity, s_drag.touching);
                        continue;
                    }
                    s_cursor.Base(s_style, RowBox(i), i, s_focus, ink.focus, s_opacity);
                    const int dest = i ? 0 : 1;
                    const bool offers = Offers(dest);
                    const Box b = Snap(x + 36.0f, y + (kModeH - kPictureH) * 0.5f, kPictureW, kPictureH);
                    const int art = dest ? 0 : 2;
                    if (s_pictures[art] >= 0) {
                        Picture(s_pictures[art], b.x, b.y, b.w, b.h, offers ? ink.text : Col("FgInvalid"));
                    }
                    if (s_pictures[art + 1] >= 0) {
                        Picture(s_pictures[art + 1], b.x, b.y, b.w, b.h, offers ? ink.accent : Col("FgInvalid"));
                    }
                    const char *title = dest ? "Move to microSD Card" : "Move to System Memory";
                    const float cy = y + kModeH * 0.5f;
                    UiLine(kNameSize, title, x + kModeTextX, offers ? cy : cy - 20.0f,
                           offers ? ink.text : Col("FgInvalid"));
                    if (!offers) {
                        UiLine(kCaptionSize, "No movable software", x + kModeTextX, cy + 24.0f, ink.sub);
                    }
                    HLine(x + 4.0f, y + kModeH - 1.0f, kModeW - 8.0f, ink.rule);
                }
            }
            Paragraph(kAsideSize, kMoveAside, x + (kModeW - kAsideW) * 0.5f,
                      s_area.y + Top(1) + kModeH + kModeAsideGap - s_scroll, kAsideW, ink.sub, true);
        }

        /// @brief What a title has in each storage, both always shown: a symbol and the size, or "---".
        void Amounts(const Entry &e, float x, float cy, Rgb c, int only = -1)
        {
            static const char *const kSymbols[2] = { "ic_nand", "ic_sd" };
            static const float kWidth[2] = { 44.0f, 16.0f }, kGap[2] = { 10.0f, 14.0f };
            for (int k = 0; k < 2; k++) {
                if (only >= 0 && k != only) {
                    continue;
                }
                const Sprite *symbol = Find(kSymbols[k]);
                if (symbol) {
                    const Box b = Snap(x, cy - 12.0f, kWidth[k], 25.0f);
                    Put(kSymbols[k], c, b.x + (b.w - symbol->w) / 2, b.y + (b.h - symbol->h) / 2);
                }
                x += kWidth[k] + kGap[k];
                char text[24] = "---";
                if (Held(e, k)) {
                    Size(Held(e, k), text, sizeof(text));
                }
                UiLine(kBreakSize, text, x, cy, c);
                x += UiWidth(kBreakSize, text) + 36.0f;
            }
        }

        void DrawChecks(const S2Document::Ink &ink)
        {
            const float x = kListX + s_dx;
            const int focused = s_onButton ? kButtonId : s_focus;
            const float head = s_area.y + kListMargin * 0.5f - s_scroll;
            if (s_view == ViewQuick) {
                if (s_rowCount && s_area.y + 20.0f - s_scroll > s_area.y) {
                    Paragraph(kCaptionSize, kQuickAside, x + 24.0f, s_area.y + 20.0f - s_scroll, kAsideW, ink.sub, true);
                }
            } else if (head > s_area.y) {
                UiLine(kCaptionSize, "Save data and some updates can't be moved.", x + 24.0f, head, ink.sub);
            }
            if (!s_rowCount && s_view == ViewQuick) {
                const float top = s_area.y + s_area.h * 0.35f;
                Paragraph(kValueSize, "No deletable software.", x + (kListW - kAsideW) * 0.5f, top, kAsideW, ink.sub,
                          true, true);
                Paragraph(kCaptionSize,
                          "To manage save data, open the Delete Save Data menu, and to manage screenshots and videos, "
                          "open the Manage Screenshots and Videos menu.",
                          x + (kListW - kAsideW) * 0.5f, top + 80.0f, kAsideW, ink.sub, true, true);
            } else if (!s_rowCount) {
                const char *none = "No software found";
                UiLine(kValueSize, none, x + (kListW - UiWidth(kValueSize, none)) * 0.5f, s_area.y + s_area.h * 0.4f,
                       ink.sub);
            }
            for (int pass = 0; pass < 2; pass++) {
                for (int i = 0; i < s_rowCount; i++) {
                    const float y = s_area.y + Top(i) - s_scroll;
                    if (y + kRowH <= s_area.y || y >= s_area.y + s_area.h) {
                        continue;
                    }
                    if (pass) {
                        s_cursor.Over(s_style, RowBox(i), i, focused, s_opacity, s_drag.touching);
                        continue;
                    }
                    s_cursor.Base(s_style, RowBox(i), i, focused, ink.focus, s_opacity);
                    Entry &e = s_entries[s_rows[i]];
                    const char *blocked = Blocked(e);
                    const Box b = Snap(x + 16.0f, y + (kRowH - kIconBox) * 0.5f, kIconBox, kIconBox);
                    const int slot = IconOf(e);
                    if (slot >= 0) {
                        Picture(slot, b.x, b.y, b.w, b.h);
                    } else {
                        Fill(b.x, b.y, b.w, b.h, ink.rule);
                    }
                    /* Moving shows no "last played": the name and the size sit about the middle. The line between
                       them is only there to say why a title cannot be picked. */
                    const bool pair = s_view == ViewMove && !blocked;
                    Name(kNameSize, e.name, x + kTextX, y + (pair ? kPairNameY : kNameY), 744.0f, ink.text, i == focused);
                    if (!pair) {
                        UiLine(kCaptionSize, blocked ? blocked : Played(e.days), x + kTextX, y + kPlayedY, ink.sub);
                    }
                    Amounts(e, x + kTextX + 2.0f, y + (pair ? kPairSizeY : kBreakY), ink.accent,
                            s_view == ViewMove ? 1 - s_dest : -1);
                    if (!blocked) {
                        const Box c = Snap(x + kListW - 32.0f - kCheckBox, y + (kRowH - kCheckBox) * 0.5f, kCheckBox,
                                           kCheckBox);
                        if (e.checked) {
                            Nine("btn_base", c.x, c.y, c.w, c.h, ink.accent);
                            const Sprite *mark = Find("check_mark");
                            if (mark) {
                                Put("check_mark", { 0.97f, 0.97f, 0.97f }, c.x + (c.w - mark->w) / 2,
                                    c.y + (c.h - mark->h) / 2);
                            }
                        } else {
                            Nine("meter", c.x, c.y, c.w, c.h, ink.sub);
                        }
                    }
                    HLine(x, y + kRowH - 1.0f, kListW, ink.rule);
                }
            }
        }

        Box MoveButton() { return Snap(1564.0f - kMoveW * 0.5f + s_dx, kMoveCentre - kMoveH * 0.5f, kMoveW, kMoveH); }

        /// @brief The panel beside the move screen: the two meters as they would be afterwards.
        void DrawMovePanel(const S2Document::Ink &ink)
        {
            const float x = kSideX + s_dx;
            const bool list = s_view == ViewMove;
            const unsigned long long bytes = list ? Selected() : 0;
            float y = kSideTop;
            for (int k = 0; k < 2; k++) {
                /* What goes: the end of the source's bar, and of the destination's once it is there. */
                const Storage kept = s_storage[k];
                const unsigned long long used = kept.total > kept.free ? kept.total - kept.free : 0;
                unsigned long long mine = s_view == ViewQuick ? Freed(k) : bytes;
                const unsigned long long freed = s_view == ViewQuick ? mine : 0;
                if (s_view == ViewQuick) {
                    mine = mine > used ? used : mine;
                } else if (list && k == s_dest) {
                    s_storage[k].free -= bytes < kept.free ? bytes : kept.free;
                } else if (mine > used) {
                    mine = used;
                }
                y += DrawSide(k, x, y, mine, NULL, ink, freed);
                s_storage[k] = kept;
                if (k == 0 && s_view == ViewQuick) {
                    y += 24.0f; /* A_Meter's gap: no arrow here */
                }
                if (k == 0 && s_view != ViewQuick) {
                    /* P_Arw, turned by "TypeArrow": the way the hovered or chosen move goes. */
                    ReadPictures();
                    const bool down = list ? s_dest == 1 : s_focus == 0;
                    const int art = s_pictures[down ? 4 : 5];
                    if (art >= 0) {
                        const Box a = Snap(1564.0f - kArrowSide * 0.5f + s_dx, y + 6.0f - kArrowSide * 0.5f,
                                           kArrowSide, kArrowSide);
                        Picture(art, a.x, a.y, a.w, a.h, ink.accent);
                    }
                    y += kArrowStep;
                }
            }
            if (!list && s_view != ViewQuick) {
                return;
            }
            const Box b = MoveButton();
            const bool ready = SelectedCount() > 0;
            Shadow("fill_sh", 7, b.x, b.y, b.w, b.h);
            Nine("btn_base", b.x, b.y, b.w, b.h, ready ? ink.accent : Col("BgInvalid"));
            const char *label = s_view == ViewQuick ? "Delete" : "Move";
            UiLine(kButtonSize, label, 1564.0f - UiWidth(kButtonSize, label) * 0.5f + s_dx, kMoveCentre,
                   ready ? Rgb{ 0.97f, 0.97f, 0.97f } : Col("FgInvalid"));
            if (s_onButton) {
                Aim((float)b.x + (float)b.w * 0.5f);
                const float part = s_cursor.Part(*s_style.cursor, kButtonId, kButtonId);
                SetOpacity(s_opacity * part);
                Shadow("btn_line_sh", 11, b.x - 4, b.y - 4, b.w + 8, b.h + 8);
                CursorLine("btn_line", b.x - 4, b.y - 4, b.w + 8, b.h + 8, 11);
                SetOpacity(s_opacity);
            }
        }

    } // namespace

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float opacity, float dx)
    {
        s_host = host;
        s_tick++;
        s_waitFrame++;
        s_cursor.Tick();
        S2Motion::Step(s_motion, s_scroll);
        /* A new view fades in only what is its own, where it is: the list (DtmManageAppList "SceneIn",
         * N_LCnt) or a title's content ("InCnt", S_Scroll). The panel beside it stays. */
        const Curve &in = s_view == ViewList ? *s_style.listIn : *s_style.contentIn;
        const float shown = Clamp01(Eval(in, (float)++s_viewFrame, 1.0f));
        s_dx = dx;
        s_opacity = opacity * shown;
        SetOpacity(s_opacity);

        const int rows = Rows();
        const float x = kListX + s_dx;
        if (s_view == ViewMode) {
            DrawMode(ink);
        } else if (Checks()) {
            DrawChecks(ink);
        } else if (s_view == ViewSoftware) {
            const Entry &e = s_entries[s_at];
            char version[48] = "", text[64] = "";
            if (e.index >= 0 && host->qextTitleVersion(e.index, version, sizeof(version)) > 0) {
                snprintf(text, sizeof(text), "Ver. %s", version);
            }
            const float cy = s_area.y + kTop + kVersionH * 0.5f - s_scroll;
            if (cy > s_area.y) {
                UiLine(kCaptionSize, text, x + 20.0f, cy, ink.sub);
            }
        } else if (s_view == ViewList && !rows) {
            Paragraph(kValueSize,
                      s_saves ? "No save data."
                              : "No software.\nTo manage save data, screenshots, and videos, use the menu options under "
                                "Save Data and Screenshots and Videos.",
                      640.0f - kAsideW * 0.5f + s_dx, s_area.y + s_area.h * 0.4f, kAsideW, ink.sub, true, true);
        }

        const bool moving = s_view == ViewMode || Checks();
        for (int pass = 0; pass < 2; pass++) { /* the cursor over its neighbours' lines */
            for (int i = 0; !moving && i < rows; i++) {
                const float y = s_area.y + Top(i) - s_scroll, cy = y + Height() * 0.5f;
                const float below = s_view == ViewSoftware ? kAsideGap + AsideHeight(i) : 0.0f;
                if (y + Height() + below <= s_area.y || y >= s_area.y + s_area.h) {
                    continue;
                }
                if (pass) {
                    s_cursor.Over(s_style, RowBox(i), i, s_focus, s_opacity, s_drag.touching);
                    continue;
                }
                s_cursor.Base(s_style, RowBox(i), i, s_focus, ink.focus, s_opacity);
                if (s_view == ViewList) {
                    Entry &e = s_entries[i];
                    const Box b = Snap(x + 16.0f, y + (kRowH - kIconBox) * 0.5f, kIconBox, kIconBox);
                    const int slot = IconOf(e);
                    if (slot >= 0) {
                        Picture(slot, b.x, b.y, b.w, b.h);
                    } else {
                        Fill(b.x, b.y, b.w, b.h, ink.rule);
                    }
                    if (s_saves) {
                        char size[40];
                        Size(e.system, size, sizeof(size));
                        /* LDtmBtnListDeleteSaveData: the title and its size. */
                        Name(kNameSize, e.name, x + kTextX, y + 66.0f, kTextW, ink.text, i == s_focus);
                        UiLine(kCaptionSize, size, x + kTextX, y + 111.0f, ink.accent);
                    } else {
                        Name(kNameSize, e.name, x + kTextX, y + kNameY, kTextW, ink.text, i == s_focus);
                        UiLine(kCaptionSize, Played(e.days), x + kTextX, y + kPlayedY, ink.sub);
                        Amounts(e, x + kTextX + 2.0f, y + kBreakY, ink.accent);
                        Figure(e.system + e.card, x + kListW - 16.0f, y + kTotalY, kTotalSize, kUnitSize, ink.accent);
                    }
                } else if (s_view == ViewSoftware) {
                    UiLine(kButtonSize, kSoftwareText[i], x + 36.0f, cy, ink.text);
                    Paragraph(kCaptionSize, kSoftwareAside[i], x + (kListW - kAsideW) * 0.5f,
                              y + Height() + kAsideGap, kAsideW, ink.sub, true);
                } else {
                    const int user = UserOf(i);
                    if (user < 0) {
                        Name(kButtonSize, "Delete Save Data for This Software", x + 36.0f, cy, kListW - 72.0f, ink.text,
                             i == s_focus);
                    } else {
                        /* LDtmBtnDeleteSaveDataUser: the user's picture, the text, the size. */
                        const User &u = s_users[user];
                        const Box b = Snap(x + 32.0f, cy - 40.0f, 80.0f, 80.0f);
                        int picture = -1;
                        for (int k = 0; u.name[0] && k < host->avatarCount(); k++) {
                            if (strcmp(host->avatarName(k), u.name) == 0) {
                                picture = host->avatarPicture(k);
                            }
                        }
                        if (picture >= 0) {
                            Picture(picture, b.x, b.y, b.w, b.h);
                        }
                        char text[96], size[24];
                        if (u.name[0]) {
                            snprintf(text, sizeof(text), "Delete Save Data for %s", u.name);
                        } else {
                            snprintf(text, sizeof(text), "Delete Console Save Data");
                        }
                        Size(u.bytes, size, sizeof(size));
                        const float right = x + kListW - 36.0f, sizeW = UiWidth(kValueSize, size);
                        UiLine(kValueSize, size, right - sizeW, cy, ink.accent);
                        /* The console's own save data has no picture, so no room is left for one. */
                        const float left = x + (u.name[0] ? 146.0f : 36.0f);
                        Name(kNameSize, text, left, cy, right - sizeW - 32.0f - left, ink.text,
                             i == s_focus);
                    }
                }
                HLine(x + 4.0f, y + Height() - 1.0f, kListW - 8.0f, ink.rule);
            }
        }

        /* The panel beside the list: the divider, the two meters, and on a title's page its total. */
        s_opacity = opacity;
        SetOpacity(s_opacity);
        const Box divider = Snap(kDividerX + s_dx, s_area.y + 1.0f, 0.0f, s_area.h - 1.0f);
        Fill((int)floorf((kDividerX + 0.5f + s_dx) / kPx), divider.y, 1, divider.h, ink.rule, 1.0f / kPx);
        const Entry *open = s_view == ViewList || moving ? NULL : &s_entries[s_at];
        const bool parts = s_view == ViewSoftware;
        float y = kSideTop;
        if (moving) {
            DrawMovePanel(ink);
        }
        for (int k = 0; !moving && k < 2; k++) {
            unsigned long long mine = !open ? 0 : parts ? (k ? open->card : open->system) : k ? 0 : open->system;
            /* Manage Software: the share of the title under the cursor. */
            if (s_view == ViewList && !s_saves && s_focus >= 0 && s_focus < s_count) {
                mine = k ? s_entries[s_focus].card : s_entries[s_focus].system;
            }
            y += DrawSide(k, kSideX + s_dx, y, mine, parts ? open->part[k] : NULL, ink);
        }
        if (parts) {
            char size[40];
            Size(open->system + open->card, size, sizeof(size));
            const float width = UiWidth(kNumberSize, size), left = kTotalRight + s_dx - width;
            UiLine(kNumberSize, size, left, kTotalBottom - 48.0f, ink.text);
            UiLine(kSizeSize, "Total", left - 24.0f - UiWidth(kSizeSize, "Total"), kTotalBottom - 34.0f, ink.text);
        }
        if (MaxScroll() > 0.0f) {
            SetOpacity(opacity * shown); /* the indicator belongs to what scrolls */
            /* N_Indicator: 820 high, against the right of the list's half. */
            const float track = 820.0f, bar = track * s_area.h / Total();
            const Box b = Snap(1270.0f + s_dx,
                               s_area.y + (s_area.h - track) * 0.5f + (track - bar) * Clamp01(s_scroll / MaxScroll()), 6.0f,
                               bar);
            Fill(b.x, b.y, b.w, b.h, ink.rule);
            SetOpacity(opacity);
        }
    }

    bool Takes() { return Rows() > 0 || s_view == ViewMove; }

    void Input(const MenuHostApi *host, const S2Document::Pad &pad)
    {
        s_host = host;
        if (const LayoutTouch *down = s_drag.Begin(pad.touches, pad.touchCount, s_motion)) {
            s_glide.Stop();
            s_cursor.touched = -1;
            s_cursor.touchFrame = 0;
            for (int k = 0; k < Rows(); k++) {
                const Box b = RowBox(k);
                if (down->x >= (float)b.x * kPx && down->x < (float)(b.x + b.w) * kPx && down->y >= (float)b.y * kPx
                    && down->y < (float)(b.y + b.h) * kPx) {
                    s_cursor.touched = k;
                    Play(Cue().touch);
                }
            }
        }
        const bool lifted = s_drag.Follow(pad.touches, pad.touchCount, s_scroll, s_motion, MaxScroll());
        if (s_drag.dragged) {
            if (s_cursor.touched >= 0) {
                Play(Cue().untouch);
            }
            s_cursor.touched = -1;
        }
        if (lifted) {
            s_cursor.touchFrame = 0;
        }

        if (Checks()) {
            /* The button is to the right of the list. */
            const auto ask = s_view == ViewQuick ? AskQuick : AskMove;
            if (pad.tapped) {
                const Box b = MoveButton();
                if (pad.x >= (float)b.x * kPx && pad.x < (float)(b.x + b.w) * kPx && pad.y >= (float)b.y * kPx
                    && pad.y < (float)(b.y + b.h) * kPx) {
                    ask();
                    return;
                }
            } else if (s_onButton) {
                if (pad.down & HidNpadButton_A) {
                    ask();
                } else if (pad.down & HidNpadButton_AnyLeft) {
                    if (s_rowCount) {
                        s_onButton = false;
                        s_cursor.Left(kButtonId);
                        Play(s_style.cursorClip);
                    }
                } else if (pad.down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyRight)) {
                    Play("Cmn_Btn_Cursor_Limit");
                }
                return;
            } else if (pad.down & HidNpadButton_AnyRight) {
                s_onButton = true;
                s_cursor.Left(s_focus);
                Play(s_style.cursorClip);
                return;
            }
        }

        if (!pad.tapped && !(pad.down & HidNpadButton_A) && !s_onButton && Rows()) {
            /* A held direction glides over the list; see S2List. */
            int moved = -1, limit = 0;
            const bool glides = s_glide.Run(
                s_focus, pad.down, pad.held, pad.moves, s_scroll, s_motion, s_area.h, MaxScroll(),
                [](int from, int by) { return from + by >= 0 && from + by < Rows() ? from + by : -1; },
                [](int i) { return S2List::Span{ Top(i), Height() }; }, moved, limit);
            if (moved >= 0) {
                s_cursor.Left(s_focus);
                s_focus = moved;
                Play(s_style.repeatClip);
            } else if (limit != 0) {
                s_cursor.Limit(0, limit);
                Play("Cmn_Btn_Cursor_Limit");
            }
            if (glides) {
                return;
            }
        }
        if (pad.tapped) {
            for (int i = 0; !s_drag.dragged && i < Rows(); i++) {
                const Box b = RowBox(i);
                if (pad.x >= (float)b.x * kPx && pad.x < (float)(b.x + b.w) * kPx && pad.y >= (float)b.y * kPx
                    && pad.y < (float)(b.y + b.h) * kPx && pad.y >= s_area.y && pad.y < s_area.y + s_area.h) {
                    if (i != s_focus || s_onButton) {
                        s_cursor.Left(s_onButton ? kButtonId : s_focus);
                        s_focus = i;
                        s_onButton = false;
                    }
                    Use(i);
                    break;
                }
            }
        } else if (pad.down & HidNpadButton_A) {
            Use(s_focus);
        } else if (pad.moves & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
            const bool repeat = !(pad.down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown));
            const int by = (pad.moves & HidNpadButton_AnyUp) ? -1 : 1, to = s_focus + by;
            if (to >= 0 && to < Rows()) {
                s_cursor.Left(s_focus);
                s_focus = to;
                Show(to, repeat ? kRepeat : kPress);
                Play(repeat ? s_style.repeatClip : s_style.cursorClip);
            } else if (!repeat) {
                s_cursor.Limit(0, by);
                Play("Cmn_Btn_Cursor_Limit");
            }
        }
    }

    bool Back()
    {
        if (s_view == ViewList || s_view == ViewMode || s_view == ViewQuick) {
            return false;
        }
        if (s_view == ViewMove) {
            s_onButton = false;
            Go(ViewMode, s_dest ? 0 : 1, 0.0f);
            return true;
        }
        Go(ViewList, s_listFocus, s_listScroll);
        return true;
    }

    bool Working() { return s_step != StepIdle; }

    void Work(const MenuHostApi *host, unsigned long long down, const LayoutTouch *touches, int touchCount)
    {
        s_host = host;
        if (s_step == StepRemove) {
            const S2Manage::Outcome out = S2Manage::Input(host, down, touches, touchCount);
            if (out == S2Manage::Busy) {
                return;
            }
            s_step = StepIdle;
            if (out == S2Manage::Deleted || out == S2Manage::Emptied) {
                host->holdTitles(0);
                host->refreshTitles();
                ReadStorage(host);
                ToList();
            }
            return;
        }
        const char *button = S2Dialog::Input(host, down, touches, touchCount);
        if (s_step == StepQuickAsk && button) {
            if (strcmp(button, "delete") == 0) {
                s_deleting = -1;
                NextQuick();
                host->holdTitles(kHoldList);
                Say("DataDeleting", StepQuickDelete);
            } else {
                s_step = StepIdle;
            }
        } else if (s_step == StepQuickDelete) {
            StepQuick();
        } else if (s_step == StepQuickNotice && !S2Dialog::IsActive()) {
            s_step = StepIdle;
            ToQuick();
        } else if (s_step == StepMoveAsk && button) {
            if (strcmp(button, "move") == 0) {
                S2Dialog::SetProgress(0.0f, S2Dialog::StatusNone, 0);
                s_moveTotal = Selected();
                s_moveBefore = 0;
                s_moveFrames = 0;
                s_moving = -1;
                Say("DataMoving", StepMoveStart);
            } else {
                s_step = StepIdle;
            }
        } else if (s_step == StepMoveStart) {
            bool failed = false;
            if (NextMove(failed)) {
                s_step = StepMoving;
            } else {
                MoveOver("DataMoveFailed");
            }
        } else if (s_step == StepMoving) {
            StepMove(button);
        } else if (s_step == StepMoveNotice && !S2Dialog::IsActive()) {
            s_step = StepIdle;
            ToMode();
        } else if (s_step == StepClose) {
            const S2Close::State state = S2Close::Step(button);
            if (state != S2Close::StateRunning) {
                s_step = StepIdle;
                if (state == S2Close::StateClosed) {
                    Say("DataSaveDelete", StepConfirm);
                }
            }
        } else if (s_step == StepConfirm && button) {
            if (strcmp(button, "delete") == 0) {
                Say("DataSaveDeleting", StepDelete);
            } else {
                s_step = StepIdle;
            }
        } else if (s_step == StepDelete) {
            /* A frame later, so that the dialog is on screen while it works. */
            const bool done = Delete();
            S2Dialog::Open(host, done ? "DataSaveDeleted" : "DataSaveFailed");
            s_step = StepNotice;
        } else if (s_step == StepNotice && !S2Dialog::IsActive()) {
            s_step = StepIdle;
            ReadStorage(host);
            ReadUsers(s_entries[s_at].tid);
            if (s_userCount) {
                Go(ViewUsers, s_focus, s_scroll);
            } else {
                ToList();
            }
        }
    }

} /* namespace S2DataMng */
