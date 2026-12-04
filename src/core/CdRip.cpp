// SPDX-License-Identifier: GPL-3.0-or-later

#include "CdRip.h"

#include "Naming.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QTimer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace lmp {
namespace {

QString which(const QString &program)
{
    return QStandardPaths::findExecutable(program);
}

int sectorFromMsf(const QString &text)
{
    const QStringList parts = text.split(QLatin1Char(':'));
    if (parts.size() != 3) {
        return 0;
    }
    const QStringList sec = parts.at(2).split(QLatin1Char('.'));
    if (sec.isEmpty()) {
        return 0;
    }
    return parts.at(0).toInt() * 60 * 75 + parts.at(1).toInt() * 75 + sec.at(0).toInt();
}

QString base64DiscId(const QByteArray &digest)
{
    QString text = QString::fromLatin1(digest.toBase64());
    text.replace(QLatin1Char('+'), QLatin1Char('-'));
    text.replace(QLatin1Char('/'), QLatin1Char('_'));
    text.replace(QLatin1Char('='), QLatin1Char('-'));
    return text;
}

} // namespace

QStringList audioCdDevices()
{
    QStringList devices;
    const QStringList candidates = {QStringLiteral("/dev/cdrom"), QStringLiteral("/dev/sr0"), QStringLiteral("/dev/sr1")};
    for (const QString &path : candidates) {
        if (QFileInfo::exists(path) && !devices.contains(QFileInfo(path).canonicalFilePath().isEmpty() ? path
                                                                                                      : QFileInfo(path).canonicalFilePath())) {
            const QString canonical = QFileInfo(path).canonicalFilePath();
            const QString use = canonical.isEmpty() ? path : canonical;
            if (!devices.contains(use)) {
                devices.append(use);
            }
        }
    }
    return devices;
}

QStringList availableRipFormats()
{
    QStringList formats = {QStringLiteral("wav")};
    if (!which(QStringLiteral("flac")).isEmpty()) {
        formats.prepend(QStringLiteral("flac"));
    }
    if (!which(QStringLiteral("oggenc")).isEmpty()) {
        formats.append(QStringLiteral("ogg"));
    }
    if (!which(QStringLiteral("lame")).isEmpty()) {
        formats.append(QStringLiteral("mp3"));
    }
    return formats;
}

bool ripToolAvailable(const QString &format)
{
    if (format == QLatin1String("wav")) {
        return !which(QStringLiteral("cdparanoia")).isEmpty();
    }
    return availableRipFormats().contains(format) && !which(QStringLiteral("cdparanoia")).isEmpty();
}

QString musicBrainzDiscId(const CdToc &toc)
{
    if (!toc.valid()) {
        return {};
    }
    QString fingerprint;
    fingerprint += QStringLiteral("%1%2%3")
                       .arg(1, 2, 16, QChar('0'))
                       .arg(toc.tracks.size(), 2, 16, QChar('0'))
                       .arg(toc.leadoutSectors, 8, 16, QChar('0'));
    QList<int> offsets;
    for (const CdTrack &track : toc.tracks) {
        offsets.append(track.offsetSectors);
    }
    while (offsets.size() < 99) {
        offsets.append(0);
    }
    for (int offset : offsets) {
        fingerprint += QStringLiteral("%1").arg(offset, 8, 16, QChar('0'));
    }
    fingerprint = fingerprint.toUpper();
    return base64DiscId(QCryptographicHash::hash(fingerprint.toLatin1(), QCryptographicHash::Sha1));
}

CdToc tocFromCdparanoia(const QString &output, const QString &device)
{
    CdToc toc;
    toc.device = device;
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1String("track"), Qt::CaseInsensitive)
            || line.startsWith(QLatin1String("TOTAL"), Qt::CaseInsensitive) || line.startsWith(QLatin1Char('='))) {
            continue;
        }
        const int dot = line.indexOf(QLatin1Char('.'));
        if (dot <= 0) {
            continue;
        }
        bool ok = false;
        const int number = line.left(dot).trimmed().toInt(&ok);
        if (!ok || number <= 0) {
            continue;
        }
        const QStringList columns = line.mid(dot + 1).simplified().split(QLatin1Char(' '));
        if (columns.size() < 4) {
            continue;
        }
        CdTrack track;
        track.number = number;
        track.lengthSectors = columns.at(0).toInt();
        const int begin = columns.indexOf(QRegularExpression(QStringLiteral("^\\d+$")), 1);
        track.offsetSectors = begin > 0 ? columns.at(begin).toInt() : 0;
        if (columns.at(1).startsWith(QLatin1Char('[')) && track.lengthSectors <= 0) {
            track.lengthSectors = sectorFromMsf(columns.at(1).mid(1, columns.at(1).size() - 2));
        }
        toc.tracks.append(track);
    }
    if (!toc.tracks.isEmpty()) {
        const CdTrack &last = toc.tracks.last();
        toc.leadoutSectors = last.offsetSectors + last.lengthSectors;
        if (toc.tracks.first().offsetSectors < 150) {
            for (CdTrack &track : toc.tracks) {
                track.offsetSectors += 150;
            }
            toc.leadoutSectors += 150;
        }
    }
    return toc;
}

