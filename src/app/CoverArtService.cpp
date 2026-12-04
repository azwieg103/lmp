// SPDX-License-Identifier: GPL-3.0-or-later

#include "CoverArtService.h"

#include "Paths.h"

#include <QBuffer>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QFutureWatcher>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <QtConcurrent>

namespace lmp {
namespace {

HttpResponse networkGet(const QUrl &url, const QByteArray &userAgent)
{
    acquireMusicBrainzPace();
    HttpResponse response;
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    if (url.host().contains(QLatin1String("musicbrainz.org"))) {
        request.setRawHeader("Accept", "application/json");
    }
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
        response.error = QStringLiteral("The artwork request timed out.");
        reply->deleteLater();
        return response;
    }
    response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    response.body = reply->readAll();
    response.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    if (reply->error() != QNetworkReply::NoError && response.status == 0) {
        response.error = reply->errorString();
    }
    reply->deleteLater();
    return response;
}

} // namespace

CoverArtService::CoverArtService(Database *database, QObject *parent)
    : QObject(parent)
    , database_(database)
{
}

void CoverArtService::setEnabled(bool enabled)
{
    enabled_ = enabled;
    if (!enabled_) {
        queue_.clear();
    }
}

bool CoverArtService::isEnabled() const
{
    return enabled_;
}

namespace {

QString localArtForAlbum(Database *database, const QString &albumArtist, const QString &album)
{
    if (!database) {
        return {};
    }
    for (const TrackRecord &track : database->tracksForAlbum(album)) {
        const QString artist = track.albumArtist.isEmpty() ? track.artist : track.albumArtist;
        if (artist != albumArtist) {
            continue;
        }
        if (!track.artworkPath.isEmpty() && QFileInfo::exists(track.artworkPath)) {
            return track.artworkPath;
        }
        const QString beside = coverFileInDirectory(QFileInfo(track.path).absolutePath());
        if (!beside.isEmpty()) {
            database->setAlbumArtworkIfMissing(albumArtist, album, beside);
            return beside;
        }
    }
    return {};
}

} // namespace

void CoverArtService::updateMissing()
{
    if (!enabled_ || !database_) {
        emit statusMessage(QStringLiteral("Online album art lookup is turned off."));
        return;
    }
    const QList<Database::AlbumGroup> missing = database_->albumsMissingArt();
    if (missing.isEmpty()) {
        emit statusMessage(QStringLiteral("Every album already has artwork."));
        return;
    }
    batchTotal_ = missing.size();
    batchDone_ = 0;
    bool filledLocally = false;
    for (const Database::AlbumGroup &group : missing) {
        if (!localArtForAlbum(database_, group.albumArtist, group.album).isEmpty()) {
            filledLocally = true;
            continue;
        }
        enqueue({group.albumArtist, group.album, false});
    }
    if (filledLocally) {
        emit artworkUpdated();
    }
    emit statusMessage(QStringLiteral("Updating album info… %1 album(s).").arg(missing.size()));
}

void CoverArtService::updateAfterScan(const QStringList &previousAlbumKeys)
{
    if (!enabled_ || !database_) {
        emit statusMessage(QStringLiteral("Album info lookup is turned off."));
        return;
    }
    QSet<QString> previous;
    for (const QString &key : previousAlbumKeys) {
        previous.insert(key);
    }
    QList<Job> jobs;
    for (const Database::AlbumGroup &group : database_->albumGroups()) {
        const QString key = group.albumArtist + QLatin1Char('\n') + group.album;
        const bool isNew = !previous.contains(key);
        if (!albumNeedsOnlineInfo(isNew, group.missingArt, group.missingYear)) {
            continue;
        }
        jobs.append({group.albumArtist, group.album, false});
    }
    if (jobs.isEmpty()) {
        emit statusMessage(QStringLiteral("Album info is up to date."));
        return;
    }
    batchTotal_ = jobs.size();
    batchDone_ = 0;
    for (const Job &job : jobs) {
        enqueue(job);
    }
    emit statusMessage(QStringLiteral("Updating album info… %1 album(s).").arg(jobs.size()));
}

void CoverArtService::updateAlbum(const QString &albumArtist, const QString &album, bool writeBesideFiles)
{
    if (!enabled_) {
        emit statusMessage(QStringLiteral("Online album art lookup is turned off. Turn it on in Tools → Options."));
        return;
    }
    enqueue({albumArtist, album, writeBesideFiles});
}

