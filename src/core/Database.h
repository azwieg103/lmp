// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QPair>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace lmp {

// True only for a file SQLite itself rejects. A missing table or column is a
// migration problem and must not cause the library file to be thrown away.
bool libraryFileErrorIsCorrupt(const QString &error);


struct TrackRecord {
    qint64 id = 0;
    qint64 folderId = 0;
    QString path;
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString genre;
    QString composer;
    int year = 0;
    int trackNumber = 0;
    int discNumber = 0;
    qint64 durationMs = 0;
    qint64 sizeBytes = 0;
    qint64 mtimeSecs = 0;
    int bitrate = 0;
    QString artworkPath;
};

struct PlaylistRecord {
    qint64 id = 0;
    QString name;
};

struct PlaylistItemRecord {
    qint64 itemId = 0;
    int position = 0;
    TrackRecord track;
};

struct DeviceRecord {
    QString volumeKey;
    QString displayName;
    int reservedPercent = 0;
    bool shuffleWhatSyncs = false;
    bool autoSync = false;
    QString partnershipId;
    QString mountHint;
    bool vehicleEnabled = false;
    int vehicleMaxFiles = 255;
    int vehicleMaxFolders = 512;
    int vehicleMaxTracks = 2500;
    int vehicleMaxDepth = 8;
    int vehicleMaxName = 64;
    bool vehicleSkipPlaylists = true;
    bool vehicleSkipArtwork = true;
    bool vehicleHideRelationship = true;
    bool vehicleSort = true;
    bool syncEntireLibrary = false;
};

struct DevicePlaylistRecord {
    qint64 playlistId = 0;
    int priority = 0;
    QString name;
};

class Database {
public:
    Database();
    ~Database();

    bool open(const QString &filePath, QString *error);
    void close();
    bool isOpen() const;

    qint64 addFolder(const QString &path);
    bool removeFolder(qint64 id);
    struct Folder {
        qint64 id = 0;
        QString path;
    };
    QList<Folder> folders() const;

    qint64 upsertTrack(const TrackRecord &track);
    bool updateTrackMedia(const TrackRecord &track);

    struct SavedTrackInfo {
        bool found = false;
        qint64 trackId = 0;
        QString title;
        QString artist;
        QString albumArtist;
        QString album;
        QString genre;
        int year = 0;
        int trackNumber = 0;
        int discNumber = 0;
    };
    struct ReviewRow {
        qint64 id = 0;
        qint64 trackId = 0;
        int confidence = 0;
        QString status;
        QString title;
        QString artist;
        QString albumArtist;
        QString album;
        QString genre;
        int year = 0;
        int trackNumber = 0;
        int discNumber = 0;
    };
    bool rememberOriginal(const TrackRecord &track);
    SavedTrackInfo trackOriginal(qint64 trackId) const;
    bool forgetOriginal(qint64 trackId);
    bool replaceMetadataReview(const ReviewRow &row);
    QList<ReviewRow> metadataReviews(const QString &status) const;
    bool dismissMetadataReviews(qint64 trackId);
    bool removeTrack(qint64 id);
    TrackRecord track(qint64 id) const;
    TrackRecord trackByPath(const QString &path) const;
    QList<TrackRecord> allTracks() const;
    QList<TrackRecord> tracksForArtist(const QString &name) const;
    QList<TrackRecord> tracksForAlbum(const QString &album) const;
    QList<TrackRecord> tracksForGenre(const QString &genre) const;
    QList<TrackRecord> tracksForFolder(qint64 folderId) const;
    QList<TrackRecord> searchTracks(const QString &text) const;
    struct HistoryEntry {
        TrackRecord track;
        qint64 playedAt = 0;
    };
    bool recordPlay(qint64 trackId);
    QList<HistoryEntry> recentPlays(int limit) const;
    QList<TrackRecord> recentlyAdded(int limit) const;
    bool clearPlayHistory();
    bool noteArtFailure(qint64 trackId, const QString &albumArtist, const QString &album, const QString &reason);
    int playCount(qint64 trackId) const;
    QStringList distinctArtists() const;
    QStringList distinctAlbums() const;
    QStringList distinctGenres() const;
    struct AlbumGroup {
        QString albumArtist;
        QString album;
        int trackCount = 0;
        int missingArt = 0;
        int missingYear = 0;
    };
    QList<AlbumGroup> albumGroups() const;
    QList<AlbumGroup> albumsMissingArt() const;
    bool setAlbumArtwork(const QString &albumArtist, const QString &album, const QString &artworkPath);
    bool setAlbumArtworkIfMissing(const QString &albumArtist, const QString &album, const QString &artworkPath);
    bool setAlbumYearIfMissing(const QString &albumArtist, const QString &album, int year);
    QString albumArtworkPath(const QString &albumArtist, const QString &album) const;
    bool syncFolder(qint64 folderId, const QList<TrackRecord> &tracks);
    int pruneMissingLooseTracks();

