#include <algorithm>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Manifest.h"
#include <QDebug>

#include "Naming.h"
#include "Playlists.h"
#include "TagReader.h"
#include "SyncPlan.h"
#include "Vehicle.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryFile>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#if defined(__linux__)
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#if __has_include(<linux/msdos_fs.h>)
#include <linux/msdos_fs.h>
#define LMP_HAS_FAT_IOCTL 1
#endif
#endif

namespace lmp {
namespace {

QStringList manifestCandidates(const QString &deviceRoot)
{
    return {deviceRoot + QStringLiteral("/.LMPSync.xml"), deviceRoot + QStringLiteral("/WMPInfo.xml")};
}

void hideOnFat(const QString &path)
{
#ifdef LMP_HAS_FAT_IOCTL
    const QByteArray local = QFile::encodeName(path);
    const int fd = ::open(local.constData(), O_RDONLY);
    if (fd < 0) {
        return;
    }
    __u32 attr = 0;
    if (ioctl(fd, FAT_IOCTL_GET_ATTRIBUTES, &attr) == 0) {
        attr |= ATTR_HIDDEN;
        ioctl(fd, FAT_IOCTL_SET_ATTRIBUTES, &attr);
    }
    ::close(fd);
#else
    Q_UNUSED(path);
#endif
}

ManifestLoad readManifestFile(const QString &path)
{
    ManifestLoad result;
    QFile file(path);
    if (!file.exists()) {
        return result;
    }
    result.exists = true;
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = file.errorString();
        return result;
    }
    // Snapshot the bounded manifest before parsing. Avoid repeated device
    // reads (including EOF retries) inside Qt's streaming XML parser.
    constexpr qint64 maxManifestBytes = 128LL * 1024 * 1024;
    QByteArray data;
    while (true) {
        const QByteArray chunk = file.read(256 * 1024);
        if (file.error() != QFileDevice::NoError) {
            result.error = file.errorString();
            return result;
        }
        if (chunk.isEmpty()) break;
        if (data.size() > maxManifestBytes - chunk.size()) {
            result.error = QStringLiteral("Sync manifest exceeds the 128 MiB safety limit.");
            return result;
        }
        data.append(chunk);
    }
    file.close();
    qInfo() << "MANIFEST snapshot" << path << "bytes" << data.size();
    QXmlStreamReader xml(data);
    bool rootSeen = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const auto name = xml.name();
        if (name == QLatin1String("WMPInfo")) {
            rootSeen = true;
            result.manifest.version = xml.attributes().value(QLatin1String("version")).toString();
            if (result.manifest.version.isEmpty()) {
                result.manifest.version = QStringLiteral("1.0");
            }
        } else if (name == QLatin1String("Partnership")) {
            result.manifest.partnershipId = xml.attributes().value(QLatin1String("id")).toString();
            result.manifest.deviceName = xml.attributes().value(QLatin1String("deviceName")).toString();
        } else if (name == QLatin1String("Track")) {
            ManifestTrack track;
            const auto attrs = xml.attributes();
            track.libraryKey = attrs.value(QLatin1String("libraryKey")).toString();
            track.relativePath = attrs.value(QLatin1String("relativePath")).toString();
            track.sizeBytes = attrs.value(QLatin1String("size")).toLongLong();
            track.destinationBytes = attrs.value(QLatin1String("destinationBytes")).toLongLong();
            track.sourceMtime = attrs.value(QLatin1String("mtime")).toLongLong();
            track.compressionKbps = attrs.value(QLatin1String("compressionKbps")).toInt();
            track.metadataRevision = attrs.value(QLatin1String("metadataRevision")).toInt();
            track.playlistName = attrs.value(QLatin1String("playlist")).toString();
            track.title = attrs.value(QLatin1String("title")).toString();
            const bool safeArtwork = track.libraryKey.startsWith(QLatin1String("lmp:art:"))
                && (QFileInfo(track.relativePath).fileName() == QLatin1String("Folder.jpg")
                    || QFileInfo(track.relativePath).fileName() == QLatin1String("AlbumArtSmall.jpg"));
            if (!track.libraryKey.isEmpty() && (safeArtwork || isAudioPath(track.relativePath))) {
                result.manifest.tracks.append(track);
            }
        } else if (name == QLatin1String("Playlist")) {
            ManifestPlaylist playlist;
            playlist.name = xml.attributes().value(QLatin1String("name")).toString();
            playlist.relativePath = xml.attributes().value(QLatin1String("relativePath")).toString();
            if (QFileInfo(playlist.relativePath).suffix().compare(QLatin1String("wpl"), Qt::CaseInsensitive) == 0) {
                result.manifest.playlists.append(playlist);
            }
        }
    }
    if (xml.hasError()) {
        result.error = xml.errorString();
        result.manifest = {};
    } else if (!rootSeen || result.manifest.partnershipId.isEmpty()) {
        result.error = QStringLiteral("Missing sync relationship.");
        result.manifest = {};
    } else if (result.manifest.version != QLatin1String("1.0")) {
        result.error = QStringLiteral("Unsupported sync relationship version %1.").arg(result.manifest.version);
        result.manifest = {};
    }
    int musicTracks = 0;
    int artworkTracks = 0;
    for (const ManifestTrack &track : result.manifest.tracks) {
        if (track.libraryKey.startsWith(QLatin1String("lmp:art:"))) ++artworkTracks;
        else ++musicTracks;
    }
    qInfo() << "MANIFEST parsed" << path << "tracks" << result.manifest.tracks.size()
            << "music" << musicTracks << "artwork" << artworkTracks << "error" << result.error;
    return result;
}

} // namespace

