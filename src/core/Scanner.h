// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TagReader.h"

#include <atomic>
#include <functional>

#include <QList>
#include <QString>
#include <QStringList>

namespace lmp {

struct ScannedTrack {
    QString path;
    Tags tags;
    qint64 sizeBytes = 0;
    qint64 mtimeSecs = 0;
};

struct ScanResult {
    QList<ScannedTrack> tracks;
    QStringList directories;
    bool cancelled = false;
};

ScanResult scanTree(const QString &root, std::atomic<bool> *cancel, const std::function<void(int)> &progress);

} // namespace lmp
