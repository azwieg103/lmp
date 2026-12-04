// SPDX-License-Identifier: GPL-3.0-or-later

#include "GoogleSession.h"

#include "Database.h"
#include "GoogleClient.h"
#include "KeychainStore.h"
#include "PhotosPicker.h"
#include "YouTubeSync.h"
#include "GoogleCredentials.h"

#include <QDate>
#include <QDesktopServices>
#include <QEventLoop>
#include <QHostAddress>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QDateTime>
#include <QDeadlineTimer>

#include <memory>
#include <QProgressDialog>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

namespace lmp {
namespace {

constexpr auto kSecret = "google-client-secret";
constexpr auto kRefresh = "google-refresh-token";

class Network final : public HttpTransport {
public:
    HttpReply send(const QString &method, const QUrl &url, const QByteArray &body, const QByteArray &contentType,
                   const QByteArray &bearer, const QList<QPair<QByteArray, QByteArray>> &extra) override
    {
        QNetworkRequest request(url);
        if (!bearer.isEmpty()) {
            request.setRawHeader("Authorization", "Bearer " + bearer);
        }
        if (!contentType.isEmpty()) {
            request.setHeader(QNetworkRequest::ContentTypeHeader, QString::fromUtf8(contentType));
        }
        for (const auto &header : extra) {
            request.setRawHeader(header.first, header.second);
        }
        QNetworkReply *reply = nullptr;
        if (method == QLatin1String("POST")) {
            reply = http.post(request, body);
        } else if (method == QLatin1String("DELETE")) {
            reply = http.deleteResource(request);
        } else {
            reply = http.get(request);
        }
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(120000, &loop, &QEventLoop::quit);
        loop.exec();
        HttpReply result;
        if (!reply->isFinished()) {
            reply->abort();
            result.error = QStringLiteral("Google is offline. Nothing was changed.");
            reply->deleteLater();
            return result;
        }
        result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        result.body = reply->readAll();
        result.headers = reply->rawHeaderPairs();
        if (reply->error() != QNetworkReply::NoError && result.status == 0) {
            result.error = reply->errorString();
        }
        reply->deleteLater();
        return result;
    }

private:
    QNetworkAccessManager http;
};

bool acceptMatch(QWidget *parent, const QString &localName, const YoutubeCandidate &hit)
{
    const auto answer = QMessageBox::question(
        parent, QStringLiteral("Check this YouTube match"),
        QStringLiteral("%1\n\nSuggested: %2\nChannel: %3\nConfidence: %4%\n\nUse this video?")
            .arg(localName, hit.title, hit.channel)
            .arg(hit.confidence));
    return answer == QMessageBox::Yes;
}

} // namespace

GoogleSession::GoogleSession(Database *database, QObject *parent)
    : QObject(parent)
    , db_(database)
{
}

void GoogleSession::apply(const Settings &settings)
{
    settings_ = settings;
    account_ = settings.googleAccountLabel;
}

QStringList GoogleSession::scopesFor(const Settings &settings) const
{
    return googleAccountScopes(settings.googleYouTube, settings.googlePhotos);
}

GoogleOAuthClient GoogleSession::oauthClient() const
{
    QString overrideSecret;
    if (!settings_.googleClientId.trimmed().isEmpty()) {
        KeychainStore store;
        QString error;
        overrideSecret = store.read(QLatin1String(kSecret), &error);
    }
    return resolveGoogleOAuthClient(settings_.googleClientId, overrideSecret, QString::fromUtf8(kEmbeddedGoogleClientId),
                                    QString::fromUtf8(kEmbeddedGoogleClientSecret));
}

QString GoogleSession::storeTokens(const QString &refreshToken)
{
    KeychainStore store;
    QString error;
    if (!refreshToken.isEmpty() && !store.write(QLatin1String(kRefresh), refreshToken, &error)) {
        return error;
    }
    return {};
}

QString GoogleSession::ensureAccess()
{
    if (!accessToken_.isEmpty()) {
        return {};
    }
    KeychainStore store;
    QString error;
    const QString refreshToken = store.read(QLatin1String(kRefresh), &error);
    const GoogleOAuthClient creds = oauthClient();
    if (refreshToken.isEmpty() || creds.clientId.isEmpty() || creds.clientSecret.isEmpty()) {
        if (creds.clientId.isEmpty()) {
            return googleSignInUnavailableMessage();
        }
        return QStringLiteral("Sign in with Google from Options → Google Account first.");
    }
    Network network;
    GoogleClient client(&network);
    const YoutubeToken token = client.refresh(creds.clientId, creds.clientSecret, refreshToken);
    if (token.accessToken.isEmpty()) {
        if (token.revoked) {
            store.remove(QLatin1String(kRefresh), &error);
            accessToken_.clear();
        }
        return token.error.isEmpty() ? QStringLiteral("Google sign-in expired. Sign in again.") : token.error;
    }
    accessToken_ = token.accessToken.toUtf8();
    if (!token.refreshToken.isEmpty() && token.refreshToken != refreshToken) {
        store.write(QLatin1String(kRefresh), token.refreshToken, &error);
    }
    return {};
}

QString GoogleSession::signIn(QWidget *parent)
{
    const QStringList scopes = scopesFor(settings_);
    if (scopes.isEmpty()) {
        return QStringLiteral("Turn on YouTube playlists or Google Photos first.");
    }
    const GoogleOAuthClient creds = oauthClient();
    if (creds.clientId.isEmpty() || creds.clientSecret.isEmpty()) {
        return googleSignInUnavailableMessage();
    }
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) {
        return QStringLiteral("Could not open a local address for Google sign-in.");
    }
    const QString redirect = QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort());
    const QByteArray verifier = makePkceVerifier();
    const QByteArray state = makePkceVerifier().left(24);
    const QUrl url = googleAuthorizationUrl(creds.clientId, redirect, QString::fromLatin1(state),
                                            pkceChallengeS256(verifier), scopes);
    QDesktopServices::openUrl(url);
    QEventLoop loop;
    QByteArray request;
    QTcpSocket *socket = nullptr;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&server, &QTcpServer::newConnection, &loop, &QEventLoop::quit);
    timeout.start(180000);
    loop.exec();
    if (!server.hasPendingConnections()) {
        return QStringLiteral("Google sign-in was not finished.");
    }
    socket = server.nextPendingConnection();
    QTimer readTimer;
    readTimer.setSingleShot(true);
    QObject::connect(socket, &QTcpSocket::readyRead, &loop, &QEventLoop::quit);
    QObject::connect(&readTimer, &QTimer::timeout, &loop, &QEventLoop::quit);
    readTimer.start(10000);
    while (!request.contains("\r\n\r\n") && readTimer.isActive()) {
        request += socket->readAll();
        loop.exec();
    }
    request += socket->readAll();
    const QByteArray page = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"
                            "<html><body><p>You can close this tab and return to Linux Media Player.</p></body></html>";
    socket->write(page);
    socket->flush();
    socket->disconnectFromHost();
    const int queryStart = request.indexOf(' ');
    const int queryEnd = request.indexOf(' ', queryStart + 1);
    QUrl requestUrl(QStringLiteral("http://127.0.0.1") + QString::fromUtf8(request.mid(queryStart + 1, queryEnd - queryStart - 1)));
    const QUrlQuery query(requestUrl);
    if (query.queryItemValue(QStringLiteral("state")) != QString::fromLatin1(state)) {
        return QStringLiteral("Google sign-in did not match this window. Try again.");
    }
    if (!query.queryItemValue(QStringLiteral("error")).isEmpty()) {
        return QStringLiteral("Google did not grant access.");
    }
    Network network;
    GoogleClient client(&network);
    const YoutubeToken token = client.exchangeCode(query.queryItemValue(QStringLiteral("code")), creds.clientId,
                                                   creds.clientSecret, redirect, verifier);
    if (token.accessToken.isEmpty()) {
        return token.error.isEmpty() ? QStringLiteral("Google sign-in failed.") : token.error;
    }
    accessToken_ = token.accessToken.toUtf8();
    if (QString saved = storeTokens(token.refreshToken); !saved.isEmpty()) {
        return saved;
    }
    account_ = client.accountEmail();
    if (account_.isEmpty() && settings_.googleYouTube) {
        account_ = client.channelTitle();
    }
    if (account_.isEmpty()) {
        account_ = QStringLiteral("Signed in");
    }
    settings_.googleAccountLabel = account_;
    emit statusMessage(QStringLiteral("Signed in as %1").arg(account_));
    Q_UNUSED(parent);
    return {};
}

