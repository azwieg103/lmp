// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QtGlobal>

namespace lmp {

// 0–100% stays the linear gain the slider already used. Above 100% the gain
// follows a cubic curve (100% = 1.0, 200% = 8.0) and is capped at playbin's 10.0.
inline double playbackGainForPercent(int percent)
{
    const int clamped = qBound(0, percent, 200);
    const double unit = clamped / 100.0;
    if (unit <= 1.0) {
        return unit;
    }
    const double cubic = unit * unit * unit;
    return qMin(cubic, 10.0);
}

// MPRIS Volume is the linear slider fraction, so 150% is 1.5.
inline double mprisVolumeForPercent(int percent)
{
    return qBound(0, percent, 200) / 100.0;
}

inline bool volumeCeilingAllowed(int percent)
{
    return percent == 100 || percent == 125 || percent == 150 || percent == 200;
}

} // namespace lmp
