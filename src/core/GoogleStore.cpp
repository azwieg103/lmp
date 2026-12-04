// SPDX-License-Identifier: GPL-3.0-or-later

#include "Database.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace lmp {

bool Database::setYoutubeLink(const YoutubeLink &link)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "INSERT INTO youtube_links(local_playlist_id, remote_id, remote_title) VALUES(?, ?, ?) "
        "ON CONFLICT(local_playlist_id) DO UPDATE SET remote_id = excluded.remote_id, remote_title = excluded.remote_title"));
    query.addBindValue(link.localPlaylistId);
    query.addBindValue(link.remoteId);
    query.addBindValue(link.remoteTitle);
    return query.exec();
}

Database::YoutubeLink Database::youtubeLink(qint64 localPlaylistId) const
{
    YoutubeLink link;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT local_playlist_id, remote_id, remote_title FROM youtube_links WHERE local_playlist_id = ?"));
    query.addBindValue(localPlaylistId);
    if (query.exec() && query.next()) {
        link.localPlaylistId = query.value(0).toLongLong();
        link.remoteId = query.value(1).toString();
        link.remoteTitle = query.value(2).toString();
    }
    return link;
}

QList<Database::YoutubeLink> Database::youtubeLinks() const
{
    QList<YoutubeLink> list;
    QSqlQuery query(db_);
    if (!query.exec(QStringLiteral("SELECT local_playlist_id, remote_id, remote_title FROM youtube_links"))) {
        return list;
    }
    while (query.next()) {
        YoutubeLink link;
        link.localPlaylistId = query.value(0).toLongLong();
        link.remoteId = query.value(1).toString();
        link.remoteTitle = query.value(2).toString();
        list.append(link);
    }
    return list;
}

bool Database::replaceYoutubeMap(qint64 localPlaylistId, const QList<YoutubeMapRow> &rows)
{
    QSqlQuery query(db_);
    if (!query.exec(QStringLiteral("BEGIN"))) {
        return false;
    }
    query.prepare(QStringLiteral("DELETE FROM youtube_map WHERE local_playlist_id = ?"));
    query.addBindValue(localPlaylistId);
    if (!query.exec()) {
        query.exec(QStringLiteral("ROLLBACK"));
        return false;
    }
    for (const YoutubeMapRow &row : rows) {
        query.prepare(QStringLiteral(
            "INSERT INTO youtube_map(local_playlist_id, local_track_id, video_id, playlist_item_id, etag, title, position) "
            "VALUES(?, ?, ?, ?, ?, ?, ?)"));
        query.addBindValue(localPlaylistId);
        query.addBindValue(row.localTrackId);
        query.addBindValue(row.videoId);
        query.addBindValue(row.playlistItemId);
        query.addBindValue(row.etag);
        query.addBindValue(row.title);
        query.addBindValue(row.position);
        if (!query.exec()) {
            query.exec(QStringLiteral("ROLLBACK"));
            return false;
        }
    }
    return query.exec(QStringLiteral("COMMIT"));
}

QList<Database::YoutubeMapRow> Database::youtubeMap(qint64 localPlaylistId) const
{
    QList<YoutubeMapRow> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT local_playlist_id, local_track_id, video_id, playlist_item_id, etag, title, position "
        "FROM youtube_map WHERE local_playlist_id = ? ORDER BY position"));
    query.addBindValue(localPlaylistId);
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        YoutubeMapRow row;
        row.localPlaylistId = query.value(0).toLongLong();
        row.localTrackId = query.value(1).toLongLong();
        row.videoId = query.value(2).toString();
        row.playlistItemId = query.value(3).toString();
        row.etag = query.value(4).toString();
        row.title = query.value(5).toString();
        row.position = query.value(6).toInt();
        rows.append(row);
    }
    return rows;
}

