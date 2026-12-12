// SPDX-License-Identifier: GPL-3.0-or-later

#include "SyncPlan.h"

#include "Naming.h"
#include "TagReader.h"

#include <QDir>
#include <QFile>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QHash>
#include <QCache>
#include <QMutex>
#include <QMutexLocker>
#include <QDateTime>
#include <sys/stat.h>
#include <QRandomGenerator>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace lmp {
namespace {

QByteArray cachedDigest(const QString &path)
{
    static QMutex mutex;
    static QCache<QString, QByteArray> cache(32768);
    auto identity = [&]() -> QString {
        struct stat st {};
        if (::stat(QFile::encodeName(path).constData(), &st) != 0) return {};
        return path + QStringLiteral("|%1:%2:%3:%4:%5:%6:%7")
            .arg(qulonglong(st.st_dev)).arg(qulonglong(st.st_ino)).arg(qlonglong(st.st_size))
            .arg(qlonglong(st.st_mtim.tv_sec)).arg(qlonglong(st.st_mtim.tv_nsec))
            .arg(qlonglong(st.st_ctim.tv_sec)).arg(qlonglong(st.st_ctim.tv_nsec));
    };
    const QString key = identity();
    if (key.isEmpty()) return {};
    {
        QMutexLocker lock(&mutex);
        if (const auto *hit = cache.object(key)) return *hit;
    }
    QFile source(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!source.open(QIODevice::ReadOnly) || !hash.addData(&source) || identity() != key) return {};
    const auto digest = hash.result();
    QMutexLocker lock(&mutex);
    cache.insert(key, new QByteArray(digest));
    return digest;
}

bool artKey(const QString &libraryKey)
{
    return libraryKey.startsWith(QLatin1String("lmp:art:"));
}

bool lessPriority(const TrackMeta &a, const TrackMeta &b)
{
    if (a.playlistPriority != b.playlistPriority) {
        return a.playlistPriority < b.playlistPriority;
    }
    if (a.orderInPlaylist != b.orderInPlaylist) {
        return a.orderInPlaylist < b.orderInPlaylist;
    }
    return a.libraryKey < b.libraryKey;
}

void fisherYates(QList<TrackMeta> &items, quint32 seed)
{
    QRandomGenerator rng(seed);
    for (int i = items.size() - 1; i > 0; --i) {
        const int j = static_cast<int>(rng.bounded(static_cast<quint32>(i + 1)));
        if (i != j) {
            std::swap(items[i], items[j]);
        }
    }
}

QString parentDir(const QString &relative)
{
    const int slash = relative.lastIndexOf(QLatin1Char('/'));
    if (slash < 0) {
        return {};
    }
    return relative.left(slash);
}

} // namespace

QString syncStatusText(SyncStatus status)
{
    switch (status) {
    case SyncStatus::Copied:
    case SyncStatus::Unchanged:
        return QStringLiteral("Synchronized to device");
    case SyncStatus::Removed:
        return QStringLiteral("Removed from device");
    case SyncStatus::SkippedNoSpace:
        return QStringLiteral("Will not fit");
    case SyncStatus::ExceedsVehicleLimit:
        return QStringLiteral("Exceeds vehicle limit");
    case SyncStatus::Error:
        return QStringLiteral("Error");
    }
    return {};
}

qint64 manifestReserveBytes(qint64 capacityBytes)
{
    constexpr qint64 oneGigabyte = 1000000000;
    if (capacityBytes <= 0) return 0;
    const qint64 onePercent = capacityBytes / 100 + (capacityBytes % 100 != 0);
    return qMin(oneGigabyte, onePercent);
}

