// SPDX-License-Identifier: GPL-3.0-or-later

#include "Manifest.h"

#include "Naming.h"

#include <QFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace lmp {
namespace {

QString manifestPath(const QString &deviceRoot)
{
    return deviceRoot + QStringLiteral("/WMPInfo.xml");
}

} // namespace

ManifestLoad readManifest(const QString &deviceRoot)
{
    ManifestLoad result;
    const QString path = manifestPath(deviceRoot);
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

bool writeManifest(const QString &deviceRoot, const Manifest &manifest, QString *error)
{
    QString pathError;
    const QString path = resolvedDevicePath(deviceRoot, QStringLiteral("WMPInfo.xml"), &pathError);
    if (path.isEmpty()) {
        if (error) {
            *error = pathError;
        }
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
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
            *error = QStringLiteral("Could not write WMPInfo.xml.");
        }
        return false;
    }
    return true;
}

} // namespace lmp
