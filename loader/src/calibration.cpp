/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* The calls of the Switch 1 HOME Menu's own System Settings (firmware 23), read from it. libnx has
   no calibration calls: the hid:sys numbers and their data are stock's. A stick command takes the
   unique pad ID and the stick; a sensor command takes the handle command 800 gives for a unique pad,
   which is not the hid sensor handle. The hid:sys session is kept for as long as the screen is up. */

#include "calibration.hpp"

namespace calibration {

    namespace {

        enum Cmd : u32 {
            kSensorHandles = 800,
            kSensorSupported = 801,
            kSensorReset = 802,
            kSensorStart = 803,
            kSensorCancel = 804,
            kPadType = 807,
            kPadInterface = 808,
            kPadNumber = 810,
            kSensorStage = 811,
            kConsoleSensor = 812,
            kStickStart = 821,
            kStickRetry = 822,
            kStickCancel = 823,
            kStickReset = 824,
            kStickState = 825,
            kStickStage = 826,
            kStickReleased = 828,
            kStickAtRim = 829,
        };

        constexpr int kMaxPads = 16;
        /* Stock's numbers for how a controller is connected: these two are on the console's rails,
           2 is wireless. */
        constexpr u32 kAttached = 1, kAttachedToo = 4, kWireless = 2;
        /* Device type bits of Joy-Con and the like on the rails. */
        constexpr u32 kHandheldBits = 0x780C;

        bool s_open = false;
        HidsysUniquePadId s_pads[kMaxPads];
        s32 s_padCount = 0;
        u64 s_picked = 0;                    /* the unique pad being calibrated */
        u32 s_sensor = 0;                    /* its hid:sys sensor handle, or the console's */
        HidSixAxisSensorHandle s_hidSensor = {}; /* and hid's, for "lies still" */
        bool s_hidStarted = false;

        struct StickArgs {
            u64 pad;
            u32 stick;
            u32 reserved;
        };

        Service *Sys() { return hidsysGetServiceSession(); }

        Result Stick(u32 cmd, int stick)
        {
            const StickArgs in = { s_picked, (u32)stick, 0 };
            return serviceDispatchIn(Sys(), cmd, in);
        }

        template <typename T>
        Result StickGet(u32 cmd, u64 pad, int stick, T &value)
        {
            const StickArgs in = { pad, (u32)stick, 0 };
            return serviceDispatchInOut(Sys(), cmd, in, value);
        }

        u32 Info(u32 cmd, u64 pad)
        {
            u64 value = 0;
            return R_SUCCEEDED(serviceDispatchInOut(Sys(), cmd, pad, value)) ? (u32)value : 0xFFFFFFFFu;
        }

        Result Refresh()
        {
            const Result rc = hidsysGetUniquePadIds(s_pads, kMaxPads, &s_padCount);
            if (R_FAILED(rc)) {
                s_padCount = 0;
            }
            s_padCount = s_padCount > kMaxPads ? kMaxPads : s_padCount;
            return rc;
        }

        /// @brief The npad a controller is part of.
        bool NpadOf(u64 pad, HidNpadIdType &id)
        {
            const u32 link = Info(kPadInterface, pad);
            if (link == kAttached || link == kAttachedToo) {
                id = HidNpadIdType_Handheld;
                return true;
            }
            const u32 number = Info(kPadNumber, pad);
            if (number < 1 || number > 8) {
                return false;
            }
            id = (HidNpadIdType)(HidNpadIdType_No1 + (number - 1));
            return true;
        }

        /// @brief A lone Joy-Con held sideways.
        bool Sideways(u64 pad)
        {
            HidNpadIdType id;
            if (!NpadOf(pad, id) || id == HidNpadIdType_Handheld) {
                return false;
            }
            const u32 style = hidGetNpadStyleSet(id);
            HidNpadJoyHoldType hold = HidNpadJoyHoldType_Vertical;
            return (style & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight)) &&
                   R_SUCCEEDED(hidGetNpadJoyHoldType(&hold)) && hold == HidNpadJoyHoldType_Horizontal;
        }

