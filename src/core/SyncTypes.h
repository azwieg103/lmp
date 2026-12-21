// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace lmp {

struct TrackMeta {
    qint64 durationMs = 0;
    int bitrate = 0;
    QString libraryKey;
    QString sourcePath;
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString genre;
    int trackNumber = 0;
    int discNumber = 0;
    QString extension;
    qint64 sizeBytes = 0;
    qint64 sourceMtime = 0;
    QByteArray artworkJpeg;
    QString playlistName;
    int playlistPriority = 0;
    int orderInPlaylist = 0;
};

struct ManifestTrack {
    int compressionKbps = 0;
    int metadataRevision = 0;
    QString libraryKey;
    QString relativePath;
    qint64 sizeBytes = 0;
    qint64 sourceMtime = 0;
    QString playlistName;
    QString title;
    qint64 destinationBytes = 0;
};

struct ManifestPlaylist {
    QString name;
    QString relativePath;
};

struct Manifest {
    QString version = QStringLiteral("1.0");
    QString partnershipId;
    QString deviceName;
    QList<ManifestTrack> tracks;
    QList<ManifestPlaylist> playlists;
};

struct ManifestLoad {
    Manifest manifest;
    bool exists = false;
    QString error;
};

// Limits that car head units actually index. Zero on a numeric field means no cap.
// The Typical preset matches the units that fail a plain WMP stick: 255 files in a
// folder, a few hundred folders, a couple of thousand tracks, eight levels, and
// short names. FAT32 is the filesystem those units read; the profile does not
// reformat the drive.
struct VehicleProfile {
    bool enabled = false;
    int buickModelYear = 0;
    int maxFilesPerFolder = 255;
    int maxFolders = 512;
    int maxTracks = 2500;
    int maxDepth = 8;
    int maxNameLength = 64;
    bool skipPlaylists = true;
    bool skipArtwork = true;
    bool hideRelationship = true;
    bool sortForPlayback = true;
};

struct SyncOptions {
    int compressionKbps = -1; // Unspecified: use profile default; zero explicitly preserves quality.
    qint64 maxFileBytes = 0;
    qint64 capacityBytes = 0;
    qint64 unmanagedBytes = 0;
    bool shuffleWhatSyncs = false;
    quint32 shuffleSeed = 1;
    QString partnershipId;
    QString deviceName;
    bool takeOver = false;
    QStringList blockedRelativePaths;
    VehicleProfile vehicle;
};

enum class SyncStatus {
    Copied,
    Unchanged,
    Removed,
    SkippedNoSpace,
    ExceedsVehicleLimit,
    Error
};

QString syncStatusText(SyncStatus status);

struct PlannedCopy {
    QString libraryKey;
    QString sourcePath;
    QString relativePath;
    QString title;
    QString playlistName;
    qint64 sizeBytes = 0;
    qint64 sourceMtime = 0;
    bool hadPrevious = false;
    ManifestTrack previous;
};

struct PlannedRemoval {
    QString libraryKey;
    QString relativePath;
    QString title;
};

struct PlannedArt {
    QString libraryKey;
    QString relativePath;
    QByteArray jpeg;
};

struct PlannedPlaylist {
    QString name;
    QString relativePath;
    QStringList libraryKeys;
};

struct SyncItemResult {
    QString libraryKey;
    QString title;
    QString relativePath;
    QString playlistName;
    QString sourcePath;
    qint64 sizeBytes = 0;
    qint64 sourceMtime = 0;
    SyncStatus status = SyncStatus::Error;
    QString message;
};

struct SyncPlan {
    int compressionKbps = 0;
    qint64 maxFileBytes = 0;
    QList<PlannedCopy> copies;
    QList<PlannedRemoval> removals;
    QList<PlannedArt> artwork;
    QList<PlannedPlaylist> playlists;
    QList<SyncItemResult> unchanged;
    QList<SyncItemResult> skipped;
    QString partnershipId;
    QString deviceName;
    QString fatalError;
    qint64 bytesToCopy = 0;
    qint64 budgetBytes = 0;
    qint64 reservedBytes = 0;
    Manifest baseline;
    QStringList blockedRelativePaths;
    QStringList selectionOrder;
    QString relationshipFile;
    QStringList notices;
    bool orderDirectories = false;
    bool simplifyMp3Tags = false;
    QString filesystemNotice;
    quint64 expectedMount = 0;
};

struct SyncProgress {
    QString phase;
    QString currentItem;
    int completed = 0;
    int total = 1;
    qint64 bytesCopied = 0;
    qint64 bytesTotal = 0;
    int percent = 0;
};

struct SyncReport {
    QList<SyncItemResult> items;
    int copied = 0;
    int unchanged = 0;
    int removed = 0;
    int skipped = 0;
    int errors = 0;
    bool cancelled = false;
    QString fatalError;
    QString partnershipId;
    QStringList notices;
};

} // namespace lmp
