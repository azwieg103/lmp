// SPDX-License-Identifier: GPL-3.0-or-later

#include "Database.h"

#include "Paths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QFileInfo>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace lmp {
namespace {

QString likePattern(const QString &text)
{
    QString escaped;
    for (const QChar c : text) {
        if (c == QLatin1Char('%') || c == QLatin1Char('_') || c == QLatin1Char('\\')) {
            escaped += QLatin1Char('\\');
        }
        escaped += c;
    }
    return QLatin1Char('%') + escaped + QLatin1Char('%');
}

} // namespace

Database::Database()
    : connectionName_(QStringLiteral("lmp-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
}

Database::~Database()
{
    close();
}

bool Database::exec(QSqlQuery &query, QString *error) const
{
    if (query.exec()) {
        return true;
    }
    if (error) {
        *error = query.lastError().text();
    }
    return false;
}

namespace {

} // namespace

bool libraryFileErrorIsCorrupt(const QString &error)
{
    const QString text = error.toLower();
    return text.contains(QStringLiteral("not a database"))
        || text.contains(QStringLiteral("malformed"))
        || text.contains(QStringLiteral("corrupt"))
        || text.contains(QStringLiteral("disk image"));
}

namespace {

} // namespace

bool Database::open(const QString &filePath, QString *error)
{
    QString firstError;
    if (openFresh(filePath, &firstError)) {
        return true;
    }
    // A missing driver or a directory we cannot create is not a bad file.
    // Only a corrupt or incompatible database is moved aside.
    if (!QFile::exists(filePath) || !libraryFileErrorIsCorrupt(firstError)) {
        if (error) {
            *error = firstError;
        }
        return false;
    }
    QString aside = filePath + QStringLiteral(".broken");
    if (QFile::exists(aside)) {
        aside += QStringLiteral("-") + QString::number(QDateTime::currentSecsSinceEpoch());
    }
    if (!QFile::rename(filePath, aside)) {
        if (error) {
            *error = firstError;
        }
        return false;
    }
    qWarning("Library database %s could not be opened (%s). Moved it to %s and started a new library.",
             qPrintable(filePath), qPrintable(firstError), qPrintable(aside));
    return openFresh(filePath, error);
}

bool Database::openFresh(const QString &filePath, QString *error)
{
    close();
    if (!ensureDirectory(QFileInfo(filePath).absolutePath())) {
        if (error) {
            *error = QStringLiteral("Could not create the library directory.");
        }
        return false;
    }
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
        if (error) {
            *error = QStringLiteral("Qt was built without the SQLite driver (QSQLITE).");
        }
        return false;
    }
    db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
    db_.setDatabaseName(filePath);
    if (!db_.open()) {
        if (error) {
            *error = db_.lastError().text();
        }
        return false;
    }
    QSqlQuery query(db_);
    const char *statements[] = {
        "PRAGMA foreign_keys = ON",
        "CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT)",
        "CREATE TABLE IF NOT EXISTS folders (id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL)",
        "CREATE TABLE IF NOT EXISTS tracks ("
        " id INTEGER PRIMARY KEY,"
        " folder_id INTEGER,"
        " path TEXT UNIQUE NOT NULL,"
        " title TEXT, artist TEXT, album_artist TEXT, album TEXT, genre TEXT,"
        " year INTEGER, track_number INTEGER, disc_number INTEGER,"
        " duration_ms INTEGER, size_bytes INTEGER, mtime INTEGER, bitrate INTEGER,"
        " artwork_path TEXT, composer TEXT, missing INTEGER NOT NULL DEFAULT 0)",
        "CREATE TABLE IF NOT EXISTS playlists ("
        " id INTEGER PRIMARY KEY, name TEXT UNIQUE NOT NULL, source_file TEXT)",
        "CREATE TABLE IF NOT EXISTS playlist_gaps ("
        " id INTEGER PRIMARY KEY,"
        " playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,"
        " position INTEGER NOT NULL,"
        " source_path TEXT NOT NULL,"
        " title TEXT, artist TEXT, album TEXT,"
        " duration_seconds INTEGER NOT NULL DEFAULT -1)",
        "CREATE TABLE IF NOT EXISTS playlist_items ("
        " id INTEGER PRIMARY KEY,"
        " playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,"
        " position INTEGER NOT NULL,"
        " track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE)",
        "CREATE TABLE IF NOT EXISTS devices ("
        " volume_key TEXT PRIMARY KEY,"
        " display_name TEXT,"
        " reserved_percent INTEGER NOT NULL DEFAULT 0,"
        " shuffle_what_syncs INTEGER NOT NULL DEFAULT 0,"
        " auto_sync INTEGER NOT NULL DEFAULT 0,"
        " partnership_id TEXT,"
        " mount_hint TEXT,"
        " vehicle_enabled INTEGER NOT NULL DEFAULT 0,"
        " vehicle_max_files INTEGER NOT NULL DEFAULT 255,"
        " vehicle_max_folders INTEGER NOT NULL DEFAULT 512,"
        " vehicle_max_tracks INTEGER NOT NULL DEFAULT 2500,"
        " vehicle_max_depth INTEGER NOT NULL DEFAULT 8,"
        " vehicle_max_name INTEGER NOT NULL DEFAULT 64,"
        " vehicle_skip_playlists INTEGER NOT NULL DEFAULT 1,"
        " vehicle_skip_artwork INTEGER NOT NULL DEFAULT 1,"
        " vehicle_hide_relationship INTEGER NOT NULL DEFAULT 1,"
        " vehicle_sort INTEGER NOT NULL DEFAULT 1,"
        " sync_entire_library INTEGER NOT NULL DEFAULT 0, compression_kbps INTEGER NOT NULL DEFAULT 128, buick_model_year INTEGER NOT NULL DEFAULT 0)",
        "CREATE TABLE IF NOT EXISTS device_folders ("
        " volume_key TEXT NOT NULL,"
        " folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,"
        " PRIMARY KEY (volume_key, folder_id))",
        "CREATE TABLE IF NOT EXISTS device_playlists ("
        " volume_key TEXT NOT NULL,"
        " playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,"
        " priority INTEGER NOT NULL,"
        " PRIMARY KEY (volume_key, playlist_id))",
        "CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist)",
        "CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album)",
        "CREATE INDEX IF NOT EXISTS idx_tracks_genre ON tracks(genre)",
        "CREATE TABLE IF NOT EXISTS track_originals ("
        " track_id INTEGER PRIMARY KEY REFERENCES tracks(id) ON DELETE CASCADE,"
        " title TEXT, artist TEXT, album_artist TEXT, album TEXT, genre TEXT,"
        " year INTEGER, track_number INTEGER, disc_number INTEGER)",
        "CREATE TABLE IF NOT EXISTS metadata_reviews ("
        " id INTEGER PRIMARY KEY,"
        " track_id INTEGER NOT NULL,"
        " confidence INTEGER NOT NULL,"
        " status TEXT NOT NULL,"
        " title TEXT, artist TEXT, album_artist TEXT, album TEXT, genre TEXT,"
        " year INTEGER, track_number INTEGER, disc_number INTEGER)",
        "CREATE TABLE IF NOT EXISTS play_history ("
        " id INTEGER PRIMARY KEY,"
        " track_id INTEGER,"
        " played_at INTEGER NOT NULL)"
    };
    for (const char *sql : statements) {
        if (!query.exec(QString::fromUtf8(sql))) {
            if (error) {
                *error = query.lastError().text();
            }
            return false;
        }
    }
    QSet<QString> deviceColumns;
    if (!query.exec(QStringLiteral("PRAGMA table_info(devices)"))) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    while (query.next()) {
        deviceColumns.insert(query.value(1).toString());
    }
    const QList<QPair<QString, QString>> added = {
        {QStringLiteral("vehicle_enabled"), QStringLiteral("INTEGER NOT NULL DEFAULT 0")},
        {QStringLiteral("vehicle_max_files"), QStringLiteral("INTEGER NOT NULL DEFAULT 255")},
        {QStringLiteral("vehicle_max_folders"), QStringLiteral("INTEGER NOT NULL DEFAULT 512")},
        {QStringLiteral("vehicle_max_tracks"), QStringLiteral("INTEGER NOT NULL DEFAULT 2500")},
        {QStringLiteral("vehicle_max_depth"), QStringLiteral("INTEGER NOT NULL DEFAULT 8")},
        {QStringLiteral("vehicle_max_name"), QStringLiteral("INTEGER NOT NULL DEFAULT 64")},
        {QStringLiteral("vehicle_skip_playlists"), QStringLiteral("INTEGER NOT NULL DEFAULT 1")},
        {QStringLiteral("vehicle_skip_artwork"), QStringLiteral("INTEGER NOT NULL DEFAULT 1")},
        {QStringLiteral("vehicle_hide_relationship"), QStringLiteral("INTEGER NOT NULL DEFAULT 1")},
        {QStringLiteral("vehicle_sort"), QStringLiteral("INTEGER NOT NULL DEFAULT 1")},
        {QStringLiteral("sync_entire_library"), QStringLiteral("INTEGER NOT NULL DEFAULT 0")},
        {QStringLiteral("compression_kbps"), QStringLiteral("INTEGER NOT NULL DEFAULT 128")},
        {QStringLiteral("buick_model_year"), QStringLiteral("INTEGER NOT NULL DEFAULT 0")},
    };
    QSet<QString> trackColumns;
    if (!query.exec(QStringLiteral("PRAGMA table_info(tracks)"))) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    while (query.next()) {
        trackColumns.insert(query.value(1).toString());
    }
    if (!trackColumns.contains(QStringLiteral("play_count"))
        && !query.exec(QStringLiteral("ALTER TABLE tracks ADD COLUMN play_count INTEGER NOT NULL DEFAULT 0"))) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    if (!trackColumns.contains(QStringLiteral("last_played"))
        && !query.exec(QStringLiteral("ALTER TABLE tracks ADD COLUMN last_played INTEGER NOT NULL DEFAULT 0"))) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    if (!trackColumns.contains(QStringLiteral("composer"))
        && !query.exec(QStringLiteral("ALTER TABLE tracks ADD COLUMN composer TEXT"))) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    QSet<QString> playlistColumns;
    if (query.exec(QStringLiteral("PRAGMA table_info(playlists)"))) {
        while (query.next()) {
            playlistColumns.insert(query.value(1).toString());
        }
    }
    if (!playlistColumns.contains(QStringLiteral("source_file"))
        && !query.exec(QStringLiteral("ALTER TABLE playlists ADD COLUMN source_file TEXT"))) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    for (const auto &column : added) {
        if (deviceColumns.contains(column.first)) {
            continue;
        }
        if (!query.exec(QStringLiteral("ALTER TABLE devices ADD COLUMN %1 %2").arg(column.first, column.second))) {
            if (error) {
                *error = query.lastError().text();
            }
            return false;
        }
    }
    return true;
}

