// SPDX-License-Identifier: GPL-3.0-or-later

#include "SyncLog.h"

#include "Paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>

#include <pwd.h>
#include <unistd.h>

#include <mpegfile.h>

namespace lmp {
namespace {

QMutex &logMutex()
{
    static QMutex mutex;
    return mutex;
}

QStringList &sessionLines()
{
    static QStringList lines;
    return lines;
}

constexpr int kMaxSessionLines = 4000;
constexpr qint64 kMaxUserLogBytes = 2 * 1024 * 1024;

QByteArray asfGuid(quint32 first, quint16 second, quint16 third, const char tail[8])
{
    QByteArray guid(16, 0);
    guid[0] = char(first);
    guid[1] = char(first >> 8);
    guid[2] = char(first >> 16);
    guid[3] = char(first >> 24);
    guid[4] = char(second);
    guid[5] = char(second >> 8);
    guid[6] = char(third);
    guid[7] = char(third >> 8);
    for (int i = 0; i < 8; ++i) guid[8 + i] = tail[i];
    return guid;
}

const QByteArray &asfHeaderGuid()
{
    static const QByteArray guid = asfGuid(0x75B22630, 0x668E, 0x11CF, "\xA6\xD9\x00\xAA\x00\x62\xCE\x6C");
    return guid;
}

bool headerContainsEncryptionGuid(const QByteArray &header)
{
    static const QByteArray objects[] = {
        asfGuid(0x2211B3FB, 0xBD23, 0x11D2, "\xB4\xB7\x00\xA0\xC9\x55\xFC\x6E"), // Content Encryption
        asfGuid(0x298AE614, 0x2622, 0x4C17, "\xB9\x35\xDA\xE0\x7E\xE9\x28\x9C"), // Extended Content Encryption
        asfGuid(0x43058533, 0x6981, 0x49E6, "\x9B\x74\xAD\x12\xCB\x86\xD5\x8C"), // Advanced Content Encryption
    };
    for (const auto &guid : objects) {
        if (header.contains(guid)) return true;
    }
    return false;
}

QString firstUsefulGstError(const QString &text)
{
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    QString fallback;
    for (QString line : lines) {
        line = line.trimmed();
        if (line.startsWith(QLatin1String("ERROR:"), Qt::CaseInsensitive)) {
            const int detail = line.lastIndexOf(QLatin1String(": "));
            const QString message = detail >= 0 ? line.mid(detail + 2).trimmed() : line.mid(6).trimmed();
            if (message.contains(QLatin1String("pipeline doesn't want to preroll"), Qt::CaseInsensitive)) {
                if (fallback.isEmpty()) fallback = message;
                continue;
            }
            if (!message.isEmpty()) return message;
        }
        if (fallback.isEmpty() && !line.startsWith(QLatin1String("Additional debug info"), Qt::CaseInsensitive)
            && !line.contains(QLatin1String("gstasfdemux.c"))
            && !line.startsWith(QLatin1String("streaming stopped"), Qt::CaseInsensitive)) {
            fallback = line;
        }
    }
    return fallback;
}

QString readLogFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    if (file.size() > kMaxUserLogBytes) file.seek(file.size() - kMaxUserLogBytes);
    return QString::fromUtf8(file.readAll());
}

} // namespace

QString drmEncryptedTrackMessage()
{
    return QStringLiteral("This file is DRM-encrypted and cannot be converted.");
}

QString sanitizeSyncError(const QString &program, const QString &rawError)
{
    QString text = unescapeLogLine(rawError).trimmed();
    if (text.isEmpty()) {
        return program.isEmpty() ? QStringLiteral("The encoder failed.")
                                 : QStringLiteral("%1 failed.").arg(QFileInfo(program).fileName());
    }
    const QString lower = text.toLower();
    if (lower.contains(QLatin1String("stream is encrypted"))
        || lower.contains(QLatin1String("decryption is not supported"))
        || (lower.contains(QLatin1String("encrypted")) && lower.contains(QLatin1String("drm")))) {
        return drmEncryptedTrackMessage();
    }
    QString useful = firstUsefulGstError(text);
    if (useful.isEmpty()) useful = text.simplified();
    useful.replace(QLatin1Char('\n'), QLatin1Char(' '));
    useful = useful.simplified();
    if (useful.size() > 240) useful = useful.left(237) + QStringLiteral("...");
    if (program.isEmpty()) return useful;
    return QStringLiteral("%1 failed: %2").arg(QFileInfo(program).fileName(), useful);
}