QString backupManifestFile(const QString &sourcePath, const QString &deviceBackupPath,
                           const QString &localBackupPath, QString *error)
{
    if (error) error->clear();
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Could not read %1: %2").arg(sourcePath, source.errorString());
        return {};
    }

    const auto copyTo = [&](const QString &path) -> QString {
        if (!source.seek(0)) return source.errorString();
        QFile target(path);
        if (!target.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return target.errorString();
        QString failure;
        while (!source.atEnd()) {
            const auto bytes = source.read(64 * 1024);
            if (bytes.isEmpty()) {
                failure = source.errorString();
                break;
            }
            if (target.write(bytes) != bytes.size()) {
                failure = target.errorString();
                break;
            }
        }
        if (failure.isEmpty() && !target.flush()) failure = target.errorString();
        target.close();
        if (failure.isEmpty() && target.error() != QFileDevice::NoError) failure = target.errorString();
        if (!failure.isEmpty()) target.remove();
        return failure;
    };

    const auto deviceError = copyTo(deviceBackupPath);
    if (deviceError.isEmpty()) return deviceBackupPath;
    const auto localError = QDir().mkpath(QFileInfo(localBackupPath).absolutePath())
        ? copyTo(localBackupPath) : QStringLiteral("Could not create the local backup directory.");
    if (localError.isEmpty()) return localBackupPath;
    if (error) {
        *error = QStringLiteral("Could not back up %1. Device backup (%2): %3. Local backup (%4): %5")
                     .arg(QFileInfo(sourcePath).fileName(), deviceBackupPath, deviceError, localBackupPath, localError);
    }
    return {};
}

bool markManifestPending(const QString &deviceRoot, QString *error)
{
    const auto path = resolvedDevicePath(deviceRoot, QStringLiteral(".LMPSync.pending"), error);
    if (path.isEmpty()) return false;
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return true;
    if (error) *error = QStringLiteral("Could not mark the sync relationship pending: %1").arg(file.errorString());
    return false;
}

