// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace lmp {
class AudioLevels {
    double peak_ = 0;
    double squares_ = 0;
    std::uint64_t count_ = 0;
public:
    bool add(float sample) {
        if (!std::isfinite(sample)) return false;
        const double value = sample;
        peak_ = std::max(peak_, std::abs(value));
        squares_ += value * value;
        ++count_;
        return true;
    }
    bool result(double &peak, double &rms) const {
        if (!count_) return false;
        peak = peak_;
        rms = std::sqrt(squares_ / double(count_));
        return true;
    }
};
}
