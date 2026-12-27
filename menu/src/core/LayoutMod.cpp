/* qlaunch-ext layout module host (C) 2026 Souldbminer */
/* Licensed under the GPLv2                             */

#include "LayoutMod.hpp"
#include "LayoutApi.hpp"
#include "HostApi.hpp"
#include "Touch.hpp"
#include "Log.hpp"
#include <dlink/dlink.h>
#include <stddef.h>
#include <stdio.h>

static_assert(sizeof(Touch::TouchPoint) == sizeof(LayoutTouch), "Touch frame ABI mismatch");
static_assert(offsetof(Touch::TouchPoint, x) == offsetof(LayoutTouch, x), "Touch frame ABI mismatch");
static_assert(offsetof(Touch::TouchPoint, y) == offsetof(LayoutTouch, y), "Touch frame ABI mismatch");
static_assert(offsetof(Touch::TouchPoint, fingerId) == offsetof(LayoutTouch, fingerId), "Touch frame ABI mismatch");
static_assert(offsetof(Touch::TouchPoint, phase) == offsetof(LayoutTouch, phase), "Touch frame ABI mismatch");

namespace LayoutMod {

    namespace {

        struct Module {
            void *handle;
            decltype(&LayoutDraw) draw;
            decltype(&LayoutInput) input;
            decltype(&LayoutHome) home;
            decltype(&LayoutReturn) comeBack;
            decltype(&LayoutShutdown) shutdown;
            bool ready;
        };

        Module s_module = {};

    } // namespace

    bool Boot(const char *packDir)
    {
        Shutdown();

        char path[256];
        snprintf(path, sizeof(path), "%s/layout.dnro", packDir);
        s_module.handle = dlopen(path, RTLD_LOCAL);

        if (!s_module.handle) {
            Log::Line("[layoutmod] cannot open %s", path);
            return false;
        }

        auto version = (decltype(&LayoutApiVersion))dlsym(s_module.handle, "LayoutApiVersion");

        if (!version || version() != kLayoutApiVersion) {
            Log::Line("[layoutmod] layout.dnro is for another menu version");
            Shutdown();
            return false;
        }

        auto boot = (decltype(&LayoutBoot))dlsym(s_module.handle, "LayoutBoot");
        s_module.draw = (decltype(&LayoutDraw))dlsym(s_module.handle, "LayoutDraw");
        s_module.input = (decltype(&LayoutInput))dlsym(s_module.handle, "LayoutInput");
        s_module.home = (decltype(&LayoutHome))dlsym(s_module.handle, "LayoutHome");
        s_module.comeBack = (decltype(&LayoutReturn))dlsym(s_module.handle, "LayoutReturn");
        s_module.shutdown = (decltype(&LayoutShutdown))dlsym(s_module.handle, "LayoutShutdown");

        if (!boot || !s_module.draw || !s_module.input || !s_module.home || !s_module.comeBack ||
            !s_module.shutdown) {
            Log::Line("[layoutmod] layout.dnro misses entry points");
            Shutdown();
            return false;
        }

        if (boot(HostApi::GetHostApi(), packDir) != 0) {
            Log::Line("[layoutmod] layout boot failed");
            Shutdown();
            return false;
        }

        s_module.ready = true;
        return true;
    }

    void Shutdown()
    {
        if (s_module.ready) {
            s_module.shutdown(HostApi::GetHostApi());
        }

        if (s_module.handle) {
            dlclose(s_module.handle);
        }

        s_module = {};
    }

    void Home()
    {
        if (s_module.ready) {
            s_module.home(HostApi::GetHostApi());
        }
    }

    void Return()
    {
        if (s_module.ready) {
            s_module.comeBack(HostApi::GetHostApi());
        }
    }

    void Draw()
    {
        if (s_module.ready) {
            s_module.draw(HostApi::GetHostApi());
        }
    }

    void Input(u64 buttonsDown, u64 buttonsHeld)
    {
        if (s_module.ready) {
            const Touch::TouchFrame &frame = Touch::Frame();
            s_module.input(HostApi::GetHostApi(), buttonsDown, buttonsHeld,
                           reinterpret_cast<const LayoutTouch *>(frame.points), frame.count);
        }
    }

} /* namespace LayoutMod */
