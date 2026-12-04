// SPDX-License-Identifier: GPL-3.0-or-later

#include "PlaylistResolve.h"

#include <algorithm>

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QUrl>

namespace lmp {
namespace {

QString unescape(QString text)
{
    for (int pass = 0; pass < 3; ++pass) {
        const QString before = text;
        text.replace(QLatin1String("&amp;"), QLatin1String("&"));
        text.replace(QLatin1String("&apos;"), QLatin1String("'"));
        text.replace(QLatin1String("&quot;"), QLatin1String("\""));
        text.replace(QLatin1String("&lt;"), QLatin1String("<"));
        text.replace(QLatin1String("&gt;"), QLatin1String(">"));
        text.replace(QLatin1String("&#39;"), QLatin1String("'"));
        if (text == before) {
            break;
        }
    }
    return text;
}

QStringList partsOf(const QString &path)
{
    QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (!parts.isEmpty() && parts.first().endsWith(QLatin1Char(':'))) {
        parts.removeFirst();
    }
    return parts;
}

QString stripVolume(const QString &path)
{
    QString text = path;
    if (text.size() >= 2 && text.at(1) == QLatin1Char(':')) {
        text = text.mid(2);
    }
    if (text.startsWith(QLatin1String("//"))) {
        const QStringList parts = text.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 3) {
            text.clear();
            for (int i = 2; i < parts.size(); ++i) {
                text += QLatin1Char('/') + parts.at(i);
            }
        }
    }
    return text;
}

void consider(QList<ResolveHit> *hits, const ResolveHit &hit)
{
    if (hit.path.isEmpty() || hit.confidence <= 0) {
        return;
    }
    for (const ResolveHit &existing : *hits) {
        if (existing.path.compare(hit.path, Qt::CaseInsensitive) == 0 && existing.confidence >= hit.confidence) {
            return;
        }
    }
    hits->append(hit);
}

int suffixLength(const QStringList &wanted, const QStringList &library)
{
    int matched = 0;
    while (matched < wanted.size() && matched < library.size()) {
        if (wanted.at(wanted.size() - 1 - matched).compare(library.at(library.size() - 1 - matched), Qt::CaseInsensitive) != 0) {
            break;
        }
        ++matched;
    }
    return matched;
}

QString stemOf(const QString &fileName)
{
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? fileName.left(dot) : fileName;
}

const QStringList kAudioExtensions = {QStringLiteral("mp3"), QStringLiteral("m4a"), QStringLiteral("flac"),
                                      QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"),
                                      QStringLiteral("aac"), QStringLiteral("wav"), QStringLiteral("wma")};

} // namespace

QString normalizeMediaSrc(const QString &src)
{
    QString path = unescape(src.trimmed());
    if (path.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
        const QString local = QUrl(path).toLocalFile();
        path = local.isEmpty() ? path.mid(5) : local;
    }
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (path.contains(QLatin1String("//")) && !path.startsWith(QLatin1String("//"))) {
        path.replace(QLatin1String("//"), QLatin1String("/"));
    }
    return path;
}

QString longestCommonPathPrefix(const QStringList &paths)
{
    QStringList common;
    bool started = false;
    for (const QString &raw : paths) {
        const QString normalized = normalizeMediaSrc(raw);
        QStringList parts = partsOf(stripVolume(normalized));
        if (!parts.isEmpty()) {
            parts.removeLast();
        }
        if (!started) {
            common = parts;
            started = true;
            continue;
        }
        int shared = 0;
        while (shared < common.size() && shared < parts.size()
               && common.at(shared).compare(parts.at(shared), Qt::CaseInsensitive) == 0) {
            ++shared;
        }
        common = common.mid(0, shared);
    }
    if (common.isEmpty()) {
        return {};
    }
    QString prefix;
    for (const QString &part : common) {
        if (!prefix.isEmpty() && !prefix.endsWith(QLatin1Char('/'))) {
            prefix += QLatin1Char('/');
        }
        if (prefix.isEmpty() && part.endsWith(QLatin1Char(':'))) {
            prefix = part + QLatin1Char('/');
        } else if (prefix.isEmpty()) {
            prefix = part;
        } else {
            prefix += part;
        }
    }
    if (!prefix.endsWith(QLatin1Char('/'))) {
        prefix += QLatin1Char('/');
    }
    return prefix;
}

QString applyRewrites(const QString &path, const QList<PathRewrite> &rewrites)
{
    const QString text = normalizeMediaSrc(path);
    QString stripped = stripVolume(text);
    while (stripped.startsWith(QLatin1Char('/'))) {
        stripped = stripped.mid(1);
    }
    for (const PathRewrite &rewrite : rewrites) {
        QString oldPrefix = normalizeMediaSrc(rewrite.oldPrefix);
        const QString fresh = normalizeMediaSrc(rewrite.newPrefix);
        if (oldPrefix.isEmpty() || fresh.isEmpty()) {
            continue;
        }
        while (oldPrefix.startsWith(QLatin1Char('/'))) {
            oldPrefix = oldPrefix.mid(1);
        }
        const bool onFull = text.startsWith(normalizeMediaSrc(rewrite.oldPrefix), Qt::CaseInsensitive);
        const bool onTail = stripped.startsWith(oldPrefix, Qt::CaseInsensitive);
        if (!onFull && !onTail) {
            continue;
        }
        QString rest = onFull ? text.mid(normalizeMediaSrc(rewrite.oldPrefix).size()) : stripped.mid(oldPrefix.size());
        while (rest.startsWith(QLatin1Char('/'))) {
            rest = rest.mid(1);
        }
        QString rewritten = fresh;
        if (!rewritten.endsWith(QLatin1Char('/'))) {
            rewritten += QLatin1Char('/');
        }
        return QDir::cleanPath(rewritten + rest);
    }
    return text;
}

