// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Database.h"
#include "Metadata.h"

#include <QObject>

namespace lmp {

class MetadataService : public QObject {
    Q_OBJECT
public:
    explicit MetadataService(Database *database, QObject *parent = nullptr);

    void setWriteTags(bool writeTags);
    void setAcoustidClient(const QString &clientKey);
    void updateAll();

signals:
    void statusMessage(const QString &text);
    void libraryChanged();

private:
    struct Fetch {
        QString artist;
        QString album;
        QList<LocalTrackInfo> tracks;
        QList<CatalogRelease> releases;
        QList<FingerprintHit> fingerprints;
        QString error;
    };

    void pump();
    Fetch fetchAlbum(const QString &artist, const QString &album, const QList<TrackRecord> &tracks,
                     const QString &clientKey) const;

    Database *database_ = nullptr;
    bool writeTags_ = false;
    QString acoustidClient_;
    QList<Database::AlbumGroup> queue_;
    bool running_ = false;
};

} // namespace lmp
