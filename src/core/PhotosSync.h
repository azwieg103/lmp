// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QString>

namespace lmp {

struct PhotoLocal {
    QString path;
    QString sha256;
};

struct PhotoRemote {
    QString mediaItemId;
    QString sha256;
    QString fileName;
};

struct PhotoMapped {
    QString path;
    QString sha256;
    QString mediaItemId;
};

// Two-way plan for an album LMP created. Local files are never deleted.
// A photo removed in Google is unlinked. A local file that disappeared is
// removed from the album only; the Google photo itself is not deleted.
struct PhotoSyncPlan {
    QStringList uploadPaths;
    QList<PhotoRemote> download;
    QStringList unlinkPaths;
    QStringList removeFromAlbum;
    QString report;
};

PhotoSyncPlan planPhotoSync(const QList<PhotoLocal> &local, const QList<PhotoRemote> &remote,
                            const QList<PhotoMapped> &mapped);

// Picker downloads skip a file whose hash is already in the destination.
bool photoHashAlreadyStored(const QString &sha256, const QList<PhotoLocal> &existing);

QString pickerDownloadUrl(const QString &baseUrl);

} // namespace lmp