void GoogleSession::signOut()
{
    KeychainStore store;
    QString error;
    store.remove(QLatin1String(kRefresh), &error);
    accessToken_.clear();
    account_.clear();
    settings_.googleAccountLabel.clear();
    clearPhotos();
    emit statusMessage(QStringLiteral("Signed out of Google."));
}

QString GoogleSession::syncYoutubePlaylist(qint64 playlistId, QWidget *parent)
{
    if (QString error = ensureAccess(); !error.isEmpty()) {
        return error;
    }
    const QString day = QDate::currentDate().toString(Qt::ISODate);
    if (db_->youtubeUnitsUsed(day) >= YoutubeQuota::kDailyLimit) {
        return YoutubeQuota().exhaustedMessage();
    }
    const Database::YoutubeLink link = db_->youtubeLink(playlistId);
    if (link.remoteId.isEmpty()) {
        return QStringLiteral("Link this playlist to a YouTube playlist first.");
    }
    Network network;
    GoogleClient client(&network);
    client.setAccessToken(accessToken_);
    const QList<YtPlaylistItem> remoteItems = client.youtubeItems(link.remoteId);
    if (!client.lastStatus().error.isEmpty()) {
        return client.lastStatus().error;
    }
    const QList<Database::YoutubeMapRow> mapping = db_->youtubeMap(playlistId);
    YoutubeSyncInput input;
    for (const Database::YoutubeMapRow &row : mapping) {
        YoutubeSong song;
        song.localTrackId = row.localTrackId;
        song.videoId = row.videoId;
        song.playlistItemId = row.playlistItemId;
        song.title = row.title;
        input.snapshot.append(song);
    }
    QList<YoutubeSong> library;
    for (const TrackRecord &track : db_->allTracks()) {
        YoutubeSong song;
        song.localTrackId = track.id;
        song.title = track.title;
        song.artist = track.artist;
        song.durationMs = track.durationMs;
        library.append(song);
    }
    for (const PlaylistItemRecord &item : db_->playlistItems(playlistId)) {
        YoutubeSong song;
        song.localTrackId = item.track.id;
        song.title = item.track.title;
        song.artist = item.track.artist;
        song.durationMs = item.track.durationMs;
        for (const Database::YoutubeMapRow &row : mapping) {
            if (row.localTrackId == item.track.id) {
                song.videoId = row.videoId;
                song.playlistItemId = row.playlistItemId;
            }
        }
        input.localNow.append(song);
    }
    for (const YtPlaylistItem &item : remoteItems) {
        YoutubeSong song;
        song.videoId = item.videoId;
        song.playlistItemId = item.playlistItemId;
        song.title = item.title;
        song.artist = item.channel;
        input.remoteNow.append(song);
    }
    const YoutubeSyncPlan plan = planYoutubeSync(input);
    QProgressDialog progress(QStringLiteral("Syncing with YouTube"), QString(), 0, plan.push.size() + plan.pull.size() + 1, parent);
    progress.setWindowTitle(QStringLiteral("YouTube"));
    progress.setMinimumDuration(0);
    int step = 0;
    QList<Database::YoutubeMapRow> nextMap = mapping;
    for (const YoutubeSong &song : plan.push) {
        progress.setValue(++step);
        progress.setLabelText(song.title);
        if (db_->youtubeUnitsUsed(day) + client.unitsSpent() + YoutubeQuota::kSearchCost > YoutubeQuota::kDailyLimit
            && song.videoId.isEmpty()) {
            db_->addYoutubeUnits(day, client.unitsSpent());
            return YoutubeQuota().exhaustedMessage();
        }
        QString videoId = song.videoId;
        if (videoId.isEmpty()) {
            const QString query = youtubeSearchQuery(song.artist, song.title);
            QString cachedId;
            QString channel;
            int confidence = 0;
            qint64 duration = 0;
            YoutubeCandidate chosen;
            if (db_->youtubeSearchCache(query, &cachedId, &channel, &confidence, &duration)) {
                chosen.videoId = cachedId;
                chosen.channel = channel;
                chosen.confidence = confidence;
                chosen.durationMs = duration;
                chosen.needsReview = confidence < 75;
            } else {
                const QList<YoutubeCandidate> hits = client.youtubeSearch(query, song.durationMs);
                if (client.lastStatus().quotaReached) {
                    db_->addYoutubeUnits(day, client.unitsSpent());
                    return client.lastStatus().error;
                }
                chosen = pickYoutubeCandidate(hits, song.durationMs);
                if (!chosen.videoId.isEmpty()) {
                    db_->rememberYoutubeSearch(query, chosen.videoId, chosen.channel, chosen.title, chosen.durationMs,
                                               chosen.confidence);
                }
            }
            if (chosen.videoId.isEmpty()) {
                continue;
            }
            if (chosen.needsReview && !acceptMatch(parent, song.artist + QStringLiteral(" - ") + song.title, chosen)) {
                continue;
            }
            videoId = chosen.videoId;
        }
        const QString itemId = client.insertYoutubeItem(link.remoteId, videoId);
        if (itemId.isEmpty()) {
            if (client.lastStatus().quotaReached) {
                db_->addYoutubeUnits(day, client.unitsSpent());
                return client.lastStatus().error;
            }
            continue;
        }
        Database::YoutubeMapRow row;
        row.localPlaylistId = playlistId;
        row.localTrackId = song.localTrackId;
        row.videoId = videoId;
        row.playlistItemId = itemId;
        row.title = song.title;
        nextMap.append(row);
    }
    for (const YoutubeSong &song : plan.pull) {
        progress.setValue(++step);
        int confidence = 0;
        const qint64 localId = matchLocalSong(song.title, song.artist, song.durationMs, library, &confidence);
        if (localId > 0) {
            db_->addToPlaylist(playlistId, localId);
            Database::YoutubeMapRow row;
            row.localPlaylistId = playlistId;
            row.localTrackId = localId;
            row.videoId = song.videoId;
            row.playlistItemId = song.playlistItemId;
            row.title = song.title;
            nextMap.append(row);
        } else {
            Database::PlaylistGap gap;
            gap.sourcePath = QStringLiteral("https://www.youtube.com/watch?v=") + song.videoId;
            gap.title = song.title + QStringLiteral(" (YouTube only)");
            gap.artist = song.artist;
            db_->addPlaylistGap(playlistId, gap);
        }
    }
    for (const YoutubeSong &song : plan.dropRemote) {
        if (!song.playlistItemId.isEmpty()) {
            client.deleteYoutubeItem(song.playlistItemId);
        }
    }
    for (const YoutubeSong &song : plan.dropLocal) {
        for (const PlaylistItemRecord &item : db_->playlistItems(playlistId)) {
            if (item.track.id == song.localTrackId) {
                db_->removePlaylistItem(item.itemId);
            }
        }
    }
    db_->replaceYoutubeMap(playlistId, nextMap);
    db_->addYoutubeUnits(day, client.unitsSpent());
    emit playlistSaved(playlistId);
    emit libraryChanged();
    return plan.conflict ? plan.report : QStringLiteral("YouTube playlist synced. %1").arg(plan.report);
}

