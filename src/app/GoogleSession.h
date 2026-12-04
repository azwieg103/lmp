// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PhotosPicker.h"
#include "Settings.h"
#include "YouTubeSync.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

class QWidget;
class QTcpServer;
class QNetworkAccessManager;

namespace lmp {

class Database;

// One Google account. YouTube playlist sync and the Photos Picker viewer
// share the sign-in. The client secret and refresh token stay in the keyring.
// Picked photos live only for this run, in memory.
class GoogleSession : public QObject {
    Q_OBJECT
public:
    GoogleSession(Database *database, QObject *parent = nullptr);
    void apply(const Settings &settings);
    QString accountLabel() const { return account_; }
    QByteArray accessToken() const { return accessToken_; }
    QStringList scopesFor(const Settings &settings) const;

    QString signIn(QWidget *parent);
    void signOut();
    QString syncYoutubePlaylist(qint64 playlistId, QWidget *parent);
    QString syncAllYoutube(QWidget *parent);
    QString linkYoutubePlaylist(qint64 playlistId, QWidget *parent);
    QString importYoutubePlaylist(const QString &remoteId, const QString &title, QWidget *parent);

    QString pickPhotos(QWidget *parent);
    void clearPhotos();
    bool photosExpired() const;
    QList<PickedMedia> pickedPhotos() const { return picked_; }
    PickedMedia pickedPhoto(const QString &id) const;
    void fetchBytes(const QString &url, const std::function<void(const QByteArray &, const QString &)> &done);
    // Local stream that adds the Bearer token when the player source cannot.
    // The bytes pass through sockets and are not written to a file.
    QUrl proxiedStream(const QUrl &target);

signals:
    void statusMessage(const QString &text);
    void libraryChanged();
    void playlistSaved(qint64 playlistId);
    void photosCleared();
    void photosExpiredNow();

private:
    QString ensureAccess();
    QString storeTokens(const QString &refreshToken);
    GoogleOAuthClient oauthClient() const;

    Database *db_ = nullptr;
    Settings settings_;
    QString account_;
    QByteArray accessToken_;
    QList<PickedMedia> picked_;
    QDateTime pickedAt_;
    PhotoByteCache cache_;
    QTcpServer *proxy_ = nullptr;
    QNetworkAccessManager *http_ = nullptr;
};

} // namespace lmp
