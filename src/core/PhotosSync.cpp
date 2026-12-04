// SPDX-License-Identifier: GPL-3.0-or-later

#include "PhotosSync.h"

#include <QHash>
#include <QSet>

namespace lmp {

PhotoSyncPlan planPhotoSync(const QList<PhotoLocal> &local, const QList<PhotoRemote> &remote,
                            const QList<PhotoMapped> &mapped)
{
    PhotoSyncPlan plan;
    QHash<QString, PhotoMapped> byPath;
    QHash<QString, PhotoMapped> byId;
    QSet<QString> knownHashes;
    for (const PhotoMapped &row : mapped) {
        if (!row.path.isEmpty()) {
            byPath.insert(row.path, row);
        }
        if (!row.mediaItemId.isEmpty()) {
            byId.insert(row.mediaItemId, row);
        }
        if (!row.sha256.isEmpty()) {
            knownHashes.insert(row.sha256);
        }
    }
    QSet<QString> remoteIds;
    for (const PhotoRemote &item : remote) {
        if (!item.mediaItemId.isEmpty()) {
            remoteIds.insert(item.mediaItemId);
        }
    }
    QSet<QString> localPaths;
    for (const PhotoLocal &file : local) {
        localPaths.insert(file.path);
        if (!file.sha256.isEmpty()) {
            knownHashes.insert(file.sha256);
        }
        const PhotoMapped link = byPath.value(file.path);
        if (!link.mediaItemId.isEmpty()) {
            if (!remoteIds.contains(link.mediaItemId)) {
                plan.unlinkPaths.append(file.path);
            }
            continue;
        }
        if (!file.sha256.isEmpty()) {
            bool already = false;
            for (const PhotoMapped &row : mapped) {
                if (row.sha256 == file.sha256 && remoteIds.contains(row.mediaItemId)) {
                    already = true;
                    break;
                }
            }
            if (already) {
                continue;
            }
        }
        plan.uploadPaths.append(file.path);
    }
    for (const PhotoRemote &item : remote) {
        if (item.mediaItemId.isEmpty() || byId.contains(item.mediaItemId)) {
            continue;
        }
        if (!item.sha256.isEmpty() && knownHashes.contains(item.sha256)) {
            continue;
        }
        plan.download.append(item);
    }
    for (const PhotoMapped &row : mapped) {
        if (row.path.isEmpty() || localPaths.contains(row.path) || row.mediaItemId.isEmpty()) {
            continue;
        }
        plan.removeFromAlbum.append(row.mediaItemId);
    }
    plan.report = QStringLiteral("Upload %1, download %2, unlink %3, remove from album %4. Pictures on disk are not deleted.")
                      .arg(plan.uploadPaths.size())
                      .arg(plan.download.size())
                      .arg(plan.unlinkPaths.size())
                      .arg(plan.removeFromAlbum.size());
    return plan;
}

bool photoHashAlreadyStored(const QString &sha256, const QList<PhotoLocal> &existing)
{
    if (sha256.isEmpty()) {
        return false;
    }
    for (const PhotoLocal &file : existing) {
        if (file.sha256 == sha256) {
            return true;
        }
    }
    return false;
}

QString pickerDownloadUrl(const QString &baseUrl)
{
    const QString trimmed = baseUrl.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    if (trimmed.contains(QLatin1String("=d"))) {
        return trimmed;
    }
    return trimmed + QStringLiteral("=d");
}

} // namespace lmp
