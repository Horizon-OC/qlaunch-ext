/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "Avatars.hpp"
#include "BoxScale.hpp"
#include "CornerMask.hpp"
#include "Gfx.hpp"
#include "Log.hpp"
#include "Qext.hpp"
#include <switch.h>
#include <string.h>
#include <stdlib.h>

#include "../third_party/stb_image.h"

constexpr int kAvatarMax = 8; /* ACC_USER_LIST_SIZE */

/* 54 framebuffer pixels: the avatar disc on the S2 home. */
constexpr int kAvatarPixels = 54;
/* 180 units: the picture on the user selection. */
constexpr int kPortraitPixels = 120;

namespace Avatars {

    namespace {

        /// @brief All mutable avatar cache state, single global.
        struct AvatarState {
            int avatarCount;
            int textureSlots[kAvatarMax] = { -1, -1, -1, -1, -1, -1, -1, -1 };
            bool slotReady[kAvatarMax];
            AccountUid userIds[kAvatarMax];
            int portraitSlots[kAvatarMax] = { -1, -1, -1, -1, -1, -1, -1, -1 };
            bool portraitReady[kAvatarMax];
            char names[kAvatarMax][sizeof(AccountProfileBase::nickname) + 1];
            s32 userTotal;
            bool hasUserIds;
        };

        static_assert(kAvatarMax == 8, "keep -1 slot init in sync");

        static AvatarState s_state = {};

        /* Users of the running software, in the balloon on its tile. */
        constexpr int kPlayerMax = 4;
        constexpr int kPlayerPixels = 48; /* 75 units at 0.96 */

        struct {
            int count;
            AccountUid users[kPlayerMax];
            int slots[kPlayerMax] = { -1, -1, -1, -1 };
            bool ready[kPlayerMax];
        } s_players;

    } // namespace

    /// @brief Free one avatar's GPU resources.
    /// @param avatarIndex Avatar slot.
    static void FreeOne(int avatarIndex)
    {
        if (s_state.slotReady[avatarIndex]) {
            s_state.slotReady[avatarIndex] = false;
        }

        s_state.portraitReady[avatarIndex] = false;
        Gfx::TexFree(s_state.portraitSlots[avatarIndex]);
        s_state.portraitSlots[avatarIndex] = -1;

        Gfx::TexFree(s_state.textureSlots[avatarIndex]);
        s_state.textureSlots[avatarIndex] = -1;
    }

    /// @brief Load a user's picture, scaled down and cut to a circle.
    /// @param size Texture size.
    /// @param diameter Diameter of the circle in the middle of it.
    /// @param slot Texture slot to fill; allocated when it is negative.
    /// @return False without a picture.
    static bool LoadPicture(const AccountUid &user, int size, float diameter, int &slot)
    {
        const int fileSize = qext_account_image_size(user);
        uint8_t *file = fileSize > 0 ? (uint8_t *)malloc((unsigned)fileSize) : nullptr;
        if (!file) {
            return false;
        }

        int width = 0, height = 0;
        const int bytesRead = qext_account_image(user, file, (unsigned)fileSize);
        uint8_t *pixels = bytesRead > 2 ? stbi_load_from_memory(file, bytesRead, &width, &height, NULL, 4) : nullptr;
        free(file);

        bool loaded = false;
        if (pixels && width >= size && height >= size && width <= 512 && height <= 512) {
            uint8_t *scaled = BoxScale(pixels, width, height, size);
            if (scaled) {
                MaskCorners(scaled, size, size, ((float)size - diameter) * 0.5f, diameter * 0.5f);
                slot = slot < 0 ? Gfx::TexAlloc() : slot;
                loaded = slot >= 0 && Gfx::TexUpload(slot, scaled, size, size, Gfx::TexFormat::RGBA);
                free(scaled);
            }
        }
        if (pixels) {
            stbi_image_free(pixels);
        }
        return loaded;
    }

    /// @brief Refresh cached avatar images from accounts.
    void Refresh()
    {
        AccountUid userIds[kAvatarMax] = {};
        int userTotal = qext_account_list(userIds, kAvatarMax);

        if (userTotal < 0) {
            return;
        }

        /* A nickname can change while the user list stays the same. */
        for (int avatarIndex = 0; avatarIndex < kAvatarMax; avatarIndex++) {
            s_state.names[avatarIndex][0] = '\0';
            if (avatarIndex < userTotal) {
                qext_account_name(userIds[avatarIndex], s_state.names[avatarIndex], sizeof(s_state.names[avatarIndex]));
            }
        }

        if (s_state.hasUserIds && userTotal == s_state.userTotal && memcmp(userIds, s_state.userIds, sizeof(userIds)) == 0) {
            return;
        }

        for (int avatarIndex = 0; avatarIndex < kAvatarMax; avatarIndex++) {
            FreeOne(avatarIndex);
        }

        s_state.avatarCount = 0;

        for (int avatarIndex = 0; avatarIndex < kAvatarMax && avatarIndex < userTotal; avatarIndex++) {
            if (!qext_account_uid_valid(userIds[avatarIndex])) {
                continue;
            }

            s_state.avatarCount++;
            /* The picture is an 80 unit circle: 53 1/3 of these 54 pixels. */
            s_state.slotReady[avatarIndex] = LoadPicture(userIds[avatarIndex], kAvatarPixels, 160.0f / 3.0f,
                                                         s_state.textureSlots[avatarIndex]);
            s_state.portraitReady[avatarIndex] = LoadPicture(userIds[avatarIndex], kPortraitPixels, (float)kPortraitPixels,
                                                             s_state.portraitSlots[avatarIndex]);
        }

        memcpy(s_state.userIds, userIds, sizeof(userIds));
        s_state.userTotal = userTotal;
        s_state.hasUserIds = true;
    }

    /// @brief Look up who plays; the pictures stay for the animation after the software ends.
    void RefreshPlayers()
    {
        AccountUid users[kPlayerMax] = {};
        const int count = qext_game_users(users, kPlayerMax);

        for (int i = 0; i < count; i++) {
            if (!s_players.ready[i] || memcmp(&users[i], &s_players.users[i], sizeof(users[i])) != 0) {
                s_players.users[i] = users[i];
                s_players.ready[i] = LoadPicture(users[i], kPlayerPixels, (float)kPlayerPixels, s_players.slots[i]);
                if (!s_players.ready[i]) {
                    Log::Line("[menu] no picture of player %d", i);
                }
            }
        }
        s_players.count = count;
    }

    int PlayerCount()
    {
        return s_players.count;
    }

    int PlayerSlot(int index)
    {
        return index >= 0 && index < s_players.count && s_players.ready[index] ? s_players.slots[index] : -1;
    }

    /// @brief Number of cached avatars.
    /// @return Avatar count.
    int Count()
    {
        return s_state.avatarCount;
    }

    int Picture(int avatarIndex)
    {
        return avatarIndex >= 0 && avatarIndex < kAvatarMax && s_state.portraitReady[avatarIndex]
            ? s_state.portraitSlots[avatarIndex] : -1;
    }

    const char *Name(int avatarIndex)
    {
        return avatarIndex >= 0 && avatarIndex < kAvatarMax ? s_state.names[avatarIndex] : "";
    }

    /// @brief Look up the icon slot for an avatar.
    /// @param avatarIndex Avatar index.
    /// @return HUD icon slot, or <= 0 when missing.
    int Slot(int avatarIndex)
    {
        if (avatarIndex < 0 || avatarIndex >= kAvatarMax || !s_state.slotReady[avatarIndex]) {
            return -1;
        }

        return s_state.textureSlots[avatarIndex];
    }

} // namespace Avatars
