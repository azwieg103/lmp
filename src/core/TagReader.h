// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

namespace lmp {

struct Tags {
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString genre;
    QString composer;
    int year = 0;
    int trackNumber = 0;
    int discNumber = 0;
    qint64 durationMs = 0;
    int bitrate = 0;
    QByteArray picture;
    QString pictureMime;
    bool ok = false;
};

Tags readTags(const QString &path);
// Writes text tags in place. Does not delete or truncate the file away.
bool writeTags(const QString &path, const Tags &tags, QString *error);
QStringList audioExtensions();
bool isAudioPath(const QString &path);

} // namespace lmp