QList<CdTrack> tracksFromMusicBrainzDisc(const QByteArray &json, QString *error)
{
    QList<CdTrack> tracks;
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        if (error) {
            *error = QStringLiteral("MusicBrainz did not return a disc.");
        }
        return tracks;
    }
    const QJsonArray releases = document.object().value(QStringLiteral("releases")).toArray();
    if (releases.isEmpty()) {
        if (error) {
            *error = QStringLiteral("MusicBrainz has no release for this disc.");
        }
        return tracks;
    }
    const QJsonObject release = releases.at(0).toObject();
    const QString album = release.value(QStringLiteral("title")).toString();
    const QString date = release.value(QStringLiteral("date")).toString();
    const int year = date.left(4).toInt();
    QString albumArtist;
    const QJsonArray credits = release.value(QStringLiteral("artist-credit")).toArray();
    if (!credits.isEmpty()) {
        albumArtist = credits.at(0).toObject().value(QStringLiteral("name")).toString();
    }
    const QJsonArray media = release.value(QStringLiteral("media")).toArray();
    if (media.isEmpty()) {
        return tracks;
    }
    const QJsonArray recordings = media.at(0).toObject().value(QStringLiteral("tracks")).toArray();
    int number = 1;
    for (const QJsonValue &value : recordings) {
        const QJsonObject object = value.toObject();
        CdTrack track;
        track.number = object.value(QStringLiteral("position")).toInt(number);
        track.title = object.value(QStringLiteral("title")).toString();
        const QJsonObject recording = object.value(QStringLiteral("recording")).toObject();
        if (track.title.isEmpty()) {
            track.title = recording.value(QStringLiteral("title")).toString();
        }
        const QJsonArray trackCredits = recording.value(QStringLiteral("artist-credit")).toArray();
        track.artist = trackCredits.isEmpty() ? albumArtist : trackCredits.at(0).toObject().value(QStringLiteral("name")).toString();
        track.album = album;
        track.albumArtist = albumArtist;
        track.year = year;
        tracks.append(track);
        ++number;
    }
    return tracks;
}

QList<CdTrack> lookupDisc(const CdToc &toc, const HttpGet &get, QString *error)
{
    const QString id = musicBrainzDiscId(toc);
    if (id.isEmpty()) {
        if (error) {
            *error = QStringLiteral("The disc table of contents is not usable.");
        }
        return {};
    }
    const QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/discid/%1?inc=artists+recordings&fmt=json").arg(id));
    const HttpResponse response = get(url, coverArtUserAgent());
    if (response.status == 404) {
        if (error) {
            *error = QStringLiteral("MusicBrainz does not know this disc (%1).").arg(id);
        }
        return {};
    }
    if (!response.error.isEmpty() && response.body.isEmpty()) {
        if (error) {
            *error = response.error;
        }
        return {};
    }
    return tracksFromMusicBrainzDisc(response.body, error);
}

QString expandRipPattern(const QString &pattern, const CdTrack &track, const QString &extension)
{
    QString text = pattern;
    const auto put = [&text](const QString &token, const QString &value) {
        text.replace(token, sanitizeComponent(value));
    };
    put(QStringLiteral("%albumartist%"), track.albumArtist.isEmpty() ? track.artist : track.albumArtist);
    put(QStringLiteral("%artist%"), track.artist);
    put(QStringLiteral("%album%"), track.album);
    put(QStringLiteral("%title%"), track.title.isEmpty() ? QStringLiteral("Track %1").arg(track.number) : track.title);
    put(QStringLiteral("%genre%"), track.genre);
    put(QStringLiteral("%year%"), track.year > 0 ? QString::number(track.year) : QString());
    text.replace(QStringLiteral("%track%"), QStringLiteral("%1").arg(track.number, 2, 10, QChar('0')));
    while (text.contains(QStringLiteral("//"))) {
        text.replace(QStringLiteral("//"), QStringLiteral("/"));
    }
    if (text.startsWith(QLatin1Char('/'))) {
        text.remove(0, 1);
    }
    return text + QLatin1Char('.') + extension;
}

