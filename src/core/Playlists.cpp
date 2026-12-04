// SPDX-License-Identifier: GPL-3.0-or-later

#include "Playlists.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QSet>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QUrl>
#include <QXmlStreamReader>

namespace lmp {
namespace {

QString decodeBytes(const QByteArray &bytes)
{
    if (bytes.startsWith(QByteArray("\xff\xfe", 2))) {
        QStringDecoder decoder(QStringDecoder::Utf16LE);
        return decoder(bytes.mid(2));
    }
    if (bytes.startsWith(QByteArray("\xfe\xff", 2))) {
        QStringDecoder decoder(QStringDecoder::Utf16BE);
        return decoder(bytes.mid(2));
    }
    QByteArray utf8 = bytes;
    if (utf8.startsWith(QByteArray("\xef\xbb\xbf", 3))) {
        utf8 = utf8.mid(3);
    }
    QStringDecoder utf8dec(QStringDecoder::Utf8);
    const QString text = utf8dec(utf8);
    if (!utf8dec.hasError()) {
        return text;
    }
    return QString::fromLatin1(utf8);
}

QString resolveMediaPath(const QString &src, const QString &playlistFile)
{
    QString path = src.trimmed();
    if (path.isEmpty()) {
        return {};
    }
    if (path.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
        return QUrl(path).toLocalFile();
    }
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path.size() >= 2 && path.at(1) == QLatin1Char(':')) {
        return path;
    }
    if (path.startsWith(QLatin1Char('/'))) {
        return QDir::cleanPath(path);
    }
    const QString base = QFileInfo(playlistFile).absolutePath();
    return QDir::cleanPath(base + QLatin1Char('/') + path);
}

PlaylistDocument readWpl(const QString &text, const QString &filePath)
{
    PlaylistDocument doc;
    QString payload = text;
    if (payload.startsWith(QLatin1String("<?wpl"))) {
        const int end = payload.indexOf(QLatin1String("?>"));
        if (end >= 0) {
            payload = payload.mid(end + 2);
        }
    }
    QXmlStreamReader xml(payload);
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        if (xml.name() == QLatin1String("title")) {
            doc.name = xml.readElementText();
        } else if (xml.name() == QLatin1String("media")) {
            const auto attributes = xml.attributes();
            const QString src = attributes.value(QLatin1String("src")).toString();
            const QString path = resolveMediaPath(src, filePath);
            if (!path.isEmpty()) {
                PlaylistEntry entry;
                entry.source = src;
                entry.path = path;
                entry.title = attributes.value(QLatin1String("trackTitle")).toString();
                if (entry.title.isEmpty()) {
                    entry.title = attributes.value(QLatin1String("title")).toString();
                }
                entry.artist = attributes.value(QLatin1String("trackArtist")).toString();
                if (entry.artist.isEmpty()) {
                    entry.artist = attributes.value(QLatin1String("artist")).toString();
                }
                entry.album = attributes.value(QLatin1String("albumTitle")).toString();
                const QString duration = attributes.value(QLatin1String("duration")).toString();
                if (!duration.isEmpty()) {
                    const int number = duration.toInt();
                    entry.durationSeconds = number > 10000 ? number / 1000 : number;
                }
                doc.entries.append(entry);
            }
        }
    }
    if (xml.hasError()) {
        doc.error = xml.errorString();
    }
    if (doc.name.isEmpty()) {
        doc.name = QFileInfo(filePath).completeBaseName();
    }
    return doc;
}

PlaylistDocument readM3u(const QString &text, const QString &filePath)
{
    PlaylistDocument doc;
    doc.name = QFileInfo(filePath).completeBaseName();
    QString pendingTitle;
    int pendingDuration = -1;
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("\r\n|\n|\r")));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        if (line.startsWith(QLatin1Char('#'))) {
            if (line.startsWith(QLatin1String("#EXTINF:"), Qt::CaseInsensitive)) {
                const QString body = line.mid(8);
                const int comma = body.indexOf(QLatin1Char(','));
                pendingDuration = comma >= 0 ? body.left(comma).toInt() : body.toInt();
                pendingTitle = comma >= 0 ? body.mid(comma + 1).trimmed() : QString();
            }
            continue;
        }
        PlaylistEntry entry;
        entry.source = line;
        entry.path = resolveMediaPath(line, filePath);
        entry.title = pendingTitle;
        entry.durationSeconds = pendingDuration;
        if (!entry.path.isEmpty()) {
            doc.entries.append(entry);
        }
        pendingTitle.clear();
        pendingDuration = -1;
    }
    return doc;
}

PlaylistDocument readPls(const QString &text, const QString &filePath)
{
    PlaylistDocument doc;
    doc.name = QFileInfo(filePath).completeBaseName();
    QHash<int, PlaylistEntry> entries;
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("\r\n|\n|\r")));
    for (QString line : lines) {
        line = line.trimmed();
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) {
            continue;
        }
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        int digit = key.size();
        while (digit > 0 && key.at(digit - 1).isDigit()) {
            --digit;
        }
        bool ok = false;
        const int index = key.mid(digit).toInt(&ok);
        const QString kind = key.left(digit);
        if (!ok || index <= 0) {
            continue;
        }
        PlaylistEntry entry = entries.value(index);
        if (kind.compare(QLatin1String("File"), Qt::CaseInsensitive) == 0) {
            entry.source = value;
            entry.path = resolveMediaPath(value, filePath);
        } else if (kind.compare(QLatin1String("Titl"), Qt::CaseInsensitive) == 0) {
            entry.title = value;
        } else if (kind.compare(QLatin1String("Leng"), Qt::CaseInsensitive) == 0) {
            entry.durationSeconds = value.toInt();
        }
        entries.insert(index, entry);
    }
    QList<int> order = entries.keys();
    std::sort(order.begin(), order.end());
    for (int index : order) {
        if (!entries.value(index).path.isEmpty()) {
            doc.entries.append(entries.value(index));
        }
    }
    return doc;
}

} // namespace