void Database::close()
{
    if (db_.isOpen()) {
        db_.close();
    }
    db_ = QSqlDatabase();
    if (QSqlDatabase::contains(connectionName_)) {
        QSqlDatabase::removeDatabase(connectionName_);
    }
}

bool Database::isOpen() const
{
    return db_.isOpen();
}

qint64 Database::addFolder(const QString &path)
{
    const QString clean = QFileInfo(path).absoluteFilePath();
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("INSERT INTO folders(path) VALUES (?) ON CONFLICT(path) DO NOTHING"));
    query.addBindValue(clean);
    if (!query.exec()) {
        return -1;
    }
    query.prepare(QStringLiteral("SELECT id FROM folders WHERE path = ?"));
    query.addBindValue(clean);
    if (!query.exec() || !query.next()) {
        return -1;
    }
    return query.value(0).toLongLong();
}

bool Database::removeFolder(qint64 id)
{
    QSqlQuery query(db_);
    db_.transaction();
    query.prepare(QStringLiteral("DELETE FROM tracks WHERE folder_id = ?"));
    query.addBindValue(id);
    if (!query.exec()) {
        db_.rollback();
        return false;
    }
    query.prepare(QStringLiteral("DELETE FROM folders WHERE id = ?"));
    query.addBindValue(id);
    const bool ok = query.exec();
    ok ? db_.commit() : db_.rollback();
    return ok;
}

QList<Database::Folder> Database::folders() const
{
    QList<Folder> rows;
    QSqlQuery query(db_);
    query.exec(QStringLiteral("SELECT id, path FROM folders ORDER BY path"));
    while (query.next()) {
        Folder folder;
        folder.id = query.value(0).toLongLong();
        folder.path = query.value(1).toString();
        rows.append(folder);
    }
    return rows;
}