// Append only after the destination file has been committed.
bool appendManifestJournal(const QString &root, const QString &partnership, const ManifestTrack &t, QString *error)
{
    const auto path = resolvedDevicePath(root, QStringLiteral(".LMPSync.journal"), error);
    if (path.isEmpty()) return false;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) { if (error) *error = f.errorString(); return false; }
    QJsonObject o{{"partnership", partnership}, {"key", t.libraryKey}, {"path", t.relativePath},
        {"destinationBytes", QString::number(t.destinationBytes)}, {"size", QString::number(t.sizeBytes)}, {"mtime", QString::number(t.sourceMtime)},
        {"compression", t.compressionKbps}, {"revision", t.metadataRevision}, {"playlist", t.playlistName}, {"title", t.title}};
    const auto line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    if (f.write(line) != line.size() || !f.flush()) { if (error) *error = f.errorString(); return false; }
#if defined(__linux__)
    if (::fsync(f.handle()) != 0) { if (error) *error = QString::fromLocal8Bit(std::strerror(errno)); return false; }
#endif
    return true;
}

static bool replayJournal(const QString &root, Manifest &m)
{
    QFile f(QDir(root).filePath(QStringLiteral(".LMPSync.journal")));
    if (!f.open(QIODevice::ReadOnly)) return false;
    QHash<QString, ManifestTrack> tracks;
    for (const auto &t : m.tracks) tracks.insert(t.libraryKey, t);
    while (!f.atEnd()) {
        const auto line = f.readLine();
        if (!line.endsWith('\n')) break; // Ignore an interrupted final record.
        QJsonParseError err;
        const auto doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
        const auto o = doc.object();
        if (o.value("partnership").toString() != m.partnershipId) return false;
        ManifestTrack t;
        t.libraryKey = o.value("key").toString();
        t.relativePath = o.value("path").toString();
        t.sizeBytes = o.value("size").toString().toLongLong();
        t.destinationBytes = o.value("destinationBytes").toString().toLongLong();
        t.sourceMtime = o.value("mtime").toString().toLongLong();
        t.compressionKbps = o.value("compression").toInt();
        t.metadataRevision = o.value("revision").toInt();
        t.playlistName = o.value("playlist").toString();
        t.title = o.value("title").toString();
        const auto path = resolvedDevicePath(root, t.relativePath, nullptr);
        if (!t.libraryKey.isEmpty() && isAudioPath(t.relativePath) && !path.isEmpty() && QFileInfo(path).isFile())
            tracks.insert(t.libraryKey, t);
    }
    m.tracks = tracks.values();
    return true;
}

ManifestLoad readManifest(const QString &deviceRoot)
{
    qInfo() << "MANIFEST read" << deviceRoot;
    ManifestLoad failure;
    const bool pending = QFileInfo::exists(QDir(deviceRoot).filePath(QStringLiteral(".LMPSync.pending")));
    qInfo() << "MANIFEST pending" << pending;
    const QString incomplete = QStringLiteral("A sync was interrupted before its manifest was committed. Rebuild the sync manifest.");
    for (const QString &path : manifestCandidates(deviceRoot)) {
        if (!QFile::exists(path)) continue;
        const auto candidate = readManifestFile(path);
        if (!candidate.error.isEmpty()) {
            const auto backup = readManifestFile(path + QStringLiteral(".bak"));
            if (backup.exists && backup.error.isEmpty()) {
                auto recovery = backup;
                recovery.error = QStringLiteral("The sync manifest is damaged. Rebuild it using the backup and device contents.");
                return recovery;
            }
        }
        if (candidate.error.isEmpty()) {
            if (!failure.exists) {
                if (!pending) return candidate;
                auto recovery = candidate;
                if (replayJournal(deviceRoot, recovery.manifest)) return recovery;
                recovery.error = incomplete;
                return recovery;
            }
            // Do not adopt a different or stale relationship automatically.
            break;
        }
        if (!failure.exists) failure = candidate;
    }
    if (failure.exists) failure.error = QStringLiteral("The device sync manifest is damaged or incomplete. Existing music has been left untouched. Back up the device before repairing its sync relationship. Details: %1").arg(failure.error);
    if (!failure.exists && pending) {
        failure.exists = true;
        failure.error = incomplete;
    }
    return failure;
}