QList<ResolvedEntry> resolvePlaylist(const PlaylistDocument &document, const QString &playlistFile,
                                     const QList<LibraryTrackRef> &library, const QList<PathRewrite> &rewrites,
                                     const std::function<bool(const QString &)> &fileExists)
{
    const QString playlistDir = QFileInfo(playlistFile).absolutePath();
    QList<ResolvedEntry> resolved;
    for (const PlaylistEntry &entry : document.entries) {
        ResolvedEntry row;
        row.source = entry.source.isEmpty() ? entry.path : entry.source;
        row.title = entry.title;
        row.artist = entry.artist;
        row.album = entry.album;
        row.durationSeconds = entry.durationSeconds;
        row.normalized = applyRewrites(row.source, rewrites);
        const bool drive = row.normalized.size() >= 2 && row.normalized.at(1) == QLatin1Char(':');
        const bool unc = row.normalized.startsWith(QLatin1String("//"));
        const bool absolute = row.normalized.startsWith(QLatin1Char('/')) || drive || unc;
        QString relative;
        if (!absolute) {
            relative = QDir::cleanPath(playlistDir + QLatin1Char('/') + row.normalized);
        }
        auto exists = [&](const QString &path) {
            return !path.isEmpty() && fileExists && fileExists(path);
        };
        if (exists(relative)) {
            consider(&row.candidates, {relative, 0, 95, QStringLiteral("Next to the playlist")});
        }
        if (exists(row.normalized) && !drive && !unc) {
            consider(&row.candidates, {QDir::cleanPath(row.normalized), 0, 100, QStringLiteral("File on disk")});
        }
        const QString stripped = stripVolume(row.normalized);
        const QStringList wanted = partsOf(stripped.isEmpty() ? row.normalized : stripped);
        const QString fileName = wanted.isEmpty() ? QString() : wanted.last();
        const QString stem = stemOf(fileName);
        int bestSuffix = 1;
        for (const LibraryTrackRef &track : library) {
            const QStringList have = partsOf(track.path);
            if (track.path.compare(row.normalized, Qt::CaseInsensitive) == 0
                || (!relative.isEmpty() && track.path.compare(relative, Qt::CaseInsensitive) == 0)) {
                consider(&row.candidates, {track.path, track.id, 96, QStringLiteral("Library path")});
            }
            const int matched = suffixLength(wanted, have);
            if (matched >= 2 && matched >= bestSuffix) {
                bestSuffix = matched;
                const int confidence = matched >= 3 ? 88 : 78;
                consider(&row.candidates,
                         {track.path, track.id, confidence,
                          QStringLiteral("Path suffix (%1)").arg(matched)});
            }
            if (!fileName.isEmpty() && have.isEmpty() == false
                && have.last().compare(fileName, Qt::CaseInsensitive) == 0) {
                bool durationOk = row.durationSeconds <= 0 || track.durationMs <= 0
                    || qAbs(track.durationMs - static_cast<qint64>(row.durationSeconds) * 1000) <= 3000;
                if (durationOk && row.durationSeconds > 0 && track.durationMs > 0) {
                    consider(&row.candidates, {track.path, track.id, 70, QStringLiteral("File name and duration")});
                }
            }
            if (!stem.isEmpty() && !have.isEmpty() && stemOf(have.last()).compare(stem, Qt::CaseInsensitive) == 0
                && have.last().compare(fileName, Qt::CaseInsensitive) != 0) {
                consider(&row.candidates, {track.path, track.id, 52, QStringLiteral("Same name, other extension")});
            }
            const bool titleOk = !row.title.isEmpty() && track.title.compare(row.title, Qt::CaseInsensitive) == 0;
            const bool artistOk = row.artist.isEmpty() || track.artist.compare(row.artist, Qt::CaseInsensitive) == 0;
            const bool albumOk = !row.album.isEmpty() && track.album.compare(row.album, Qt::CaseInsensitive) == 0;
            if (titleOk && artistOk && !row.artist.isEmpty()) {
                consider(&row.candidates,
                         {track.path, track.id, albumOk ? 64 : 58,
                          albumOk ? QStringLiteral("Title, artist, and album") : QStringLiteral("Title and artist")});
            }
        }
        std::sort(row.candidates.begin(), row.candidates.end(), [](const ResolveHit &a, const ResolveHit &b) {
            return a.confidence > b.confidence;
        });
        if (!row.candidates.isEmpty()) {
            row.best = row.candidates.first();
        }
        resolved.append(row);
    }
    return resolved;
}

} // namespace lmp
