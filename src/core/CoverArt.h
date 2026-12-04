// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

#include <functional>

namespace lmp {

struct HttpResponse {
    int status = 0;
    QByteArray body;
    QString contentType;
    QString error;
};

using HttpGet = std::function<HttpResponse(const QUrl &url, const QByteArray &userAgent)>;

struct ReleaseMatch {
    QString mbid;
    QString title;
    QString artist;
    QString date;
    QString primaryType;
    int score = 0;
    bool hasFront = false;
};

struct ArtResult {
    ReleaseMatch match;
    QList<ReleaseMatch> matches;
    QByteArray image;
    QString error;
    bool found = false;
};

QByteArray coverArtUserAgent();
QUrl musicBrainzReleaseSearchUrl(const QString &albumArtist, const QString &album);
QUrl musicBrainzRecordingSearchUrl(const QString &title, const QString &artist);

struct RecordingMatch {
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString releaseMbid;
    int trackNumber = 0;
    int discNumber = 0;
    int year = 0;
    bool hasFront = false;
};

QList<RecordingMatch> parseMusicBrainzRecordings(const QByteArray &json, QString *error);
QUrl coverArtFrontUrl(const QString &mbid);

QList<ReleaseMatch> parseMusicBrainzReleases(const QByteArray &json, QString *error);
QList<ReleaseMatch> rankReleases(QList<ReleaseMatch> matches);

// An album needs a MusicBrainz lookup when it was just added to the library
// or when its tracks are missing a cover or a year. The lookup updates the
// library only; it does not decide to rewrite source files.
bool albumNeedsOnlineInfo(bool isNew, int missingArt, int missingYear);
QString coverFileInDirectory(const QString &directory);

// One shared limiter for MusicBrainz, AcoustID, and artwork lookups.
void acquireMusicBrainzPace();

class RequestPacer {
public:
    void setIntervalMs(qint64 intervalMs);
    void setClock(std::function<qint64()> nowMs);
    void setSleeper(std::function<void(qint64)> sleepMs);
    void acquire();

private:
    qint64 intervalMs_ = 1000;
    qint64 lastMs_ = -1;
    std::function<qint64()> clock_;
    std::function<void(qint64)> sleeper_;
};

class CoverArtClient {
public:
    explicit CoverArtClient(HttpGet get);

    QList<ReleaseMatch> search(const QString &albumArtist, const QString &album, QString *error) const;
    QByteArray downloadFront(const QString &mbid, QString *error) const;
    ArtResult lookupBest(const QString &albumArtist, const QString &album) const;

private:
    HttpGet get_;
};

} // namespace lmp