QString GoogleSession::syncAllYoutube(QWidget *parent)
{
    QStringList notes;
    for (const Database::YoutubeLink &link : db_->youtubeLinks()) {
        const QString note = syncYoutubePlaylist(link.localPlaylistId, parent);
        notes.append(note);
        if (note.contains(QLatin1String("quota"), Qt::CaseInsensitive) || note.contains(QLatin1String("Sign in"))) {
            break;
        }
    }
    return notes.isEmpty() ? QStringLiteral("No playlists are linked to YouTube.") : notes.join(QLatin1Char('\n'));
}

QString GoogleSession::linkYoutubePlaylist(qint64 playlistId, QWidget *parent)
{
    if (QString error = ensureAccess(); !error.isEmpty()) {
        return error;
    }
    Network network;
    GoogleClient client(&network);
    client.setAccessToken(accessToken_);
    QList<YtPlaylistInfo> remote = client.youtubePlaylists();
    if (settings_.googleIncludeLiked) {
        YtPlaylistInfo liked;
        liked.id = QStringLiteral("LL");
        liked.title = QStringLiteral("Liked Music");
        remote.append(liked);
    }
    QStringList labels;
    labels.append(QStringLiteral("Create a new private playlist"));
    for (const YtPlaylistInfo &info : remote) {
        labels.append(info.title.isEmpty() ? info.id : info.title);
    }
    bool ok = false;
    const QString choice = QInputDialog::getItem(parent, QStringLiteral("Link to YouTube playlist"),
                                                 QStringLiteral("Playlist"), labels, 0, false, &ok);
    if (!ok) {
        return {};
    }
    QString remoteId;
    QString title;
    if (choice == labels.first()) {
        QString localName;
        for (const PlaylistRecord &playlist : db_->playlists()) {
            if (playlist.id == playlistId) {
                localName = playlist.name;
            }
        }
        remoteId = client.createYoutubePlaylist(localName.isEmpty() ? QStringLiteral("Linux Media Player") : localName);
        title = localName;
    } else {
        for (const YtPlaylistInfo &info : remote) {
            if (info.title == choice || info.id == choice) {
                remoteId = info.id;
                title = info.title;
            }
        }
    }
    if (remoteId.isEmpty()) {
        return client.lastStatus().error.isEmpty() ? QStringLiteral("Could not link the playlist.") : client.lastStatus().error;
    }
    Database::YoutubeLink link;
    link.localPlaylistId = playlistId;
    link.remoteId = remoteId;
    link.remoteTitle = title;
    db_->setYoutubeLink(link);
    emit libraryChanged();
    return QStringLiteral("Linked to %1.").arg(title.isEmpty() ? remoteId : title);
}