    qint64 createPlaylist(const QString &name, QString *error);
    bool renamePlaylist(qint64 id, const QString &name, QString *error);
    bool deletePlaylist(qint64 id);
    QList<PlaylistRecord> playlists() const;
    PlaylistRecord playlistByName(const QString &name) const;
    bool addToPlaylist(qint64 playlistId, qint64 trackId);
    bool setPlaylistSource(qint64 id, const QString &filePath);
    QString playlistSource(qint64 id) const;
    qint64 playlistIdForSource(const QString &filePath) const;
    struct PlaylistGap {
        qint64 id = 0;
        qint64 playlistId = 0;
        int position = 0;
        QString sourcePath;
        QString title;
        QString artist;
        QString album;
        int durationSeconds = -1;
    };
    bool addPlaylistGap(qint64 playlistId, const PlaylistGap &gap);
    QList<PlaylistGap> playlistGaps(qint64 playlistId) const;
    bool removePlaylistGap(qint64 id);
    bool clearPlaylistEntries(qint64 playlistId);
    bool removePlaylistItem(qint64 itemId);
    bool movePlaylistItem(qint64 playlistId, int fromIndex, int toIndex);
    QList<PlaylistItemRecord> playlistItems(qint64 playlistId) const;

    struct YoutubeLink {
        qint64 localPlaylistId = 0;
        QString remoteId;
        QString remoteTitle;
    };
    struct YoutubeMapRow {
        qint64 localPlaylistId = 0;
        qint64 localTrackId = 0;
        QString videoId;
        QString playlistItemId;
        QString etag;
        QString title;
        int position = 0;
    };
    struct PhotoAlbumLink {
        QString folderPath;
        QString albumId;
        QString title;
    };
    struct PhotoMapRow {
        QString path;
        QString sha256;
        QString mediaItemId;
        QString albumId;
    };
    bool setYoutubeLink(const YoutubeLink &link);
    YoutubeLink youtubeLink(qint64 localPlaylistId) const;
    QList<YoutubeLink> youtubeLinks() const;
    bool replaceYoutubeMap(qint64 localPlaylistId, const QList<YoutubeMapRow> &rows);
    QList<YoutubeMapRow> youtubeMap(qint64 localPlaylistId) const;
    bool rememberYoutubeSearch(const QString &queryKey, const QString &videoId, const QString &channel, const QString &title,
                               qint64 durationMs, int confidence);
    bool youtubeSearchCache(const QString &queryKey, QString *videoId, QString *channel, int *confidence, qint64 *durationMs) const;
    int youtubeUnitsUsed(const QString &day) const;
    bool addYoutubeUnits(const QString &day, int units);
    bool setPhotoAlbumLink(const PhotoAlbumLink &link);
    PhotoAlbumLink photoAlbumLink(const QString &folderPath) const;
    bool replacePhotoMap(const QString &albumId, const QList<PhotoMapRow> &rows);
    QList<PhotoMapRow> photoMap(const QString &albumId) const;
    bool unlinkPhoto(const QString &path);

    bool saveDevice(const DeviceRecord &device);
    DeviceRecord device(const QString &volumeKey) const;
    bool hasDevice(const QString &volumeKey) const;
    QList<DevicePlaylistRecord> devicePlaylists(const QString &volumeKey) const;
    bool setDevicePlaylists(const QString &volumeKey, const QList<QPair<qint64, int>> &ordered);
    QList<qint64> deviceSyncFolders(const QString &volumeKey) const;
    bool setDeviceSyncFolders(const QString &volumeKey, const QList<qint64> &folderIds);

private:
    TrackRecord trackFromQuery(class QSqlQuery &query) const;
    QList<TrackRecord> tracksWhere(const QString &clause, const QVariantList &args) const;
    bool exec(class QSqlQuery &query, QString *error) const;

    bool openFresh(const QString &filePath, QString *error);

    QString connectionName_;
    QSqlDatabase db_;
};

} // namespace lmp