SyncPlan buildSyncPlan(const QList<TrackMeta> &tracks, const Manifest &manifest, const SyncOptions &options)
{
    SyncPlan plan;
    plan.baseline = manifest;
    plan.simplifyMp3Tags = true;
    plan.maxFileBytes = options.maxFileBytes;
    plan.blockedRelativePaths = options.blockedRelativePaths;
    plan.compressionKbps = options.compressionKbps >= 0 ? options.compressionKbps : (options.vehicle.enabled && (options.vehicle.buickModelYear == 2013 || options.vehicle.buickModelYear < 0) ? 128 : 0);
    const auto budgetSize = [&](const TrackMeta &track) -> qint64 {
        if (plan.compressionKbps > 0 && track.durationMs > 0 && (track.bitrate > plan.compressionKbps || QFileInfo(track.sourcePath).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) != 0))
            return track.durationMs * plan.compressionKbps / 8 + 16384;
        return qMax<qint64>(0, track.sizeBytes);
    };
    plan.deviceName = options.deviceName.isEmpty() ? manifest.deviceName : options.deviceName;
    plan.reservedBytes = manifestReserveBytes(options.capacityBytes);
    plan.budgetBytes = options.capacityBytes > 0
        ? options.capacityBytes - plan.reservedBytes : std::numeric_limits<qint64>::max();

    if (!manifest.partnershipId.isEmpty() && manifest.partnershipId != options.partnershipId && !options.takeOver) {
        plan.fatalError = QStringLiteral(
            "This device is paired with a different sync relationship. Adopt that relationship to sync.");
        return plan;
    }
    plan.partnershipId = options.partnershipId;
    if (plan.partnershipId.isEmpty()) {
        plan.partnershipId = manifest.partnershipId;
    }
    if (plan.partnershipId.isEmpty()) {
        plan.partnershipId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    QHash<QString, QStringList> membership;
    for (const TrackMeta &track : tracks) {
        if (isAudioPath(track.sourcePath) && !track.playlistName.isEmpty() && !track.libraryKey.isEmpty()) {
            membership[track.playlistName].append(track.libraryKey);
        }
    }

    QList<TrackMeta> ordered = tracks;
    std::stable_sort(ordered.begin(), ordered.end(), lessPriority);
    QList<TrackMeta> unique;
    QSet<QString> seen;
    for (const TrackMeta &track : ordered) {
        if (!isAudioPath(track.sourcePath) || track.libraryKey.isEmpty() || seen.contains(track.libraryKey)) {
            continue;
        }
        seen.insert(track.libraryKey);
        unique.append(track);
    }

    // Deduplicate exact source bytes before applying the capacity budget.
    QHash<qint64, int> sizeCounts;
    for (const auto &track : unique) ++sizeCounts[track.sizeBytes];
    QHash<QByteArray, QString> canonicalKeys;
    QHash<QString, QString> aliases;
    QList<TrackMeta> distinct;
    for (const auto &track : unique) {
        if (track.sizeBytes > 0 && sizeCounts.value(track.sizeBytes) > 1) {
            {
                const auto digest = cachedDigest(track.sourcePath);
                if (!digest.isEmpty()) {
                    if (canonicalKeys.contains(digest)) {
                        aliases.insert(track.libraryKey, canonicalKeys.value(digest));
                        continue;
                    }
                    canonicalKeys.insert(digest, track.libraryKey);
                }
            }
        }
        distinct.append(track);
    }
    unique = distinct;
    for (auto &keys : membership)
        for (auto &key : keys) key = aliases.value(key, key);
    if (!aliases.isEmpty())
        plan.notices.append(QStringLiteral("Skipped %1 byte-identical duplicate tracks.").arg(aliases.size()));

    const qint64 unmanaged = options.unmanagedBytes > 0 ? options.unmanagedBytes : 0;
    qint64 sum = unmanaged;
    bool overflow = false;
    for (const TrackMeta &track : unique) {
        const qint64 size = budgetSize(track);
        if (sum > std::numeric_limits<qint64>::max() - size) {
            overflow = true;
            break;
        }
        sum += size;
    }
    const bool shuffle = options.shuffleWhatSyncs && (overflow || sum > plan.budgetBytes);
    if (shuffle) {
        fisherYates(unique, options.shuffleSeed);
    }

    QList<TrackMeta> selected;
    QList<TrackMeta> skipped;
    qint64 used = unmanaged;
    for (const TrackMeta &track : unique) {
        const qint64 size = budgetSize(track);
        if ((plan.maxFileBytes > 0 && size > plan.maxFileBytes) || used > plan.budgetBytes || size > plan.budgetBytes - used) {
            skipped.append(track);
        } else {
            selected.append(track);
            used += size;
        }
    }

    QHash<QString, ManifestTrack> previous;
    QList<ManifestTrack> previousArt;
    for (const ManifestTrack &track : manifest.tracks) {
        if (artKey(track.libraryKey)) {
            previousArt.append(track);
        } else {
            previous.insert(track.libraryKey, track);
        }
    }

    QSet<QString> usedLower;
    QSet<QString> ownedPaths;
    for (const auto &entry : manifest.tracks) ownedPaths.insert(QDir::cleanPath(entry.relativePath).toLower());
    for (const auto &entry : manifest.playlists) ownedPaths.insert(QDir::cleanPath(entry.relativePath).toLower());
    plan.blockedRelativePaths.clear();
    for (const QString &blocked : options.blockedRelativePaths) {
        const auto key = QDir::cleanPath(blocked).toLower();
        if (!ownedPaths.contains(key)) {
            usedLower.insert(key);
            plan.blockedRelativePaths.append(blocked);
        }
    }

    QList<TrackMeta> namingOrder = selected;
    std::stable_sort(namingOrder.begin(), namingOrder.end(), lessPriority);

    QHash<QString, QString> pathByKey;
    QSet<QString> albumDirs;
    QSet<QString> artDirsWritten;

    for (const TrackMeta &track : namingOrder) {
        plan.selectionOrder.append(track.libraryKey);
        TrackMeta destination = track;
        destination.artist = destination.artist.normalized(QString::NormalizationForm_C).simplified();
        destination.albumArtist = destination.albumArtist.normalized(QString::NormalizationForm_C).simplified();
        destination.album = destination.album.normalized(QString::NormalizationForm_C).simplified();
        if (plan.compressionKbps > 0) destination.extension = QStringLiteral("mp3");
        const QString relative = assignTrackRelativePath(destination, usedLower);
        pathByKey.insert(track.libraryKey, relative);
        albumDirs.insert(parentDir(relative));

        const QString albumDir = parentDir(relative);
        if (!track.artworkJpeg.isEmpty() && !artDirsWritten.contains(albumDir)) {
            artDirsWritten.insert(albumDir);
            const QString folderJpg = albumDir + QStringLiteral("/Folder.jpg");
            const QString smallJpg = albumDir + QStringLiteral("/AlbumArtSmall.jpg");
            if (!usedLower.contains(folderJpg.toLower())) {
                PlannedArt art;
                art.libraryKey = QStringLiteral("lmp:art:") + folderJpg;
                art.relativePath = folderJpg;
                art.jpeg = track.artworkJpeg;
                plan.artwork.append(art);
                usedLower.insert(folderJpg.toLower());
            }
            if (!usedLower.contains(smallJpg.toLower())) {
                PlannedArt art;
                art.libraryKey = QStringLiteral("lmp:art:") + smallJpg;
                art.relativePath = smallJpg;
                art.jpeg = track.artworkJpeg;
                plan.artwork.append(art);
                usedLower.insert(smallJpg.toLower());
            }
        }

        const auto found = previous.constFind(track.libraryKey);
        const bool samePath = found != previous.cend()
            && found->relativePath.compare(relative, Qt::CaseInsensitive) == 0;
        const bool sameContent = found != previous.cend() && found->sizeBytes == track.sizeBytes
            && found->sourceMtime == track.sourceMtime
            && found->compressionKbps == plan.compressionKbps
            && (QFileInfo(relative).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) != 0 || found->metadataRevision >= 7);
        if (found != previous.cend() && samePath && sameContent) {
            SyncItemResult item;
            item.libraryKey = track.libraryKey;
            item.title = track.title;
            item.relativePath = relative;
            item.playlistName = track.playlistName;
            item.sourcePath = track.sourcePath;
            item.sizeBytes = track.sizeBytes;
            item.sourceMtime = track.sourceMtime;
            item.status = SyncStatus::Unchanged;
            item.message = syncStatusText(SyncStatus::Unchanged);
            plan.unchanged.append(item);
        } else {
            PlannedCopy copy;
            copy.libraryKey = track.libraryKey;
            copy.sourcePath = track.sourcePath;
            copy.relativePath = relative;
            copy.title = track.title;
            copy.playlistName = track.playlistName;
            copy.sizeBytes = track.sizeBytes > 0 ? track.sizeBytes : 0;
            copy.sourceMtime = track.sourceMtime;
            if (found != previous.cend()) {
                copy.hadPrevious = true;
                copy.previous = *found;
                if (!samePath) {
                    PlannedRemoval removal;
                    removal.libraryKey = track.libraryKey;
                    removal.relativePath = found->relativePath;
                    removal.title = track.title;
                    plan.removals.append(removal);
                }
            }
            plan.copies.append(copy);
            plan.bytesToCopy += copy.sizeBytes;
        }
    }

    QSet<QString> selectedKeys;
    for (const TrackMeta &track : selected) {
        selectedKeys.insert(track.libraryKey);
    }
    QSet<QString> destinationLower;
    for (const QString &path : pathByKey) {
        destinationLower.insert(path.toLower());
    }
    for (const ManifestTrack &track : manifest.tracks) {
        if (artKey(track.libraryKey)) {
            continue;
        }
        if (!selectedKeys.contains(track.libraryKey)) {
            if (destinationLower.contains(track.relativePath.toLower())) {
                continue;
            }
            PlannedRemoval removal;
            removal.libraryKey = track.libraryKey;
            removal.relativePath = track.relativePath;
            removal.title = track.title;
            plan.removals.append(removal);
        }
    }

    for (const ManifestTrack &art : previousArt) {
        if (!albumDirs.contains(parentDir(art.relativePath))) {
            PlannedRemoval removal;
            removal.libraryKey = art.libraryKey;
            removal.relativePath = art.relativePath;
            removal.title = QFileInfo(art.relativePath).fileName();
            plan.removals.append(removal);
        }
    }

    QSet<QString> playlistPaths;
    QStringList playlistNames = membership.keys();
    std::sort(playlistNames.begin(), playlistNames.end());
    for (const QString &name : playlistNames) {
        QStringList keys;
        QSet<QString> seenKeys;
        for (const QString &key : membership.value(name)) {
            if (!selectedKeys.contains(key) || seenKeys.contains(key)) {
                continue;
            }
            seenKeys.insert(key);
            keys.append(key);
        }
        if (keys.isEmpty()) {
            continue;
        }
        PlannedPlaylist playlist;
        playlist.name = name;
        playlist.relativePath = assignPlaylistRelativePath(name, usedLower);
        playlist.libraryKeys = keys;
        playlistPaths.insert(playlist.relativePath.toLower());
        plan.playlists.append(playlist);
    }
    for (const ManifestPlaylist &old : manifest.playlists) {
        if (!playlistPaths.contains(old.relativePath.toLower())) {
            PlannedRemoval removal;
            removal.libraryKey = QStringLiteral("lmp:playlist:") + old.name;
            removal.relativePath = old.relativePath;
            removal.title = old.name;
            plan.removals.append(removal);
        }
    }

    for (const TrackMeta &track : skipped) {
        SyncItemResult item;
        item.libraryKey = track.libraryKey;
        item.title = track.title;
        item.playlistName = track.playlistName;
        item.status = SyncStatus::SkippedNoSpace;
        item.message = syncStatusText(SyncStatus::SkippedNoSpace);
        plan.skipped.append(item);
    }
    return plan;
}

} // namespace lmp