qint64 Database::upsertTrack(const TrackRecord &track)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "INSERT INTO tracks(folder_id, path, title, artist, album_artist, album, genre, year,"
        " track_number, disc_number, duration_ms, size_bytes, mtime, bitrate, artwork_path, composer, missing)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0)"
        " ON CONFLICT(path) DO UPDATE SET"
        " folder_id = excluded.folder_id, title = excluded.title, artist = excluded.artist,"
        " album_artist = excluded.album_artist, album = excluded.album, genre = excluded.genre,"
        " year = excluded.year, track_number = excluded.track_number, disc_number = excluded.disc_number,"
        " duration_ms = excluded.duration_ms, size_bytes = excluded.size_bytes, mtime = excluded.mtime,"
        " bitrate = excluded.bitrate,"
        " artwork_path = CASE WHEN excluded.artwork_path IS NOT NULL AND excluded.artwork_path != ''"
        " THEN excluded.artwork_path ELSE tracks.artwork_path END,"
        " composer = excluded.composer, missing = 0"));
    query.addBindValue(track.folderId > 0 ? QVariant(track.folderId) : QVariant());
    query.addBindValue(track.path);
    query.addBindValue(track.title);
    query.addBindValue(track.artist);
    query.addBindValue(track.albumArtist);
    query.addBindValue(track.album);
    query.addBindValue(track.genre);
    query.addBindValue(track.year);
    query.addBindValue(track.trackNumber);
    query.addBindValue(track.discNumber);
    query.addBindValue(track.durationMs);
    query.addBindValue(track.sizeBytes);
    query.addBindValue(track.mtimeSecs);
    query.addBindValue(track.bitrate);
    query.addBindValue(track.artworkPath);
    query.addBindValue(track.composer);
    if (!query.exec()) {
        return -1;
    }
    return trackByPath(track.path).id;
}

bool Database::rememberOriginal(const TrackRecord &track)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "INSERT INTO track_originals(track_id, title, artist, album_artist, album, genre, year, track_number, disc_number)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(track_id) DO NOTHING"));
    query.addBindValue(track.id);
    query.addBindValue(track.title);
    query.addBindValue(track.artist);
    query.addBindValue(track.albumArtist);
    query.addBindValue(track.album);
    query.addBindValue(track.genre);
    query.addBindValue(track.year);
    query.addBindValue(track.trackNumber);
    query.addBindValue(track.discNumber);
    return query.exec();
}

Database::SavedTrackInfo Database::trackOriginal(qint64 trackId) const
{
    SavedTrackInfo info;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT title, artist, album_artist, album, genre, year, track_number, disc_number"
        " FROM track_originals WHERE track_id = ?"));
    query.addBindValue(trackId);
    if (!query.exec() || !query.next()) {
        return info;
    }
    info.found = true;
    info.trackId = trackId;
    info.title = query.value(0).toString();
    info.artist = query.value(1).toString();
    info.albumArtist = query.value(2).toString();
    info.album = query.value(3).toString();
    info.genre = query.value(4).toString();
    info.year = query.value(5).toInt();
    info.trackNumber = query.value(6).toInt();
    info.discNumber = query.value(7).toInt();
    return info;
}

bool Database::forgetOriginal(qint64 trackId)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM track_originals WHERE track_id = ?"));
    query.addBindValue(trackId);
    return query.exec();
}

bool Database::replaceMetadataReview(const ReviewRow &row)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM metadata_reviews WHERE track_id = ? AND status IN ('pending', 'applied')"));
    query.addBindValue(row.trackId);
    if (!query.exec()) {
        return false;
    }
    query.prepare(QStringLiteral(
        "INSERT INTO metadata_reviews(track_id, confidence, status, title, artist, album_artist, album, genre,"
        " year, track_number, disc_number) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(row.trackId);
    query.addBindValue(row.confidence);
    query.addBindValue(row.status);
    query.addBindValue(row.title);
    query.addBindValue(row.artist);
    query.addBindValue(row.albumArtist);
    query.addBindValue(row.album);
    query.addBindValue(row.genre);
    query.addBindValue(row.year);
    query.addBindValue(row.trackNumber);
    query.addBindValue(row.discNumber);
    return query.exec();
}

QList<Database::ReviewRow> Database::metadataReviews(const QString &status) const
{
    QList<ReviewRow> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT id, track_id, confidence, status, title, artist, album_artist, album, genre, year, track_number, disc_number"
        " FROM metadata_reviews WHERE status = ? ORDER BY confidence DESC, id"));
    query.addBindValue(status);
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        ReviewRow row;
        row.id = query.value(0).toLongLong();
        row.trackId = query.value(1).toLongLong();
        row.confidence = query.value(2).toInt();
        row.status = query.value(3).toString();
        row.title = query.value(4).toString();
        row.artist = query.value(5).toString();
        row.albumArtist = query.value(6).toString();
        row.album = query.value(7).toString();
        row.genre = query.value(8).toString();
        row.year = query.value(9).toInt();
        row.trackNumber = query.value(10).toInt();
        row.discNumber = query.value(11).toInt();
        rows.append(row);
    }
    return rows;
}

bool Database::dismissMetadataReviews(qint64 trackId)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("UPDATE metadata_reviews SET status = 'dismissed' WHERE track_id = ?"));
    query.addBindValue(trackId);
    return query.exec();
}

bool Database::updateTrackMedia(const TrackRecord &track)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "UPDATE tracks SET title = ?, artist = ?, album_artist = ?, album = ?, genre = ?, composer = ?,"
        " year = ?, track_number = ?, disc_number = ?, artwork_path = ? WHERE id = ?"));
    query.addBindValue(track.title);
    query.addBindValue(track.artist);
    query.addBindValue(track.albumArtist);
    query.addBindValue(track.album);
    query.addBindValue(track.genre);
    query.addBindValue(track.composer);
    query.addBindValue(track.year);
    query.addBindValue(track.trackNumber);
    query.addBindValue(track.discNumber);
    query.addBindValue(track.artworkPath);
    query.addBindValue(track.id);
    return query.exec();
}

bool Database::removeTrack(qint64 id)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM tracks WHERE id = ?"));
    query.addBindValue(id);
    return query.exec();
}

TrackRecord Database::trackFromQuery(QSqlQuery &query) const
{
    TrackRecord track;
    track.id = query.value(0).toLongLong();
    track.folderId = query.value(1).toLongLong();
    track.path = query.value(2).toString();
    track.title = query.value(3).toString();
    track.artist = query.value(4).toString();
    track.albumArtist = query.value(5).toString();
    track.album = query.value(6).toString();
    track.genre = query.value(7).toString();
    track.year = query.value(8).toInt();
    track.trackNumber = query.value(9).toInt();
    track.discNumber = query.value(10).toInt();
    track.durationMs = query.value(11).toLongLong();
    track.sizeBytes = query.value(12).toLongLong();
    track.mtimeSecs = query.value(13).toLongLong();
    track.bitrate = query.value(14).toInt();
    track.artworkPath = query.value(15).toString();
    track.composer = query.value(16).toString();
    return track;
}