bool asfFileIsEncrypted(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != QLatin1String("wma") && suffix != QLatin1String("asf")) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray prefix = file.read(30);
    if (prefix.size() < 30 || !prefix.startsWith(asfHeaderGuid())) return false;
    quint64 headerSize = 0;
    for (int i = 0; i < 8; ++i) headerSize |= quint64(uchar(prefix.at(16 + i))) << (8 * i);
    if (headerSize < 30) return false;
    const qint64 capped = qMin<qint64>(qint64(headerSize), 8 * 1024 * 1024);
    file.seek(0);
    return headerContainsEncryptionGuid(file.read(capped));
}

int mp3BitrateKbps(const QString &path)
{
    const QByteArray name = QFile::encodeName(path);
    TagLib::MPEG::File file(name.constData(), true);
    if (!file.isValid() || !file.audioProperties()) return 0;
    return file.audioProperties()->bitrate();
}

bool mp3ExceedsCompression(const QString &path, int compressionKbps)
{
    if (compressionKbps <= 0) return false;
    if (QFileInfo(path).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) != 0) return true;
    const int bitrate = mp3BitrateKbps(path);
    // TagLib can report a 96 kbps CBR file as 97. Allow a small encoder margin
    // so a successful compress is not recopied on every later sync.
    return bitrate <= 0 || bitrate > compressionKbps + 8;
}

bool isDiscoveryLogLine(const QString &line)
{
    return line.contains(QLatin1String("DISCOVERY "));
}

bool isSyncLogLine(const QString &line)
{
    if (isDiscoveryLogLine(line)) return false;
    return line.contains(QLatin1String(" SYNC "))
        || line.contains(QLatin1String("SYNC "))
        || line.contains(QLatin1String(" METADATA "))
        || line.contains(QLatin1String("MANIFEST "))
        || line.contains(QLatin1String(" WARN "))
        || line.contains(QLatin1String(" ERROR "))
        || line.contains(QLatin1String(" FATAL "))
        || line.contains(QLatin1String("[WARN]"))
        || line.contains(QLatin1String("[ERROR]"))
        || line.contains(QLatin1String("[FATAL]"))
        || line.contains(QLatin1String("[CRITICAL]"));
}

QString unescapeLogLine(const QString &line)
{
    QString text = line;
    text.replace(QLatin1String("\\n"), QStringLiteral("\n"));
    text.replace(QLatin1String("\\r"), QStringLiteral("\n"));
    return text;
}

QString cleanSyncLogLine(const QString &line)
{
    QString text = unescapeLogLine(line).trimmed();
    const int notice = text.indexOf(QLatin1String("SYNC notice "));
    if (notice >= 0) {
        const QString prefix = text.left(notice + 12);
        const QString body = text.mid(notice + 12);
        if (body.contains(QLatin1String("gst-launch")) || body.contains(QLatin1String("GstASFDemux"))
            || body.contains(QLatin1String("gstasfdemux")) || body.contains(QLatin1Char('\n'))) {
            const int errorAt = body.indexOf(QLatin1String(" — Error: "));
            if (errorAt >= 0) {
                return prefix + body.left(errorAt + 10)
                    + sanitizeSyncError(QString(), body.mid(errorAt + 10));
            }
            return prefix + sanitizeSyncError(QString(), body);
        }
    }
    return text;
}

QStringList filterSyncLogLines(const QStringList &lines)
{
    QStringList filtered;
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || !isSyncLogLine(trimmed)) continue;
        filtered.append(cleanSyncLogLine(trimmed));
    }
    return filtered;
}