void CoverArtService::findAlbumInfo(const QString &albumArtist, const QString &album, QWidget *parent)
{
    if (!enabled_) {
        QMessageBox::information(parent, QStringLiteral("Find album info"),
                                 QStringLiteral("Online album art lookup is turned off. Turn it on in Tools → Options."));
        return;
    }
    emit statusMessage(QStringLiteral("Searching MusicBrainz for %1 — %2").arg(albumArtist, album));
    auto *watcher = new QFutureWatcher<QList<ReleaseMatch>>(this);
    connect(watcher, &QFutureWatcher<QList<ReleaseMatch>>::finished, this, [this, watcher, parent, albumArtist, album] {
        const QList<ReleaseMatch> matches = watcher->result();
        watcher->deleteLater();
        if (matches.isEmpty()) {
            emit statusMessage(QStringLiteral("MusicBrainz did not match %1 — %2.").arg(albumArtist, album));
            return;
        }
        QDialog dialog(parent);
        dialog.setWindowTitle(QStringLiteral("Find album info"));
        dialog.resize(520, 360);
        auto *layout = new QVBoxLayout(&dialog);
        layout->addWidget(new QLabel(QStringLiteral("Choose a MusicBrainz release. The front cover is saved for this album."), &dialog));
        auto *list = new QListWidget(&dialog);
        for (const ReleaseMatch &match : matches) {
            const QString line = QStringLiteral("%1 — %2 (%3, %4)%5")
                                     .arg(match.artist, match.title,
                                          match.date.isEmpty() ? QStringLiteral("unknown date") : match.date.left(4),
                                          match.primaryType.isEmpty() ? QStringLiteral("Release") : match.primaryType,
                                          match.hasFront ? QString() : QStringLiteral(" — no front cover"));
            auto *item = new QListWidgetItem(line);
            item->setData(Qt::UserRole, match.mbid);
            list->addItem(item);
        }
        list->setCurrentRow(0);
        layout->addWidget(list, 1);
        auto *buttons = new QHBoxLayout;
        auto *ok = new QPushButton(QStringLiteral("Use this cover"), &dialog);
        auto *cancel = new QPushButton(QStringLiteral("Cancel"), &dialog);
        buttons->addStretch(1);
        buttons->addWidget(ok);
        buttons->addWidget(cancel);
        layout->addLayout(buttons);
        QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted || !list->currentItem()) {
            return;
        }
        const QString mbid = list->currentItem()->data(Qt::UserRole).toString();
        emit statusMessage(QStringLiteral("Downloading cover art…"));
        auto *download = new QFutureWatcher<ArtResult>(this);
        connect(download, &QFutureWatcher<ArtResult>::finished, this, [this, download, albumArtist, album] {
            const ArtResult result = download->result();
            download->deleteLater();
            applyImage({albumArtist, album, true}, result);
        });
        download->setFuture(QtConcurrent::run([mbid] {
            CoverArtClient client(networkGet);
            QString error;
            ArtResult result;
            result.image = client.downloadFront(mbid, &error);
            result.found = !result.image.isEmpty();
            result.error = error;
            result.match.mbid = mbid;
            return result;
        }));
    });
    watcher->setFuture(QtConcurrent::run([albumArtist, album] {
        CoverArtClient client(networkGet);
        QString error;
        return client.search(albumArtist, album, &error);
    }));
}

void CoverArtService::enqueue(const Job &job)
{
    if (job.album.trimmed().isEmpty() && job.albumArtist.trimmed().isEmpty()) {
        return;
    }
    for (const Job &queued : queue_) {
        if (queued.albumArtist == job.albumArtist && queued.album == job.album) {
            return;
        }
    }
    queue_.append(job);
    pump();
}

void CoverArtService::pump()
{
    if (running_ || queue_.isEmpty() || !enabled_) {
        return;
    }
    running_ = true;
    const Job job = queue_.takeFirst();
    const int step = batchDone_ + 1;
    const int total = qMax(batchTotal_, step);
    emit statusMessage(QStringLiteral("Updating album info… %1 of %2: %3 — %4")
                           .arg(step)
                           .arg(total)
                           .arg(job.albumArtist, job.album));
    auto *watcher = new QFutureWatcher<ArtResult>(this);
    connect(watcher, &QFutureWatcher<ArtResult>::finished, this, [this, watcher, job] {
        const ArtResult result = watcher->result();
        watcher->deleteLater();
        running_ = false;
        applyImage(job, result);
        pump();
    });
    watcher->setFuture(QtConcurrent::run([job] {
        CoverArtClient client(networkGet);
        return client.lookupBest(job.albumArtist, job.album);
    }));
}

