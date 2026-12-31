/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "App.hpp"
#include "Gfx.hpp"
#include "Font.hpp"
#include "Icons.hpp"
#include "Theme.hpp"
#include "Frames.hpp"
#include "LayoutMod.hpp"
#include "Packs.hpp"
#include "Touch.hpp"
#include "Clock.hpp"
#include "Sfx.hpp"
#include "PadIcon.hpp"
#include "Avatars.hpp"
#include "Qext.hpp"
#include "Log.hpp"
#include <stdio.h>
#include <stdlib.h>

namespace App {

    namespace {

        struct AppState {
            AppRow rows[kAppMaxTitles];
            int rowCount;
            int sel;
            bool away;     /* software was put in front of the menu */
            int picture = -1; /* texture of the software's last picture */
            bool hasPicture;
            PadState pad;
            bool padReady;
            unsigned tick;
            u64 lastTick;   /* system ticks at the last loop, or 0 */
            double seconds; /* the loop has run for */
            int syncedSel, syncedCount; /* state at the last icon sync */
            int hold;         /* HoldTitles */
            bool missed;      /* a refresh was due while the list was held */
        };

        AppState s_state;

        /// @brief Assign icon textures to all rows, nearest to the selection first.
        void AssignIconSlots()
        {
            static u64 titleIds[kAppMaxTitles];
            static int iconSlots[kAppMaxTitles];

            for (int i = 0; i < s_state.rowCount; i++) {
                titleIds[i] = s_state.rows[i].tid;
                iconSlots[i] = -1;
            }

            Icons::Sync(titleIds, iconSlots, s_state.rowCount, s_state.sel);

            for (int i = 0; i < s_state.rowCount; i++) {
                s_state.rows[i].iconSlot = iconSlots[i];
            }

            s_state.syncedSel = s_state.sel;
            s_state.syncedCount = s_state.rowCount;
        }

        /// @brief Reload the title list in loader order, keeping the selected title selected.
        void Reload()
        {
            const u64 keep = s_state.sel >= 0 && s_state.sel < s_state.rowCount ? s_state.rows[s_state.sel].tid : 0;
            int count = qext_title_count();
            count = count < 0 ? 0 : (count > kAppMaxTitles ? kAppMaxTitles : count);

            int want = -1;
            for (int i = 0; i < count; i++) {
                AppRow &row = s_state.rows[i];
                row.tid = qext_title_id(i);
                row.ejected = qext_title_ejected(i) > 0;
                row.onGameCard = qext_title_gamecard(i) > 0;
                row.mark = qext_title_mark(i);
                row.iconSlot = -1;
                row.name[0] = 0;
                if (qext_title_name(i, row.name, kAppNameMax) < 0 || !row.name[0]) {
                    snprintf(row.name, sizeof(row.name), "Unknown title");
                }
                row.name[kAppNameMax - 1] = 0;
                if (keep != 0 && row.tid == keep && want < 0) {
                    want = i;
                }
            }
            s_state.rowCount = count;

            if (want >= 0) {
                s_state.sel = want;
            } else if (s_state.sel >= count) {
                s_state.sel = count > 0 ? count - 1 : 0;
            }
            if (s_state.sel < 0) {
                s_state.sel = 0;
            }
        }

        /// @brief Follow the system's light or dark setting.
        /* Measure the loop. It runs once a screen refresh, so a time near a panel's rate is that rate:
           the jitter would leave animations a frame short. */
        void StepClock()
        {
            const u64 now = armGetSystemTick();
            float step = s_state.lastTick ? (float)armTicksToNs(now - s_state.lastTick) * (60.0f / 1e9f) : 1.0f;
            s_state.lastTick = now;
            static const float kRates[] = { 0.5f, 2.0f / 3.0f, 1.0f }; /* 120, 90, 60 Hz */
            for (const float rate : kRates) {
                if (step > rate * 0.92f && step < rate * 1.08f) {
                    step = rate;
                }
            }
            /* After a stall, as when software was in front, animations carry on instead of jumping. */
            step = step > 2.0f ? 1.0f : step;
            FrameClock::SetStep(step);
            s_state.seconds += step / 60.0;
        }

        void RefreshTheme()
        {
            if (Theme::Refresh()) {
                Icons::ResetHud(); /* loaded for the other theme */
            }
        }

        void Present()
        {
            Gfx::ResetCounts();
            Font::NewFrame();
            LayoutMod::Draw();

            if (!Gfx::BeginFrame()) {
                return;
            }

            Gfx::DrawColor();

            for (int layer = 0; layer < Gfx::kGfxLayerCount; layer++) {
                Gfx::DrawPanels(layer);
                Gfx::DrawHighlights(layer);
                Gfx::DrawIcons(layer);

                if (layer == (int)Gfx::GfxLayer::Overlay) {
                    Gfx::DrawOverlay();
                }

                Gfx::DrawTextBuf(Font::Slot(kFontBufLatin), kFontBufLatin, layer);
                Gfx::DrawTextBuf(Font::Slot(kFontBufSystem), kFontBufSystem, layer);
                Gfx::DrawTextBuf(Font::Slot(kFontBufIcon), kFontBufIcon, layer);
            }

            Gfx::EndFrame();
        }