        /// @brief The pad whose - or + is held: a lone or a paired Joy-Con only by its own key.
        /* keys: 1 for -, 2 for +, of those that pick the pad. */
        int Held(int &keys)
        {
            static const HidNpadIdType kIds[] = { HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3,
                                                  HidNpadIdType_No4, HidNpadIdType_No5, HidNpadIdType_No6,
                                                  HidNpadIdType_No7, HidNpadIdType_No8, HidNpadIdType_Handheld };
            for (const HidNpadIdType id : kIds) {
                if (!hidGetNpadStyleSet(id)) {
                    continue;
                }
                PadState pad;
                padInitialize(&pad, id);
                padUpdate(&pad);
                const u64 held = padGetButtons(&pad) & (HidNpadButton_Minus | HidNpadButton_Plus);
                if (!held) {
                    continue;
                }
                for (int i = 0; i < s_padCount; i++) {
                    HidNpadIdType of;
                    if (!NpadOf(s_pads[i].id, of) || of != id) {
                        continue;
                    }
                    const u32 type = Info(kPadType, s_pads[i].id);
                    keys = ((held & HidNpadButton_Minus) ? 1 : 0) | ((held & HidNpadButton_Plus) ? 2 : 0);
                    keys &= type == HidsysUniquePadType_LeftController  ? 1
                            : type == HidsysUniquePadType_RightController ? 2
                                                                          : 3;
                    if (!keys) {
                        continue;
                    }
                    return i;
                }
            }
            return -1;
        }

        /// @brief hid's handle of the same sensor, started so it can say when the pad lies still.
        void StartHidSensor(u64 pad, u32 type)
        {
            s_hidStarted = false;
            HidNpadIdType id;
            if (!NpadOf(pad, id)) {
                return;
            }
            const u32 styles = hidGetNpadStyleSet(id);
            u32 style = styles & (0u - styles);
            s32 count = 1, pick = 0;
            if (styles & HidNpadStyleTag_NpadJoyDual) {
                style = HidNpadStyleTag_NpadJoyDual;
                count = 2;
                pick = type == HidsysUniquePadType_RightController ? 1 : 0;
            }
            HidSixAxisSensorHandle handles[2] = {};
            if (R_SUCCEEDED(hidGetSixAxisSensorHandles(handles, count, id, (HidNpadStyleTag)style))) {
                s_hidSensor = handles[pick];
                s_hidStarted = R_SUCCEEDED(hidStartSixAxisSensor(s_hidSensor));
            }
        }

        void StopHidSensor()
        {
            if (s_hidStarted) {
                hidStopSixAxisSensor(s_hidSensor);
            }
            s_hidStarted = false;
        }

