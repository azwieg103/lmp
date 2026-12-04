// SPDX-License-Identifier: GPL-3.0-or-later

#include "Naming.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>

namespace lmp {
namespace {

constexpr int kMaxComponent = 127;
constexpr int kMaxRelative = 240;

bool isInvalidFileChar(QChar c)
{
    const ushort u = c.unicode();
    if (u < 32) {
        return true;
    }
    switch (u) {
    case '<':
    case '>':
    case ':':
    case '"':
    case '/':
    case '\\':
    case '|':
    case '?':
    case '*':
        return true;
    default:
        return false;
    }
}

QString limitLength(QString value, int maxLen)
{
    if (value.size() <= maxLen) {
        return value;
    }
    value.truncate(maxLen);
    while (value.endsWith(QLatin1Char(' ')) || value.endsWith(QLatin1Char('.'))) {
        value.chop(1);
    }
    return value;
}

} // namespace

bool isReservedDeviceName(const QString &stem)
{
    const QString upper = stem.toUpper();
    if (upper == QLatin1String("CON") || upper == QLatin1String("PRN")
        || upper == QLatin1String("AUX") || upper == QLatin1String("NUL")) {
        return true;
    }
    if (upper.size() == 4
        && (upper.startsWith(QLatin1String("COM")) || upper.startsWith(QLatin1String("LPT")))) {
        const QChar last = upper.at(3);
        return last >= QLatin1Char('1') && last <= QLatin1Char('9');
    }
    return false;
}

QString sanitizeComponent(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed == QLatin1String(".") || trimmed == QLatin1String("..")) {
        return trimmed + QLatin1Char('_');
    }
    QString out;
    out.reserve(trimmed.size());
    for (const QChar c : trimmed) {
        out.append(isInvalidFileChar(c) ? QLatin1Char('_') : c);
    }
    while (out.endsWith(QLatin1Char(' ')) || out.endsWith(QLatin1Char('.'))) {
        out.chop(1);
    }
    while (out.startsWith(QLatin1Char(' '))) {
        out.remove(0, 1);
    }
    if (out == QLatin1String(".") || out == QLatin1String("..")) {
        out.append(QLatin1Char('_'));
    }
    if (isReservedDeviceName(out)) {
        out.append(QLatin1Char('_'));
    }
    return limitLength(out, kMaxComponent);
}

QString normalizeExtension(const QString &extension)
{
    QString ext = extension.trimmed().toLower();
    if (ext.startsWith(QLatin1Char('.'))) {
        ext.remove(0, 1);
    }
    if (ext.isEmpty()) {
        return {};
    }
    for (const QChar c : ext) {
        if (!c.isLetterOrNumber()) {
            return QStringLiteral(".dat");
        }
    }
    if (ext.size() > 8) {
        ext.truncate(8);
    }
    return QLatin1Char('.') + ext;
}

QString assignTrackRelativePath(const TrackMeta &meta, QSet<QString> &usedLower)
{
    QString artist = sanitizeComponent(meta.albumArtist);
    if (artist.isEmpty()) {
        artist = sanitizeComponent(meta.artist);
    }
    if (artist.isEmpty()) {
        artist = QStringLiteral("Unknown Artist");
    }
    QString album = sanitizeComponent(meta.album);
    if (album.isEmpty()) {
        album = QStringLiteral("Unknown Album");
    }
    QString title = sanitizeComponent(meta.title);
    if (title.isEmpty()) {
        title = sanitizeComponent(QFileInfo(meta.sourcePath).completeBaseName());
    }
    if (title.isEmpty()) {
        title = QStringLiteral("Unknown Title");
    }

    QString stem = title;
    if (meta.trackNumber > 0) {
        stem = QStringLiteral("%1 %2").arg(meta.trackNumber, 2, 10, QLatin1Char('0')).arg(title);
        stem = limitLength(stem, kMaxComponent);
    }
    const QString ext = normalizeExtension(meta.extension);

    auto assemble = [&](const QString &fileStem) {
        return QStringLiteral("Music/%1/%2/%3%4").arg(artist, album, fileStem, ext);
    };
    while (assemble(stem).size() > kMaxRelative && stem.size() > 1) {
        stem.chop(1);
        while (stem.endsWith(QLatin1Char(' ')) || stem.endsWith(QLatin1Char('.'))) {
            stem.chop(1);
        }
    }

    auto claim = [&](const QString &relative) -> bool {
        const QString key = relative.toLower();
        if (usedLower.contains(key)) {
            return false;
        }
        usedLower.insert(key);
        return true;
    };

    const QString first = assemble(stem);
    if (claim(first)) {
        return first;
    }
    for (int n = 2; n < 10000; ++n) {
        QString numbered = stem + QStringLiteral(" (%1)").arg(n);
        numbered = limitLength(numbered, kMaxComponent);
        const QString candidate = assemble(numbered);
        if (claim(candidate)) {
            return candidate;
        }
    }
    const QString fallback = assemble(stem + QStringLiteral(" (copy)"));
    usedLower.insert(fallback.toLower());
    return fallback;
}

