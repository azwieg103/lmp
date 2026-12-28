// SPDX-License-Identifier: GPL-3.0-or-later

#include "Scanner.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QSet>

namespace lmp {
namespace {

void scanDirectory(const QString &path, ScanResult &result, QSet<QString> &ancestors, int &seen,
                   std::atomic<bool> *cancel, const std::function<void(int)> &progress,
                   const QHash<QString, QPair<qint64, qint64>> &indexed)
{
    if (cancel && cancel->load()) {
        result.cancelled = true;
        return;
    }
    const QFileInfo directory(path);
    if (!directory.isDir()) {
        return;
    }
    // Follow directory symlinks, but refuse a canonical path already on this
    // walk so a loop cannot stall the startup scan.
    const QString canonical = directory.canonicalFilePath();
    if (canonical.isEmpty() || ancestors.contains(canonical)) {
        return;
    }
    ancestors.insert(canonical);

    QDirIterator entries(path, QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
    while (entries.hasNext()) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            break;
        }
        const QString child = entries.next();
        const QFileInfo info(child);
        if (info.isDir()) {
            result.directories.append(info.absoluteFilePath());
            scanDirectory(child, result, ancestors, seen, cancel, progress, indexed);
            if (result.cancelled) {
                break;
            }
            continue;
        }
        if (!info.isFile() || !info.isReadable()) {
            continue;
        }
        ++seen;
        if (progress) {
            progress(seen);
        }
        if (!isAudioPath(child)) {
            continue;
        }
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
    ancestors.remove(canonical);
}

} // namespace

ScanResult scanTree(const QString &root, std::atomic<bool> *cancel, const std::function<void(int)> &progress,
                    const QHash<QString, QPair<qint64, qint64>> &indexed)
{
    ScanResult result;
    result.directories.append(QFileInfo(root).absoluteFilePath());
    QSet<QString> ancestors;
    int seen = 0;
    scanDirectory(root, result, ancestors, seen, cancel, progress, indexed);
    return result;
}

} // namespace lmp
