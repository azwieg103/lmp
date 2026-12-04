// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QVector>

namespace lmp {

// GStreamer spectrum reports each band in dB, from the element's threshold
// (typically -80) up to 0. These helpers turn that into 0..1 levels the
// Now Playing view can draw. They do not talk to GStreamer, so tests can
// feed them plain numbers.
QVector<float> barLevels(const QVector<float> &magnitudeDb, float floorDb = -80.f);
float spectrumEnergy(const QVector<float> &levels);

} // namespace lmp
