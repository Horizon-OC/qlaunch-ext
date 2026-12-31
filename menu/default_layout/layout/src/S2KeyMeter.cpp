/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2KeyMeter.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include <math.h>

namespace S2KeyMeter {

    using namespace S2Kit;

    namespace {

        constexpr float kRingWidth = 25.0f; /* the stroke of its three circles' shape records */
        constexpr float kOuter = kRadius + kRingWidth; /* the line is stroked outside the 210 pane */
        constexpr int kRingSide = 232;     /* framebuffer pixels: the ring and its edge */
        constexpr float kTurn = 6.2831853f;
        constexpr float kLabelDrop = 78.0f; /* T_00: its box stands 16 below P_Base's bottom edge */

        int s_track = -1; /* P_Base's whole ring, painted once for every meter */
        bool s_trackPainted = false;

        Curve s_effectAlpha, s_effectScale;

        unsigned char s_ring[kRingSide * kRingSide]; /* one is painted at a time */

        float Clamped(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

        /// @brief How much of a pixel a ring covers, from its outer radius; all in framebuffer pixels.
        float Band(float distance, float outer)
        {
            return Clamped(outer - distance + 0.5f) * Clamped(distance - (outer - kRingWidth / kPx) + 0.5f);
        }

        /// @brief The arc from the top, clockwise, as far as the share held.
        void PaintRing(float share)
        {
            const float middle = (float)kRingSide * 0.5f, end = share * kTurn;
            for (int y = 0; y < kRingSide; y++) {
                for (int x = 0; x < kRingSide; x++) {
                    const float dx = (float)x + 0.5f - middle, dy = (float)y + 0.5f - middle;
                    const float r = sqrtf(dx * dx + dy * dy);
                    float cover = share > 0.0f ? Band(r, kOuter / kPx) : 0.0f;
                    if (cover > 0.0f && share < 1.0f) {
                        float a = atan2f(dx, -dy);
                        a = a < 0.0f ? a + kTurn : a;
                        /* How far inside the arc's two ends, along the ring. */
                        const float inside = a <= end ? fminf(a, end - a) : -fminf(a - end, kTurn - a);
                        cover *= Clamped(inside * r + 0.5f);
                    }
                    s_ring[y * kRingSide + x] = (unsigned char)(cover * 255.0f + 0.5f);
                }
            }
        }

    } // namespace

    void Read(const JxDoc &d, int obj)
    {
        ReadCurve(d, obj, "opacity", s_effectAlpha);
        ReadCurve(d, obj, "scale", s_effectScale);
    }

    void Draw(const MenuHostApi *host, Meter &meter, float x, float y, float share, float burst,
              const char *glyph, int keySize, const char *label, int labelSize,
              Rgb accent, Rgb ink)
    {
        const Box base = Snap(x - kRadius, y - kRadius, kRadius * 2.0f, kRadius * 2.0f);
        const int left = base.x + base.w / 2 - kRingSide / 2, top = base.y + base.h / 2 - kRingSide / 2;
        if (s_track < 0) {
            s_track = host->gfxTexAlloc();
        }
        if (s_track >= 0 && !s_trackPainted) {
            PaintRing(1.0f);
            s_trackPainted = host->gfxTexUploadR8(s_track, s_ring, kRingSide, kRingSide);
        }
        /* P_Effect, under the rest: the same circle again, swelling and fading. */
        const float effect = burst >= 0.0f ? Eval(s_effectAlpha, burst, 0.0f) : 0.0f;
        if (s_trackPainted && effect > 0.0f) {
            const int side = (int)((float)kRingSide * Eval(s_effectScale, burst, 1.0f) + 0.5f);
            const float was = Opacity();
            SetOpacity(was * effect);
            Picture(s_track, base.x + base.w / 2 - side / 2, base.y + base.h / 2 - side / 2, side, side, Col("BgAccent"));
            SetOpacity(was);
        }
        if (s_trackPainted) {
            Picture(s_track, left, top, kRingSide, kRingSide, Col("FgInvalid"));
        }
        if (share > 0.0f && meter.slot < 0) {
            meter.slot = host->gfxTexAlloc();
            meter.share = -1.0f;
        }
        if (share > 0.0f && meter.slot >= 0) {
            bool painted = share == meter.share;
            if (!painted) {
                PaintRing(share);
                painted = host->gfxTexUploadR8(meter.slot, s_ring, kRingSide, kRingSide);
                if (painted) {
                    meter.share = share;
                }
            }
            if (painted) {
                Picture(meter.slot, left, top, kRingSide, kRingSide, accent);
            }
        }
        CentredLines(keySize, glyph, x, y, ink);
        CentredLines(labelSize, label, x, y + kLabelDrop, Col("FgSub"));
    }

    bool Hit(const LayoutTouch &t, float x, float y)
    {
        const float dx = t.x - x, dy = t.y - y;
        return t.phase != kLayoutTouchUp && dx * dx + dy * dy <= kOuter * kOuter;
    }

    void Start(const MenuHostApi *host) { host->sfxPlayLink("LSetKeyMeter", "hold", 1.0f); }

    void Cancel(const MenuHostApi *host)
    {
        /* LSetKeyMeter's hold cue fades over its 5 frames. */
        if (host->sfxStop) {
            host->sfxStop("Set_KeyMeter_Hold", 5);
        }
    }

    void Finish(const MenuHostApi *host) { host->sfxPlayLink("LSetKeyMeter", "finish", 1.0f); }

} /* namespace S2KeyMeter */
