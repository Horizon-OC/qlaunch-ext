/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "PadIcon.hpp"
#include <switch.h>

namespace PadIcon {

    namespace {

        /// @brief All mutable pad icon state, single global.
        struct PadIconState {
            unsigned glyphCodepoint;
            unsigned tickCount;
            bool isReady;
        };

        static PadIconState s_state = { 0xE122, 0, false };

    } // namespace

    /// @brief Poll the controller style set and cache glyph + color.
    static void Refresh()
    {
        u32 styleSet = hidGetNpadStyleSet(HidNpadIdType_No1);

        if (styleSet == 0) {
            styleSet = hidGetNpadStyleSet(HidNpadIdType_Handheld);
        }

        unsigned glyphCodepoint = 0xE122;

        if (styleSet & HidNpadStyleTag_NpadHandheld) {
            glyphCodepoint = 0xE121;
        } else if (styleSet & HidNpadStyleTag_NpadJoyDual) {
            glyphCodepoint = 0xE122;
        } else if (styleSet & HidNpadStyleTag_NpadJoyLeft) {
            glyphCodepoint = (styleSet & HidNpadStyleTag_NpadJoyRight) ? 0xE122 : 0xE123;
        } else if (styleSet & HidNpadStyleTag_NpadJoyRight) {
            glyphCodepoint = 0xE124;
        } else if (styleSet & HidNpadStyleTag_NpadFullKey) {
            glyphCodepoint = 0xE12C;
        } else if (styleSet & HidNpadStyleTag_NpadGc) {
            glyphCodepoint = 0xE12C; /* No GC font */
        } else if (styleSet & HidNpadStyleTag_NpadPalma) {
            glyphCodepoint = 0xE122; /* No ball font */
        } else if (styleSet & HidNpadStyleTag_NpadLark) {
            glyphCodepoint = 0xE127;
        } else if (styleSet & HidNpadStyleTag_NpadHandheldLark) {
            glyphCodepoint = 0xE127;
        } else if (styleSet & HidNpadStyleTag_NpadLucia) {
            glyphCodepoint = 0xE128;
        } else if (styleSet & HidNpadStyleTag_NpadLagon) {
            glyphCodepoint = 0xE12C; /* No N64 glyph */
        } else if (styleSet & HidNpadStyleTag_NpadLager) {
            glyphCodepoint = 0xE129;
        } else if (styleSet & (HidNpadStyleTag_NpadSystemExt | HidNpadStyleTag_NpadSystem)) {
            glyphCodepoint = 0xE12C;
        } else if (styleSet == 0) {
            glyphCodepoint = 0xE122;
        }

        s_state.glyphCodepoint = glyphCodepoint;
        s_state.isReady = true;
    }

    /// @brief Poll connected styles into the cached pad icon.
    void Tick()
    {
        /* Poll colors slowly. */
        s_state.tickCount++;

        if (!s_state.isReady || (s_state.tickCount % 30) == 1) {
            Refresh();
        }
    }

    /// @brief Give the glyph for the current controller type.
    /// @return Glyph codepoint.
    unsigned Glyph()
    {
        if (!s_state.isReady) {
            Refresh();
        }

        return s_state.glyphCodepoint;
    }

} // namespace PadIcon