QString assignPlaylistRelativePath(const QString &playlistName, QSet<QString> &usedLower)
{
    QString stem = sanitizeComponent(playlistName);
    if (stem.isEmpty()) {
        stem = QStringLiteral("Playlist");
    }
    auto claim = [&](const QString &relative) {
        const QString key = relative.toLower();
        if (usedLower.contains(key)) {
            return false;
        }
        usedLower.insert(key);
        return true;
    };
    const QString first = QStringLiteral("Playlists/%1.wpl").arg(stem);
    if (claim(first)) {
        return first;
    }
    for (int n = 2; n < 10000; ++n) {
        const QString candidate = QStringLiteral("Playlists/%1 (%2).wpl").arg(stem).arg(n);
        if (claim(candidate)) {
            return candidate;
        }
    }
    return QStringLiteral("Playlists/%1 (copy).wpl").arg(stem);
}

QString deviceMediaSrc(const QString &relativePath)
{
    QString path = relativePath;
    path.replace(QLatin1Char('/'), QLatin1Char('\\'));
    return QStringLiteral("..\\") + path;
}

bool pathContained(const QString &deviceRoot, const QString &relativePath)
{
    return !resolvedDevicePath(deviceRoot, relativePath, nullptr).isEmpty();
}

QString resolvedDevicePath(const QString &deviceRoot, const QString &relativePath, QString *error)
{
    auto fail = [&](const QString &message) -> QString {
        if (error) {
            *error = message;
        }
        return {};
    };

    const QString root = QFileInfo(deviceRoot).canonicalFilePath();
    if (root.isEmpty() || !QFileInfo(root).isDir()) {
        return fail(QStringLiteral("Device root is not a directory."));
    }
    const QString relative = QDir::cleanPath(relativePath);
    if (relative.isEmpty() || relative == QLatin1String(".")
        || relative.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(relative)) {
        return fail(QStringLiteral("Path escapes the device."));
    }

    const QStringList parts = relative.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString current = root;
    for (const QString &part : parts) {
        if (part == QLatin1String(".") || part == QLatin1String("..")) {
            return fail(QStringLiteral("Path escapes the device."));
        }
        const QString next = current + QLatin1Char('/') + part;
        const QFileInfo info(next);
        if (info.exists()) {
            if (info.isSymLink()) {
                return fail(QStringLiteral("Refusing to follow a symlink on the device."));
            }
            const QString canon = info.canonicalFilePath();
            if (canon.isEmpty() || (canon != root && !canon.startsWith(root + QLatin1Char('/')))) {
                return fail(QStringLiteral("Path escapes the device."));
            }
            current = canon;
        } else {
            if (!current.startsWith(root)) {
                return fail(QStringLiteral("Path escapes the device."));
            }
            current = next;
        }
    }
    if (current != root && !current.startsWith(root + QLatin1Char('/'))) {
        return fail(QStringLiteral("Path escapes the device."));
    }
    if (error) {
        error->clear();
    }
    return current;
}

} // namespace lmp
