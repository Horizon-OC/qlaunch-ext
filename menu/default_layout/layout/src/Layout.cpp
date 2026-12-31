/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "LayoutApi.hpp"
#include "MenuHost.hpp"
#include "S2Dialog.hpp"
#include "S2Download.hpp"
#include "S2Kit.hpp"
#include "S2Options.hpp"
#include "S2Rights.hpp"
#include "S2Scene.hpp"
#include "S2Settings.hpp"
#include "S2Users.hpp"
#include <switch.h>

/* Module exports: the home screen, and the options of a title on top of it, and dialogs over both. */

namespace {
    /* The press that brought the cursor back does nothing else until it is let go of. */
    unsigned long long s_swallowed = 0;
}

extern "C" {

    QLAUNCH_HOOK int LayoutApiVersion(void)
    {
        return kLayoutApiVersion;
    }

    QLAUNCH_HOOK int LayoutBoot(const MenuHostApi *hostApi, const char *packDir)
    {
        if (!hostApi || !S2Scene::Load(packDir)) {
            if (hostApi) {
                hostApi->logText("[layout] cannot load assets/layouts/home.json or its picture");
            }
            return 1;
        }
        if (!S2Options::Load(packDir)) {
            hostApi->logText("[layout] cannot load assets/layouts/options.json or its picture; no software options");
        }
        if (!S2Dialog::Load(packDir)) {
            hostApi->logText("[layout] cannot load assets/layouts/dialogs.json or its picture; no dialogs");
        }
        if (!S2Users::Load(packDir)) {
            hostApi->logText("[layout] cannot load assets/layouts/users.json or its picture; no user selection");
        }
        if (!S2Settings::Load(packDir)) {
            hostApi->logText("[layout] cannot load assets/layouts/settings.json or its picture; no system settings");
        }
        return 0;
    }

    QLAUNCH_HOOK void LayoutDraw(const MenuHostApi *hostApi)
    {
        FrameClock::SetStep(hostApi->frameStep());
        S2Scene::Draw(hostApi, S2Options::IsOpen() || S2Settings::IsOpen(), S2Dialog::IsOpen() || S2Users::IsActive());
        S2Options::Draw(hostApi);
        S2Settings::Draw(hostApi);
        S2Users::Draw(hostApi);
        S2Dialog::Draw(hostApi);
        S2Scene::DrawFade(hostApi);
        S2Kit::FlushCues(hostApi);
    }

    QLAUNCH_HOOK void LayoutInput(const MenuHostApi *hostApi, unsigned long long buttonsDown,
                                  unsigned long long buttonsHeld, const LayoutTouch *touches, int touchCount)
    {
        FrameClock::SetStep(hostApi->frameStep());
        for (int i = 0; touches && i < touchCount; i++) {
            S2Kit::Finger(touches[i]);
        }
        if (buttonsDown != 0 && S2Kit::CursorHidden()) {
            S2Kit::ShowCursor();
            /* A shortcut (B, X, Y, +) still acts; a move or A only shows where the cursor is. */
            s_swallowed |= buttonsDown
                           & (HidNpadButton_A | HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft
                              | HidNpadButton_AnyRight);
        }
        s_swallowed &= buttonsDown | buttonsHeld;
        buttonsDown &= ~s_swallowed;
        buttonsHeld &= ~s_swallowed;
        if (S2Scene::IsLeaving()) {
            S2Scene::StepLeave(hostApi);
        } else if (S2Options::IsActive()) {
            S2Options::Input(hostApi, buttonsDown, buttonsHeld, touches, touchCount);
        } else if (S2Settings::IsActive()) {
            S2Settings::Input(hostApi, buttonsDown, buttonsHeld, touches, touchCount);
        } else if (S2Scene::IsAsking()) { /* this and the next before S2Download, which takes any open dialog */
            S2Scene::Input(hostApi, buttonsDown, buttonsHeld, touches, touchCount);
        } else if (S2Rights::IsActive()) {
            S2Rights::Input(hostApi, buttonsDown, buttonsHeld, touches, touchCount);
        } else if (S2Download::IsActive()) {
            S2Download::Input(hostApi, buttonsDown, buttonsHeld, touches, touchCount);
        } else {
            S2Scene::Input(hostApi, buttonsDown, buttonsHeld, touches, touchCount);
        }
    }

    QLAUNCH_HOOK void LayoutHome(const MenuHostApi *hostApi)
    {
        (void)hostApi;
        S2Scene::PlayHome();
        S2Download::Drop();
        S2Rights::Drop();
        S2Scene::Drop();
        S2Options::Close();
        S2Settings::Close();
        S2Dialog::Drop();
    }

    QLAUNCH_HOOK void LayoutReturn(const MenuHostApi *hostApi)
    {
        S2Scene::Return(hostApi);
    }

    QLAUNCH_HOOK void LayoutShutdown(const MenuHostApi *hostApi)
    {
        S2Users::Unload(hostApi);
        S2Dialog::Unload(hostApi);
        S2Options::Unload(hostApi);
        S2Settings::Unload(hostApi);
        S2Scene::Unload(hostApi);
    }

} /* extern C */
