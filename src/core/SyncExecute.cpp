// SPDX-License-Identifier: GPL-3.0-or-later

#include "SyncExecute.h"

#include "Manifest.h"
#include "Naming.h"
#include "Playlists.h"
#include "Vehicle.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QTemporaryFile>
#include <QStorageInfo>

#include <algorithm>
#include <mpegfile.h>
#include <id3v2tag.h>
#include <tpropertymap.h>

namespace lmp {
namespace {

bool cancelled(std::atomic<bool> *cancel)
{
    return cancel && cancel->load();
}

void cleanupPartials(const QString &root)
{
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (!path.endsWith(QLatin1String(".lmp-partial"))) {
            continue;
        }
        const QString relative = QDir(root).relativeFilePath(path);
        if (pathContained(root, relative)) {
            QFile::remove(path);
        }
    }
}

bool copyContents(const QString &source, const QString &destination, qint64 *copied, std::atomic<bool> *cancel, QString *error, bool simplifyMp3Tags, int compressionKbps)
{
    QTemporaryFile encoded;
    QString input = source;
    if (compressionKbps > 0 && QFileInfo(source).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0) {
        const QByteArray name = QFile::encodeName(source);
        TagLib::MPEG::File original(name.constData(), true);
        if (original.isValid() && original.audioProperties() && original.audioProperties()->bitrate() > compressionKbps) {
            if (!encoded.open()) { if (error) *error = encoded.errorString(); return false; }
            encoded.close();
            QProcess encoder;
            encoder.start(QStringLiteral("/usr/bin/lame"), {QStringLiteral("--silent"), QStringLiteral("--mp3input"), QStringLiteral("--cbr"), QStringLiteral("-b"), QString::number(compressionKbps), source, encoded.fileName()});
            if (!encoder.waitForStarted()) { if (error) *error = encoder.errorString(); return false; }
            while (!encoder.waitForFinished(200)) {
                if (cancelled(cancel)) { encoder.kill(); encoder.waitForFinished(); if (error) *error = QStringLiteral("Sync cancelled."); return false; }
            }
            if (encoder.exitStatus() != QProcess::NormalExit || encoder.exitCode() != 0) { if (error) *error = QStringLiteral("MP3 compression failed: ") + QString::fromLocal8Bit(encoder.readAllStandardError()); return false; }
            {
                const QByteArray outputName = QFile::encodeName(encoded.fileName());
                TagLib::MPEG::File output(outputName.constData(), false);
                TagLib::PropertyMap basic;
                const auto originalTags = original.properties();
                for (const char *key : {"TITLE", "ARTIST", "ALBUMARTIST", "ALBUM", "GENRE", "DATE", "TRACKNUMBER", "DISCNUMBER"}) {
                    const auto values = originalTags[key];
                    if (!values.isEmpty()) basic.replace(key, values);
                }
                output.setProperties(basic);
                if (!output.isValid() || !output.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripOthers, TagLib::ID3v2::v3)) { if (error) *error = QStringLiteral("Could not preserve compressed MP3 metadata."); return false; }
            }
            if (QFileInfo(encoded.fileName()).size() < QFileInfo(source).size()) input = encoded.fileName();
        }
    }
    QFile in(input);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = in.errorString();
        }
        return false;
    }
    const QString temporary = destination + QStringLiteral(".lmp-partial");
    QFile out(temporary);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) {
            *error = out.errorString();
        }
        return false;
    }
    while (!in.atEnd()) {
        if (cancelled(cancel)) {
            out.close();
            QFile::remove(temporary);
            if (error) {
                *error = QStringLiteral("Sync cancelled.");
            }
            return false;
        }
        const QByteArray chunk = in.read(256 * 1024);
        if (chunk.isEmpty() && in.error() != QFile::NoError) {
            if (error) {
                *error = in.errorString();
            }
            out.close();
            QFile::remove(temporary);
            return false;
        }
        if (out.write(chunk) != chunk.size()) {
            if (error) {
                *error = out.errorString();
            }
            out.close();
            QFile::remove(temporary);
            return false;
        }
        if (copied) {
            *copied += chunk.size();
        }
    }
    if (!out.flush()) {
        if (error) *error = out.errorString();
        out.close(); QFile::remove(temporary); return false;
    }
    out.close();
    if (simplifyMp3Tags && QFileInfo(source).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0) {
        bool ok = false;
        {
            const QByteArray name = QFile::encodeName(temporary);
            TagLib::MPEG::File file(name.constData(), false);
            if (file.isValid()) {
                const auto original = file.properties();
                TagLib::PropertyMap basic;
                for (const char *key : {"TITLE", "ARTIST", "ALBUMARTIST", "ALBUM", "GENRE", "DATE", "TRACKNUMBER", "DISCNUMBER"}) {
                    const auto values = original[key];
                    if (!values.isEmpty()) {
                        const QString value = QString::fromUtf8(values.front().toCString(true)).simplified();
                        if (!value.isEmpty()) basic.replace(key, TagLib::String(value.toUtf8().constData(), TagLib::String::UTF8));
                    }
                }
                file.strip(TagLib::MPEG::File::AllTags);
                file.setProperties(basic);
                ok = file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripOthers, TagLib::ID3v2::v3);
            }
        }
        if (!ok) {
            QFile::remove(temporary);
            if (error) *error = QStringLiteral("Could not optimize MP3 metadata for the vehicle.");
            return false;
        }
    }
    if (QFile::exists(destination)) {
        QFile::remove(destination);
    }
    if (!QFile::rename(temporary, destination)) {
        QFile::remove(temporary);
        if (error) {
            *error = QStringLiteral("Could not place the file on the device.");
        }
        return false;
    }
    return true;
}