QString GoogleSession::importYoutubePlaylist(const QString &remoteId, const QString &title, QWidget *parent)
{
    Q_UNUSED(parent);
    if (QString error = ensureAccess(); !error.isEmpty()) {
        return error;
    }
    QString error;
    const qint64 id = db_->createPlaylist(title.isEmpty() ? remoteId : title, &error);
    if (id <= 0) {
        return error.isEmpty() ? QStringLiteral("Could not create the local playlist.") : error;
    }
    Database::YoutubeLink link;
    link.localPlaylistId = id;
    link.remoteId = remoteId;
    link.remoteTitle = title;
    db_->setYoutubeLink(link);
    return syncYoutubePlaylist(id, parent);
}

class HeaderProxy : public QTcpServer {
public:
    explicit HeaderProxy(QObject *parent = nullptr)
        : QTcpServer(parent)
    {
        http_.setCache(nullptr);
    }

    QUrl open(const QUrl &target, const QByteArray &token)
    {
        target_ = target;
        token_ = token;
        if (!isListening() && !listen(QHostAddress::LocalHost, 0)) {
            return {};
        }
        return QUrl(QStringLiteral("http://127.0.0.1:%1/stream").arg(serverPort()));
    }

    void shut() { close(); }

protected:
    void incomingConnection(qintptr handle) override
    {
        auto *socket = new QTcpSocket(this);
        if (!socket->setSocketDescriptor(handle)) {
            delete socket;
            return;
        }
        const QUrl target = target_;
        const QByteArray token = token_;
        auto *pending = new QByteArray;
        QObject::connect(socket, &QTcpSocket::disconnected, socket, [pending, socket] {
            delete pending;
            socket->deleteLater();
        });
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, pending, target, token] {
            if (socket->property("started").toBool()) {
                socket->readAll();
                return;
            }
            pending->append(socket->readAll());
            if (!pending->contains("\r\n\r\n")) {
                return;
            }
            socket->setProperty("started", true);
            const QByteArray head = pending->left(pending->indexOf("\r\n\r\n"));
            QNetworkRequest request(target);
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            request.setRawHeader("Authorization", "Bearer " + token);
            for (QByteArray line : head.split('\n')) {
                line = line.trimmed();
                if (line.toLower().startsWith("range:")) {
                    request.setRawHeader("Range", line.mid(QByteArray("range:").size()).trimmed());
                }
            }
            QNetworkReply *reply = http_.get(request);
            auto headersSent = std::make_shared<bool>(false);
            const auto writeHeaders = [socket, reply, headersSent] {
                if (*headersSent) {
                    return;
                }
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (status == 0) {
                    return;
                }
                *headersSent = true;
                QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " \r\n";
                const QList<QByteArray> names = {QByteArray("Content-Type"), QByteArray("Content-Length"),
                                                 QByteArray("Content-Range"), QByteArray("Accept-Ranges")};
                for (const QByteArray &name : names) {
                    const QByteArray value = reply->rawHeader(name);
                    if (!value.isEmpty()) {
                        response += name + ": " + value + "\r\n";
                    }
                }
                response += "\r\n";
                socket->write(response);
                if (reply->bytesAvailable() > 0) {
                    socket->write(reply->readAll());
                }
            };
            QObject::connect(reply, &QNetworkReply::metaDataChanged, socket, writeHeaders);
            QObject::connect(reply, &QNetworkReply::readyRead, socket, [socket, reply, headersSent, writeHeaders] {
                writeHeaders();
                if (*headersSent && reply->bytesAvailable() > 0) {
                    socket->write(reply->readAll());
                }
            });
            QObject::connect(reply, &QNetworkReply::finished, socket, [socket, reply, headersSent, writeHeaders] {
                writeHeaders();
                if (!*headersSent) {
                    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    socket->write("HTTP/1.1 " + QByteArray::number(status == 0 ? 502 : status)
                                  + " \r\nContent-Length: 0\r\n\r\n");
                } else if (reply->bytesAvailable() > 0) {
                    socket->write(reply->readAll());
                }
                socket->disconnectFromHost();
                reply->deleteLater();
            });
        });
    }

