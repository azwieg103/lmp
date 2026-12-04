// SPDX-License-Identifier: GPL-3.0-or-later

#include "CoverArt.h"

#include <algorithm>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QUrlQuery>

namespace lmp {
namespace {

QString luceneQuote(const QString &value)
{
    QString escaped;
    escaped.reserve(value.size());
    for (const QChar c : value) {
        if (c == QLatin1Char('\\') || c == QLatin1Char('"')) {
            escaped += QLatin1Char('\\');
        }
        escaped += c;
    }
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QMutex &pacerMutex()
{
    static QMutex mutex;
    return mutex;
}

} // namespace

QByteArray coverArtUserAgent()
{
    return QByteArray("LinuxMediaPlayer/") + LMP_VERSION + " ( https://github.com/azwieg103/lmp )";
}

QUrl musicBrainzReleaseSearchUrl(const QString &albumArtist, const QString &album)
{
    QString query;
    if (!album.isEmpty()) {
        query = QStringLiteral("release:") + luceneQuote(album);
    }
    if (!albumArtist.isEmpty()) {
        if (!query.isEmpty()) {
            query += QStringLiteral(" AND ");
        }
        query += QStringLiteral("artist:") + luceneQuote(albumArtist);
    }
    QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/release/"));
    QUrlQuery items;
    items.addQueryItem(QStringLiteral("query"), query);
    items.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    items.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(items);
    return url;
}

QUrl musicBrainzRecordingSearchUrl(const QString &title, const QString &artist)
{
    QString query;
    if (!title.isEmpty()) {
        query = QStringLiteral("recording:") + luceneQuote(title);
    }
    if (!artist.isEmpty()) {
        if (!query.isEmpty()) {
            query += QStringLiteral(" AND ");
        }
        query += QStringLiteral("artist:") + luceneQuote(artist);
    }
    QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/recording/"));
    QUrlQuery items;
    items.addQueryItem(QStringLiteral("query"), query);
    items.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    items.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(items);
    return url;
}

QList<RecordingMatch> parseMusicBrainzRecordings(const QByteArray &json, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = parseError.errorString();
        }
        return {};
    }
    QList<RecordingMatch> matches;
    const QJsonArray recordings = document.object().value(QStringLiteral("recordings")).toArray();
    for (const QJsonValue &value : recordings) {
        const QJsonObject object = value.toObject();
        RecordingMatch match;
        match.title = object.value(QStringLiteral("title")).toString();
        const QJsonArray credits = object.value(QStringLiteral("artist-credit")).toArray();
        if (!credits.isEmpty()) {
            match.artist = credits.at(0).toObject().value(QStringLiteral("name")).toString();
        }
        const QJsonArray releases = object.value(QStringLiteral("releases")).toArray();
        if (!releases.isEmpty()) {
            const QJsonObject release = releases.at(0).toObject();
            match.album = release.value(QStringLiteral("title")).toString();
            match.releaseMbid = release.value(QStringLiteral("id")).toString();
            match.year = release.value(QStringLiteral("date")).toString().left(4).toInt();
            const QJsonArray albumCredits = release.value(QStringLiteral("artist-credit")).toArray();
            if (!albumCredits.isEmpty()) {
                match.albumArtist = albumCredits.at(0).toObject().value(QStringLiteral("name")).toString();
            }
            const QJsonObject art = release.value(QStringLiteral("cover-art-archive")).toObject();
            match.hasFront = art.value(QStringLiteral("front")).toBool();
            const QJsonArray media = release.value(QStringLiteral("media")).toArray();
            if (!media.isEmpty()) {
                match.discNumber = media.at(0).toObject().value(QStringLiteral("position")).toInt();
                const QJsonArray tracks = media.at(0).toObject().value(QStringLiteral("tracks")).toArray();
                if (!tracks.isEmpty()) {
                    match.trackNumber = tracks.at(0).toObject().value(QStringLiteral("position")).toInt();
                }
            }
        }
        if (match.albumArtist.isEmpty()) {
            match.albumArtist = match.artist;
        }
        if (!match.title.isEmpty()) {
            matches.append(match);
        }
    }
    return matches;
}

QUrl coverArtFrontUrl(const QString &mbid)
{
    return QUrl(QStringLiteral("https://coverartarchive.org/release/%1/front-500").arg(mbid));
}

QList<ReleaseMatch> parseMusicBrainzReleases(const QByteArray &json, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = parseError.errorString();
        }
        return {};
    }
    QList<ReleaseMatch> matches;
    const QJsonArray releases = document.object().value(QStringLiteral("releases")).toArray();
    for (const QJsonValue &value : releases) {
        const QJsonObject object = value.toObject();
        ReleaseMatch match;
        match.mbid = object.value(QStringLiteral("id")).toString();
        match.title = object.value(QStringLiteral("title")).toString();
        match.date = object.value(QStringLiteral("date")).toString();
        match.score = object.value(QStringLiteral("score")).toInt();
        const QJsonArray credits = object.value(QStringLiteral("artist-credit")).toArray();
        if (!credits.isEmpty()) {
            match.artist = credits.at(0).toObject().value(QStringLiteral("name")).toString();
        }
        match.primaryType = object.value(QStringLiteral("release-group")).toObject().value(QStringLiteral("primary-type")).toString();
        const QJsonObject art = object.value(QStringLiteral("cover-art-archive")).toObject();
        match.hasFront = art.value(QStringLiteral("front")).toBool();
        if (!match.mbid.isEmpty()) {
            matches.append(match);
        }
    }
    return rankReleases(matches);
}