RipPlan planRip(const QString &folder, const QString &pattern, const QString &format, int quality, const CdTrack &track)
{
    RipPlan plan;
    const QString relative = expandRipPattern(pattern, track, format == QLatin1String("ogg") ? QStringLiteral("ogg") : format);
    plan.outputPath = QDir(folder).filePath(relative);
    plan.wavPath = QDir(folder).filePath(expandRipPattern(pattern, track, QStringLiteral("wav")));
    const int bounded = qBound(0, quality, 10);
    if (format == QLatin1String("flac")) {
        plan.encoder = QStringLiteral("flac");
        plan.arguments = {QStringLiteral("-%1").arg(qBound(0, bounded, 8)), QStringLiteral("-s"), QStringLiteral("-o"),
                          plan.outputPath, plan.wavPath};
    } else if (format == QLatin1String("ogg")) {
        plan.encoder = QStringLiteral("oggenc");
        plan.arguments = {QStringLiteral("-q"), QString::number(qBound(0, bounded, 10)), QStringLiteral("-o"), plan.outputPath,
                          plan.wavPath};
    } else if (format == QLatin1String("mp3")) {
        plan.encoder = QStringLiteral("lame");
        plan.arguments = {QStringLiteral("-V"), QString::number(qBound(0, bounded, 9)), plan.wavPath, plan.outputPath};
    } else if (format == QLatin1String("wav")) {
        plan.outputPath = plan.wavPath;
        plan.encoder = QStringLiteral("cdparanoia");
    } else {
        plan.error = QStringLiteral("Unknown rip format.");
    }
    return plan;
}

CdToc readCdToc(const QString &device, QString *error)
{
    if (which(QStringLiteral("cdparanoia")).isEmpty()) {
        if (error) {
            *error = QStringLiteral("cdparanoia is not installed.");
        }
        return {};
    }
    QProcess process;
    process.start(QStringLiteral("cdparanoia"), {QStringLiteral("-Q"), QStringLiteral("-d"), device});
    if (!process.waitForStarted(3000)) {
        if (error) {
            *error = QStringLiteral("Could not start cdparanoia.");
        }
        return {};
    }
    process.waitForFinished(20000);
    const QString output = QString::fromUtf8(process.readAllStandardError() + process.readAllStandardOutput());
    const CdToc toc = tocFromCdparanoia(output, device);
    if (!toc.valid() && error) {
        *error = QStringLiteral("No audio tracks were found on %1.").arg(device);
    }
    return toc;
}

QList<CdTrack> lookupDiscOnline(const CdToc &toc, QString *error)
{
    return lookupDisc(toc, [](const QUrl &url, const QByteArray &agent) {
        HttpResponse response;
        QNetworkAccessManager manager;
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, agent);
        request.setRawHeader("Accept", "application/json");
        QNetworkReply *reply = manager.get(request);
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(20000);
        loop.exec();
        if (!reply->isFinished()) {
            reply->abort();
            response.error = QStringLiteral("MusicBrainz timed out.");
        } else {
            response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            response.body = reply->readAll();
            if (reply->error() != QNetworkReply::NoError && response.status == 0) {
                response.error = reply->errorString();
            }
        }
        reply->deleteLater();
        return response;
    }, error);
}

RipResult ripCdTrack(const QString &device, const CdTrack &track, const QString &folder, const QString &pattern,
                     const QString &format, int quality)
{
    RipResult result;
    if (which(QStringLiteral("cdparanoia")).isEmpty()) {
        result.message = QStringLiteral("cdparanoia is not installed.");
        return result;
    }
    const RipPlan plan = planRip(folder, pattern, format, quality, track);
    if (!plan.error.isEmpty()) {
        result.message = plan.error;
        return result;
    }
    QDir().mkpath(QFileInfo(plan.outputPath).absolutePath());
    QProcess reader;
    reader.start(QStringLiteral("cdparanoia"), {QStringLiteral("-d"), device, QStringLiteral("-w"),
                                                QString::number(track.number), plan.wavPath});
    if (!reader.waitForStarted(3000) || !reader.waitForFinished(15 * 60 * 1000) || reader.exitCode() != 0) {
        result.message = QStringLiteral("cdparanoia could not read track %1.").arg(track.number);
        return result;
    }
    if (format != QLatin1String("wav")) {
        if (which(plan.encoder).isEmpty()) {
            result.message = QStringLiteral("%1 is not installed, so %2 cannot be encoded. The WAV file was kept.")
                                 .arg(plan.encoder, format);
            result.outputPath = plan.wavPath;
            result.ok = true;
            return result;
        }
        QProcess encoder;
        encoder.start(plan.encoder, plan.arguments);
        if (!encoder.waitForStarted(3000) || !encoder.waitForFinished(15 * 60 * 1000) || encoder.exitCode() != 0) {
            result.message = QStringLiteral("%1 failed for track %2.").arg(plan.encoder).arg(track.number);
            result.outputPath = plan.wavPath;
            return result;
        }
        QFile::remove(plan.wavPath);
    }
    result.ok = QFileInfo::exists(plan.outputPath);
    result.outputPath = plan.outputPath;
    result.message = result.ok ? QStringLiteral("Ripped %1").arg(plan.outputPath) : QStringLiteral("Rip produced no file.");
    return result;
}

} // namespace lmp