Manifest reconstructManifest(const QString &deviceRoot, const QList<TrackMeta> &library,
                             Manifest backup, std::atomic<bool> *cancel, const SyncOptions &options,
                             const std::function<void(int, const QString &)> &progress)
{
    const auto cancelled = [cancel] { return cancel && cancel->load(); };
    const auto update = [&](int percent, const QString &phase) {
        if (progress && !cancelled()) progress(percent, phase);
    };
    update(20, QStringLiteral("Checking existing manifest entries"));
    if (cancelled()) return backup;
    QSet<QString> knownPaths;
    QSet<QString> knownKeys;
    auto exists = [&](const QString &relative) {
        const QString path = resolvedDevicePath(deviceRoot, relative, nullptr);
        return !path.isEmpty() && QFileInfo(path).isFile();
    };
    backup.tracks.removeIf([&](const ManifestTrack &track) {
        if (cancelled()) return false;
        if (!exists(track.relativePath)) return true;
        knownPaths.insert(track.relativePath.toLower());
        knownKeys.insert(track.libraryKey);
        return false;
    });
    backup.playlists.removeIf([&](const ManifestPlaylist &playlist) { return !cancelled() && !exists(playlist.relativePath); });
    if (cancelled()) return backup;
    update(25, QStringLiteral("Preparing library matches"));
    QHash<qint64, QList<const TrackMeta *>> bySize;
    for (const auto &track : library) {
        if (isAudioPath(track.sourcePath) && !knownKeys.contains(track.libraryKey))
            bySize[track.sizeBytes].append(&track);
    }
    QHash<QString, const TrackMeta *> expected;
    QHash<QString, const TrackMeta *> sources;
    for (const auto &track : library) sources.insert(track.libraryKey, &track);
    SyncOptions recoveryOptions = options;
    // Existing files are candidates for recovery, not naming collisions.
    recoveryOptions.blockedRelativePaths.clear();
    recoveryOptions.unmanagedBytes = 0;
    SyncPlan plan = buildSyncPlan(library, {}, recoveryOptions);
    if (options.vehicle.enabled) plan = applyVehicleProfile(std::move(plan), options.vehicle, cancel);
    for (const auto &copy : plan.copies)
        if (const auto *source = sources.value(copy.libraryKey)) expected.insert(copy.relativePath.toLower(), source);
    auto digest = [&](const QString &path) {
        QFile file(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly)) return QByteArray{};
        while (!file.atEnd()) {
            if (cancelled()) return QByteArray{};
            const auto chunk = file.read(256 * 1024);
            if (chunk.isEmpty()) return QByteArray{};
            hash.addData(chunk);
        }
        return hash.result();
    };
    update(35, QStringLiteral("Scanning device folders"));
    const QDir root(deviceRoot);
    QDirIterator files(root.filePath(QStringLiteral("Music")), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    QList<QFileInfo> deviceFiles;
    while (!cancelled() && files.hasNext()) {
        const QString path = files.next();
        if (isAudioPath(path) && !knownPaths.contains(root.relativeFilePath(path).toLower()))
            deviceFiles.append(files.fileInfo());
    }
    std::sort(deviceFiles.begin(), deviceFiles.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.absoluteFilePath() < b.absoluteFilePath();
    });
    QHash<qint64, QHash<QByteArray, QList<const TrackMeta *>>> fingerprints;
    for (qsizetype i = 0; i < deviceFiles.size() && !cancelled(); ++i) {
        update(40 + int(50 * i / deviceFiles.size()),
               QStringLiteral("Matching device music (%1 of %2)").arg(i + 1).arg(deviceFiles.size()));
        if (cancelled()) return backup;
        const auto &file = deviceFiles.at(i);
        const QString path = file.absoluteFilePath();
        const QString relative = root.relativeFilePath(path);
        if (!exists(relative)) continue;
        const TrackMeta *match = nullptr;
        bool ambiguous = false;
        const auto candidates = bySize.constFind(file.size());
        if (candidates != bySize.cend()) {
            const auto hash = digest(path);
            if (!hash.isEmpty()) {
                auto found = fingerprints.find(file.size());
                if (found == fingerprints.end()) {
                    QHash<QByteArray, QList<const TrackMeta *>> bucket;
                    QSet<QString> indexed;
                    for (const auto *candidate : *candidates) {
                        if (cancelled()) return backup;
                        if (knownKeys.contains(candidate->libraryKey) || indexed.contains(candidate->libraryKey)) continue;
                        indexed.insert(candidate->libraryKey);
                        update(40 + int(50 * i / deviceFiles.size()),
                               QStringLiteral("Indexing matching-size library files (%1 of %2)")
                                   .arg(indexed.size()).arg(candidates->size()));
                        const auto fingerprint = digest(candidate->sourcePath);
                        if (!fingerprint.isEmpty()) bucket[fingerprint].append(candidate);
                    }
                    found = fingerprints.insert(file.size(), std::move(bucket));
                }
                for (const auto *candidate : found->value(hash)) {
                    if (knownKeys.contains(candidate->libraryKey)) continue;
                    if (match) { ambiguous = true; break; }
                    match = candidate;
                }
            }
        }
        int compression = 0;
        bool metadataMatch = false;
        if (!match && !ambiguous && plan.simplifyMp3Tags) {
            const auto *candidate = expected.value(relative.toLower());
            if (candidate && !knownKeys.contains(candidate->libraryKey) && candidate->durationMs > 0
                && !candidate->title.isEmpty() && !candidate->album.isEmpty() && !candidate->artist.isEmpty()) {
                const auto tags = readTags(path);
                const auto same = [](const QString &a, const QString &b) {
                    return a.simplified().compare(b.simplified(), Qt::CaseInsensitive) == 0;
                };
                if (tags.ok && (plan.compressionKbps <= 0 || tags.bitrate <= plan.compressionKbps + 5) && qAbs(tags.durationMs - candidate->durationMs) <= 150
                    && same(tags.title, candidate->title) && same(tags.artist, candidate->artist)
                    && same(tags.album, candidate->album) && tags.trackNumber == candidate->trackNumber) {
                    match = candidate;
                    compression = plan.compressionKbps;
                    metadataMatch = true;
                }
            }
        }
        if (!match || ambiguous) continue;
        ManifestTrack entry;
        entry.libraryKey = match->libraryKey;
        entry.relativePath = relative;
        entry.sizeBytes = match->sizeBytes;
        entry.sourceMtime = match->sourceMtime;
        entry.title = match->title;
        entry.compressionKbps = compression;
        // Re-verify the bytes against the source before a future sync trusts a metadata-only match.
        if (metadataMatch) entry.sourceMtime = 0;
        backup.tracks.append(entry);
        knownKeys.insert(entry.libraryKey);
    }
    if (cancelled()) return backup;
    update(90, QStringLiteral("Checking album artwork"));
    QHash<QString, QString> recoveredMusic;
    QSet<QString> recoveredFolders;
    for (const auto &track : backup.tracks) {
        if (track.libraryKey.startsWith(QLatin1String("lmp:art:"))) continue;
        recoveredMusic.insert(track.libraryKey, track.relativePath);
        recoveredFolders.insert(QFileInfo(track.relativePath).path().toLower());
    }
    const auto matches = [&](const QString &relative, const QByteArray &bytes) {
        const auto path = resolvedDevicePath(deviceRoot, relative, nullptr);
        if (path.isEmpty()) return false;
        QFile file(path);
        return file.open(QIODevice::ReadOnly) && file.size() == bytes.size() && file.readAll() == bytes;
    };
    for (const auto &art : plan.artwork) {
        if (cancel && cancel->load()) return backup;
        if (knownPaths.contains(art.relativePath.toLower())
            || !recoveredFolders.contains(QFileInfo(art.relativePath).path().toLower())
            || !matches(art.relativePath, art.jpeg)) continue;
        ManifestTrack entry;
        entry.libraryKey = art.libraryKey;
        entry.relativePath = art.relativePath;
        entry.sizeBytes = art.jpeg.size();
        entry.title = QFileInfo(art.relativePath).fileName();
        backup.tracks.append(entry);
    }
    update(95, QStringLiteral("Checking playlists"));
    QSet<QString> existingPlaylists;
    for (const auto &playlist : backup.playlists) existingPlaylists.insert(playlist.relativePath.toLower());
    for (const auto &playlist : plan.playlists) {
        if (cancel && cancel->load()) return backup;
        if (existingPlaylists.contains(playlist.relativePath.toLower())) continue;
        QStringList media;
        for (const auto &key : playlist.libraryKeys) {
            const auto path = recoveredMusic.value(key);
            if (!path.isEmpty()) media.append(deviceMediaSrc(path));
        }
        if (!media.isEmpty() && matches(playlist.relativePath, wplDocument(playlist.name, media).toUtf8()))
            backup.playlists.append({playlist.name, playlist.relativePath});
    }
    return backup;
}