bool albumNeedsOnlineInfo(bool isNew, int missingArt, int missingYear)
{
    return isNew || missingArt > 0 || missingYear > 0;
}

QString coverFileInDirectory(const QString &directory)
{
    const QDir dir(directory);
    if (!dir.exists()) {
        return {};
    }
    const QStringList names = {QStringLiteral("Folder.jpg"), QStringLiteral("folder.jpg"), QStringLiteral("Cover.jpg"),
                               QStringLiteral("cover.jpg"), QStringLiteral("Front.jpg"), QStringLiteral("front.jpg"),
                               QStringLiteral("Folder.png"), QStringLiteral("cover.png"), QStringLiteral("front.png")};
    for (const QString &name : names) {
        const QFileInfo info(dir.filePath(name));
        if (info.exists() && info.isFile() && !info.isSymLink()) {
            return info.absoluteFilePath();
        }
    }
    const QStringList matches = dir.entryList({QStringLiteral("front.*"), QStringLiteral("cover.*"), QStringLiteral("folder.*")},
                                              QDir::Files | QDir::NoSymLinks);
    for (const QString &name : matches) {
        if (!name.startsWith(QLatin1Char('.'))) {
            return dir.filePath(name);
        }
    }
    return {};
}

QList<ReleaseMatch> rankReleases(QList<ReleaseMatch> matches)
{
    std::sort(matches.begin(), matches.end(), [](const ReleaseMatch &a, const ReleaseMatch &b) {
        if (a.hasFront != b.hasFront) {
            return a.hasFront;
        }
        const bool aAlbum = a.primaryType.compare(QLatin1String("Album"), Qt::CaseInsensitive) == 0;
        const bool bAlbum = b.primaryType.compare(QLatin1String("Album"), Qt::CaseInsensitive) == 0;
        if (aAlbum != bAlbum) {
            return aAlbum;
        }
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return a.mbid < b.mbid;
    });
    return matches;
}

void RequestPacer::setIntervalMs(qint64 intervalMs)
{
    intervalMs_ = intervalMs < 0 ? 0 : intervalMs;
}

void RequestPacer::setClock(std::function<qint64()> nowMs)
{
    clock_ = std::move(nowMs);
}

void RequestPacer::setSleeper(std::function<void(qint64)> sleepMs)
{
    sleeper_ = std::move(sleepMs);
}

void RequestPacer::acquire()
{
    QMutexLocker locker(&pacerMutex());
    const qint64 now = clock_ ? clock_() : QDateTime::currentMSecsSinceEpoch();
    if (lastMs_ >= 0) {
        const qint64 wait = intervalMs_ - (now - lastMs_);
        if (wait > 0) {
            if (sleeper_) {
                sleeper_(wait);
            } else {
                QThread::msleep(static_cast<unsigned long>(wait));
            }
        }
    }
    lastMs_ = clock_ ? clock_() : QDateTime::currentMSecsSinceEpoch();
}

void acquireMusicBrainzPace()
{
    static RequestPacer pacer;
    pacer.acquire();
}

CoverArtClient::CoverArtClient(HttpGet get)
    : get_(std::move(get))
{
}

QList<ReleaseMatch> CoverArtClient::search(const QString &albumArtist, const QString &album, QString *error) const
{
    if (album.trimmed().isEmpty() && albumArtist.trimmed().isEmpty()) {
        if (error) {
            *error = QStringLiteral("Album name is empty.");
        }
        return {};
    }
    const HttpResponse response = get_(musicBrainzReleaseSearchUrl(albumArtist.trimmed(), album.trimmed()), coverArtUserAgent());
    if (!response.error.isEmpty() && response.status == 0) {
        if (error) {
            *error = response.error;
        }
        return {};
    }
    if (response.status != 200) {
        if (error) {
            *error = QStringLiteral("MusicBrainz returned HTTP %1.").arg(response.status);
        }
        return {};
    }
    return parseMusicBrainzReleases(response.body, error);
}

QByteArray CoverArtClient::downloadFront(const QString &mbid, QString *error) const
{
    const HttpResponse response = get_(coverArtFrontUrl(mbid), coverArtUserAgent());
    if (!response.error.isEmpty() && response.status == 0) {
        if (error) {
            *error = response.error;
        }
        return {};
    }
    if (response.status == 404) {
        if (error) {
            *error = QStringLiteral("Cover Art Archive has no front image.");
        }
        return {};
    }
    if (response.status != 200 || response.body.isEmpty()) {
        if (error) {
            *error = QStringLiteral("Cover Art Archive returned HTTP %1.").arg(response.status);
        }
        return {};
    }
    return response.body;
}

ArtResult CoverArtClient::lookupBest(const QString &albumArtist, const QString &album) const
{
    ArtResult result;
    QString error;
    result.matches = search(albumArtist, album, &error);
    if (!error.isEmpty() && result.matches.isEmpty()) {
        result.error = error;
        return result;
    }
    int tries = 0;
    for (const ReleaseMatch &match : result.matches) {
        if (tries >= 3) {
            break;
        }
        if (!match.hasFront && tries > 0) {
            continue;
        }
        ++tries;
        QString downloadError;
        const QByteArray image = downloadFront(match.mbid, &downloadError);
        if (!image.isEmpty()) {
            result.found = true;
            result.match = match;
            result.image = image;
            return result;
        }
    }
        result.error = result.matches.isEmpty()
            ? (error.isEmpty() ? QStringLiteral("No MusicBrainz release matched.") : error)
            : QStringLiteral("No front cover was available.");
        if (!result.matches.isEmpty()) {
            result.match = result.matches.first();
        }
        return result;
}

} // namespace lmp