bool Database::rememberYoutubeSearch(const QString &queryKey, const QString &videoId, const QString &channel, const QString &title,
                                     qint64 durationMs, int confidence)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "INSERT INTO youtube_search_cache(query_key, video_id, channel, title, duration_ms, confidence) VALUES(?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(query_key) DO UPDATE SET video_id = excluded.video_id, channel = excluded.channel, title = excluded.title, "
        "duration_ms = excluded.duration_ms, confidence = excluded.confidence"));
    query.addBindValue(queryKey);
    query.addBindValue(videoId);
    query.addBindValue(channel);
    query.addBindValue(title);
    query.addBindValue(durationMs);
    query.addBindValue(confidence);
    return query.exec();
}

bool Database::youtubeSearchCache(const QString &queryKey, QString *videoId, QString *channel, int *confidence, qint64 *durationMs) const
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT video_id, channel, confidence, duration_ms FROM youtube_search_cache WHERE query_key = ?"));
    query.addBindValue(queryKey);
    if (!query.exec() || !query.next()) {
        return false;
    }
    if (videoId) {
        *videoId = query.value(0).toString();
    }
    if (channel) {
        *channel = query.value(1).toString();
    }
    if (confidence) {
        *confidence = query.value(2).toInt();
    }
    if (durationMs) {
        *durationMs = query.value(3).toLongLong();
    }
    return true;
}

int Database::youtubeUnitsUsed(const QString &day) const
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT units FROM youtube_quota WHERE day = ?"));
    query.addBindValue(day);
    if (query.exec() && query.next()) {
        return query.value(0).toInt();
    }
    return 0;
}

bool Database::addYoutubeUnits(const QString &day, int units)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "INSERT INTO youtube_quota(day, units) VALUES(?, ?) "
        "ON CONFLICT(day) DO UPDATE SET units = units + excluded.units"));
    query.addBindValue(day);
    query.addBindValue(units);
    return query.exec();
}

bool Database::setPhotoAlbumLink(const PhotoAlbumLink &link)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "INSERT INTO photo_albums(folder_path, album_id, title) VALUES(?, ?, ?) "
        "ON CONFLICT(folder_path) DO UPDATE SET album_id = excluded.album_id, title = excluded.title"));
    query.addBindValue(link.folderPath);
    query.addBindValue(link.albumId);
    query.addBindValue(link.title);
    return query.exec();
}

Database::PhotoAlbumLink Database::photoAlbumLink(const QString &folderPath) const
{
    PhotoAlbumLink link;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT folder_path, album_id, title FROM photo_albums WHERE folder_path = ?"));
    query.addBindValue(folderPath);
    if (query.exec() && query.next()) {
        link.folderPath = query.value(0).toString();
        link.albumId = query.value(1).toString();
        link.title = query.value(2).toString();
    }
    return link;
}

bool Database::replacePhotoMap(const QString &albumId, const QList<PhotoMapRow> &rows)
{
    QSqlQuery query(db_);
    query.exec(QStringLiteral("BEGIN"));
    query.prepare(QStringLiteral("DELETE FROM photo_map WHERE album_id = ?"));
    query.addBindValue(albumId);
    if (!query.exec()) {
        query.exec(QStringLiteral("ROLLBACK"));
        return false;
    }
    for (const PhotoMapRow &row : rows) {
        query.prepare(QStringLiteral("INSERT INTO photo_map(path, sha256, media_item_id, album_id) VALUES(?, ?, ?, ?)"));
        query.addBindValue(row.path);
        query.addBindValue(row.sha256);
        query.addBindValue(row.mediaItemId);
        query.addBindValue(albumId);
        if (!query.exec()) {
            query.exec(QStringLiteral("ROLLBACK"));
            return false;
        }
    }
    return query.exec(QStringLiteral("COMMIT"));
}

QList<Database::PhotoMapRow> Database::photoMap(const QString &albumId) const
{
    QList<PhotoMapRow> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT path, sha256, media_item_id, album_id FROM photo_map WHERE album_id = ?"));
    query.addBindValue(albumId);
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        PhotoMapRow row;
        row.path = query.value(0).toString();
        row.sha256 = query.value(1).toString();
        row.mediaItemId = query.value(2).toString();
        row.albumId = query.value(3).toString();
        rows.append(row);
    }
    return rows;
}

bool Database::unlinkPhoto(const QString &path)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM photo_map WHERE path = ?"));
    query.addBindValue(path);
    return query.exec();
}

} // namespace lmp
