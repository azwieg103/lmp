// SPDX-License-Identifier: GPL-3.0-or-later

#include "Scanner.h"

#include <QDirIterator>
#include <QFileInfo>

namespace lmp {

ScanResult scanTree(const QString &root, std::atomic<bool> *cancel, const std::function<void(int)> &progress)
{
    ScanResult result;
    QDirIterator directories(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    result.directories.append(QFileInfo(root).absoluteFilePath());
    while (directories.hasNext()) {
        result.directories.append(directories.next());
    }
    QDirIterator files(root, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    int seen = 0;
    while (files.hasNext()) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            break;
        }
        const QString path = files.next();
        ++seen;
        if (progress) {
            progress(seen);
        }
        if (!isAudioPath(path)) {
            continue;
        }
        const QFileInfo info(path);
        if (info.fileName().startsWith(QLatin1Char('.'))) {
            continue;
        }
        ScannedTrack track;
        track.path = info.absoluteFilePath();
        track.tags = readTags(track.path);
        track.sizeBytes = info.size();
        track.mtimeSecs = info.lastModified().toSecsSinceEpoch();
        if (track.tags.title.isEmpty()) {
            track.tags.title = info.completeBaseName();
        }
        result.tracks.append(track);
    }
    return result;
}

} // namespace lmp
