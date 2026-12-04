// SPDX-License-Identifier: GPL-3.0-or-later

#include "GoogleSession.h"

#include "Database.h"
#include "GoogleClient.h"
#include "KeychainStore.h"
#include "YouTubeSync.h"
#include "GoogleCredentials.h"

#include "Playlists.h"

#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QListWidget>
#include <QVBoxLayout>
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
    return googleAccountScopes(settings.googleYouTube);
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
        return QStringLiteral("Turn on YouTube playlists first.");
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
    settings_.googleAuthScopes = expectedGoogleScopes();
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
    settings_.googleAuthScopes.clear();
    emit statusMessage(QStringLiteral("Signed out of Google."));
}

void GoogleSession::retireStaleGrant()
{
    if (settings_.googleAuthScopes == expectedGoogleScopes()) {
        return;
    }
    KeychainStore store;
    QString error;
    const QString refresh = store.read(QLatin1String(kRefresh), &error);
    if (refresh.isEmpty() && accessToken_.isEmpty()) {
        return;
    }
    store.remove(QLatin1String(kRefresh), &error);
    accessToken_.clear();
    account_.clear();
    settings_.googleAccountLabel.clear();
    emit statusMessage(QStringLiteral("Sign in with Google again. YouTube access is now read-only."));
}

QString GoogleSession::importRemote(const QString &remoteId, const QString &title, GoogleClient &client)
{
    const QList<YtPlaylistItem> remoteItems = client.youtubeItems(remoteId);
    if (!client.lastStatus().error.isEmpty()) {
        return client.lastStatus().error;
    }
    QStringList ids;
    QList<YoutubeImportItem> remote;
    for (const YtPlaylistItem &item : remoteItems) {
        YoutubeImportItem row;
        row.videoId = item.videoId;
        row.title = item.title;
        row.channel = item.channel;
        remote.append(row);
        ids.append(item.videoId);
    }
    const QList<YtVideoInfo> details = client.youtubeVideoDetails(ids);
    if (!client.lastStatus().error.isEmpty() && details.isEmpty() && !ids.isEmpty()) {
        return client.lastStatus().error;
    }
    for (YoutubeImportItem &row : remote) {
        for (const YtVideoInfo &info : details) {
            if (info.videoId == row.videoId) {
                row.durationSeconds = info.durationMs > 0 ? static_cast<int>(info.durationMs / 1000) : -1;
                if (row.channel.isEmpty()) {
                    row.channel = info.channel;
                }
                if (row.title.isEmpty()) {
                    row.title = info.title;
                }
            }
        }
    }
    qint64 playlistId = 0;
    for (const Database::YoutubeLink &link : db_->youtubeLinks()) {
        if (link.remoteId == remoteId) {
            playlistId = link.localPlaylistId;
        }
    }
    const QString playlistName = title.startsWith(QStringLiteral("YouTube - ")) ? title : QStringLiteral("YouTube - %1").arg(title);
    if (playlistId <= 0) {
        QString error;
        playlistId = db_->createPlaylist(playlistName, &error);
        if (playlistId <= 0) {
            return error.isEmpty() ? QStringLiteral("Could not create the playlist.") : error;
        }
    }
    QStringList previous;
    for (const Database::PlaylistGap &gap : db_->playlistGaps(playlistId)) {
        previous.append(youtubeVideoIdFromUrl(gap.sourcePath));
    }
    const YoutubeImportPlan plan = planYoutubeImport(previous, remote);
    if (!db_->clearPlaylistEntries(playlistId)) {
        return QStringLiteral("Could not update the playlist.");
    }
    for (const YoutubeImportItem &item : plan.ordered) {
        Database::PlaylistGap gap;
        gap.sourcePath = youtubeWatchUrl(item.videoId);
        gap.title = item.title.isEmpty() ? item.videoId : item.title;
        gap.artist = item.channel;
        gap.durationSeconds = item.durationSeconds;
        db_->addPlaylistGap(playlistId, gap);
    }
    QString stem = playlistName;
    for (QChar &character : stem) {
        if (QStringLiteral("\\/:*?\"<>|").contains(character)) {
            character = QLatin1Char('_');
        }
    }
    const QString directory = playlistSaveDirectory();
    QDir().mkpath(directory);
    const QString path = directory + QLatin1Char('/') + stem + QStringLiteral(".m3u8");
    db_->setPlaylistSource(playlistId, path);
    Database::YoutubeLink link;
    link.localPlaylistId = playlistId;
    link.remoteId = remoteId;
    link.remoteTitle = title;
    db_->setYoutubeLink(link);
    emit playlistSaved(playlistId);
    emit libraryChanged();
    return plan.report;
}

