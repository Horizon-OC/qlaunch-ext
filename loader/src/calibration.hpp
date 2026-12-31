/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

/// @file calibration.hpp
/// @brief Control stick and motion sensor calibration, as Switch 1's System Settings does it.

#pragma once

#include <switch.h>
#include "../../shared/calibration_ops.h"

namespace calibration {

    /// @brief One step of a calibration (CalibrationOp).
    int Run(int op, int pad, int arg, int out[2]);

} // namespace calibration