private:
    QUrl target_;
    QByteArray token_;
    QNetworkAccessManager http_;
};

void GoogleSession::clearPhotos()
{
    picked_.clear();
    pickedAt_ = {};
    cache_.clear();
    if (auto *proxy = dynamic_cast<HeaderProxy *>(proxy_)) {
        proxy->shut();
    }
    emit photosCleared();
}

bool GoogleSession::photosExpired() const
{
    if (!pickedAt_.isValid()) {
        return false;
    }
    return pickerSessionExpired(pickedAt_, QDateTime::currentDateTimeUtc());
}

PickedMedia GoogleSession::pickedPhoto(const QString &id) const
{
    for (const PickedMedia &media : picked_) {
        if (media.id == id) {
            return media;
        }
    }
    return {};
}

QString GoogleSession::pickPhotos(QWidget *parent)
{
    if (!settings_.googlePhotos) {
        return QStringLiteral("Turn on Google Photos in Options → Google Account, then sign in again.");
    }
    if (QString error = ensureAccess(); !error.isEmpty()) {
        return error;
    }
    const QList<PickedMedia> previous = picked_;
    const QDateTime previousAt = pickedAt_;
    const auto restore = [this, previous, previousAt] {
        picked_ = previous;
        pickedAt_ = previousAt;
    };
    Network network;
    GoogleClient client(&network);
    client.setAccessToken(accessToken_);
    PickerSession session = client.startPicker();
    if (session.pickerUri.isEmpty()) {
        restore();
        return session.error.isEmpty() ? QStringLiteral("Could not open the Google Photos picker.") : session.error;
    }
    QDesktopServices::openUrl(QUrl(session.pickerUri));
    QProgressDialog progress(QStringLiteral("Waiting for the photos you pick in Google…"), QStringLiteral("Cancel"), 0, 0,
                             parent);
    progress.setWindowTitle(QStringLiteral("Google Photos"));
    progress.setMinimumDuration(0);
    const QDeadlineTimer deadline(session.timeoutMs);
    while (!session.mediaItemsSet) {
        if (progress.wasCanceled()) {
            restore();
            return QStringLiteral("Choose cancelled. Nothing was saved.");
        }
        if (deadline.hasExpired()) {
            restore();
            return QStringLiteral("The Google Photos picker timed out. Choose again.");
        }
        QEventLoop wait;
        QTimer::singleShot(session.pollIntervalMs, &wait, &QEventLoop::quit);
        wait.exec();
        if (progress.wasCanceled()) {
            restore();
            return QStringLiteral("Choose cancelled. Nothing was saved.");
        }
        session = client.pollPicker(session.id);
        if (client.lastStatus().unauthorized) {
            restore();
            return client.lastStatus().error;
        }
        if (!session.error.isEmpty() && session.id.isEmpty()) {
            restore();
            return session.error;
        }
    }
    const QList<PickedMedia> chosen = client.pickerItems(session.id);
    if (!client.lastStatus().error.isEmpty()) {
        restore();
        return client.lastStatus().error;
    }
    if (chosen.isEmpty()) {
        restore();
        return QStringLiteral("No photos were chosen.");
    }
    picked_ = chosen;
    pickedAt_ = QDateTime::currentDateTimeUtc();
    cache_.clear();
    return QStringLiteral("Showing %1 item(s) from Google Photos. They stay on Google.").arg(picked_.size());
}