QList<TrackRecord> Database::tracksWhere(const QString &clause, const QVariantList &args) const
{
    QList<TrackRecord> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
                      "SELECT id, folder_id, path, title, artist, album_artist, album, genre, year,"
                      " track_number, disc_number, duration_ms, size_bytes, mtime, bitrate, artwork_path, composer"
                      " FROM tracks WHERE missing = 0 AND ")
                  + clause);
    for (const QVariant &arg : args) {
        query.addBindValue(arg);
    }
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        rows.append(trackFromQuery(query));
    }
    return rows;
}

TrackRecord Database::track(qint64 id) const
{
    const QList<TrackRecord> rows = tracksWhere(QStringLiteral("id = ?"), {id});
    return rows.isEmpty() ? TrackRecord{} : rows.first();
}

TrackRecord Database::trackByPath(const QString &path) const
{
    const QList<TrackRecord> rows = tracksWhere(QStringLiteral("path = ?"), {path});
    return rows.isEmpty() ? TrackRecord{} : rows.first();
}

QList<TrackRecord> Database::allTracks() const
{
    return tracksWhere(QStringLiteral("1 = 1 ORDER BY album_artist, album, disc_number, track_number, title"), {});
}

QList<TrackRecord> Database::tracksForArtist(const QString &name) const
{
    return tracksWhere(QStringLiteral(
                           "(artist = ? COLLATE NOCASE OR album_artist = ? COLLATE NOCASE)"
                           " ORDER BY album, disc_number, track_number, title"),
                       {name, name});
}

QList<TrackRecord> Database::tracksForAlbum(const QString &album) const
{
    return tracksWhere(QStringLiteral("album = ? ORDER BY disc_number, track_number, title"), {album});
}

QList<TrackRecord> Database::tracksForGenre(const QString &genre) const
{
    return tracksWhere(QStringLiteral("genre = ? ORDER BY album_artist, album, track_number, title"), {genre});
}

QList<TrackRecord> Database::tracksForFolder(qint64 folderId) const
{
    return tracksWhere(QStringLiteral("folder_id = ? ORDER BY album_artist, album, disc_number, track_number, title"),
                       {folderId});
}

QList<TrackRecord> Database::searchTracks(const QString &text) const
{
    const QString pattern = likePattern(text);
    return tracksWhere(QStringLiteral(
                           "(title LIKE ? ESCAPE '\\' OR artist LIKE ? ESCAPE '\\' OR album_artist LIKE ? ESCAPE '\\'"
                           " OR album LIKE ? ESCAPE '\\' OR genre LIKE ? ESCAPE '\\')"
                           " ORDER BY album_artist, album, track_number, title"),
                       {pattern, pattern, pattern, pattern, pattern});
}

QStringList Database::distinctArtists() const
{
    QStringList names;
    QSqlQuery query(db_);
    query.exec(QStringLiteral(
        "SELECT DISTINCT CASE WHEN album_artist IS NOT NULL AND album_artist != '' THEN album_artist ELSE artist END"
        " FROM tracks WHERE missing = 0 ORDER BY 1"));
    while (query.next()) {
        const QString name = query.value(0).toString();
        if (!name.isEmpty()) {
            names.append(name);
        }
    }
    return names;
}

QStringList Database::distinctAlbums() const
{
    QStringList names;
    QSqlQuery query(db_);
    query.exec(QStringLiteral("SELECT DISTINCT album FROM tracks WHERE missing = 0 AND album != '' ORDER BY album"));
    while (query.next()) {
        names.append(query.value(0).toString());
    }
    return names;
}

QStringList Database::distinctGenres() const
{
    QStringList names;
    QSqlQuery query(db_);
    query.exec(QStringLiteral("SELECT DISTINCT genre FROM tracks WHERE missing = 0 AND genre != '' ORDER BY genre"));
    while (query.next()) {
        names.append(query.value(0).toString());
    }
    return names;
}

QList<Database::AlbumGroup> Database::albumGroups() const
{
    QList<AlbumGroup> groups;
    QSqlQuery query(db_);
    query.exec(QStringLiteral(
        "SELECT CASE WHEN album_artist IS NOT NULL AND album_artist != '' THEN album_artist ELSE artist END,"
        " album, COUNT(*),"
        " SUM(CASE WHEN artwork_path IS NULL OR artwork_path = '' THEN 1 ELSE 0 END),"
        " SUM(CASE WHEN year IS NULL OR year = 0 THEN 1 ELSE 0 END)"
        " FROM tracks WHERE missing = 0 AND album != ''"
        " GROUP BY 1, album ORDER BY 1, album"));
    while (query.next()) {
        AlbumGroup group;
        group.albumArtist = query.value(0).toString();
        group.album = query.value(1).toString();
        group.trackCount = query.value(2).toInt();
        group.missingArt = query.value(3).toInt();
        group.missingYear = query.value(4).toInt();
        groups.append(group);
    }
    return groups;
}

QList<Database::AlbumGroup> Database::albumsMissingArt() const
{
    QList<AlbumGroup> missing;
    for (const AlbumGroup &group : albumGroups()) {
        if (group.missingArt > 0) {
            missing.append(group);
        }
    }
    return missing;
}

bool Database::setAlbumArtwork(const QString &albumArtist, const QString &album, const QString &artworkPath)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "UPDATE tracks SET artwork_path = ? WHERE missing = 0 AND album = ? AND ("
        " (album_artist IS NOT NULL AND album_artist != '' AND album_artist = ?)"
        " OR ((album_artist IS NULL OR album_artist = '') AND artist = ?))"));
    query.addBindValue(artworkPath);
    query.addBindValue(album);
    query.addBindValue(albumArtist);
    query.addBindValue(albumArtist);
    return query.exec();
}

bool Database::setAlbumArtworkIfMissing(const QString &albumArtist, const QString &album, const QString &artworkPath)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "UPDATE tracks SET artwork_path = ? WHERE missing = 0 AND album = ?"
        " AND (artwork_path IS NULL OR artwork_path = '') AND ("
        " (album_artist IS NOT NULL AND album_artist != '' AND album_artist = ?)"
        " OR ((album_artist IS NULL OR album_artist = '') AND artist = ?))"));
    query.addBindValue(artworkPath);
    query.addBindValue(album);
    query.addBindValue(albumArtist);
    query.addBindValue(albumArtist);
    return query.exec();
}

