// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Playlists.h"

#include <functional>

#include <QList>
#include <QString>
#include <QtGlobal>

namespace lmp {

struct LibraryTrackRef {
    qint64 id = 0;
    QString path;
    QString title;
    QString artist;
    QString album;
    qint64 durationMs = 0;
};

struct PathRewrite {
    QString oldPrefix;
    QString newPrefix;
};

struct ResolveHit {
    QString path;
    qint64 trackId = 0;
    int confidence = 0;
    QString reason;
};

struct ResolvedEntry {
    QString source;
    QString normalized;
    QString title;
    QString artist;
    QString album;
    int durationSeconds = -1;
    ResolveHit best;
    QList<ResolveHit> candidates;
};

QString normalizeMediaSrc(const QString &src);
QString longestCommonPathPrefix(const QStringList &paths);
QString applyRewrites(const QString &path, const QList<PathRewrite> &rewrites);

// fileExists is how a path is checked on disk. Library rows are matched even
// when the file is not passed to fileExists.
QList<ResolvedEntry> resolvePlaylist(const PlaylistDocument &document, const QString &playlistFile,
                                     const QList<LibraryTrackRef> &library, const QList<PathRewrite> &rewrites,
                                     const std::function<bool(const QString &)> &fileExists);

} // namespace lmp