void pruneEmptyParents(const QString &root, const QString &removedFile)
{
    QDir dir = QFileInfo(removedFile).dir();
    const QString rootCanon = QFileInfo(root).canonicalFilePath();
    while (true) {
        const QString canon = QFileInfo(dir.absolutePath()).canonicalFilePath();
        if (canon.isEmpty() || canon == rootCanon || !canon.startsWith(rootCanon + QLatin1Char('/'))) {
            break;
        }
        if (QFileInfo(canon).isSymLink() || !dir.isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System | QDir::Hidden)) {
            break;
        }
        const QString name = dir.dirName();
        if (!dir.cdUp()) {
            break;
        }
        dir.rmdir(name);
    }
}

void dropPath(QHash<QString, ManifestTrack> &saved, const QString &relative)
{
    const QString needle = relative.toLower();
    for (auto it = saved.begin(); it != saved.end();) {
        if (it->relativePath.compare(needle, Qt::CaseInsensitive) == 0) {
            it = saved.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace

SyncReport executeSyncPlan(const QString &deviceRoot,
                           const SyncPlan &plan,
                           const std::function<void(const SyncProgress &)> &progress,
                           std::atomic<bool> *cancel)
{
    SyncReport report;
    report.partnershipId = plan.partnershipId;
    if (!plan.fatalError.isEmpty()) {
        report.fatalError = plan.fatalError;
        return report;
    }
    QString rootError;
    if (resolvedDevicePath(deviceRoot, QStringLiteral("Music"), &rootError).isEmpty()
        && !QFileInfo(deviceRoot).isDir()) {
        report.fatalError = QStringLiteral("Device root is not a directory.");
        return report;
    }
    if (!QFileInfo(deviceRoot).isDir()) {
        report.fatalError = QStringLiteral("Device root is not a directory.");
        return report;
    }

    const int total = plan.removals.size() + plan.copies.size() + plan.artwork.size() + plan.playlists.size() + 1;
    int completed = 0;
    qint64 bytesCopied = 0;
    const qint64 bytesTotal = plan.bytesToCopy > 0 ? plan.bytesToCopy : 0;
    auto emitProgress = [&](const QString &phase, const QString &item) {
        SyncProgress tick;
        tick.phase = phase;
        tick.currentItem = item;
        tick.completed = completed;
        tick.total = total > 0 ? total : 1;
        tick.bytesCopied = bytesCopied;
        tick.bytesTotal = bytesTotal;
        if (bytesTotal > 0) {
            tick.percent = static_cast<int>((bytesCopied * 100) / bytesTotal);
        } else {
            tick.percent = static_cast<int>((completed * 100) / tick.total);
        }
        if (progress) {
            progress(tick);
        }
    };

    cleanupPartials(deviceRoot);

    QHash<QString, ManifestTrack> saved;
    for (const ManifestTrack &track : plan.baseline.tracks) {
        QString error;
        const QString full = resolvedDevicePath(deviceRoot, track.relativePath, &error);
        if (!full.isEmpty() && QFileInfo(full).isFile()) {
            saved.insert(track.libraryKey, track);
        }
    }

    bool stop = false;
    for (const PlannedRemoval &removal : plan.removals) {
        if (cancelled(cancel)) {
            stop = true;
            report.cancelled = true;
            break;
        }
        QString error;
        const QString full = resolvedDevicePath(deviceRoot, removal.relativePath, &error);
        SyncItemResult item;
        item.libraryKey = removal.libraryKey;
        item.title = removal.title;
        item.relativePath = removal.relativePath;
        if (full.isEmpty()) {
            item.status = SyncStatus::Error;
            item.message = error;
            report.errors++;
        } else if (!QFileInfo(full).exists()) {
            item.status = SyncStatus::Removed;
            item.message = syncStatusText(SyncStatus::Removed);
            report.removed++;
            dropPath(saved, removal.relativePath);
        } else if (QFile::remove(full)) {
            item.status = SyncStatus::Removed;
            item.message = syncStatusText(SyncStatus::Removed);
            report.removed++;
            dropPath(saved, removal.relativePath);
            pruneEmptyParents(deviceRoot, full);
        } else {
            item.status = SyncStatus::Error;
            item.message = QStringLiteral("Could not remove %1.").arg(removal.relativePath);
            report.errors++;
        }
        report.items.append(item);
        ++completed;
        emitProgress(QStringLiteral("Removing"), removal.relativePath);
    }

    QHash<QString, QString> pathByKey;
    QList<PlannedCopy> repairs;
    for (const SyncItemResult &kept : plan.unchanged) {
        QString error;
        const QString full = resolvedDevicePath(deviceRoot, kept.relativePath, &error);
        const bool present = !full.isEmpty() && QFileInfo(full).isFile();
        if (present) {
            pathByKey.insert(kept.libraryKey, kept.relativePath);
            report.items.append(kept);
            report.unchanged++;
            continue;
        }
        PlannedCopy repair;
        repair.libraryKey = kept.libraryKey;
        repair.sourcePath = kept.sourcePath;
        repair.relativePath = kept.relativePath;
        repair.title = kept.title;
        repair.playlistName = kept.playlistName;
        repair.sizeBytes = kept.sizeBytes;
        repair.sourceMtime = kept.sourceMtime;
        repairs.append(repair);
    }
    for (const SyncItemResult &item : plan.skipped) {
        report.items.append(item);
        report.skipped++;
    }

    QList<PlannedCopy> copies = plan.copies;
    copies.append(repairs);
    for (const PlannedCopy &copy : copies) {
        if (stop || cancelled(cancel)) {
            stop = true;
            report.cancelled = true;
            break;
        }
        SyncItemResult item;
        item.libraryKey = copy.libraryKey;
        item.title = copy.title;
        item.relativePath = copy.relativePath;
        item.playlistName = copy.playlistName;
        QString error;
        const QString full = resolvedDevicePath(deviceRoot, copy.relativePath, &error);
        if (full.isEmpty()) {
            item.status = SyncStatus::Error;
            item.message = error;
            report.errors++;
        } else if (!QFileInfo::exists(copy.sourcePath)) {
            item.status = SyncStatus::Error;
            item.message = QStringLiteral("Source file is missing.");
            report.errors++;
        } else {
            QDir().mkpath(QFileInfo(full).absolutePath());
            QString copyError;
            if (copyContents(copy.sourcePath, full, &bytesCopied, cancel, &copyError, plan.simplifyMp3Tags, plan.compressionKbps)) {
                item.status = SyncStatus::Copied;
                item.message = syncStatusText(SyncStatus::Copied);
                report.copied++;
                ManifestTrack track;
                track.libraryKey = copy.libraryKey;
                track.relativePath = copy.relativePath;
                track.sizeBytes = QFileInfo(copy.sourcePath).size();
                track.sourceMtime = copy.sourceMtime;
                track.compressionKbps = plan.compressionKbps;
                if (plan.simplifyMp3Tags && QFileInfo(copy.sourcePath).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0) track.metadataRevision = 1;
                track.playlistName = copy.playlistName;
                track.title = copy.title;
                saved.insert(track.libraryKey, track);
                pathByKey.insert(copy.libraryKey, copy.relativePath);
            } else if (copyError == QLatin1String("Sync cancelled.")) {
                item.status = SyncStatus::Error;
                item.message = copyError;
                report.cancelled = true;
                stop = true;
                report.errors++;
            } else {
                item.status = SyncStatus::Error;
                item.message = copyError;
                report.errors++;
            }
        }
        report.items.append(item);
        ++completed;
        emitProgress(QStringLiteral("Copying"), copy.title.isEmpty() ? copy.relativePath : copy.title);
        if (stop) {
            break;
        }
    }

    if (!stop) {
        for (const PlannedArt &art : plan.artwork) {
            if (cancelled(cancel)) {
                report.cancelled = true;
                stop = true;
                break;
            }
            QString error;
            const QString full = resolvedDevicePath(deviceRoot, art.relativePath, &error);
            if (full.isEmpty()) {
                continue;
            }
            QDir().mkpath(QFileInfo(full).absolutePath());
            QFile file(full);
            if (file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(art.jpeg) == art.jpeg.size()) {
                file.close();
                ManifestTrack track;
                track.libraryKey = art.libraryKey;
                track.relativePath = art.relativePath;
                track.sizeBytes = art.jpeg.size();
                track.title = QFileInfo(art.relativePath).fileName();
                saved.insert(track.libraryKey, track);
            }
            ++completed;
            emitProgress(QStringLiteral("Artwork"), art.relativePath);
        }
    }

    QList<ManifestPlaylist> playlists;
    if (!stop) {
        for (const PlannedPlaylist &playlist : plan.playlists) {
            if (cancelled(cancel)) {
                report.cancelled = true;
                stop = true;
                break;
            }
            QStringList srcs;
            for (const QString &key : playlist.libraryKeys) {
                const auto found = pathByKey.constFind(key);
                if (found != pathByKey.cend()) {
                    srcs.append(deviceMediaSrc(*found));
                }
            }
            QString error;
            const QString full = resolvedDevicePath(deviceRoot, playlist.relativePath, &error);
            if (full.isEmpty()) {
                report.errors++;
            } else {
                QDir().mkpath(QFileInfo(full).absolutePath());
                QString writeError;
                if (writeWplFile(full, playlist.name, srcs, &writeError)) {
                    ManifestPlaylist savedPlaylist;
                    savedPlaylist.name = playlist.name;
                    savedPlaylist.relativePath = playlist.relativePath;
                    playlists.append(savedPlaylist);
                } else {
                    report.errors++;
                }
            }
            ++completed;
            emitProgress(QStringLiteral("Playlists"), playlist.name);
        }
    }

    if (plan.orderDirectories && !stop) {
        QList<ManifestTrack> ordered = saved.values();
        std::sort(ordered.begin(), ordered.end(), [](const ManifestTrack &a, const ManifestTrack &b) {
            const QStringList left = a.relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            const QStringList right = b.relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            const int count = qMin(left.size(), right.size());
            for (int i = 0; i < count; ++i) {
                const int compared = QString::compare(left.at(i), right.at(i), Qt::CaseInsensitive);
                if (compared != 0) {
                    return compared < 0;
                }
            }
            return left.size() < right.size();
        });
        QHash<QString, QStringList> byDirectory;
        QStringList directories;
        for (const ManifestTrack &track : ordered) {
            if (track.libraryKey.startsWith(QLatin1String("lmp:art:"))) {
                continue;
            }
            const int slash = track.relativePath.lastIndexOf(QLatin1Char('/'));
            const QString folder = slash < 0 ? QString() : track.relativePath.left(slash);
            const QString name = slash < 0 ? track.relativePath : track.relativePath.mid(slash + 1);
            if (!byDirectory.contains(folder)) {
                directories.append(folder);
            }
            byDirectory[folder].append(name);
        }
        for (const QString &folder : directories) {
            const QString full = folder.isEmpty() ? deviceRoot : deviceRoot + QLatin1Char('/') + folder;
            QString orderError;
            if (!orderDirectoryForPlayback(full, byDirectory.value(folder), &orderError)) {
                report.notices.append(orderError);
            }
        }
    }

    Manifest manifest;
    manifest.version = QStringLiteral("1.0");
    manifest.partnershipId = plan.partnershipId;
    manifest.deviceName = plan.deviceName;
    manifest.playlists = playlists.isEmpty() && stop ? plan.baseline.playlists : playlists;
    for (const ManifestTrack &track : saved) {
        manifest.tracks.append(track);
    }
    const QString relationship = plan.relationshipFile.isEmpty() ? QStringLiteral("WMPInfo.xml") : plan.relationshipFile;
    QString manifestError;
    if (!writeManifest(deviceRoot, manifest, &manifestError, relationship)) {
        report.errors++;
        if (report.fatalError.isEmpty()) {
            report.fatalError = manifestError;
        }
    } else {
        const QStringList names = {QStringLiteral("WMPInfo.xml"), QStringLiteral(".LMPSync.xml")};
        for (const QString &name : names) {
            if (name == relationship) {
                continue;
            }
            QString removeError;
            const QString full = resolvedDevicePath(deviceRoot, name, &removeError);
            if (!full.isEmpty() && QFileInfo(full).isFile()) {
                QFile::remove(full);
            }
        }
    }
    if (plan.simplifyMp3Tags) {
        qint64 sourceBytes = 0;
        qint64 deviceBytes = 0;
        for (const auto &track : saved) {
            if (track.libraryKey.startsWith(QLatin1String("lmp:art:"))) continue;
            const QString full = resolvedDevicePath(deviceRoot, track.relativePath, nullptr);
            if (full.isEmpty() || !QFileInfo(full).isFile()) continue;
            sourceBytes += track.sizeBytes;
            deviceBytes += QFileInfo(full).size();
        }
        report.notices.append(QStringLiteral("Buick sync: %1 copied, %2 unchanged, %3 skipped, %4 errors. Music source bytes: %5; device bytes: %6; net savings: %7.")
            .arg(report.copied).arg(report.unchanged).arg(report.skipped).arg(report.errors)
            .arg(sourceBytes).arg(deviceBytes).arg(sourceBytes - deviceBytes));
        const QStorageInfo storage(deviceRoot);
        if (storage.fileSystemType().toLower() != QByteArray("vfat") && storage.fileSystemType().toLower() != QByteArray("msdos"))
            report.notices.append(QStringLiteral("Buick compatibility: FAT32 is recommended; detected filesystem: %1.").arg(QString::fromLatin1(storage.fileSystemType())));
    }
    report.notices.append(plan.notices);
    ++completed;
    emitProgress(QStringLiteral("Done"), QString());
    if (progress) {
        SyncProgress done;
        done.phase = QStringLiteral("Done");
        done.completed = total;
        done.total = total > 0 ? total : 1;
        done.bytesCopied = bytesCopied;
        done.bytesTotal = bytesTotal;
        done.percent = report.cancelled ? done.percent : 100;
        if (!report.cancelled) {
            done.percent = 100;
        }
        progress(done);
    }
    return report;
}

} // namespace lmp