QString GoogleSession::syncYoutubePlaylistId(const QString &remoteId, const QString &title, QWidget *parent)
{
    Q_UNUSED(parent);
    if (QString error = ensureAccess(); !error.isEmpty()) {
        return error;
    }
    Network network;
    GoogleClient client(&network);
    client.setAccessToken(accessToken_);
    return importRemote(remoteId, title.isEmpty() ? remoteId : title, client);
}

QString GoogleSession::syncFromYoutube(QWidget *parent, bool ask)
{
    if (!settings_.googleYouTube) {
        return QStringLiteral("Turn on YouTube playlists in Options, then sign in.");
    }
    if (QString error = ensureAccess(); !error.isEmpty()) {
        return error;
    }
    Network network;
    GoogleClient client(&network);
    client.setAccessToken(accessToken_);
    QList<YtPlaylistInfo> lists = client.youtubePlaylists();
    if (!client.lastStatus().error.isEmpty()) {
        return client.lastStatus().error;
    }
    if (settings_.googleIncludeLiked) {
        YtPlaylistInfo liked;
        liked.id = QStringLiteral("LL");
        liked.title = QStringLiteral("Liked videos");
        lists.prepend(liked);
    }
    QStringList chosen = settings_.googleYoutubePlaylistIds;
    if (ask) {
        QDialog dialog(parent);
        dialog.setWindowTitle(QStringLiteral("Sync from YouTube"));
        dialog.setMinimumWidth(420);
        auto *layout = new QVBoxLayout(&dialog);
        layout->addWidget(new QLabel(QStringLiteral("Choose the YouTube playlists to copy into Linux Media Player. "
                                                    "Nothing is uploaded or changed on YouTube."),
                                     &dialog));
        auto *box = new QListWidget(&dialog);
        for (const YtPlaylistInfo &info : lists) {
            auto *item = new QListWidgetItem(info.title.isEmpty() ? info.id : info.title, box);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setData(Qt::UserRole, info.id);
            const bool wasSelected = chosen.isEmpty() || chosen.contains(info.id);
            item->setCheckState(wasSelected ? Qt::Checked : Qt::Unchecked);
        }
        layout->addWidget(box, 1);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) {
            return QStringLiteral("Sync cancelled. Nothing was changed.");
        }
        chosen.clear();
        for (int i = 0; i < box->count(); ++i) {
            if (box->item(i)->checkState() == Qt::Checked) {
                chosen.append(box->item(i)->data(Qt::UserRole).toString());
            }
        }
        settings_.googleYoutubePlaylistIds = chosen;
    } else if (chosen.isEmpty()) {
        return QStringLiteral("No YouTube playlists are selected yet.");
    }
    int copied = 0;
    QString error;
    for (const YtPlaylistInfo &info : lists) {
        if (!chosen.contains(info.id)) {
            continue;
        }
        const QString note = importRemote(info.id, info.title, client);
        if (note.startsWith(QStringLiteral("Added ")) || note.contains(QStringLiteral("videos"))) {
            ++copied;
        } else if (!note.isEmpty()) {
            error = note;
            break;
        }
    }
    if (!error.isEmpty()) {
        return error;
    }
    return QStringLiteral("Copied %1 YouTube playlist(s) into the library. Local playlists were left as they are.").arg(copied);
}

} // namespace lmp


