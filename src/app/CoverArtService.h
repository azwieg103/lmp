// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoverArt.h"
#include "Database.h"

#include <QObject>

class QWidget;

namespace lmp {

class CoverArtService : public QObject {
    Q_OBJECT
public:
    explicit CoverArtService(Database *database, QObject *parent = nullptr);

    void setEnabled(bool enabled);
    bool isEnabled() const;
    void updateMissing();
    void updateAfterScan(const QStringList &previousAlbumKeys);
    void updateAlbum(const QString &albumArtist, const QString &album, bool writeBesideFiles);
    void findAlbumInfo(const QString &albumArtist, const QString &album, QWidget *parent);
    void requestArtist(const QString &artist, bool force);

signals:
    void artworkUpdated();
    void statusMessage(const QString &text);
    void artistInfoReady(const QString &artist, const QString &summary, const QString &imagePath, const QString &attribution);

private:
    struct Job {
        QString albumArtist;
        QString album;
        bool writeBesideFiles = false;
    };

    void enqueue(const Job &job);
    void pump();
    void applyImage(const Job &job, const ArtResult &result);
    static QString cacheImage(const QByteArray &image, const QString &mbid);
    static void writeBeside(Database *database, const QString &albumArtist, const QString &album, const QString &imagePath);

    Database *database_ = nullptr;
    bool enabled_ = true;
    bool running_ = false;
    int batchTotal_ = 0;
    int batchDone_ = 0;
    QList<Job> queue_;
};

} // namespace lmp
