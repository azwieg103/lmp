// SPDX-License-Identifier: GPL-3.0-or-later

#include "Scanner.h"

#include <QDirIterator>
#include <QFileInfo>

namespace lmp {

ScanResult scanTree(const QString &root, std::atomic<bool> *cancel, const std::function<void(int)> &progress,
                    const QHash<QString, QPair<qint64, qint64>> &indexed)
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
        track.sizeBytes = info.size();
        track.mtimeSecs = info.lastModified().toSecsSinceEpoch();
        const auto cached = indexed.constFind(track.path);
        if (cached != indexed.cend() && cached->first == track.mtimeSecs && cached->second == track.sizeBytes) {
            result.tracks.append(track);
            continue;
        }
        track.tags = readTags(track.path);
        if (track.tags.title.isEmpty()) {
            track.tags.title = info.completeBaseName();
        }
        result.tracks.append(track);
    }
    return result;
}

} // namespace lmp