        Result OpenSensor(int index, int &verdict)
        {
            const u64 pad = s_pads[index].id;
            s_picked = pad;
            s32 total = 0;
            u32 handles[16] = {};
            Result rc = serviceDispatchInOut(Sys(), kSensorHandles, pad, total,
                                             .buffer_attrs = { SfBufferAttr_HipcPointer | SfBufferAttr_Out },
                                             .buffers = { { handles, sizeof(handles) } });
            if (R_FAILED(rc) || total < 1) {
                return R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_NotFound);
            }
            s_sensor = handles[0];
            u8 supported = 0;
            rc = serviceDispatchInOut(Sys(), kSensorSupported, s_sensor, supported);
            if (R_FAILED(rc)) {
                return rc;
            }
            const u32 type = Info(kPadType, pad);
            if (!supported) {
                verdict = kCalSensorUnsupported;
            } else if (type != HidsysUniquePadType_FullKeyController && Info(kPadInterface, pad) != kWireless) {
                verdict = kCalSensorAttached;
            } else {
                verdict = kCalSensorReady;
                StartHidSensor(pad, type);
            }
            return 0;
        }

        Result Dispatch(int op, int pad, int arg, int out[2])
        {
            const bool listed = op == kCalStickAt || op == kCalStickPick || op == kCalSensorOpen;
            const bool stick = op == kCalStickAt || (op >= kCalStickPosition && op <= kCalStickReset);
            if ((listed && (pad < 0 || pad >= s_padCount)) || (stick && (arg < 0 || arg > 1))) {
                return MAKERESULT(Module_Libnx, LibnxError_BadInput);
            }

            Result rc = 0;
            u32 value = 0;
            u8 flag = 0;
            struct {
                s32 x, y;
            } at = {};

            switch (op) {
                case kCalPads:
                    rc = Refresh();
                    out[0] = s_padCount;
                    break;
                case kCalStickAt:
                case kCalStickPosition:
                    rc = StickGet(kStickState, op == kCalStickAt ? s_pads[pad].id : s_picked, arg, at);
                    out[0] = at.x;
                    out[1] = at.y;
                    break;
                case kCalStickPick:
                    s_picked = s_pads[pad].id;
                    out[0] = Sideways(s_picked);
                    break;
                case kCalStickPresent:
                    rc = Refresh();
                    for (int i = 0; i < s_padCount; i++) {
                        out[0] |= s_pads[i].id == s_picked;
                    }
                    break;
                case kCalStickStage:
                    rc = StickGet(kStickStage, s_picked, arg, value);
                    out[0] = (int)value;
                    break;
                case kCalStickReleased:
                case kCalStickAtRim:
                    rc = StickGet(op == kCalStickReleased ? kStickReleased : kStickAtRim, s_picked, arg, flag);
                    out[0] = flag & 1;
                    break;
                case kCalStickStart: rc = Stick(kStickStart, arg); break;
                case kCalStickRetry: rc = Stick(kStickRetry, arg); break;
                case kCalStickCancel: rc = Stick(kStickCancel, arg); break;
                case kCalStickReset: rc = Stick(kStickReset, arg); break;
                case kCalSensorHeld:
                    rc = Refresh();
                    out[0] = Held(out[1]);
                    break;
                case kCalSensorOpen: rc = OpenSensor(pad, out[0]); break;
                case kCalSensorConsole:
                    s_picked = 0;
                    rc = serviceDispatchOut(Sys(), kConsoleSensor, s_sensor);
                    out[0] = kCalSensorReady;
                    break;
                case kCalSensorAtRest: {
                    bool still = false;
                    /* With no hid sensor to ask, the calibration itself still refuses a moving pad. */
                    rc = s_hidStarted ? hidIsSixAxisSensorAtRest(s_hidSensor, &still) : 0;
                    out[0] = !s_hidStarted || still;
                    break;
                }
                case kCalSensorStart: rc = serviceDispatchIn(Sys(), kSensorStart, s_sensor); break;
                case kCalSensorStage:
                    rc = serviceDispatchInOut(Sys(), kSensorStage, s_sensor, value);
                    out[0] = (int)value;
                    break;
                case kCalSensorCancel: rc = serviceDispatchIn(Sys(), kSensorCancel, s_sensor); break;
                case kCalSensorReset: rc = serviceDispatchIn(Sys(), kSensorReset, s_sensor); break;
                case kCalConsoleState:
                    out[0] = appletGetOperationMode() == AppletOperationMode_Console;
                    out[1] = (hidGetNpadDeviceType(HidNpadIdType_Handheld) & kHandheldBits) != 0;
                    break;
                default: rc = MAKERESULT(Module_Libnx, LibnxError_BadInput); break;
            }
            return rc;
        }

    } // namespace

    int Run(int op, int pad, int arg, int out[2])
    {
        out[0] = out[1] = 0;
        if (op == kCalEnd) {
            StopHidSensor();
            if (s_open) {
                hidsysExit();
                s_open = false;
            }
            return 0;
        }
        if (!s_open) {
            const Result rc = hidsysInitialize();
            if (R_FAILED(rc)) {
                return (int)rc;
            }
            s_open = true;
        }
        return (int)Dispatch(op, pad, arg, out);
    }

} // namespace calibration