bool writeManifest(const QString &deviceRoot, const Manifest &manifest, QString *error, const QString &fileName, bool keepPrevious)
{
    qInfo() << "MANIFEST write" << deviceRoot << fileName << "tracks" << manifest.tracks.size() << "playlists" << manifest.playlists.size();
    const QString safeName = fileName.isEmpty() ? QStringLiteral("WMPInfo.xml") : fileName;
    QString pathError;
    const QString path = resolvedDevicePath(deviceRoot, safeName, &pathError);
    if (path.isEmpty()) {
        if (error) {
            *error = pathError;
        }
        return false;
    }
    // Keep the previous complete manifest for recovery; never replace it with damaged XML.
    const auto previous = keepPrevious ? readManifestFile(path) : ManifestLoad{};
    if (previous.exists && previous.error.isEmpty()) {
        const auto &old = previous.manifest;
        auto tracks = old.tracks;
        auto desired = manifest.tracks;
        auto byPath = [](const ManifestTrack &a, const ManifestTrack &b) {
            if (a.relativePath != b.relativePath) return a.relativePath < b.relativePath;
            return a.libraryKey < b.libraryKey;
        };
        std::sort(tracks.begin(), tracks.end(), byPath);
        std::sort(desired.begin(), desired.end(), byPath);
        bool same = old.partnershipId == manifest.partnershipId && old.deviceName == manifest.deviceName
            && tracks.size() == desired.size() && old.playlists.size() == manifest.playlists.size();
        for (int i = 0; same && i < tracks.size(); ++i) {
            const auto &a = tracks.at(i);
            const auto &b = desired.at(i);
            same = a.libraryKey == b.libraryKey && a.relativePath == b.relativePath &&
                a.destinationBytes == b.destinationBytes && a.sizeBytes == b.sizeBytes && a.sourceMtime == b.sourceMtime &&
                a.compressionKbps == b.compressionKbps && a.metadataRevision == b.metadataRevision &&
                a.playlistName == b.playlistName && a.title == b.title;
        }
        auto playlists = old.playlists;
        auto wanted = manifest.playlists;
        auto byPlaylist = [](const ManifestPlaylist &a, const ManifestPlaylist &b) {
            if (a.relativePath != b.relativePath) return a.relativePath < b.relativePath;
            return a.name < b.name;
        };
        std::sort(playlists.begin(), playlists.end(), byPlaylist);
        std::sort(wanted.begin(), wanted.end(), byPlaylist);
        for (int i = 0; same && i < playlists.size(); ++i)
            same = playlists.at(i).name == wanted.at(i).name && playlists.at(i).relativePath == wanted.at(i).relativePath;
        if (same) {
            QFile marker(QDir(deviceRoot).filePath(QStringLiteral(".LMPSync.pending")));
            if (marker.exists() && !marker.remove()) {
                if (error) *error = QStringLiteral("Could not clear the pending sync marker: %1").arg(marker.errorString());
                return false;
            }
            qInfo() << "MANIFEST unchanged; write skipped" << path;
            return true;
        }
        QFile source(path);
        QSaveFile backup(path + QStringLiteral(".bak"));
        backup.setDirectWriteFallback(false);
        if (source.open(QIODevice::ReadOnly) && backup.open(QIODevice::WriteOnly)) {
            const auto bytes = source.readAll();
            if (source.error() == QFile::NoError && backup.write(bytes) == bytes.size()) backup.commit();
            else backup.cancelWriting();
        }
    }
    // A forced replacement needs directory write access. Stage beside the old XML
    // so the final rename can replace it even when its own mode is read-only.
    QTemporaryFile staging(path + QStringLiteral(".force-XXXXXX"));
    QString destination = path;
    if (!keepPrevious) {
        if (!staging.open()) {
            if (error) *error = QStringLiteral("Could not stage the rebuilt manifest: %1").arg(staging.errorString());
            return false;
        }
        destination = staging.fileName();
        staging.close();
    }
    QSaveFile file(destination);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(2);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("WMPInfo"));
    xml.writeAttribute(QStringLiteral("version"), QStringLiteral("1.0"));
    xml.writeAttribute(QStringLiteral("generator"), QStringLiteral("Linux Media Player"));
    xml.writeEmptyElement(QStringLiteral("Partnership"));
    xml.writeAttribute(QStringLiteral("id"), manifest.partnershipId);
    xml.writeAttribute(QStringLiteral("deviceName"), manifest.deviceName);
    for (const ManifestTrack &track : manifest.tracks) {
        xml.writeEmptyElement(QStringLiteral("Track"));
        xml.writeAttribute(QStringLiteral("libraryKey"), track.libraryKey);
        xml.writeAttribute(QStringLiteral("relativePath"), track.relativePath);
        if (track.destinationBytes > 0)
            xml.writeAttribute(QStringLiteral("destinationBytes"), QString::number(track.destinationBytes));
        xml.writeAttribute(QStringLiteral("size"), QString::number(track.sizeBytes));
        xml.writeAttribute(QStringLiteral("mtime"), QString::number(track.sourceMtime));
        xml.writeAttribute(QStringLiteral("compressionKbps"), QString::number(track.compressionKbps));
        if (track.metadataRevision > 0) xml.writeAttribute(QStringLiteral("metadataRevision"), QString::number(track.metadataRevision));
        xml.writeAttribute(QStringLiteral("playlist"), track.playlistName);
        xml.writeAttribute(QStringLiteral("title"), track.title);
    }
    for (const ManifestPlaylist &playlist : manifest.playlists) {
        xml.writeEmptyElement(QStringLiteral("Playlist"));
        xml.writeAttribute(QStringLiteral("name"), playlist.name);
        xml.writeAttribute(QStringLiteral("relativePath"), playlist.relativePath);
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError() || file.error() != QFile::NoError) {
        if (error) {
            *error = QStringLiteral("Could not write %1: %2").arg(safeName, file.errorString());
        }
        return false;
    }
    if (!file.commit()) {
        if (error) *error = QStringLiteral("Could not safely save sync manifest: %1").arg(file.errorString());
        return false;
    }
    if (!keepPrevious && std::rename(QFile::encodeName(destination).constData(), QFile::encodeName(path).constData()) != 0) {
        const int reason = errno;
        if (error) *error = QStringLiteral("Could not replace the old manifest: %1").arg(QString::fromLocal8Bit(std::strerror(reason)));
        return false;
    }
    if (safeName.startsWith(QLatin1Char('.'))) {
        hideOnFat(path);
    }
    const QString pending = QDir(deviceRoot).filePath(QStringLiteral(".LMPSync.pending"));
    QFile marker(pending);
    if (marker.exists() && !marker.remove()) {
        if (error) *error = QStringLiteral("Could not clear the pending sync marker: %1").arg(marker.errorString());
        return false;
    }
    qInfo() << "MANIFEST committed" << path;
    return true;
}

} // namespace lmp
