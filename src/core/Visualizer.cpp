// SPDX-License-Identifier: GPL-3.0-or-later

#include "Visualizer.h"

#include <QtGlobal>

namespace lmp {

QVector<float> barLevels(const QVector<float> &magnitudeDb, float floorDb)
{
    QVector<float> levels;
    levels.reserve(magnitudeDb.size());
    const float span = 0.f - floorDb;
    for (float db : magnitudeDb) {
        float level = 0.f;
        if (span > 0.f) {
            level = (db - floorDb) / span;
        }
        levels.append(qBound(0.f, level, 1.f));
    }
    return levels;
}

float spectrumEnergy(const QVector<float> &levels)
{
    if (levels.isEmpty()) {
        return 0.f;
    }
    float sum = 0.f;
    for (float level : levels) {
        sum += level;
    }
    return sum / static_cast<float>(levels.size());
}

} // namespace lmp