        /// @brief Fetch the last picture of the running software, or give its memory back when nothing runs.
        void RefreshPicture()
        {
            constexpr int kWidth = 1280, kHeight = 720;
            constexpr unsigned kSize = kWidth * kHeight * 4;
            const bool had = s_state.hasPicture;
            s_state.hasPicture = false;

            if (qext_game_running()) {
                uint8_t *pixels = (uint8_t *)malloc(kSize);
                if (pixels && R_SUCCEEDED(qext_game_picture(pixels, kSize))) {
                    for (unsigned i = 3; i < kSize; i += 4) {
                        pixels[i] = 0xFF; /* software leaves anything in here */
                    }
                    s_state.picture = s_state.picture < 0 ? Gfx::TexAlloc() : s_state.picture;
                    s_state.hasPicture = s_state.picture >= 0 &&
                                         Gfx::TexUpload(s_state.picture, pixels, kWidth, kHeight, Gfx::TexFormat::RGBA);
                }
                free(pixels);
            } else if (had) {
                /* A freed slot is never used again, so the texture shrinks instead. */
                const uint8_t pixel[4] = {};
                Gfx::TexUpload(s_state.picture, pixel, 1, 1, Gfx::TexFormat::RGBA);
            }
        }

    } // namespace

    bool Boot(NWindow *win)
    {
        Shutdown();

        int fbW = 1280, fbH = 720;
        qext_display_size(&fbW, &fbH);
        Log::Line("[menu] display %dx%d", fbW, fbH);

        if (fbW < 640 || fbH < 360 || fbW > 7680 || fbH > 4320) {
            fbW = 1280;
            fbH = 720;
        }

        if ((unsigned long long)fbW * (unsigned long long)fbH > 1280ULL * 720ULL) {
            Log::Line("[menu] Too much memory, downsizing framebuffer");
            fbW = 1280;
            fbH = 720;
        }

        if (!Gfx::Init(win, fbW, fbH)) {
            return false;
        }

        char packDir[192] = { 0 };

        if (!Packs::Resolve(packDir, sizeof(packDir)) || !Font::Init(packDir)) {
            Shutdown();
            return false;
        }

        logging::LogLine("[menu] build %s %s", __DATE__, __TIME__);
        Theme::Refresh();
        Icons::InitHudPack(packDir);

        if (!LayoutMod::Boot(packDir)) {
            Shutdown();
            return false;
        }

        Sfx::Init(packDir);

        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&s_state.pad);
        s_state.padReady = true;
        Touch::Init();

        Clock::Tick();
        Avatars::Refresh();

        s_state.sel = 0;
        s_state.tick = 0;
        s_state.lastTick = 0;
        s_state.seconds = 0.0;
        s_state.away = false;
        s_state.hold = 0;
        s_state.missed = false;
        s_state.syncedSel = s_state.syncedCount = -1;
        qext_refresh_titles();
        Reload();
        return true;
    }

    void Shutdown()
    {
        s_state.padReady = false;
        LayoutMod::Shutdown();
        Sfx::Shutdown();
        Icons::FreeAll();
        Font::Shutdown();
        Gfx::Destroy();
    }

    void HoldTitles(int mode)
    {
        s_state.hold = mode;
    }

    void RefreshTitles()
    {
        s_state.missed = s_state.hold != 0;
        if (s_state.missed) {
            return;
        }
        qext_refresh_titles();
        Reload();
        AssignIconSlots();
    }

    bool Activate()
    {
        if (s_state.sel < 0 || s_state.sel >= s_state.rowCount) {
            return false;
        }

        const AppRow &row = s_state.rows[s_state.sel];
        const bool running = qext_game_running() != 0;

        /* The layout closes other software first. */
        if (row.ejected || qext_game_has_foreground() || (running && qext_suspended_title() != row.tid)) {
            return false;
        }

        Sfx::Finish(); /* nothing is mixed while the software is in front */

        if (R_FAILED(running ? qext_resume_game() : qext_launch_title(row.tid))) {
            if (running) {
                qext_terminate_game();
            }
            return false;
        }

        s_state.away = true;
        return true;
    }

    int Picture()
    {
        return s_state.hasPicture ? s_state.picture : -1;
    }

    void Loop()
    {
        if (!s_state.padReady) {
            return;
        }

        StepClock();
        padUpdate(&s_state.pad);
        const u64 buttonsDown = padGetButtonsDown(&s_state.pad);
        const u64 buttonsHeld = padGetButtons(&s_state.pad);
        Touch::Poll();
        PadIcon::Tick();

        LayoutMod::Input(buttonsDown, buttonsHeld);

        s_state.tick++;

        /* Moving the selection moves the icon budget; the periodic pass fills in the rest. */
        if (s_state.sel != s_state.syncedSel || s_state.rowCount != s_state.syncedCount || s_state.tick % 4u == 0) {
            AssignIconSlots();
        }

        if (s_state.tick % 60u == 0) {
            Clock::Tick();
        }

        if (s_state.hold == 0 && (qext_titles_changed() || s_state.missed)) {
            RefreshTitles();
        }

        Present();
        Sfx::Tick();
    }

    void OnOpen()
    {
        RefreshTheme();
        RefreshTitles();
        Avatars::Refresh();

        if (qext_game_running()) {
            Avatars::RefreshPlayers();
        }

        if (s_state.away) {
            s_state.away = false;
            RefreshPicture();
            LayoutMod::Return();
        } else if (s_state.hasPicture && !qext_game_running()) {
            RefreshPicture();
        }
    }

    void OnReload()
    {
        RefreshTheme();
        RefreshTitles();
    }

    void OnHome()
    {
        if (s_state.hold == 2) {
            return;
        }
        LayoutMod::Home();
        s_state.sel = 0;
    }

    void OnPower()
    {
    }

    int RowCount()
    {
        return s_state.rowCount;
    }

    const AppRow &Row(int index)
    {
        if (index >= s_state.rowCount) {
            index = s_state.rowCount - 1;
        }

        return s_state.rows[index < 0 ? 0 : index];
    }

    int Sel()
    {
        return s_state.sel;
    }

    void SetSel(int index)
    {
        s_state.sel = index;
    }

    float Time()
    {
        return (float)s_state.seconds;
    }

} /* namespace App */
