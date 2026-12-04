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
QStringList audioExtensions();
bool isAudioPath(const QString &path);

} // namespace lmp
