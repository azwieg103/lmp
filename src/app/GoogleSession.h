// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"

#include <QObject>
#include <QString>

class QWidget;

namespace lmp {

class Database;

// One Google account for YouTube playlists and Google Photos. The client secret
// and refresh token stay in the keyring.
class GoogleSession : public QObject {
    Q_OBJECT
public:
    GoogleSession(Database *database, QObject *parent = nullptr);
    void apply(const Settings &settings);
    QString accountLabel() const { return account_; }
    QStringList scopesFor(const Settings &settings) const;

    QString signIn(QWidget *parent);
    void signOut();
    QString syncYoutubePlaylist(qint64 playlistId, QWidget *parent);
    QString syncAllYoutube(QWidget *parent);
    QString linkYoutubePlaylist(qint64 playlistId, QWidget *parent);
    QString importYoutubePlaylist(const QString &remoteId, const QString &title, QWidget *parent);
    QString syncPicturesFolder(const QString &folder, QWidget *parent);
    QString importFromPicker(const QString &folder, QWidget *parent);

signals:
    void statusMessage(const QString &text);
    void libraryChanged();
    void playlistSaved(qint64 playlistId);

private:
    QString ensureAccess();
    QString storeTokens(const QString &refreshToken);
    QString picturesImportFolder() const;

    Database *db_ = nullptr;
    Settings settings_;
    QString account_;
    QByteArray accessToken_;
};

} // namespace lmp