QString xmlEscape(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        switch (c.unicode()) {
        case '&':
            out += QLatin1String("&amp;");
            break;
        case '<':
            out += QLatin1String("&lt;");
            break;
        case '>':
            out += QLatin1String("&gt;");
            break;
        case '"':
            out += QLatin1String("&quot;");
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

QString wplDocument(const QString &title, const QStringList &mediaSrcs)
{
    QString xml;
    xml += QLatin1String("<?wpl version=\"1.0\"?>\n");
    xml += QLatin1String("<smil>\n");
    xml += QLatin1String("    <head>\n");
    xml += QLatin1String("        <meta name=\"Generator\" content=\"Linux Media Player -- 1.0\"/>\n");
    xml += QLatin1String("        <meta name=\"ItemCount\" content=\"")
        + QString::number(mediaSrcs.size()) + QLatin1String("\"/>\n");
    xml += QLatin1String("        <author/>\n");
    xml += QLatin1String("        <title>") + xmlEscape(title) + QLatin1String("</title>\n");
    xml += QLatin1String("    </head>\n");
    xml += QLatin1String("    <body>\n");
    xml += QLatin1String("        <seq>\n");
    for (const QString &src : mediaSrcs) {
        xml += QLatin1String("            <media src=\"") + xmlEscape(src) + QLatin1String("\"/>\n");
    }
    xml += QLatin1String("        </seq>\n");
    xml += QLatin1String("    </body>\n");
    xml += QLatin1String("</smil>\n");
    return xml;
}

bool writeWplFile(const QString &filePath, const QString &title, const QStringList &mediaSrcs, QString *error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    const QByteArray bytes = wplDocument(title, mediaSrcs).toUtf8();
    if (file.write(bytes) != bytes.size()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

bool writeM3uFile(const QString &filePath, const QList<PlaylistEntry> &entries, QString *error)
{
    QString body = QStringLiteral("#EXTM3U\n");
    for (const PlaylistEntry &entry : entries) {
        const QString label = entry.title.isEmpty() ? QFileInfo(entry.path).completeBaseName() : entry.title;
        body += QStringLiteral("#EXTINF:%1,%2\n").arg(entry.durationSeconds).arg(label);
        body += entry.path;
        body += QLatin1Char('\n');
    }
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    const QByteArray bytes = body.toUtf8();
    return file.write(bytes) == bytes.size();
}

QString playlistSaveDirectory()
{
    const QString dataRoot = QStringLiteral("/data/Music");
    const QString dataPlaylists = dataRoot + QStringLiteral("/Playlists");
    if (QDir().mkpath(dataPlaylists)) {
        QFile probe(dataPlaylists + QStringLiteral("/.lmp-write-test"));
        if (probe.open(QIODevice::WriteOnly)) {
            probe.close();
            probe.remove();
            return dataPlaylists;
        }
    }
    const QString homePlaylists = QDir::homePath() + QStringLiteral("/Music/Playlists");
    QDir().mkpath(homePlaylists);
    return homePlaylists;
}

QList<DuplicatePlaylistGroup> duplicatePlaylistGroups(const QList<PlaylistSnapshot> &playlists)
{
    QList<DuplicatePlaylistGroup> groups;
    QSet<int> usedSongs;
    for (int i = 0; i < playlists.size(); ++i) {
        if (usedSongs.contains(i) || playlists.at(i).trackPaths.isEmpty()) {
            continue;
        }
        QList<int> same;
        same.append(i);
        for (int j = i + 1; j < playlists.size(); ++j) {
            if (playlists.at(j).trackPaths == playlists.at(i).trackPaths) {
                same.append(j);
            }
        }
        if (same.size() > 1) {
            for (int index : same) {
                usedSongs.insert(index);
            }
            groups.append({QStringLiteral("Same songs"), same});
        }
    }
    QSet<int> usedNames;
    for (int i = 0; i < playlists.size(); ++i) {
        if (playlists.at(i).name.trimmed().isEmpty()) {
            continue;
        }
        QList<int> same;
        same.append(i);
        for (int j = i + 1; j < playlists.size(); ++j) {
            if (playlists.at(j).name.compare(playlists.at(i).name, Qt::CaseInsensitive) == 0
                && QFileInfo(playlists.at(j).filePath).absoluteFilePath()
                    != QFileInfo(playlists.at(i).filePath).absoluteFilePath()) {
                same.append(j);
            }
        }
        if (same.size() > 1) {
            bool fresh = false;
            for (int index : same) {
                if (!usedNames.contains(index)) {
                    fresh = true;
                }
                usedNames.insert(index);
            }
            if (fresh) {
                groups.append({QStringLiteral("Same name"), same});
            }
        }
    }
    return groups;
}

PlaylistDocument readPlaylistFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        PlaylistDocument doc;
        doc.error = file.errorString();
        return doc;
    }
    const QString text = decodeBytes(file.readAll());
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    if (suffix == QLatin1String("pls") || text.trimmed().startsWith(QLatin1String("[playlist]"), Qt::CaseInsensitive)) {
        return readPls(text, filePath);
    }
    if (suffix == QLatin1String("wpl") || suffix == QLatin1String("zpl") || text.contains(QLatin1String("<smil"))) {
        return readWpl(text, filePath);
    }
    return readM3u(text, filePath);
}

} // namespace lmp