bool Database::setAlbumYearIfMissing(const QString &albumArtist, const QString &album, int year)
{
    if (year <= 0) {
        return false;
    }
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "UPDATE tracks SET year = ? WHERE missing = 0 AND album = ? AND (year IS NULL OR year = 0) AND ("
        " (album_artist IS NOT NULL AND album_artist != '' AND album_artist = ?)"
        " OR ((album_artist IS NULL OR album_artist = '') AND artist = ?))"));
    query.addBindValue(year);
    query.addBindValue(album);
    query.addBindValue(albumArtist);
    query.addBindValue(albumArtist);
    return query.exec();
}

QString Database::albumArtworkPath(const QString &albumArtist, const QString &album) const
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT artwork_path FROM tracks WHERE missing = 0 AND album = ? AND artwork_path != '' AND ("
        " (album_artist IS NOT NULL AND album_artist != '' AND album_artist = ?)"
        " OR ((album_artist IS NULL OR album_artist = '') AND artist = ?)) LIMIT 1"));
    query.addBindValue(album);
    query.addBindValue(albumArtist);
    query.addBindValue(albumArtist);
    if (query.exec() && query.next()) {
        return query.value(0).toString();
    }
    return {};
}

bool Database::syncFolder(qint64 folderId, const QList<TrackRecord> &tracks)
{
    QSqlQuery lookup(db_);
    lookup.prepare(QStringLiteral("SELECT path FROM folders WHERE id = ?"));
    lookup.addBindValue(folderId);
    if (!lookup.exec() || !lookup.next()) {
        return false;
    }
    if (!QFileInfo::exists(lookup.value(0).toString())) {
        return false;
    }
    QSqlQuery current(db_);
    current.prepare(QStringLiteral("SELECT path, mtime, size_bytes FROM tracks WHERE folder_id = ?"));
    current.addBindValue(folderId);
    if (!current.exec()) {
        return false;
    }
    QHash<QString, QPair<qint64, qint64>> unchanged;
    int existingCount = 0;
    while (current.next()) {
        ++existingCount;
        unchanged.insert(current.value(0).toString(),
                         qMakePair(current.value(1).toLongLong(), current.value(2).toLongLong()));
    }
    if (tracks.isEmpty() && existingCount > 0) {
        return true;
    }
    if (!db_.transaction()) {
        return false;
    }
    QSet<QString> keep;
    for (TrackRecord track : tracks) {
        track.folderId = folderId;
        keep.insert(track.path);
        const auto found = unchanged.constFind(track.path);
        if (found != unchanged.cend() && found->first == track.mtimeSecs && found->second == track.sizeBytes) {
            continue;
        }
        if (upsertTrack(track) < 0) {
            db_.rollback();
            return false;
        }
    }
    QSqlQuery existing(db_);
    existing.prepare(QStringLiteral("SELECT id, path FROM tracks WHERE folder_id = ?"));
    existing.addBindValue(folderId);
    if (!existing.exec()) {
        db_.rollback();
        return false;
    }
    QList<qint64> drop;
    while (existing.next()) {
        if (!keep.contains(existing.value(1).toString())) {
            drop.append(existing.value(0).toLongLong());
        }
    }
    for (qint64 id : drop) {
        if (!removeTrack(id)) {
            db_.rollback();
            return false;
        }
    }
    return db_.commit();
}

int Database::pruneMissingLooseTracks()
{
    QSqlQuery query(db_);
    query.exec(QStringLiteral("SELECT id, path FROM tracks WHERE folder_id IS NULL"));
    QList<qint64> drop;
    while (query.next()) {
        if (!QFileInfo::exists(query.value(1).toString())) {
            drop.append(query.value(0).toLongLong());
        }
    }
    for (qint64 id : drop) {
        removeTrack(id);
    }
    return drop.size();
}

qint64 Database::createPlaylist(const QString &name, QString *error)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("INSERT INTO playlists(name) VALUES (?)"));
    query.addBindValue(name.trimmed());
    if (!query.exec()) {
        if (error) {
            *error = query.lastError().text();
        }
        return -1;
    }
    return query.lastInsertId().toLongLong();
}

bool Database::renamePlaylist(qint64 id, const QString &name, QString *error)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("UPDATE playlists SET name = ? WHERE id = ?"));
    query.addBindValue(name.trimmed());
    query.addBindValue(id);
    if (!query.exec()) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    return query.numRowsAffected() > 0;
}

bool Database::deletePlaylist(qint64 id)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM playlists WHERE id = ?"));
    query.addBindValue(id);
    return query.exec();
}

QList<PlaylistRecord> Database::playlists() const
{
    QList<PlaylistRecord> rows;
    QSqlQuery query(db_);
    query.exec(QStringLiteral("SELECT id, name FROM playlists ORDER BY name"));
    while (query.next()) {
        PlaylistRecord playlist;
        playlist.id = query.value(0).toLongLong();
        playlist.name = query.value(1).toString();
        rows.append(playlist);
    }
    return rows;
}

PlaylistRecord Database::playlistByName(const QString &name) const
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT id, name FROM playlists WHERE name = ?"));
    query.addBindValue(name);
    PlaylistRecord playlist;
    if (query.exec() && query.next()) {
        playlist.id = query.value(0).toLongLong();
        playlist.name = query.value(1).toString();
    }
    return playlist;
}

bool Database::addToPlaylist(qint64 playlistId, qint64 trackId)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT COALESCE(MAX(position), -1) + 1 FROM playlist_items WHERE playlist_id = ?"));
    query.addBindValue(playlistId);
    if (!query.exec() || !query.next()) {
        return false;
    }
    const int position = query.value(0).toInt();
    query.prepare(QStringLiteral("INSERT INTO playlist_items(playlist_id, position, track_id) VALUES (?, ?, ?)"));
    query.addBindValue(playlistId);
    query.addBindValue(position);
    query.addBindValue(trackId);
    return query.exec();
}

