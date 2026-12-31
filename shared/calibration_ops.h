/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/* What qext_calibrate / MenuHostApi::calibrate do: the calls Switch 1's own calibration screens
   make. A pad is an index into the last kCalPads list and a stick 0 (left) or 1 (right); the stick
   ops take (kCalStickPick's controller, arg = stick) once one is picked. All of them return 0 when
   they worked, otherwise a Result (or -1 for a bad request). */

#pragma once

enum CalibrationOp {
    kCalPads = 0,           /* out[0]: how many controllers */
    kCalStickAt,            /* pad, stick. out: x, y, -32767..32767 */
    kCalStickPick,          /* pad: the controller the stick ops below are about. out[0]: it is a
                               single Joy-Con held sideways, which can't be calibrated */
    kCalStickPresent,       /* out[0]: the picked controller is still there */
    kCalStickPosition,      /* stick. out: x, y */
    kCalStickStage,         /* stick. out[0]: a kCalStage value */
    kCalStickReleased,      /* stick. out[0]: tilted far enough to let go */
    kCalStickAtRim,         /* stick. out[0]: pushed all the way */
    kCalStickStart,         /* stick */
    kCalStickRetry,         /* stick: the current step again */
    kCalStickCancel,        /* stick */
    kCalStickReset,         /* stick: back to the factory calibration */
    kCalSensorHeld,         /* out[0]: the pad whose - or + is held, or -1. out[1]: 1 -, 2 + */
    kCalSensorOpen,         /* pad. out[0]: a kCalSensor verdict */
    kCalSensorConsole,      /* the console's own sensor. out[0]: a kCalSensor verdict */
    kCalSensorAtRest,       /* out[0]: the picked controller lies still */
    kCalSensorStart,
    kCalSensorStage,        /* out[0]: 0 and 1 while measuring, 2 done */
    kCalSensorCancel,
    kCalSensorReset,        /* back to the factory calibration */
    kCalConsoleState,       /* out[0]: docked. out[1]: Joy-Con are attached */
    kCalEnd,                /* let go of everything */
};

/* What kCalSensorOpen says of the picked controller. */
enum { kCalSensorReady = 0, kCalSensorUnsupported = 1, kCalSensorAttached = 2 };

/* What stock's screen does at each stick stage: a direction is tilted, then released. */
enum { kCalStageDirections = 4, kCalStageComplete = 6, kCalStageResetDone = 8 };
