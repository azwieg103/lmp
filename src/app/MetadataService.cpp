// SPDX-License-Identifier: GPL-3.0-or-later

#include "MetadataService.h"

#include "CoverArt.h"
#include "TagReader.h"

#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QTimer>
#include <QUrlQuery>

#include <QtConcurrent>

namespace lmp {
namespace {

HttpResponse networkGet(const QUrl &url)
{
    acquireMusicBrainzPace();
    HttpResponse response;
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, coverArtUserAgent());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("Accept", "application/json");
    QNetworkReply *reply = manager.get(request);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(20000);
    loop.exec();
    if (!reply->isFinished()) {
        reply->abort();
        response.error = QStringLiteral("The album-info request timed out.");
        reply->deleteLater();
        return response;
    }
    response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    response.body = reply->readAll();
    if (reply->error() != QNetworkReply::NoError && response.status == 0) {
        response.error = reply->errorString();
    }
    reply->deleteLater();
    return response;
}

LocalTrackInfo localFrom(const TrackRecord &track)
{
    LocalTrackInfo info;
    info.id = track.id;
    info.title = track.title;
    info.artist = track.artist;
    info.albumArtist = track.albumArtist;
    info.album = track.album;
    info.genre = track.genre;
    info.year = track.year;
    info.trackNumber = track.trackNumber;
    info.discNumber = track.discNumber;
    info.durationMs = track.durationMs;
    return info;
}

FingerprintHit fingerprintTrack(const TrackRecord &track, const QString &clientKey)
{
    const QString program = fpcalcProgram();
    if (program.isEmpty() || clientKey.isEmpty() || track.path.isEmpty() || track.durationMs <= 0) {
        return {};
    }
    QProcess process;
    process.start(program, {QStringLiteral("-json"), QStringLiteral("-length"), QStringLiteral("120"), track.path});
    if (!process.waitForFinished(20000) || process.exitCode() != 0) {
        return {};
    }
    const FpcalcResult parsed = parseFpcalcJson(process.readAllStandardOutput());
    if (!parsed.ok) {
        return {};
    }
    const HttpResponse response = networkGet(acoustIdLookupUrl(clientKey, parsed.fingerprint, parsed.durationSeconds));
    if (response.status != 200) {
        return {};
    }
    const QList<FingerprintHit> hits = parseAcoustIdLookup(response.body, nullptr);
    if (hits.isEmpty()) {
        return {};
    }
    FingerprintHit best = hits.first();
    for (const FingerprintHit &hit : hits) {
        if (hit.score > best.score) {
            best = hit;
        }
    }
    best.trackId = track.id;
    return best;
}

} // namespace

MetadataService::MetadataService(Database *database, QObject *parent)
    : QObject(parent)
    , database_(database)
{
}

void MetadataService::setWriteTags(bool writeTags)
{
    writeTags_ = writeTags;
}

void MetadataService::setAcoustidClient(const QString &clientKey)
{
    acoustidClient_ = clientKey.trimmed();
    if (acoustidClient_.isEmpty()) {
        acoustidClient_ = QString::fromUtf8(qgetenv("LMP_ACOUSTID_CLIENT"));
    }
}

void MetadataService::updateAll()
{
    if (!database_ || running_) {
        return;
    }
    queue_.clear();
    for (const Database::AlbumGroup &group : database_->albumGroups()) {
        if (!group.album.trimmed().isEmpty() || !group.albumArtist.trimmed().isEmpty()) {
            queue_.append(group);
        }
    }
    if (queue_.isEmpty()) {
        emit statusMessage(QStringLiteral("No albums to update."));
        return;
    }
    emit statusMessage(QStringLiteral("Updating album info… %1 album(s).").arg(queue_.size()));
    pump();
}

void MetadataService::pump()
{
    if (running_ || queue_.isEmpty() || !database_) {
        if (!running_ && queue_.isEmpty()) {
            emit statusMessage(QStringLiteral("Album info finished."));
            emit libraryChanged();
        }
        return;
    }
    running_ = true;
    const Database::AlbumGroup group = queue_.takeFirst();
    const QList<TrackRecord> tracks = database_->tracksForAlbum(group.album);
    const QString client = acoustidClient_;
    emit statusMessage(QStringLiteral("Updating album info… %1 — %2").arg(group.albumArtist, group.album));
    auto *watcher = new QFutureWatcher<Fetch>(this);
    connect(watcher, &QFutureWatcher<Fetch>::finished, this, [this, watcher] {
        const Fetch fetch = watcher->result();
        watcher->deleteLater();
        running_ = false;
        if (!fetch.error.isEmpty() && fetch.releases.isEmpty()) {
            emit statusMessage(fetch.error);
        } else {
            const MetadataPlan plan = planAlbumInfo(fetch.tracks, fetch.releases, fetch.fingerprints);
            for (const InfoProposal &proposal : plan.automatic) {
                QString error;
                if (!applyInfoProposal(database_, proposal, writeTags_, &error) && !error.isEmpty()) {
                    emit statusMessage(error);
                }
            }
            for (const InfoProposal &proposal : plan.review) {
                queueInfoProposal(database_, proposal);
            }
            if (!plan.automatic.isEmpty() || !plan.review.isEmpty()) {
                emit statusMessage(QStringLiteral("Album info for %1 — %2: %3 applied, %4 to review.")
                                       .arg(fetch.artist, fetch.album)
                                       .arg(plan.automatic.size())
                                       .arg(plan.review.size()));
            }
        }
        pump();
    });
    watcher->setFuture(QtConcurrent::run([this, group, tracks, client] {
        return fetchAlbum(group.albumArtist, group.album, tracks, client);
    }));
}

MetadataService::Fetch MetadataService::fetchAlbum(const QString &artist, const QString &album,
                                                   const QList<TrackRecord> &tracks, const QString &clientKey) const
{
    Fetch fetch;
    fetch.artist = artist;
    fetch.album = album;
    for (const TrackRecord &track : tracks) {
        const QString owner = track.albumArtist.isEmpty() ? track.artist : track.albumArtist;
        if (owner == artist && track.album == album) {
            fetch.tracks.append(localFrom(track));
        }
    }
    QString error;
    CoverArtClient catalog([](const QUrl &url, const QByteArray &) { return networkGet(url); });
    const QList<ReleaseMatch> matches = catalog.search(artist, album, &error);
    if (!error.isEmpty() && matches.isEmpty()) {
        fetch.error = error;
        return fetch;
    }
    const int limit = qMin(3, matches.size());
    for (int i = 0; i < limit; ++i) {
        const HttpResponse response = networkGet(musicBrainzReleaseLookupUrl(matches.at(i).mbid));
        if (response.status != 200) {
            continue;
        }
        QString parseError;
        const CatalogRelease release = parseMusicBrainzRelease(response.body, &parseError);
        if (!release.mbid.isEmpty()) {
            fetch.releases.append(release);
        }
    }
    int fingerprinted = 0;
    for (const TrackRecord &track : tracks) {
        if (fingerprinted >= 2) {
            break;
        }
        const FingerprintHit hit = fingerprintTrack(track, clientKey);
        if (hit.trackId > 0) {
            fetch.fingerprints.append(hit);
            ++fingerprinted;
        }
    }
    return fetch;
}

} // namespace lmp