bool Database::insertPlaylistTracks(qint64 playlistId, const QList<qint64> &ids, bool atTop)
{
    if (ids.isEmpty() || !db_.transaction()) return false;
    QSqlQuery query(db_);
    if (atTop) {
        query.prepare(QStringLiteral("UPDATE playlist_items SET position = position + ? WHERE playlist_id = ?"));
        query.addBindValue(ids.size());
        query.addBindValue(playlistId);
        if (!query.exec()) { db_.rollback(); return false; }
    }
    for (int i = 0; i < ids.size(); ++i) {
        if (atTop) {
            query.prepare(QStringLiteral("INSERT INTO playlist_items(playlist_id, position, track_id) VALUES (?, ?, ?)"));
            query.addBindValue(playlistId);
            query.addBindValue(i);
            query.addBindValue(ids.at(i));
            if (!query.exec()) { db_.rollback(); return false; }
        } else if (!addToPlaylist(playlistId, ids.at(i))) {
            db_.rollback(); return false;
        }
    }
    if (!db_.commit()) { db_.rollback(); return false; }
    return true;
}

bool Database::removePlaylistItem(qint64 itemId)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT playlist_id, position FROM playlist_items WHERE id = ?"));
    query.addBindValue(itemId);
    if (!query.exec() || !query.next()) {
        return false;
    }
    const qint64 playlistId = query.value(0).toLongLong();
    const int position = query.value(1).toInt();
    db_.transaction();
    query.prepare(QStringLiteral("DELETE FROM playlist_items WHERE id = ?"));
    query.addBindValue(itemId);
    if (!query.exec()) {
        db_.rollback();
        return false;
    }
    query.prepare(QStringLiteral(
        "UPDATE playlist_items SET position = position - 1 WHERE playlist_id = ? AND position > ?"));
    query.addBindValue(playlistId);
    query.addBindValue(position);
    const bool ok = query.exec();
    ok ? db_.commit() : db_.rollback();
    return ok;
}

bool Database::movePlaylistItem(qint64 playlistId, int fromIndex, int toIndex)
{
    QList<qint64> ids;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT id FROM playlist_items WHERE playlist_id = ? ORDER BY position"));
    query.addBindValue(playlistId);
    if (!query.exec()) {
        return false;
    }
    while (query.next()) {
        ids.append(query.value(0).toLongLong());
    }
    if (fromIndex < 0 || toIndex < 0 || fromIndex >= ids.size() || toIndex >= ids.size() || fromIndex == toIndex) {
        return false;
    }
    const qint64 moved = ids.takeAt(fromIndex);
    ids.insert(toIndex, moved);
    db_.transaction();
    for (int i = 0; i < ids.size(); ++i) {
        query.prepare(QStringLiteral("UPDATE playlist_items SET position = ? WHERE id = ?"));
        query.addBindValue(i);
        query.addBindValue(ids.at(i));
        if (!query.exec()) {
            db_.rollback();
            return false;
        }
    }
    return db_.commit();
}

QList<PlaylistItemRecord> Database::playlistItems(qint64 playlistId) const
{
    QList<PlaylistItemRecord> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT i.id, i.position, t.id, t.folder_id, t.path, t.title, t.artist, t.album_artist, t.album, t.genre,"
        " t.year, t.track_number, t.disc_number, t.duration_ms, t.size_bytes, t.mtime, t.bitrate, t.artwork_path, t.composer"
        " FROM playlist_items i JOIN tracks t ON t.id = i.track_id"
        " WHERE i.playlist_id = ? ORDER BY i.position"));
    query.addBindValue(playlistId);
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        PlaylistItemRecord item;
        item.itemId = query.value(0).toLongLong();
        item.position = query.value(1).toInt();
        TrackRecord track;
        track.id = query.value(2).toLongLong();
        track.folderId = query.value(3).toLongLong();
        track.path = query.value(4).toString();
        track.title = query.value(5).toString();
        track.artist = query.value(6).toString();
        track.albumArtist = query.value(7).toString();
        track.album = query.value(8).toString();
        track.genre = query.value(9).toString();
        track.year = query.value(10).toInt();
        track.trackNumber = query.value(11).toInt();
        track.discNumber = query.value(12).toInt();
        track.durationMs = query.value(13).toLongLong();
        track.sizeBytes = query.value(14).toLongLong();
        track.mtimeSecs = query.value(15).toLongLong();
        track.bitrate = query.value(16).toInt();
        track.artworkPath = query.value(17).toString();
        track.composer = query.value(18).toString();
        item.track = track;
        rows.append(item);
    }
    return rows;
}

bool Database::saveDevice(const DeviceRecord &device)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "INSERT INTO devices(volume_key, display_name, reserved_percent, shuffle_what_syncs, auto_sync,"
        " partnership_id, mount_hint, vehicle_enabled, vehicle_max_files, vehicle_max_folders,"
        " vehicle_max_tracks, vehicle_max_depth, vehicle_max_name, vehicle_skip_playlists,"
        " vehicle_skip_artwork, vehicle_hide_relationship, vehicle_sort, sync_entire_library, compression_kbps, buick_model_year)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
        " ON CONFLICT(volume_key) DO UPDATE SET"
        " display_name = excluded.display_name, reserved_percent = excluded.reserved_percent,"
        " shuffle_what_syncs = excluded.shuffle_what_syncs, auto_sync = excluded.auto_sync,"
        " partnership_id = excluded.partnership_id, mount_hint = excluded.mount_hint,"
        " vehicle_enabled = excluded.vehicle_enabled, vehicle_max_files = excluded.vehicle_max_files,"
        " vehicle_max_folders = excluded.vehicle_max_folders, vehicle_max_tracks = excluded.vehicle_max_tracks,"
        " vehicle_max_depth = excluded.vehicle_max_depth, vehicle_max_name = excluded.vehicle_max_name,"
        " vehicle_skip_playlists = excluded.vehicle_skip_playlists,"
        " vehicle_skip_artwork = excluded.vehicle_skip_artwork,"
        " vehicle_hide_relationship = excluded.vehicle_hide_relationship, vehicle_sort = excluded.vehicle_sort,"
        " sync_entire_library = excluded.sync_entire_library, compression_kbps = excluded.compression_kbps, buick_model_year = excluded.buick_model_year"));
    query.addBindValue(device.volumeKey);
    query.addBindValue(device.displayName);
    query.addBindValue(device.reservedPercent);
    query.addBindValue(device.shuffleWhatSyncs ? 1 : 0);
    query.addBindValue(device.autoSync ? 1 : 0);
    query.addBindValue(device.partnershipId);
    query.addBindValue(device.mountHint);
    query.addBindValue(device.vehicleEnabled ? 1 : 0);
    query.addBindValue(device.vehicleMaxFiles);
    query.addBindValue(device.vehicleMaxFolders);
    query.addBindValue(device.vehicleMaxTracks);
    query.addBindValue(device.vehicleMaxDepth);
    query.addBindValue(device.vehicleMaxName);
    query.addBindValue(device.vehicleSkipPlaylists ? 1 : 0);
    query.addBindValue(device.vehicleSkipArtwork ? 1 : 0);
    query.addBindValue(device.vehicleHideRelationship ? 1 : 0);
    query.addBindValue(device.vehicleSort ? 1 : 0);
    query.addBindValue(device.syncEntireLibrary ? 1 : 0);
    query.addBindValue(device.compressionKbps);
    query.addBindValue(device.buickModelYear);
    return query.exec();
}