QString CoverArtService::cacheImage(const QByteArray &image, const QString &mbid)
{
    ensureDirectory(cacheDirectory() + QStringLiteral("/coverart"));
    const QString path = cacheDirectory() + QStringLiteral("/coverart/") + mbid + QStringLiteral(".jpg");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return {};
    }
    file.write(image);
    return path;
}

void CoverArtService::writeBeside(Database *database, const QString &albumArtist, const QString &album, const QString &imagePath)
{
    if (!database) {
        return;
    }
    QSet<QString> directories;
    for (const TrackRecord &track : database->tracksForAlbum(album)) {
        const QString artist = track.albumArtist.isEmpty() ? track.artist : track.albumArtist;
        if (artist != albumArtist) {
            continue;
        }
        const QString dir = QFileInfo(track.path).absolutePath();
        if (!dir.isEmpty()) {
            directories.insert(dir);
        }
    }
    QImage image(imagePath);
    if (image.isNull()) {
        return;
    }
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "JPEG", 90)) {
        return;
    }
    QImage small = image.scaled(200, 200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray smallJpeg;
    QBuffer smallBuffer(&smallJpeg);
    smallBuffer.open(QIODevice::WriteOnly);
    small.save(&smallBuffer, "JPEG", 85);
    for (const QString &dir : directories) {
        QFile folder(dir + QStringLiteral("/Folder.jpg"));
        if (folder.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            folder.write(jpeg);
        }
        QFile thumb(dir + QStringLiteral("/AlbumArtSmall.jpg"));
        if (thumb.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            thumb.write(smallJpeg.isEmpty() ? jpeg : smallJpeg);
        }
    }
}

void CoverArtService::applyImage(const Job &job, const ArtResult &result)
{
    ++batchDone_;
    int year = 0;
    if (result.match.date.size() >= 4) {
        year = result.match.date.left(4).toInt();
    }
    if (!job.writeBesideFiles && database_ && year > 0) {
        database_->setAlbumYearIfMissing(job.albumArtist, job.album, year);
    }
    if (!result.found || result.image.isEmpty()) {
        if (database_) {
            for (const TrackRecord &track : database_->tracksForAlbum(job.album)) {
                const QString artist = track.albumArtist.isEmpty() ? track.artist : track.albumArtist;
                if (artist == job.albumArtist) {
                    database_->noteArtFailure(track.id, job.albumArtist, job.album,
                                              result.error.isEmpty() ? QStringLiteral("No cover art was found") : result.error);
                    break;
                }
            }
        }
        if (!job.writeBesideFiles && year > 0) {
            emit statusMessage(QStringLiteral("Saved the release year for %1 — %2.").arg(job.albumArtist, job.album));
        } else {
            emit statusMessage(result.error.isEmpty()
                                   ? QStringLiteral("No cover art for %1 — %2.").arg(job.albumArtist, job.album)
                                   : result.error);
        }
        if (queue_.isEmpty()) {
            emit statusMessage(QStringLiteral("Album info finished."));
        }
        return;
    }
    QImage image;
    if (!image.loadFromData(result.image)) {
        emit statusMessage(QStringLiteral("The downloaded cover for %1 was not an image.").arg(job.album));
        return;
    }
    const QString mbid = result.match.mbid.isEmpty() ? QStringLiteral("cover") : result.match.mbid;
    const QString path = cacheImage(result.image, mbid);
    if (path.isEmpty() || !database_) {
        emit statusMessage(QStringLiteral("Could not store the cover art."));
        return;
    }
    if (job.writeBesideFiles) {
        database_->setAlbumArtwork(job.albumArtist, job.album, path);
        writeBeside(database_, job.albumArtist, job.album, path);
    } else {
        database_->setAlbumArtworkIfMissing(job.albumArtist, job.album, path);
    }
    emit artworkUpdated();
    emit statusMessage(queue_.isEmpty()
                           ? QStringLiteral("Album info finished.")
                           : QStringLiteral("Updated album info for %1 — %2.").arg(job.albumArtist, job.album));
}

