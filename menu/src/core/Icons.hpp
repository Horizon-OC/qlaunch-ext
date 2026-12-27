/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */
#pragma once
#include <switch.h>
#include <deko3d.h>
/* Bounded LRU title icon cache (sLaunch-style: fixed capacity, texture reuse,
   per-pass decode budget). Replaces the old fixed 6-entry array. */
constexpr int kIconCacheCap = 48;
constexpr int kIconScaleMax = 192;
constexpr int kHudUser = 0; /* user icon silhouette */
constexpr int kHudCount = 1;
struct IconReq {
    u64 titleId;
    int rowIndex;
};
namespace Icons {
    void Sync(const u64 *titleIds, int *outputSlots, int rowCount, int focusedRow, int maxLoadsPerPass = 2);
    /// @brief A title's icon shrunk to size x size pixels, square corners. The last two are kept.
    /// @return Texture slot, or -1 without an icon.
    int Small(u64 titleId, int size);
    void FreeAll();
    void ResetHud();
    bool InitHudPack(const char *packDir);
    int HudSlot(int hudId);
    struct Entry {
        u64 titleId;
        bool isUsed;
        u64 sequence;
        int textureSlot;
    };
    bool Upload(Entry *iconEntry, const uint8_t *pixelData, int imageWidth, int imageHeight);
    bool UploadPng(const uint8_t *pngData, unsigned pngSize, bool downscale, int *textureSlotOut);
    void Free(Entry *iconEntry);
} /* namespace Icons */