void GoogleSession::fetchBytes(const QString &url, const std::function<void(const QByteArray &, const QString &)> &done)
{
    if (url.isEmpty()) {
        done({}, QStringLiteral("That Google item has no address."));
        return;
    }
    if (photosExpired()) {
        done({}, pickerExpiredMessage());
        return;
    }
    if (cache_.contains(url)) {
        done(cache_.value(url), {});
        return;
    }
    if (accessToken_.isEmpty()) {
        if (QString error = ensureAccess(); !error.isEmpty()) {
            done({}, error);
            return;
        }
    }
    if (!http_) {
        http_ = new QNetworkAccessManager(this);
        http_->setCache(nullptr);
    }
    QNetworkRequest request{QUrl(url)};
    request.setRawHeader("Authorization", "Bearer " + accessToken_);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = http_->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (pickerBytesExpired(status)) {
            pickedAt_ = QDateTime::currentDateTimeUtc().addSecs(-pickerUrlLifetimeSeconds());
            emit photosExpiredNow();
            done({}, pickerExpiredMessage());
            return;
        }
        if (reply->error() != QNetworkReply::NoError || status >= 400) {
            done({}, reply->errorString().isEmpty() ? QStringLiteral("Google did not return the picture.") : reply->errorString());
            return;
        }
        const QByteArray bytes = reply->readAll();
        cache_.insert(url, bytes);
        done(bytes, {});
    });
}

QUrl GoogleSession::proxiedStream(const QUrl &target)
{
    auto *proxy = dynamic_cast<HeaderProxy *>(proxy_);
    if (!proxy) {
        proxy = new HeaderProxy(this);
        proxy_ = proxy;
    }
    return proxy->open(target, accessToken_);
}

} // namespace lmp