void CoverArtService::requestArtist(const QString &artist, bool force)
{
    const QString name = artist.trimmed();
    if (name.isEmpty()) {
        emit artistInfoReady(name, QString(), QString(), QString());
        return;
    }
    const QString dir = cacheDirectory() + QStringLiteral("/artists");
    ensureDirectory(dir);
    const QString key = QString::fromLatin1(QCryptographicHash::hash(name.toLower().toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString jsonPath = dir + QLatin1Char('/') + key + QStringLiteral(".json");
    if (!force && QFileInfo::exists(jsonPath)) {
        QFile file(jsonPath);
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
            emit artistInfoReady(name, object.value(QStringLiteral("summary")).toString(),
                                 object.value(QStringLiteral("image")).toString(),
                                 object.value(QStringLiteral("attribution")).toString());
            return;
        }
    }
    auto *watcher = new QFutureWatcher<QJsonObject>(this);
    connect(watcher, &QFutureWatcher<QJsonObject>::finished, this, [this, watcher, name, jsonPath] {
        const QJsonObject object = watcher->result();
        watcher->deleteLater();
        QFile file(jsonPath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
        }
        emit artistInfoReady(name, object.value(QStringLiteral("summary")).toString(),
                             object.value(QStringLiteral("image")).toString(),
                             object.value(QStringLiteral("attribution")).toString());
    });
    watcher->setFuture(QtConcurrent::run([name, dir, key] {
        QJsonObject stored;
        stored.insert(QStringLiteral("attribution"), QStringLiteral("MusicBrainz and Wikipedia"));
        const QByteArray agent = coverArtUserAgent();
        QUrl search(QStringLiteral("https://musicbrainz.org/ws/2/artist/"));
        QUrlQuery items;
        items.addQueryItem(QStringLiteral("query"), QStringLiteral("artist:") + name);
        items.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
        items.addQueryItem(QStringLiteral("limit"), QStringLiteral("1"));
        search.setQuery(items);
        const HttpResponse found = networkGet(search, agent);
        const QJsonArray artists = QJsonDocument::fromJson(found.body).object().value(QStringLiteral("artists")).toArray();
        if (artists.isEmpty()) {
            stored.insert(QStringLiteral("summary"), QStringLiteral("No artist summary was found."));
            return stored;
        }
        const QString mbid = artists.at(0).toObject().value(QStringLiteral("id")).toString();
        QUrl detail(QStringLiteral("https://musicbrainz.org/ws/2/artist/") + mbid);
        QUrlQuery detailQuery;
        detailQuery.addQueryItem(QStringLiteral("inc"), QStringLiteral("url-rels"));
        detailQuery.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
        detail.setQuery(detailQuery);
        const HttpResponse rels = networkGet(detail, agent);
        QString wikiTitle;
        const QJsonArray relations = QJsonDocument::fromJson(rels.body).object().value(QStringLiteral("relations")).toArray();
        for (const QJsonValue &value : relations) {
            const QJsonObject relation = value.toObject();
            const QString type = relation.value(QStringLiteral("type")).toString();
            const QString resource = relation.value(QStringLiteral("url")).toObject().value(QStringLiteral("resource")).toString();
            if (type == QLatin1String("wikipedia") && resource.contains(QStringLiteral("en.wikipedia.org"))) {
                wikiTitle = QUrl(resource).fileName(QUrl::FullyDecoded);
                break;
            }
        }
        if (wikiTitle.isEmpty()) {
            stored.insert(QStringLiteral("summary"), QStringLiteral("MusicBrainz has this artist, but no English Wikipedia summary."));
            return stored;
        }
        const QUrl summaryUrl(QStringLiteral("https://en.wikipedia.org/api/rest_v1/page/summary/") + QString::fromUtf8(QUrl::toPercentEncoding(wikiTitle)));
        const HttpResponse summary = networkGet(summaryUrl, agent);
        const QJsonObject page = QJsonDocument::fromJson(summary.body).object();
        stored.insert(QStringLiteral("summary"), page.value(QStringLiteral("extract")).toString());
        const QString thumb = page.value(QStringLiteral("thumbnail")).toObject().value(QStringLiteral("source")).toString();
        if (!thumb.isEmpty()) {
            const HttpResponse image = networkGet(QUrl(thumb), agent);
            if (image.status == 200 && !image.body.isEmpty()) {
                const QString imagePath = dir + QLatin1Char('/') + key + QStringLiteral(".img");
                QFile imageFile(imagePath);
                if (imageFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    imageFile.write(image.body);
                    stored.insert(QStringLiteral("image"), imagePath);
                }
            }
        }
        return stored;
    }));
}

} // namespace lmp
