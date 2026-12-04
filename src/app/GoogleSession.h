// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"
#include "YouTubeSync.h"

#include <QByteArray>
#include <QObject>
#include <QString>

class QWidget;

namespace lmp {

class Database;

// One Google account. YouTube playlist import is read-only.
// The client secret and refresh token stay in the keyring.
class GoogleSession : public QObject {
    Q_OBJECT
public:
    GoogleSession(Database *database, QObject *parent = nullptr);
    void apply(const Settings &settings);
    QString accountLabel() const { return account_; }
    QString grantedScopes() const { return settings_.googleAuthScopes; }
    QStringList selectedYoutubePlaylists() const { return settings_.googleYoutubePlaylistIds; }
    QStringList scopesFor(const Settings &settings) const;

    QString signIn(QWidget *parent);
    void signOut();
    // Drops a refresh token that was granted for the old write or Photos scopes.
    void retireStaleGrant();
    QString syncFromYoutube(QWidget *parent, bool ask);
    QString syncYoutubePlaylistId(const QString &remoteId, const QString &title, QWidget *parent);

signals:
    void statusMessage(const QString &text);
    void libraryChanged();
    void playlistSaved(qint64 playlistId);

private:
    QString ensureAccess();
    QString storeTokens(const QString &refreshToken);
    GoogleOAuthClient oauthClient() const;
    QString importRemote(const QString &remoteId, const QString &title, class GoogleClient &client);

    Database *db_ = nullptr;
    Settings settings_;
    QString account_;
    QByteArray accessToken_;
};

} // namespace lmp
