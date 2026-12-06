// SPDX-License-Identifier: GPL-3.0-or-later

#include "Manifest.h"

#include "Naming.h"

#include <QFile>
#include <QSaveFile>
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
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const auto name = xml.name();
        if (name == QLatin1String("WMPInfo")) {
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
            track.sourceMtime = attrs.value(QLatin1String("mtime")).toLongLong();
            track.compressionKbps = attrs.value(QLatin1String("compressionKbps")).toInt();
            track.metadataRevision = attrs.value(QLatin1String("metadataRevision")).toInt();
            track.playlistName = attrs.value(QLatin1String("playlist")).toString();
            track.title = attrs.value(QLatin1String("title")).toString();
            if (!track.libraryKey.isEmpty() && !track.relativePath.isEmpty()) {
                result.manifest.tracks.append(track);
            }
        } else if (name == QLatin1String("Playlist")) {
            ManifestPlaylist playlist;
            playlist.name = xml.attributes().value(QLatin1String("name")).toString();
            playlist.relativePath = xml.attributes().value(QLatin1String("relativePath")).toString();
            if (!playlist.relativePath.isEmpty()) {
                result.manifest.playlists.append(playlist);
            }
        }
    }
    if (xml.hasError()) {
        result.error = xml.errorString();
        result.manifest = {};
    } else if (result.manifest.version != QLatin1String("1.0")) {
        result.error = QStringLiteral("Unsupported sync relationship version %1.").arg(result.manifest.version);
        result.manifest = {};
    }
    return result;
}

} // namespace

ManifestLoad readManifest(const QString &deviceRoot)
{
    ManifestLoad failure;
    for (const QString &path : manifestCandidates(deviceRoot)) {
        if (!QFile::exists(path)) continue;
        const auto candidate = readManifestFile(path);
        if (!candidate.error.isEmpty()) {
            const auto backup = readManifestFile(path + QStringLiteral(".bak"));
            if (backup.exists && backup.error.isEmpty() && !backup.manifest.partnershipId.isEmpty()) return backup;
        }
        if (candidate.error.isEmpty()) {
            if (!failure.exists) return candidate;
            // Do not adopt a different or stale relationship automatically.
            break;
        }
        if (!failure.exists) failure = candidate;
    }
    if (failure.exists) failure.error = QStringLiteral("The device sync manifest is damaged or incomplete. Existing music has been left untouched. Back up the device before repairing its sync relationship. Details: %1").arg(failure.error);
    return failure;
}

bool writeManifest(const QString &deviceRoot, const Manifest &manifest, QString *error, const QString &fileName)
{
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
    const auto previous = readManifestFile(path);
    if (previous.exists && previous.error.isEmpty()) {
        QFile source(path);
        QSaveFile backup(path + QStringLiteral(".bak"));
        backup.setDirectWriteFallback(false);
        if (source.open(QIODevice::ReadOnly) && backup.open(QIODevice::WriteOnly)) {
            const auto bytes = source.readAll();
            if (source.error() == QFile::NoError && backup.write(bytes) == bytes.size()) backup.commit();
            else backup.cancelWriting();
        }
    }
    QSaveFile file(path);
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
            *error = QStringLiteral("Could not write %1.").arg(safeName);
        }
        return false;
    }
    if (!file.commit()) {
        if (error) *error = QStringLiteral("Could not safely save sync manifest: %1").arg(file.errorString());
        return false;
    }
    if (safeName.startsWith(QLatin1Char('.'))) {
        hideOnFat(path);
    }
    return true;
}

} // namespace lmp
