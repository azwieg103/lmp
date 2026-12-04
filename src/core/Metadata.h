// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Database.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

namespace lmp {

// A release track as returned by MusicBrainz (or a test double).
struct CatalogTrack {
    QString title;
    QString artist;
    int trackNumber = 0;
    int discNumber = 1;
    int durationMs = 0;
};

struct CatalogRelease {
    QString mbid;
    QString title;
    QString artist;
    QString genre;
    int year = 0;
    QList<CatalogTrack> tracks;
};

struct LocalTrackInfo {
    qint64 id = 0;
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString genre;
    int year = 0;
    int trackNumber = 0;
    int discNumber = 0;
    qint64 durationMs = 0;
};

// AcoustID (or a test double). score is 0..100. album is the release-group title.
struct FingerprintHit {
    qint64 trackId = 0;
    int score = 0;
    QString title;
    QString artist;
    QString album;
    QString releaseMbid;
};

struct ProposedInfo {
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString genre;
    int year = 0;
    int trackNumber = 0;
    int discNumber = 0;
};

struct InfoProposal {
    qint64 trackId = 0;
    int confidence = 0;
    QString reason;
    ProposedInfo fields;
};

struct MetadataPlan {
    QList<InfoProposal> automatic;
    QList<InfoProposal> review;
};

// 90 and above is applied by itself. 55..89 waits in Review album info.
// Anything weaker is ignored.
constexpr int kMetadataAutoConfidence = 90;
constexpr int kMetadataReviewConfidence = 55;

QString metadataKey(const QString &text);

CatalogRelease parseMusicBrainzRelease(const QByteArray &json, QString *error);
QUrl musicBrainzReleaseLookupUrl(const QString &mbid);

QList<FingerprintHit> parseAcoustIdLookup(const QByteArray &json, QString *error);
QUrl acoustIdLookupUrl(const QString &clientKey, const QString &fingerprint, int durationSeconds);

struct FpcalcResult {
    QString fingerprint;
    int durationSeconds = 0;
    bool ok = false;
};
FpcalcResult parseFpcalcJson(const QByteArray &json);
QString fpcalcProgram();

MetadataPlan planAlbumInfo(const QList<LocalTrackInfo> &tracks, const QList<CatalogRelease> &candidates,
                           const QList<FingerprintHit> &fingerprints);

// Writes the library row and, only when writeFiles is true, the file tags.
// The original library values are kept once so the change can be reverted.
// The file is never deleted.
bool applyInfoProposal(Database *database, const InfoProposal &proposal, bool writeFiles, QString *error);
bool queueInfoProposal(Database *database, const InfoProposal &proposal);
bool revertTrackInfo(Database *database, qint64 trackId, bool writeFiles, QString *error);

} // namespace lmp