QString formatSyncLog(const SyncReport *report, const QStringList &logLines, bool syncInProgress)
{
    QStringList out;
    out.append(QStringLiteral("Sync Log"));
    out.append(QString());
    const QStringList activityPreview = filterSyncLogLines(logLines);
    bool sawStart = false;
    bool sawResult = false;
    QString lastFailure;
    for (const QString &line : activityPreview) {
        if (line.contains(QLatin1String("SYNC start"))) {
            sawStart = true;
            sawResult = false;
        }
        if (line.contains(QLatin1String("SYNC result")) || line.contains(QLatin1String("SYNC failed"))) {
            sawResult = true;
            if (line.contains(QLatin1String("SYNC failed"))) lastFailure = line;
        }
        if (line.contains(QLatin1String("[ERROR]")) || line.contains(QLatin1String("[WARN]"))
            || line.contains(QLatin1String("[FATAL]")) || line.contains(QLatin1String("[CRITICAL]"))) {
            lastFailure = line;
        }
    }
    if (syncInProgress) {
        out.append(QStringLiteral("A sync is running for this device. The summary will appear when it finishes."));
        out.append(QString());
    }
    if (report) {
        out.append(QStringLiteral("Copied: %1 | Unchanged: %2 | Removed: %3 | Skipped: %4 | Errors: %5")
                       .arg(report->copied).arg(report->unchanged).arg(report->removed)
                       .arg(report->skipped).arg(report->errors));
        if (report->cancelled) out.append(QStringLiteral("Sync cancelled."));
        if (!report->fatalError.isEmpty()) out.append(report->fatalError);
        QStringList errors;
        QStringList skipped;
        for (const auto &item : report->items) {
            const QString title = item.title.isEmpty() ? item.relativePath : item.title;
            const QString detail = item.message.contains(QLatin1String("gst-launch"))
                    || item.message.contains(QLatin1String("GstASFDemux"))
                    || item.message.contains(QLatin1Char('\n'))
                ? sanitizeSyncError(QString(), item.message) : item.message;
            if (item.status == SyncStatus::Error)
                errors.append(QStringLiteral("%1 — Error: %2").arg(title, detail));
            else if (item.status != SyncStatus::Copied && item.status != SyncStatus::Unchanged
                     && item.status != SyncStatus::Removed)
                skipped.append(QStringLiteral("%1 — %2: %3").arg(title, syncStatusText(item.status), detail));
        }
        if (!errors.isEmpty()) {
            out.append(QString());
            out.append(QStringLiteral("Tracks with errors"));
            out.append(errors);
        }
        if (!skipped.isEmpty()) {
            out.append(QString());
            out.append(QStringLiteral("Skipped tracks"));
            out.append(skipped);
        }
        QStringList notices;
        for (const QString &notice : report->notices) {
            if (notice.contains(QLatin1String(" — Error:")) || notice.contains(QLatin1String(" — Will not fit:")))
                continue;
            notices.append(notice.contains(QLatin1String("gst-launch")) || notice.contains(QLatin1Char('\n'))
                               ? sanitizeSyncError(QString(), notice) : notice);
        }
        if (!notices.isEmpty()) {
            out.append(QString());
            out.append(QStringLiteral("Sync notes"));
            out.append(notices);
        }
    } else if (sawStart && !sawResult) {
        out.append(QStringLiteral("The last sync did not finish. No completed sync summary was stored for this device."));
        if (!lastFailure.isEmpty()) out.append(lastFailure);
        else out.append(QStringLiteral("See the sync activity below for the last recorded step."));
    } else if (sawResult && !lastFailure.isEmpty() && lastFailure.contains(QLatin1String("SYNC failed"))) {
        out.append(QStringLiteral("The last sync failed."));
        out.append(lastFailure);
    } else {
        out.append(QStringLiteral("No completed sync is stored for this device in the current session."));
    }

    const QStringList activity = activityPreview;
    out.append(QString());
    out.append(QStringLiteral("Sync activity"));
    if (activity.isEmpty()) out.append(QStringLiteral("No sync activity has been recorded yet."));
    else out.append(activity);
    return out.join(QLatin1Char('\n'));
}

void appendSessionLogLine(const QString &line)
{
    if (line.trimmed().isEmpty()) return;
    QMutexLocker lock(&logMutex());
    sessionLines().append(line.trimmed());
    while (sessionLines().size() > kMaxSessionLines) sessionLines().removeFirst();
}

QStringList sessionLogLines()
{
    QMutexLocker lock(&logMutex());
    return sessionLines();
}

QString userSyncLogPath()
{
    return dataDirectory() + QStringLiteral("/lmp.log");
}

void persistUserLogLine(const QString &line)
{
    if (line.trimmed().isEmpty()) return;
    appendSessionLogLine(line);
    if (!ensureDirectory(dataDirectory())) return;
    const QString path = userSyncLogPath();
    QFile file(path);
    if (file.exists() && file.size() > kMaxUserLogBytes) {
        QFile previous(path);
        if (previous.open(QIODevice::ReadOnly)) {
            previous.seek(qMax<qint64>(0, previous.size() - kMaxUserLogBytes / 2));
            const QByteArray tail = previous.readAll();
            previous.close();
            QFile rewrite(path);
            if (rewrite.open(QIODevice::WriteOnly | QIODevice::Truncate)) rewrite.write(tail);
        }
    }
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) return;
    file.write(line.trimmed().toUtf8());
    file.write("\n");
    file.flush();
}

QStringList loadSyncLogLines(const QStringList &extraPaths)
{
    QStringList paths = extraPaths;
    paths.append(userSyncLogPath());
    if (const passwd *user = getpwuid(geteuid())) {
        paths.append(QStringLiteral("/var/log/lmp/users/%1.log").arg(QString::fromLocal8Bit(user->pw_name)));
    }
    QStringList lines;
    QSet<QString> seen;
    auto appendUnique = [&](const QStringList &chunk) {
        for (const QString &line : chunk) {
            const QString trimmed = line.trimmed();
            if (trimmed.isEmpty() || seen.contains(trimmed)) continue;
            seen.insert(trimmed);
            lines.append(trimmed);
        }
    };
    for (const QString &path : paths) appendUnique(readLogFile(path).split(QLatin1Char('\n')));
    appendUnique(sessionLogLines());
    return lines;
}

} // namespace lmp