DeviceRecord Database::device(const QString &volumeKey) const
{
    DeviceRecord device;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT volume_key, display_name, reserved_percent, shuffle_what_syncs, auto_sync, partnership_id, mount_hint,"
        " vehicle_enabled, vehicle_max_files, vehicle_max_folders, vehicle_max_tracks, vehicle_max_depth,"
        " vehicle_max_name, vehicle_skip_playlists, vehicle_skip_artwork, vehicle_hide_relationship, vehicle_sort,"
        " sync_entire_library, compression_kbps, buick_model_year"
        " FROM devices WHERE volume_key = ?"));
    query.addBindValue(volumeKey);
    if (query.exec() && query.next()) {
        device.volumeKey = query.value(0).toString();
        device.displayName = query.value(1).toString();
        device.reservedPercent = query.value(2).toInt();
        device.shuffleWhatSyncs = query.value(3).toInt() != 0;
        device.autoSync = query.value(4).toInt() != 0;
        device.partnershipId = query.value(5).toString();
        device.mountHint = query.value(6).toString();
        device.vehicleEnabled = query.value(7).toInt() != 0;
        device.vehicleMaxFiles = query.value(8).toInt();
        device.vehicleMaxFolders = query.value(9).toInt();
        device.vehicleMaxTracks = query.value(10).toInt();
        device.vehicleMaxDepth = query.value(11).toInt();
        device.vehicleMaxName = query.value(12).toInt();
        device.vehicleSkipPlaylists = query.value(13).toInt() != 0;
        device.vehicleSkipArtwork = query.value(14).toInt() != 0;
        device.vehicleHideRelationship = query.value(15).toInt() != 0;
        device.vehicleSort = query.value(16).toInt() != 0;
        device.syncEntireLibrary = query.value(17).toInt() != 0;
        device.compressionKbps = query.value(18).toInt();
        device.buickModelYear = query.value(19).toInt();
    }
    return device;
}

bool Database::hasDevice(const QString &volumeKey) const
{
    return !device(volumeKey).volumeKey.isEmpty();
}

QList<DevicePlaylistRecord> Database::devicePlaylists(const QString &volumeKey) const
{
    QList<DevicePlaylistRecord> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT d.playlist_id, d.priority, p.name FROM device_playlists d"
        " JOIN playlists p ON p.id = d.playlist_id WHERE d.volume_key = ? ORDER BY d.priority, p.name"));
    query.addBindValue(volumeKey);
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        DevicePlaylistRecord row;
        row.playlistId = query.value(0).toLongLong();
        row.priority = query.value(1).toInt();
        row.name = query.value(2).toString();
        rows.append(row);
    }
    return rows;
}

bool Database::setDevicePlaylists(const QString &volumeKey, const QList<QPair<qint64, int>> &ordered)
{
    db_.transaction();
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM device_playlists WHERE volume_key = ?"));
    query.addBindValue(volumeKey);
    if (!query.exec()) {
        db_.rollback();
        return false;
    }
    for (const auto &entry : ordered) {
        query.prepare(QStringLiteral(
            "INSERT INTO device_playlists(volume_key, playlist_id, priority) VALUES (?, ?, ?)"));
        query.addBindValue(volumeKey);
        query.addBindValue(entry.first);
        query.addBindValue(entry.second);
        if (!query.exec()) {
            db_.rollback();
            return false;
        }
    }
    return db_.commit();
}

QList<qint64> Database::deviceSyncFolders(const QString &volumeKey) const
{
    QList<qint64> ids;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT folder_id FROM device_folders WHERE volume_key = ? ORDER BY folder_id"));
    query.addBindValue(volumeKey);
    if (!query.exec()) {
        return ids;
    }
    while (query.next()) {
        ids.append(query.value(0).toLongLong());
    }
    return ids;
}

bool Database::setDeviceSyncFolders(const QString &volumeKey, const QList<qint64> &folderIds)
{
    db_.transaction();
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM device_folders WHERE volume_key = ?"));
    query.addBindValue(volumeKey);
    if (!query.exec()) {
        db_.rollback();
        return false;
    }
    for (qint64 folderId : folderIds) {
        query.prepare(QStringLiteral("INSERT INTO device_folders(volume_key, folder_id) VALUES (?, ?)"));
        query.addBindValue(volumeKey);
        query.addBindValue(folderId);
        if (!query.exec()) {
            db_.rollback();
            return false;
        }
    }
    return db_.commit();
}

bool Database::rekeyDevice(const QString &oldKey, const QString &newKey)
{
    if (oldKey.isEmpty() || newKey.isEmpty()) {
        return false;
    }
    if (oldKey == newKey) {
        return hasDevice(oldKey);
    }
    if (!hasDevice(oldKey)) {
        return false;
    }
    if (!db_.transaction()) {
        return false;
    }
    QSqlQuery query(db_);
    auto fail = [&] {
        db_.rollback();
        return false;
    };
    if (hasDevice(newKey)) {
        query.prepare(QStringLiteral("DELETE FROM device_playlists WHERE volume_key = ?"));
        query.addBindValue(newKey);
        if (!query.exec()) return fail();
        query.prepare(QStringLiteral("DELETE FROM device_folders WHERE volume_key = ?"));
        query.addBindValue(newKey);
        if (!query.exec()) return fail();
        query.prepare(QStringLiteral("DELETE FROM devices WHERE volume_key = ?"));
        query.addBindValue(newKey);
        if (!query.exec()) return fail();
    }
    query.prepare(QStringLiteral("UPDATE devices SET volume_key = ? WHERE volume_key = ?"));
    query.addBindValue(newKey);
    query.addBindValue(oldKey);
    if (!query.exec()) return fail();
    query.prepare(QStringLiteral("UPDATE device_playlists SET volume_key = ? WHERE volume_key = ?"));
    query.addBindValue(newKey);
    query.addBindValue(oldKey);
    if (!query.exec()) return fail();
    query.prepare(QStringLiteral("UPDATE device_folders SET volume_key = ? WHERE volume_key = ?"));
    query.addBindValue(newKey);
    query.addBindValue(oldKey);
    if (!query.exec()) return fail();
    return db_.commit();
}

