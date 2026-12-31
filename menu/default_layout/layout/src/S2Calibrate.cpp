/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Calibrate.hpp"
#include "S2Dialog.hpp"
#include "S2KeyMeter.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include "../../../src/third_party/stb_image.h"
#include "../../../../shared/calibration_ops.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2Calibrate {

    using namespace S2Kit;

    namespace {

        /* Results of the calibration calls (module and description). */
        enum : int {
            kRcDisconnected = 0x142ca,
            kRcDisconnected2 = 0x642ca,
            kRcNotSupported = 0x144ca,
            kRcWrongMove = 0x146ca,
            kRcSensorLost = 0x156ca,
            kRcNotStill = 0x15cca,
            kRcNotLevel = 0x15eca,
            kRcMask = 0x3fffff,
        };

        /* Stock's screens: the stick's three and the wait of a reset, the motion ones. */
        enum Step {
            StepStickTop, StepStickCheck, StepStickTurn, StepStickReset,
            StepSensorTop, StepSensorHold, StepSensorSettle, StepSensorRest, StepSensorMeasure,
        };

        /* Stock's numbers. */
        constexpr int kPickTilt = 16000;   /* how far a stick has to move from where it was */
        constexpr int kPickFrames = 60;    /* and for how long, to pick it */
        constexpr int kResetFrames = 60;   /* the least a reset's dialog stays up */
        constexpr float kRim = 127.0f / 128.0f; /* from here the check screen's circle lights */
        constexpr int kMaxPads = 16;

        /* The pictures, each a file of its own: the settings atlas has no room for them. */
        enum Picture_ {
            PicBase, PicBaseEdge, PicTop, PicTopEdge, PicArrow, PicArrowLine, PicWedge,
            PicPinCross, PicPinDot, PicRoundR, PicRoundL, PicCheck, PicJoy, PicJoyEdge, PicPro, PicProEdge,
            PicConsole, PicConsoleEdge, PicCount,
        };

        const char *const kFiles[PicCount] = {
            "illust_cal_stickbtm", "illust_cal_stickbtm_edge", "illust_cal_sticktop", "illust_cal_sticktop_edge",
            "cal_arrow_l",    "cal_arrow_line", "cal_wedge",      "cal_pin_cross",  "cal_pin_dot",   "cal_round_r",
            "cal_round_l",    "cal_check",      "illust_cal_joy", "illust_cal_joy_edge", "illust_cal_pro",
            "illust_cal_pro_edge", "illust_cal_console", "illust_cal_console_edge",
        };

        /* The graphs, painted at the size they are drawn so that no line is resampled. */
        enum Graph_ { GraphRings, GraphCross, GraphCheckRing, GraphCheckRim, GraphCheckCross, GraphCount };

        /* The calibration graph's animations, from stock's layout animations (frames at 60 a second). */
        enum Anim_ {
            AnimLit, AnimTilt, AnimStep, AnimCheckIn, AnimArrowOut, AnimCrossOut, AnimCheckScale, AnimCheckOut,
            AnimExplainRise, AnimExplainOut, AnimTurnExplainIn, AnimTurnIn, AnimRoundScale, AnimRoundTurn, AnimRoundIn,
            AnimChange,
            AnimCount,
        };

        const char *const kAnims[AnimCount] = {
            "lit",        "tiltLoop",    "step",       "checkIn",       "arrowOut",      "crossOut",
            "checkScale", "checkOut",    "explainRise", "explainOut",   "turnExplainIn", "turnIn",
            "roundScale", "roundTurn",   "roundIn",
            "change",
        };

        constexpr int kTiltLoop = 600, kStepFrames = 18, kTurnFrames = 32, kLitFrames = 3;

        struct PictureSlot {
            int slot, w, h;
        };

        struct Config {
            char tilt[96], check[192], checkText[512], checkKey[192], calibrate[32], reset[48];
            char toward[160], release[24], turn[24], circle[160];
            char hold[160], holdKey[16], place[256], flat[160];
            Curve anim[AnimCount];
            char minusKey[8], plusKey[8];
            int settleFrames, holdFrames;
        } s_configs[3]; /* the stick screens', the console's and the controllers' */

        bool s_motion = false;

        const MenuHostApi *s_host = NULL;
        char s_pack[192];
        PictureSlot s_pictures[PicCount];
        bool s_picturesRead = false;
        int s_graphs[GraphCount] = { -1, -1, -1, -1, -1 };

        Step s_step = StepStickTop;
        int s_stick = 0;             /* the stick being calibrated, of the picked controller */
        /* The calibration screen, as stock holds it: 0 to 7 for each tilt and its release, 8 the circles. */
        int s_ui = 0;
        int s_done = -1;
        Frames s_doneFrame = 0; /* the step's animation playing: the tilt it finished, or none */
        bool s_lit = false;               /* tilted far enough, or all the way round */
        Frames s_litFrame = 0;
        int s_zone = 0;                   /* the check screen's stick: 0 at rest, 1 inside, 2 at the edge */
        Frames s_centerFrame = 0, s_rimFrame = 0, s_pinFrame = 0, s_tiltFrame = 0;
        float s_x = 0.0f, s_y = 0.0f;
        int s_count = -1;            /* controllers, when their sticks' places were taken */
        int s_start[kMaxPads][2][2]; /* where each stick was then */
        int s_candidate = -1, s_which = 0;
        Frames s_frames = 0;
        bool s_console = false;
        S2KeyMeter::Meter s_meters[2]; /* under - and under + */
        int s_keys = 0;
        Frames s_taken = -1;  /* which of the two are held; frames since the hold was taken */
        Frames s_changeFrame = 0, s_loadFrame = 0; /* since leaving the meters; since measuring began */
        Frames s_spin = 0;
        constexpr int kBurstFrames = 24;
        bool s_release = false;      /* - or + has to be let go before it counts again */
        char s_asked[40];            /* the dialog waiting for its answer */

        int Call(int op, int pad, int arg, int *a = NULL, int *b = NULL)
        {
            int out[2] = { 0, 0 };
            const int rc = s_host->calibrate ? s_host->calibrate(op, pad, arg, out) : -1;
            if (a) {
                *a = out[0];
            }
            if (b) {
                *b = out[1];
            }
            return rc;
        }

        void Ask(const char *dialog)
        {
            if (S2Dialog::Open(s_host, dialog)) {
                snprintf(s_asked, sizeof(s_asked), "%s", dialog);
            }
        }

        void ReadPictures()
        {
            if (s_picturesRead) {
                return;
            }
            s_picturesRead = true;
            for (int i = 0; i < PicCount; i++) {
                char path[256];
                snprintf(path, sizeof(path), "%s/assets/layouts/%s.png", s_pack, kFiles[i]);
                static unsigned char file[96 * 1024];
                size_t size = 0;
                if (FILE *f = fopen(path, "rb")) {
                    size = fread(file, 1, sizeof(file), f);
                    fclose(f);
                }
                int w = 0, h = 0, channels = 0;
                unsigned char *pixels = size ? stbi_load_from_memory(file, (int)size, &w, &h, &channels, 4) : NULL;
                if (!pixels) {
                    continue;
                }
                const int slot = s_pictures[i].slot >= 0 ? s_pictures[i].slot : s_host->gfxTexAlloc();
                if (slot >= 0 && s_host->gfxTexUploadRgba(slot, pixels, w, h)) {
                    s_pictures[i] = { slot, w, h };
                }
                stbi_image_free(pixels);
            }
        }

        /// @brief A picture at its own size, centred on a design point.
        void Put(int picture, float x, float y, Rgb tint)
        {
            const PictureSlot &p = s_pictures[picture];
            if (p.slot < 0 || p.w <= 0) {
                return;
            }
            const Box b = Snap(x, y, 0.0f, 0.0f);
            Picture(p.slot, b.x - p.w / 2, b.y - p.h / 2, p.w, p.h, tint);
        }

        float Anim(int which, float frame, float end)
        {
            return Eval(s_configs[0].anim[which], frame, end);
        }

        void Step_(Frames &frame, bool on)
        {
            const float to = frame + (on ? FrameClock::Step() : -FrameClock::Step());
            frame = to < 0.0f ? 0.0f : to > kLitFrames ? (float)kLitFrames : to;
        }

        /// @brief A picture centred on a design point, scaled, faded and turned about a pivot.
        void PutTurned(int picture, float x, float y, Rgb tint, float alpha, float degrees, float pivotX, float pivotY,
                       float scale = 1.0f)
        {
            const PictureSlot &p = s_pictures[picture];
            if (p.slot < 0 || p.w <= 0 || alpha <= 0.0f) {
                return;
            }
            const Box b = Snap(x, y, 0.0f, 0.0f), pivot = Snap(pivotX, pivotY, 0.0f, 0.0f);
            const int w = (int)((float)p.w * scale + 0.5f), h = (int)((float)p.h * scale + 0.5f);
            const float before = Opacity();
            SetOpacity(before * alpha);
            PictureTurned(p.slot, b.x - w / 2, b.y - h / 2, w, h, tint, degrees, (float)pivot.x, (float)pivot.y);
            SetOpacity(before);
        }

        /// @brief Lines centred on x, the block centred on y.
        void Lines(int size, const char *text, float x, float y, Rgb ink, float alpha = 1.0f)
        {
            if (alpha <= 0.0f) {
                return;
            }
            const float before = Opacity();
            SetOpacity(before * alpha);
            CentredLines(size, text, x, y, ink);
            SetOpacity(before);
        }

        /// @brief Rings {diameter, strength} of one line width, and a cross, in design units.
        void Graph(int which, float x, float y, Rgb ink, float alpha)
        {
            struct Ring { float across, strength; };
            static const Ring kRings[5] = { { 60.0f, 180.0f }, { 150.0f, 128.0f }, { 240.0f, 96.0f },
                                            { 330.0f, 64.0f }, { 420.0f, 32.0f } };
            static const Ring kCheck[1] = { { 396.0f, 255.0f } };
            const Ring *rings = which == GraphRings ? kRings : kCheck;
            const int count = which == GraphRings ? 5 : which == GraphCheckRing || which == GraphCheckRim ? 1 : 0;
            const float width = which == GraphRings ? 2.25f : which == GraphCheckRim ? 3.9f : 3.0f;
            const float reach = which == GraphCross ? 233.0f : which == GraphCheckCross ? 227.0f : 0.0f;
            const float span = reach > 0.0f ? reach * 2.0f : rings[count - 1].across;
            const int side = ((int)(span / kPx) + 6) & ~1;
            int &slot = s_graphs[which];
            if (slot < 0) {
                slot = s_host->gfxTexAlloc();
                unsigned char *pixels = slot >= 0 ? (unsigned char *)malloc((size_t)side * side) : NULL;
                if (!pixels) {
                    return;
                }
                const float middle = side * 0.5f, half = width * 0.5f / kPx, arm = 1.0f / kPx;
                for (int py = 0; py < side; py++) {
                    for (int px = 0; px < side; px++) {
                        const float dx = px + 0.5f - middle, dy = py + 0.5f - middle;
                        const float r = sqrtf(dx * dx + dy * dy);
                        float cover = 0.0f;
                        for (int i = 0; i < count; i++) {
                            const float ring = Clamp01(half + 0.5f - fabsf(r - rings[i].across * 0.5f / kPx));
                            cover = fmaxf(cover, ring * rings[i].strength / 255.0f);
                        }
                        if (reach > 0.0f && fabsf(dx) <= reach / kPx && fabsf(dy) <= reach / kPx) {
                            cover = fmaxf(cover, Clamp01(arm + 0.5f - fminf(fabsf(dx), fabsf(dy))));
                        }
                        pixels[py * side + px] = (unsigned char)(cover * 255.0f + 0.5f);
                    }
                }
                s_host->gfxTexUploadR8(slot, pixels, side, side);
                free(pixels);
            }
            if (alpha > 0.0f) {
                const Box b = Snap(x, y, 0.0f, 0.0f);
                const float before = Opacity();
                SetOpacity(before * alpha);
                Picture(slot, b.x - side / 2, b.y - side / 2, side, side, ink);
                SetOpacity(before);
            }
        }

        /// @brief N_Pin: a cross at rest, which gives way to a dot as the stick leaves the middle.
        void Pin(float x, float y, Rgb ink)
        {
            Step_(s_pinFrame, s_x != 0.0f || s_y != 0.0f);
            const float moved = Anim(AnimLit, s_pinFrame, 1.0f);
            PutTurned(PicPinCross, x, y, ink, 1.0f - moved, 0.0f, x, y, 1.0f - 0.5f * moved);
            PutTurned(PicPinDot, x, y, ink, moved, 0.0f, x, y, 0.5f + 0.5f * moved);
        }

        /* A stock render: its shading as drawn, its outline in the theme's colour. */
        void Illust(int picture, float x, float y, float degrees = 0.0f, float pivotX = 0.0f, float pivotY = 0.0f)
        {
            PutTurned(picture, x, y, Col("Knob"), 1.0f, degrees, pivotX, pivotY);
            PutTurned(picture + 1, x, y, Col("IllustEdge"), 1.0f, degrees, pivotX, pivotY);
        }

        /// @brief SetControllerStickTop's picture of a stick. P_StickTop stands on its bottom edge and leans
        ///        about it.
        void StickPicture(float x, float y, float degrees)
        {
            Illust(PicBase, x, y - 8.0f);
            const float foot = y - 0.22f;
            Illust(PicTop, x, foot - 82.0f, degrees, x, foot);
        }

        bool Read1(int op, int *a, int *b = NULL)
        {
            return Call(op, 0, s_stick, a, b) == 0;
        }

        void Position()
        {
            int x = 0, y = 0;
            if (Read1(kCalStickPosition, &x, &y)) {
                s_x = x / 32767.0f;
                s_y = y / 32767.0f;
            }
        }

        bool Lost(int code) { return code == kRcDisconnected || code == kRcDisconnected2; }

        /// @brief Show the check screen, its stick at rest and lit, without a sound.
        void CheckTop()
        {
            s_step = StepStickCheck;
            s_x = s_y = 0.0f;
            s_zone = 0;
            s_centerFrame = kLitFrames;
            s_rimFrame = s_pinFrame = 0;
        }

        void StickTop()
        {
            s_step = StepStickTop;
            s_tiltFrame = 0;
            s_count = -1;
            s_candidate = -1;
        }

        void StickGone(const char *dialog)
        {
            Call(kCalStickCancel, 0, s_stick);
            StickTop();
            Ask(dialog);
        }

        void StartStick()
        {
            s_ui = 0;
            s_done = -1;
            s_lit = false;
            s_litFrame = s_pinFrame = 0;
            s_x = s_y = 0.0f;
            const int rc = Call(kCalStickStart, 0, s_stick);
            if (rc == 0) {
                s_step = StepStickTurn;
            } else {
                StickTop();
                Ask(Lost(rc & kRcMask) ? "SetControllerStickDisconnected" : "SetControllerStickNotSupported");
            }
        }

        void StickFrame()
        {
            int stage = 0;
            const int rc = Call(kCalStickStage, 0, s_stick, &stage);
            if (rc != 0) {
                if ((rc & kRcMask) == kRcWrongMove) {
                    Call(kCalStickRetry, 0, s_stick);
                } else {
                    StickGone("SetControllerStickDisconnected");
                }
                return;
            }
            Position();
            /* Stock's one number for where the calibration is: each tilt, then its release, then the circles. */
            int flag = 0;
            int at = stage >= kCalStageComplete ? 9 : stage >= kCalStageDirections ? 8 : 2 * stage;
            if (stage < kCalStageDirections) {
                at += Read1(kCalStickReleased, &flag) && flag;
            }
            const bool rim = stage >= kCalStageDirections && stage < kCalStageComplete &&
                             Read1(kCalStickAtRim, &flag) && flag;
            if (s_ui < 8 && at != s_ui) {
                if (s_ui % 2 == 0) { /* Out: far enough */
                    s_lit = true;
                    Play("SeCntStickCheckOut");
                } else {             /* Sequance_00 to 03: let go, on to the next */
                    s_lit = false;
                    s_litFrame = 0;
                    s_done = s_ui / 2;
                    s_doneFrame = 0;
                    Play("SeCntStickSeq");
                }
                s_ui++;
            } else if (s_ui == 8) {
                if (rim != s_lit) {
                    s_lit = rim;
                    if (rim) {
                        Play("SeCntStickCheckOut");
                    }
                }
                if (at != 8) {
                    CheckTop();
                    Ask("SetControllerStickAdjustComplete");
                }
            }
        }

        /// @brief The first stick moved far from where it started, and held there, is picked.
        void Choose()
        {
            int count = 0;
            if (Call(kCalPads, 0, 0, &count) != 0) {
                return;
            }
            count = count > kMaxPads ? kMaxPads : count;
            const bool fresh = count != s_count;
            s_count = count;
            int found = -1;
            for (int pad = 0; pad < count; pad++) {
                for (int stick = 0; stick < 2; stick++) {
                    int x = 0, y = 0;
                    Call(kCalStickAt, pad, stick, &x, &y);
                    int *start = s_start[pad][stick];
                    if (fresh) {
                        start[0] = x;
                        start[1] = y;
                    }
                    const double dx = x - start[0], dy = y - start[1];
                    if (found < 0 && dx * dx + dy * dy >= (double)kPickTilt * kPickTilt) {
                        found = pad * 2 + stick;
                    }
                }
            }
            s_frames = found >= 0 && found == s_candidate ? s_frames + FrameClock::Step() : FrameClock::Step();
            s_candidate = found;
            if (found < 0 || s_frames < kPickFrames) {
                return;
            }
            int sideways = 0;
            const int rc = Call(kCalStickPick, found / 2, 0, &sideways);
            s_count = -1; /* take the places again next time */
            s_candidate = -1;
            if (rc != 0) {
                return;
            }
            if (sideways) {
                Ask("SetControllerStickHorizontalGrip");
                return;
            }
            s_stick = found % 2;
            Play("SeSetStickPush");
            CheckTop();
        }

        /// @brief Wait for a reset to come through, behind its dialog.
        void ResetFrame()
        {
            int stage = 0;
            const int rc = Call(kCalStickStage, 0, s_stick, &stage);
            s_frames++;
            if (rc != 0) {
                StickTop();
                S2Dialog::Close();
                Ask((rc & kRcMask) == kRcNotSupported ? "SetControllerStickNotSupported"
                                                      : "SetControllerStickDisconnected");
            } else if (stage == kCalStageResetDone && s_frames >= kResetFrames) {
                CheckTop();
                S2Dialog::Close();
                Ask("SetControllerStickRevertComplete");
            }
        }

        void SensorTop()
        {
            s_step = StepSensorTop;
            s_frames = 0;
            s_candidate = -1;
            s_keys = 0;
            s_taken = -1;
        }

        void SensorFailed(int rc)
        {
            const int code = rc & kRcMask;
            Call(kCalSensorCancel, 0, 0);
            SensorTop();
            if (code == kRcSensorLost || Lost(code)) {
                Ask("SetControllerGyroCtrlDisconnected");
            } else if (code == kRcNotLevel) {
                Ask(s_console ? "SetControllerGyroHardwareErrorLevel" : "SetControllerGyroCtrlErrorLevel");
            } else {
                Ask("SetControllerGyroErrorStand");
            }
        }

        /// @brief - or + held on a controller picks it.
        void HoldFrame()
        {
            int pad = -1, keys = 0;
            Call(kCalSensorHeld, 0, 0, &pad, &keys);
            if (s_release) {
                s_release = pad >= 0;
                return;
            }
            if (s_taken >= 0) {
                if (++s_taken < kBurstFrames) {
                    return;
                }
                pad = s_candidate;
            } else {
                const float frames = pad >= 0 && pad == s_candidate ? s_frames + FrameClock::Step() : 0.0f;
                const bool began = s_frames <= 0.0f && frames > 0.0f;
                if (s_frames > 0 && frames == 0) {
                    S2KeyMeter::Cancel(s_host);
                }
                s_frames = frames;
                s_candidate = pad;
                s_keys = pad >= 0 ? keys : 0;
                if (began) {
                    S2KeyMeter::Start(s_host);
                }
                if (pad >= 0 && s_frames >= s_configs[2].holdFrames) {
                    S2KeyMeter::Finish(s_host);
                    s_taken = 0;
                }
                return;
            }
            s_taken = -1;
            int verdict = kCalSensorReady;
            const int rc = Call(kCalSensorOpen, pad, 0, &verdict);
            s_frames = 0;
            s_candidate = -1;
            s_release = true;
            if (rc != 0) {
                Ask("SetControllerGyroCtrlDisconnected");
            } else if (verdict == kCalSensorUnsupported) {
                SensorTop();
                Ask("SetControllerGyroNotSupported");
            } else if (verdict == kCalSensorAttached) {
                Ask("SetControllerGyroJointed");
            } else {
                s_step = StepSensorSettle;
            }
        }

        void SensorFrame()
        {
            if (s_step == StepSensorHold) {
                HoldFrame();
                return;
            }
            if (s_console) {
                int docked = 0;
                Call(kCalConsoleState, 0, 0, &docked);
                if (docked) {
                    Call(kCalSensorCancel, 0, 0);
                    SensorTop();
                    Ask("SetControllerGyroDockOut");
                    return;
                }
            } else {
                int present = 0;
                Call(kCalStickPresent, 0, 0, &present);
                if (!present) {
                    SensorFailed(kRcSensorLost);
                    return;
                }
            }
            if (s_step == StepSensorSettle) {
                /* The time to put it down and let go. */
                if (++s_frames < s_configs[s_which].settleFrames) {
                    return;
                }
                if (!s_console) {
                    s_step = StepSensorRest;
                    return;
                }
                int verdict = 0;
                const int rc = Call(kCalSensorConsole, 0, 0, &verdict);
                if (rc != 0) {
                    SensorFailed(rc);
                    return;
                }
            } else if (s_step == StepSensorRest) {
                int still = 0;
                const int rc = Call(kCalSensorAtRest, 0, 0, &still);
                if (rc != 0) {
                    SensorFailed(rc);
                    return;
                }
                if (!still) {
                    return;
                }
            } else {
                int stage = 0;
                const int rc = Call(kCalSensorStage, 0, 0, &stage);
                if (rc != 0) {
                    SensorFailed(rc);
                } else if (stage == 2) {
                    SensorTop();
                    Ask("SetControllerGyroCalibrateComplete");
                }
                return;
            }
            const int rc = Call(kCalSensorStart, 0, 0);
            if (rc != 0) {
                SensorFailed(rc);
                return;
            }
            s_step = StepSensorMeasure;
        }

        void DrawCheck(const S2Document::Ink &ink, float x)
        {
            const float y = 390.0f;
            const int zone = s_x == 0.0f && s_y == 0.0f ? 0 : s_x * s_x + s_y * s_y >= kRim * kRim ? 2 : 1;
            if (zone != s_zone && zone == 0) {
                Play("SeCntStickCheckCenter");
            } else if (zone != s_zone && zone == 2) {
                Play("SeCntStickCheckOut");
            }
            s_zone = zone;
            Step_(s_centerFrame, zone == 0);
            Step_(s_rimFrame, zone == 2);
            const float centre = Anim(AnimLit, s_centerFrame, 0.0f), rim = Anim(AnimLit, s_rimFrame, 0.0f);
            Graph(GraphCheckCross, x, y, ink.text, 128.0f / 255.0f * (1.0f - centre));
            Graph(GraphCheckCross, x, y, ink.accent, centre);
            Graph(GraphCheckRing, x, y, ink.text, 128.0f / 255.0f * (1.0f - rim));
            Graph(GraphCheckRim, x, y, ink.accent, rim);
            Pin(x + s_x * 212.0f, y - s_y * 212.0f, ink.accent);
        }

        void DrawTurn(const S2Document::Ink &ink, float dx)
        {
            const Config &c = s_configs[0];
            const float x = 960.0f + dx, y = 484.0f;
            /* The tilts in stock's order: right, down, left, up. */
            static const float kX[4] = { 1.0f, 0.0f, -1.0f, 0.0f }, kY[4] = { 0.0f, 1.0f, 0.0f, -1.0f };
            /* Where P_Arw's "release" stands beside each. */
            static const float kReleaseX[4] = { 447.0f, 165.0f, -447.0f, 165.0f };
            static const float kReleaseY[4] = { -2.0f, 277.5f, -2.0f, -276.0f };

            if (s_done >= 0 && s_doneFrame < kTurnFrames) {
                s_doneFrame++;
            }
            Step_(s_litFrame, s_lit);
            const float lit = Anim(AnimLit, s_litFrame, 0.0f);
            const bool circles = s_ui >= 8;
            const float turn = circles ? (float)s_doneFrame : 0.0f;
            const int tilt = circles ? 3 : s_ui / 2;

            /* N_DirectionAngle: the wedge and the arrow, a quarter turn on with each step. */
            float angle = -180.0f - 90.0f * (float)tilt;
            if (!circles && s_done >= 0 && s_done == tilt - 1 && s_doneFrame < kStepFrames) {
                angle += 90.0f * (1.0f - Anim(AnimStep, s_doneFrame, 1.0f));
            }
            const float shown = circles ? Anim(AnimArrowOut, turn, 0.0f) : 1.0f;
            PutTurned(PicWedge, x - 157.0f, y, Col("BgLight"), shown * 150.0f / 255.0f * (1.0f - lit), angle, x, y);
            if (s_litFrame < 2) {
                PutTurned(PicArrowLine, x - 270.0f, y, ink.text, shown, angle, x, y);
            } else {
                PutTurned(PicArrow, x - 270.0f, y, ink.accent, shown, angle, x, y);
            }

            /* N_Check: a tick for each tilt done; they swell and leave as the circles begin. */
            const float ticks = circles ? Anim(AnimCheckOut, turn, 0.0f) : 1.0f;
            const float swell = circles ? Anim(AnimCheckScale, turn, 1.05f) : 1.0f;
            for (int i = 0; i < 4 && i <= s_done; i++) {
                const float in = i == s_done ? Anim(AnimCheckIn, s_doneFrame, 1.0f) : 1.0f;
                PutTurned(PicCheck, x + kX[i] * 280.0f * swell, y + kY[i] * 280.0f * swell, ink.accent, in * ticks,
                          0.0f, x, y, swell);
            }

            const float cross = circles ? Anim(AnimCrossOut, turn, 0.0f) : 1.0f;
            Graph(GraphCross, x, y, ink.text, cross * 128.0f / 255.0f * (1.0f - lit));
            Graph(GraphCross, x, y, ink.accent, cross * lit);
            Graph(GraphRings, x, y, ink.text, 1.0f - lit);
            Graph(GraphRings, x, y, ink.accent, lit);

            if (circles) {
                /* N_Round: the two arrows turn into place around the circle. */
                const float in = Anim(AnimRoundIn, turn, 1.0f), size = Anim(AnimRoundScale, turn, 1.0f);
                const float angleIn = Anim(AnimRoundTurn, turn, 0.0f);
                const float alpha = in * (128.0f + 127.0f * lit) / 255.0f;
                PutTurned(PicRoundR, x + 303.0f * size, y, ink.accent, alpha, angleIn, x, y, size);
                PutTurned(PicRoundL, x - 303.0f * size, y, ink.accent, alpha, angleIn, x, y, size);
                Lines(32, c.turn, x + 390.0f, y, ink.text, alpha * Anim(AnimTurnIn, turn, 1.0f));
            } else {
                Lines(32, c.release, x + kReleaseX[tilt], y + kReleaseY[tilt], ink.text, lit);
            }
            const float rise = circles ? 20.0f * Anim(AnimExplainRise, turn, 1.0f) : 0.0f;
            Lines(29, c.toward, x, 872.0f - rise, ink.text, circles ? Anim(AnimExplainOut, turn, 0.0f) : 1.0f);
            if (circles) {
                Lines(29, c.circle, x, 892.0f - rise, ink.text, Anim(AnimTurnExplainIn, turn, 1.0f));
            }
            /* N_PinMove: 346 across. */
            Pin(x + s_x * 173.0f, y - s_y * 173.0f, ink.accent);
        }

    } // namespace

    void Load(const char *packDir) { snprintf(s_pack, sizeof(s_pack), "%s", packDir); }

    int Read(const JxDoc &d, int obj)
    {
        char mode[16] = "";
        StrOf(d, obj, "mode", mode, sizeof(mode));
        const int which = strcmp(mode, "console") == 0 ? 1 : strcmp(mode, "controllers") == 0 ? 2 : 0;
        Config &c = s_configs[which];
        memset(&c, 0, sizeof(c));
        const struct {
            const char *key;
            char *out;
            size_t cap;
        } texts[] = {
            { "tilt", c.tilt, sizeof(c.tilt) },          { "check", c.check, sizeof(c.check) },
            { "checkText", c.checkText, sizeof(c.checkText) }, { "checkKey", c.checkKey, sizeof(c.checkKey) },
            { "calibrate", c.calibrate, sizeof(c.calibrate) }, { "reset", c.reset, sizeof(c.reset) },
            { "toward", c.toward, sizeof(c.toward) },    { "release", c.release, sizeof(c.release) },
            { "turn", c.turn, sizeof(c.turn) },          { "circle", c.circle, sizeof(c.circle) },
            { "holdText", c.hold, sizeof(c.hold) },      { "holdKey", c.holdKey, sizeof(c.holdKey) },
            { "minusKey", c.minusKey, sizeof(c.minusKey) }, { "plusKey", c.plusKey, sizeof(c.plusKey) },
            { "place", c.place, sizeof(c.place) },       { "flat", c.flat, sizeof(c.flat) },
        };
        for (const auto &t : texts) {
            StrOf(d, obj, t.key, t.out, t.cap);
        }
        for (int i = 0; i < AnimCount; i++) {
            ReadCurve(d, obj, kAnims[i], c.anim[i]);
        }
        c.settleFrames = (int)NumOr(d, obj, "settleFrames", 300.0f);
        c.holdFrames = (int)NumOr(d, obj, "holdFrames", 40.0f);
        return which;
    }

    bool Open(const MenuHostApi *host, int which)
    {
        s_host = host;
        s_which = which;
        s_motion = which != 0;
        s_console = which == 1;
        if (!s_picturesRead) {
            for (int i = 0; i < PicCount; i++) {
                s_pictures[i] = { -1, 0, 0 };
            }
        }
        ReadPictures();
        s_asked[0] = 0;
        s_x = s_y = 0.0f;
        if (!s_motion) {
            StickTop();
            return true;
        }
        SensorTop();
        s_changeFrame = s_loadFrame = 0;
        if (!s_console) {
            s_release = true;
            s_step = StepSensorHold;
            return true;
        }
        int docked = 0, attached = 0;
        Call(kCalConsoleState, 0, 0, &docked, &attached);
        if (docked || attached) {
            Ask(docked ? "SetControllerGyroDockOut" : "SetControllerGyroJointed");
            return false;
        }
        s_step = StepSensorSettle;
        return true;
    }

    bool Left() { return s_motion && s_step == StepSensorTop; }

    /* Whatever is under way is cancelled. */
    static void Stop()
    {
        if (s_step == StepStickTurn) {
            Call(kCalStickCancel, 0, s_stick);
        } else if (s_step == StepSensorMeasure) {
            Call(kCalSensorCancel, 0, 0);
        }
    }

    void Close(const MenuHostApi *host)
    {
        s_host = host;
        Stop();
        Call(kCalEnd, 0, 0);
        if (s_motion) {
            SensorTop();
        } else {
            StickTop();
        }
        s_asked[0] = 0;
    }

    void Unload(const MenuHostApi *host)
    {
        for (int i = 0; i < PicCount; i++) {
            if (s_picturesRead && s_pictures[i].slot >= 0) {
                host->gfxTexFree(s_pictures[i].slot);
            }
            s_pictures[i] = { -1, 0, 0 };
        }
        for (int &slot : s_graphs) {
            if (slot >= 0) {
                host->gfxTexFree(slot);
            }
            slot = -1;
        }
        s_picturesRead = false;
    }

    void Tick(const MenuHostApi *host)
    {
        s_host = host;
        if (s_step == StepStickReset) {
            ResetFrame();
        }
    }

    static void DrawHold(const S2Document::Ink &ink, float x, float alpha)
    {
        const Config &c = s_configs[2];
        const float before = Opacity();
        if (alpha <= 0.0f) {
            return;
        }
        SetOpacity(before * alpha);
        CentredLines(32, c.hold, x, 316.0f, ink.text);
        const float full = (float)(c.holdFrames > 0 ? c.holdFrames : 1);
        const float share = s_taken >= 0 ? 1.0f : (float)s_frames / full;
        const float burst = (float)s_taken;
        for (int i = 0; i < 2; i++) {
            const bool held = (s_keys >> i) & 1;
            S2KeyMeter::Draw(s_host, s_meters[i], x + (i ? 240.0f : -240.0f), 648.0f, held ? share : 0.0f,
                             held ? burst : -1.0f, i ? c.plusKey : c.minusKey, S2KeyMeter::kKeySize, c.holdKey,
                             S2KeyMeter::kLabelSize, ink.accent, ink.text);
        }
        SetOpacity(before);
    }

    /* SetControllerGyroCtrl's and SetControllerGyroHardware's: the instructions give way to the loading
       icon once the sensor is being measured. */
    static void DrawPlace(const S2Document::Ink &ink, float x, float alpha, float loading)
    {
        const Config &c = s_configs[s_which];
        const float before = Opacity();
        SetOpacity(before * alpha);
        if (s_console) {
            const Box plate = Snap(x - 576.0f, 650.0f - 226.0f, 1152.0f, 452.0f);
            Fill(plate.x, plate.y, plate.w, plate.h, ink.plate);
            Illust(PicConsole, x, 650.0f);
        } else {
            for (int i = 0; i < 2; i++) {
                const float at = x + (i ? 256.0f : -256.0f);
                const Box plate = Snap(at - 224.0f, 656.0f - 198.0f, 448.0f, 396.0f);
                Fill(plate.x, plate.y, plate.w, plate.h, ink.plate);
                Illust(i ? PicPro : PicJoy, at, 656.0f);
            }
        }
        Lines(32, s_console ? c.flat : c.place, x, s_console ? 296.0f : 316.0f, ink.text, 1.0f - loading);
        if (loading > 0.0f) {
            SetOpacity(before * alpha * loading);
            Spinner("load", x, s_console ? 316.0f : 336.0f, s_spin, 80, ink.sub);
        }
        SetOpacity(before);
    }

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float dx)
    {
        s_host = host;
        const Config &c = s_configs[s_which];
        const float x = 960.0f + dx;
        switch (s_step) {
            case StepStickTop:
                Lines(32, c.tilt, x, 344.0f, ink.text);
                ++s_tiltFrame;
                if (s_tiltFrame >= kTiltLoop) {
                    s_tiltFrame = s_tiltFrame - kTiltLoop;
                }
                StickPicture(x, 732.0f, Anim(AnimTilt, s_tiltFrame, 0.0f));
                break;
            case StepStickCheck:
            case StepStickReset:
                DrawCheck(ink, x);
                Lines(29, c.check, x, 650.0f, ink.text);
                Lines(25, c.checkText, x, 770.0f, ink.sub);
                Lines(29, c.checkKey, x, 900.0f, ink.text);
                break;
            case StepStickTurn: DrawTurn(ink, dx); break;
            case StepSensorTop: break; /* finished: the page is leaving */
            case StepSensorHold:
                s_changeFrame = s_loadFrame = 0;
                DrawHold(ink, x, 1.0f);
                break;
            case StepSensorSettle:
            case StepSensorRest:
            case StepSensorMeasure: {
                s_spin++;
                s_changeFrame++;
                s_loadFrame = s_step == StepSensorSettle ? 0 : s_loadFrame + 1;
                const Curve &change = s_configs[s_which].anim[AnimChange];
                const float in = Clamp01(Eval(change, (float)s_changeFrame, 1.0f));
                if (!s_console) {
                    DrawHold(ink, x, 1.0f - in);
                }
                DrawPlace(ink, x, in, s_loadFrame ? Clamp01(Eval(change, (float)s_loadFrame, 1.0f)) : 0.0f);
                break;
            }
        }
    }

    void Input(const MenuHostApi *host, const S2Document::Pad &pad)
    {
        s_host = host;
        unsigned long long down = pad.down;
        switch (s_step) {
            case StepStickTop: Choose(); break;
            case StepStickCheck: {
                int present = 0;
                Call(kCalStickPresent, 0, 0, &present);
                if (!present) {
                    StickTop();
                    Ask("SetControllerStickDisconnected");
                    break;
                }
                Position();
                if (down & HidNpadButton_X) {
                    Ask("SetControllerStickAdjustConfirm");
                } else if (down & HidNpadButton_Y) {
                    Ask("SetControllerStickRevertConfirm");
                }
                break;
            }
            case StepStickTurn: StickFrame(); break;
            case StepStickReset: break;
            case StepSensorTop: break;
            default:
                if (s_step == StepSensorSettle && !s_console && (down & HidNpadButton_Y)) {
                    Ask("SetControllerGyroRevertConfirm");
                    break;
                }
                SensorFrame();
                break;
        }
    }

    bool Back(const MenuHostApi *host)
    {
        s_host = host;
        if (!s_motion && s_step == StepStickTop) {
            return false;
        }
        const Step was = s_step;
        Stop();
        if (s_motion) {
            return false; /* back to the two buttons */
        }
        if (was == StepStickTurn) {
            CheckTop();
        } else {
            StickTop();
        }
        return true;
    }

    bool Answer(const MenuHostApi *host, const char *button)
    {
        if (!s_asked[0]) {
            return false;
        }
        s_host = host;
        const bool yes = strcmp(button, "cancel") != 0 && strcmp(button, "ok") != 0;
        if (yes && strcmp(s_asked, "SetControllerStickAdjustConfirm") == 0) {
            s_asked[0] = 0;
            StartStick();
            return true;
        }
        if (yes && strcmp(s_asked, "SetControllerStickRevertConfirm") == 0) {
            s_asked[0] = 0;
            const int rc = Call(kCalStickReset, 0, s_stick);
            if (rc == 0) {
                s_step = StepStickReset;
                s_frames = 0;
                Ask("SetControllerStickInitializing");
            } else {
                StickTop();
                Ask((rc & kRcMask) == kRcNotSupported ? "SetControllerStickNotSupported"
                                                      : "SetControllerStickDisconnected");
            }
            return true;
        }
        if (yes && strcmp(s_asked, "SetControllerGyroRevertConfirm") == 0) {
            s_asked[0] = 0;
            const int rc = Call(kCalSensorReset, 0, 0);
            if (rc != 0) {
                SensorFailed(rc);
            } else {
                SensorTop();
                Ask("SetControllerGyroRevertComplete");
            }
            return true;
        }
        s_asked[0] = 0;
        return true;
    }

    const char *Key(int index, unsigned long long &button, const char *&glyph)
    {
        static const char *const kX = "\xEE\x83\xA2", *const kY = "\xEE\x83\xA3";
        if (s_step == StepStickCheck && index < 2) {
            button = index == 0 ? HidNpadButton_X : HidNpadButton_Y;
            glyph = index == 0 ? kX : kY;
            return index == 0 ? s_configs[0].calibrate : s_configs[0].reset;
        }
        if (s_step == StepSensorSettle && !s_console && index == 0) {
            button = HidNpadButton_Y;
            glyph = kY;
            return s_configs[0].reset;
        }
        return NULL;
    }

} /* namespace S2Calibrate */
