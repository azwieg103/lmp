// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoverArt.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace lmp {

struct CdTrack {
    int number = 0;
    int offsetSectors = 0;
    int lengthSectors = 0;
    QString title;
    QString artist;
    QString album;
    QString albumArtist;
    int year = 0;
    QString genre;
};

struct CdToc {
    QString device;
    QList<CdTrack> tracks;
    int leadoutSectors = 0;
    bool valid() const { return !tracks.isEmpty() && leadoutSectors > tracks.last().offsetSectors; }
};

QStringList audioCdDevices();
QStringList availableRipFormats();
bool ripToolAvailable(const QString &format);

// MusicBrainz disc ID from CD sector offsets. The first track offset includes
// the standard 150-sector pregap when the drive reports a start of 0.
QString musicBrainzDiscId(const CdToc &toc);
CdToc tocFromCdparanoia(const QString &output, const QString &device);
QList<CdTrack> tracksFromMusicBrainzDisc(const QByteArray &json, QString *error);
QList<CdTrack> lookupDisc(const CdToc &toc, const HttpGet &get, QString *error);

QString expandRipPattern(const QString &pattern, const CdTrack &track, const QString &extension);

struct RipPlan {
    QString wavPath;
    QString outputPath;
    QStringList arguments;
    QString encoder;
    QString error;
};

RipPlan planRip(const QString &folder, const QString &pattern, const QString &format, int quality, const CdTrack &track);

struct RipResult {
    bool ok = false;
    QString message;
    QString outputPath;
};

RipResult ripCdTrack(const QString &device, const CdTrack &track, const QString &folder, const QString &pattern,
                     const QString &format, int quality);
QList<CdTrack> lookupDiscOnline(const CdToc &toc, QString *error);
CdToc readCdToc(const QString &device, QString *error);

} // namespace lmp