bool Database::recordPlay(qint64 trackId)
{
    if (track(trackId).id <= 0) {
        return false;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("INSERT INTO play_history(track_id, played_at) VALUES (?, ?)"));
    query.addBindValue(trackId);
    query.addBindValue(now);
    if (!query.exec()) {
        return false;
    }
    query.prepare(QStringLiteral("UPDATE tracks SET play_count = COALESCE(play_count, 0) + 1, last_played = ? WHERE id = ?"));
    query.addBindValue(now);
    query.addBindValue(trackId);
    if (!query.exec()) {
        return false;
    }
    query.exec(QStringLiteral(
        "DELETE FROM play_history WHERE id NOT IN (SELECT id FROM play_history ORDER BY played_at DESC, id DESC LIMIT 500)"));
    return true;
}

QList<Database::HistoryEntry> Database::recentPlays(int limit) const
{
    QList<HistoryEntry> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT track_id, MAX(played_at) FROM play_history GROUP BY track_id "
        "ORDER BY MAX(played_at) DESC LIMIT ?"));
    query.addBindValue(qMax(1, limit));
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        HistoryEntry entry;
        entry.track = track(query.value(0).toLongLong());
        entry.playedAt = query.value(1).toLongLong();
        if (entry.track.id > 0) {
            rows.append(entry);
        }
    }
    return rows;
}

QList<TrackRecord> Database::recentlyAdded(int limit) const
{
    return tracksWhere(QStringLiteral("1 = 1 ORDER BY id DESC LIMIT ?"), {qMax(1, limit)});
}

bool Database::clearPlayHistory()
{
    QSqlQuery query(db_);
    const bool cleared = query.exec(QStringLiteral("DELETE FROM play_history"));
    query.exec(QStringLiteral("UPDATE tracks SET play_count = 0, last_played = 0"));
    return cleared;
}

bool Database::noteArtFailure(qint64 trackId, const QString &albumArtist, const QString &album, const QString &reason)
{
    if (trackId <= 0) {
        return false;
    }
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM metadata_reviews WHERE track_id = ? AND status = 'art'"));
    query.addBindValue(trackId);
    if (!query.exec()) {
        return false;
    }
    query.prepare(QStringLiteral(
        "INSERT INTO metadata_reviews(track_id, confidence, status, title, artist, album_artist, album, genre,"
        " year, track_number, disc_number) VALUES (?, 0, 'art', ?, ?, ?, ?, '', 0, 0, 0)"));
    query.addBindValue(trackId);
    query.addBindValue(reason);
    query.addBindValue(albumArtist);
    query.addBindValue(albumArtist);
    query.addBindValue(album);
    return query.exec();
}

bool Database::setPlaylistSource(qint64 id, const QString &filePath)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("UPDATE playlists SET source_file = ? WHERE id = ?"));
    query.addBindValue(filePath);
    query.addBindValue(id);
    return query.exec();
}

QString Database::playlistSource(qint64 id) const
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT source_file FROM playlists WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec() || !query.next()) {
        return {};
    }
    return query.value(0).toString();
}

qint64 Database::playlistIdForSource(const QString &filePath) const
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT id FROM playlists WHERE source_file = ?"));
    query.addBindValue(filePath);
    if (!query.exec() || !query.next()) {
        return -1;
    }
    return query.value(0).toLongLong();
}

bool Database::addPlaylistGap(qint64 playlistId, const PlaylistGap &gap)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT COALESCE(MAX(position), -1) FROM ("
        " SELECT position FROM playlist_items WHERE playlist_id = ?"
        " UNION ALL SELECT position FROM playlist_gaps WHERE playlist_id = ?)"));
    query.addBindValue(playlistId);
    query.addBindValue(playlistId);
    if (!query.exec() || !query.next()) {
        return false;
    }
    const int position = query.value(0).toInt() + 1;
    query.prepare(QStringLiteral(
        "INSERT INTO playlist_gaps(playlist_id, position, source_path, title, artist, album, duration_seconds)"
        " VALUES (?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(playlistId);
    query.addBindValue(position);
    query.addBindValue(gap.sourcePath);
    query.addBindValue(gap.title);
    query.addBindValue(gap.artist);
    query.addBindValue(gap.album);
    query.addBindValue(gap.durationSeconds);
    return query.exec();
}

QList<Database::PlaylistGap> Database::playlistGaps(qint64 playlistId) const
{
    QList<PlaylistGap> rows;
    QSqlQuery query(db_);
    query.prepare(QStringLiteral(
        "SELECT id, playlist_id, position, source_path, title, artist, album, duration_seconds"
        " FROM playlist_gaps WHERE playlist_id = ? ORDER BY position"));
    query.addBindValue(playlistId);
    if (!query.exec()) {
        return rows;
    }
    while (query.next()) {
        PlaylistGap gap;
        gap.id = query.value(0).toLongLong();
        gap.playlistId = query.value(1).toLongLong();
        gap.position = query.value(2).toInt();
        gap.sourcePath = query.value(3).toString();
        gap.title = query.value(4).toString();
        gap.artist = query.value(5).toString();
        gap.album = query.value(6).toString();
        gap.durationSeconds = query.value(7).toInt();
        rows.append(gap);
    }
    return rows;
}

bool Database::removePlaylistGap(qint64 id)
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("DELETE FROM playlist_gaps WHERE id = ?"));
    query.addBindValue(id);
    return query.exec();
}

bool Database::clearPlaylistEntries(qint64 playlistId)
{
    QSqlQuery query(db_);
    db_.transaction();
    query.prepare(QStringLiteral("DELETE FROM playlist_items WHERE playlist_id = ?"));
    query.addBindValue(playlistId);
    if (!query.exec()) {
        db_.rollback();
        return false;
    }
    query.prepare(QStringLiteral("DELETE FROM playlist_gaps WHERE playlist_id = ?"));
    query.addBindValue(playlistId);
    const bool ok = query.exec();
    ok ? db_.commit() : db_.rollback();
    return ok;
}

int Database::playCount(qint64 trackId) const
{
    QSqlQuery query(db_);
    query.prepare(QStringLiteral("SELECT COALESCE(play_count, 0) FROM tracks WHERE id = ?"));
    query.addBindValue(trackId);
    if (!query.exec() || !query.next()) {
        return 0;
    }
    return query.value(0).toInt();
}

} // namespace lmp
