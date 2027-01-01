// SPDX-License-Identifier: GPL-3.0-or-later

#include "SyncExecute.h"
#include "SyncLog.h"
#include "DeviceProbe.h"
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <QScopeGuard>
#include "AudioLevels.h"
#include "SyncPlan.h"

#include "Manifest.h"
#include "Naming.h"
#include "Playlists.h"
#include "Vehicle.h"
#include "TagReader.h"

#include <gst/pbutils/pbutils.h>
#include <gst/app/gstappsink.h>
#include <QElapsedTimer>
#include <QDateTime>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QProcess>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <fileref.h>
#include <QTemporaryFile>
#include <QStorageInfo>
#include <cstdio>

#include <algorithm>
#include <future>
#include <memory>
#include <deque>
#include <QThread>
#include <cmath>
#include <cstring>
#include <QtEndian>
#include <mpegfile.h>
#include <id3v2tag.h>
#include <privateframe.h>
#include <textidentificationframe.h>
#include <QDebug>
#include <tpropertymap.h>

namespace lmp {
namespace {

bool cancelled(std::atomic<bool> *cancel)
{
    return cancel && cancel->load();
}

bool currentAudioLevels(const QString &path)
{
    const QByteArray name = QFile::encodeName(path);
    TagLib::MPEG::File file(name.constData(), false);
    auto *tag = file.ID3v2Tag(false);
    if (!tag) return false;
    auto *revision = TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_LEVELS_REVISION");
    return revision && revision->fieldList().size() >= 2 &&
        revision->fieldList().back() == "7" &&
        TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_SAMPLE_PEAK") &&
        TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_RMS_AMPLITUDE");
}

bool identicalFiles(const QString &a, const QString &b, std::atomic<bool> *cancel)
{
    QFile left(a), right(b);
    if (!left.open(QIODevice::ReadOnly) || !right.open(QIODevice::ReadOnly) || left.size() != right.size()) return false;
    while (!left.atEnd()) {
        if (cancelled(cancel)) return false;
        const QByteArray block = left.read(1024 * 1024);
        if (block.isEmpty() || block != right.read(block.size())) return false;
    }
    return right.atEnd() && left.error() == QFileDevice::NoError && right.error() == QFileDevice::NoError;
}

bool runEncoder(const QString &program, const QStringList &arguments, std::atomic<bool> *cancel, QString *error)
{
    QProcess process;
    process.setStandardOutputFile(QProcess::nullDevice());
    process.start(program, arguments);
    if (!process.waitForStarted()) {
        if (error) *error = process.errorString();
        return false;
    }
    while (process.state() != QProcess::NotRunning && !process.waitForFinished(200)) {
        if (cancelled(cancel)) {
            process.kill();
            process.waitForFinished(1000);
            if (error) *error = QStringLiteral("Sync cancelled.");
            return false;
        }
    }
    if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) return true;
    if (error) *error = sanitizeSyncError(program, QString::fromLocal8Bit(process.readAllStandardError()));
    return false;
}

// Measure decoded output without modifying audio. legacy player PRIV level
// algorithms are not established; keep measured values in named TXXX tags.
bool measureOutputLevels(const QString &path, std::atomic<bool> *cancel,
                         double &peak, double &rms, QString *error)
{
    {
        QProcess decoder;
        decoder.setProcessChannelMode(QProcess::MergedChannels);
        decoder.start(QStringLiteral("ffmpeg"), {QStringLiteral("-nostdin"), QStringLiteral("-hide_banner"),
            QStringLiteral("-nostats"), QStringLiteral("-c:a"), QStringLiteral("mp3float"),
            QStringLiteral("-i"), path, QStringLiteral("-map"), QStringLiteral("0:a:0"),
            QStringLiteral("-af"), QStringLiteral("astats=metadata=0:reset=0"),
            QStringLiteral("-c:a"), QStringLiteral("pcm_f32le"), QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")});
        if (!decoder.waitForStarted(5000)) {
            if (error) *error = decoder.errorString();
            return false;
        }
        QElapsedTimer deadline;
        deadline.start();
        while (decoder.state() != QProcess::NotRunning) {
            if (cancelled(cancel) || deadline.elapsed() > 60000) {
                decoder.kill();
                decoder.waitForFinished(3000);
                if (error) *error = QStringLiteral("MP3 analysis cancelled or timed out.");
                return false;
            }
            decoder.waitForFinished(100);
        }
        const QString output = QString::fromLocal8Bit(decoder.readAll());
        const QRegularExpression peakPattern(QStringLiteral("Peak level dB: ([^\\r\\n ]+)"));
        const QRegularExpression rmsPattern(QStringLiteral("RMS level dB: ([^\\r\\n ]+)"));
        auto readLevel = [&](const QRegularExpression &pattern, double &value) {
            auto matches = pattern.globalMatch(output);
            QString last;
            while (matches.hasNext()) last = matches.next().captured(1);
            if (last == QLatin1String("-inf")) { value = 0; return true; }
            bool valid = false;
            const double db = last.toDouble(&valid);
            if (!valid || !std::isfinite(db)) return false;
            value = std::pow(10.0, db / 20.0);
            return std::isfinite(value);
        };
        if (decoder.exitStatus() == QProcess::NormalExit && decoder.exitCode() == 0 &&
            readLevel(peakPattern, peak) && readLevel(rmsPattern, rms)) return true;
        if (error) *error = QStringLiteral("FFmpeg analysis failed: %1").arg(output.right(1500));
        return false;
    }

}

QString existingStorageRoot(const QString &directory, qint64 *directoryBlocks)
{
    QDir existing(directory);
    qint64 blocks = 1; // Allow room for the staged file's directory entry.
    while (!existing.exists()) {
        const auto absolute = existing.absolutePath();
        const auto parent = QFileInfo(absolute).absolutePath();
        if (parent == absolute) return {};
        existing.setPath(parent);
        ++blocks;
    }
    if (directoryBlocks) *directoryBlocks = blocks;
    return existing.absolutePath();
}

qint64 storageAvailableBytes(const QString &directory)
{
    const QString root = existingStorageRoot(directory, nullptr);
    if (root.isEmpty()) return 0;
    return QStorageInfo(root).bytesAvailable();
}

bool canStageMedia(const QString &directory, qint64 bytes, qint64 reservedBytes, bool replacing = false)
{
    qint64 directoryBlocks = 1;
    const QString root = existingStorageRoot(directory, &directoryBlocks);
    if (root.isEmpty()) return false;
    const QStorageInfo storage(root);
    if (reservedBytes <= 0) reservedBytes = manifestReserveBytes(storage.bytesTotal());
    const qint64 available = storage.bytesAvailable();
    const qint64 block = qMax<qint64>(4096, storage.blockSize());
    const qint64 fileBlocks = bytes / block + (bytes % block != 0);
    const qint64 needed = fileBlocks + directoryBlocks;
    // Replacing a file already on the device only needs room for the staged
    // copy. The recovery reserve still applies to brand-new files.
    if (replacing) return needed <= available / block;
    if (available < reservedBytes) return false;
    return needed <= (available - reservedBytes) / block;
}

bool reclaimWouldFreeEnough(const QString &destination, qint64 bytes)
{
    const QFileInfo dest(destination);
    if (!dest.exists() || dest.isSymLink() || !dest.isFile()) return false;
    qint64 directoryBlocks = 1;
    const QString root = existingStorageRoot(dest.absolutePath(), &directoryBlocks);
    if (root.isEmpty()) return false;
    const QStorageInfo storage(root);
    const qint64 block = qMax<qint64>(4096, storage.blockSize());
    const qint64 fileBlocks = bytes / block + (bytes % block != 0);
    const qint64 needed = fileBlocks + directoryBlocks;
    const qint64 availableAfter = storage.bytesAvailable() + dest.size();
    return needed <= availableAfter / block;
}

bool reclaimDestinationForStage(const QString &destination, qint64 bytes, QString *error)
{
    const QFileInfo dest(destination);
    if (!dest.exists() || dest.isSymLink() || !dest.isFile()) return false;
    if (!reclaimWouldFreeEnough(destination, bytes)) return false;
    const qint64 existing = dest.size();
    if (!QFile::remove(destination)) {
        if (error) *error = QStringLiteral("Could not free space by replacing %1.").arg(dest.fileName());
        return false;
    }
    qInfo() << "SYNC reclaimed" << destination << "bytes" << existing;
    return true;
}

bool prepareMedia(const QString &source, const QString &destination, QTemporaryFile &out, std::atomic<bool> *cancel, QString *error, bool simplifyMp3Tags, int compressionKbps, qint64 maxFileBytes, bool reuseEncoded)
{
    QTemporaryFile encoded;
    QString input = reuseEncoded ? destination : source;
    const bool mp3 = QFileInfo(source).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0;
    if (!reuseEncoded && asfFileIsEncrypted(source)) {
        if (error) *error = drmEncryptedTrackMessage();
        return false;
    }
    if (!reuseEncoded && compressionKbps > 0) {
        const QByteArray name = QFile::encodeName(source);
        TagLib::FileRef original(name.constData(), mp3);
        const int bitrate = (!original.isNull() && original.audioProperties()) ? original.audioProperties()->bitrate() : 0;
        // Re-encode when the source is not MP3, the bitrate is unknown, or it is
        // above the configured target. Skipping unknown bitrates previously copied
        // full-quality MP3s onto devices that asked for 96 kbps compression.
        if (!mp3 || bitrate <= 0 || bitrate > compressionKbps) {
            if (!encoded.open()) { if (error) *error = encoded.errorString(); return false; }
            encoded.close();
            QTemporaryFile pcm;
            QStringList args = {QStringLiteral("--silent"), QStringLiteral("--cbr"), QStringLiteral("-m"), QStringLiteral("j"), QStringLiteral("--resample"), QStringLiteral("44.1"), QStringLiteral("-b"),
                                QString::number(compressionKbps)};
            if (mp3) {
                args.append(QStringLiteral("--mp3input"));
            } else {
                if (!pcm.open()) { if (error) *error = pcm.errorString(); return false; }
                pcm.close();
                if (!runEncoder(QStringLiteral("/usr/bin/gst-launch-1.0"),
                    {QStringLiteral("-q"), QStringLiteral("uridecodebin"),
                     QStringLiteral("uri=") + QUrl::fromLocalFile(source).toString(QUrl::FullyEncoded),
                     QStringLiteral("!"), QStringLiteral("audioconvert"), QStringLiteral("!"),
                     QStringLiteral("audioresample"), QStringLiteral("!"),
                     QStringLiteral("audio/x-raw,format=S16LE,channels=2,rate=44100"), QStringLiteral("!"),
                     QStringLiteral("wavenc"), QStringLiteral("!"), QStringLiteral("filesink"),
                     QStringLiteral("location=") + pcm.fileName()}, cancel, error)) return false;
            }
            args.append(mp3 ? source : pcm.fileName());
            args.append(encoded.fileName());
            QElapsedTimer encodeClock;
            encodeClock.start();
            if (!runEncoder(QStringLiteral("/usr/bin/lame"), args, cancel, error)) return false;
            qInfo() << "SYNC encoded" << source << "ms" << encodeClock.elapsed();
            {
                const QByteArray outputName = QFile::encodeName(encoded.fileName());
                TagLib::MPEG::File output(outputName.constData(), false);
                TagLib::PropertyMap basic;
                const auto originalTags = original.isNull() ? TagLib::PropertyMap{} : original.file()->properties();
                for (const char *key : {"TITLE", "ARTIST", "ALBUMARTIST", "ALBUM", "GENRE", "DATE", "TRACKNUMBER", "DISCNUMBER"}) {
                    const auto values = originalTags[key];
                    if (!values.isEmpty()) basic.replace(key, values);
                }
                output.setProperties(basic);
                if (!output.isValid() || !output.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripOthers, TagLib::ID3v2::v3)) { if (error) *error = QStringLiteral("Could not preserve compressed MP3 metadata."); return false; }
            }
            input = encoded.fileName();
        }
    }
    if (maxFileBytes > 0 && QFileInfo(input).size() > maxFileBytes) {
        if (error) *error = QStringLiteral("The encoded file exceeds the filesystem's maximum file size.");
        return false;
    }
    QFile in(input);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = in.errorString();
        }
        return false;
    }
    QElapsedTimer stageClock;
    stageClock.start();
    if (!out.open()) {
        if (error) {
            *error = out.errorString();
        }
        return false;
    }
    const QString temporary = out.fileName();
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

    }
    if (!out.flush()) {
        if (error) *error = out.errorString();
        out.close(); QFile::remove(temporary); return false;
    }
    out.close();
    if (simplifyMp3Tags && QFileInfo(destination).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0) {
        // Preserve existing legacy level frames only when the audio bytes
        // have not been re-encoded. Do not invent proprietary level values.
        TagLib::ByteVector peakPayload, averagePayload;
        if ((input == source && mp3) || reuseEncoded) {
            const QByteArray sourceName = QFile::encodeName(input);
            TagLib::MPEG::File originalFile(sourceName.constData(), false);
            if (auto *tag = originalFile.ID3v2Tag(false)) {
                for (auto *frame : tag->frameList("PRIV")) {
                    auto *priv = dynamic_cast<TagLib::ID3v2::PrivateFrame *>(frame);
                    if (!priv || priv->data().size() != 4) continue;
                    if (priv->owner() == "PeakValue") peakPayload = priv->data();
                    if (priv->owner() == "AverageLevel") averagePayload = priv->data();
                }
            }
        }
        bool ok = false;
        {
            const QByteArray name = QFile::encodeName(temporary);
            TagLib::MPEG::File file(name.constData(), true);
            if (file.isValid() && file.audioProperties() && file.audioProperties()->lengthInMilliseconds() > 0) {
                const auto original = file.properties();
                TagLib::PropertyMap basic;
                for (const char *key : {"TITLE", "ARTIST", "ALBUMARTIST", "ALBUM", "GENRE", "DATE", "TRACKNUMBER", "DISCNUMBER"}) {
                    const auto values = original[key];
                    if (!values.isEmpty()) {
                        const QString value = QString::fromUtf8(values.front().toCString(true)).simplified();
                        if (!value.isEmpty()) basic.replace(key, TagLib::String(value.toUtf8().constData(), TagLib::String::UTF8));
                    }
                }
                if (file.audioProperties()) {
                    const auto duration = QByteArray::number(file.audioProperties()->lengthInMilliseconds());
                    basic.replace("LENGTH", TagLib::String(duration.constData(), TagLib::String::Latin1));
                }
                double peak = 0, rms = 0;
                QString levelError;
                const bool measured = measureOutputLevels(temporary, cancel, peak, rms, &levelError);
                if (measured) qInfo() << "METADATA measured" << destination << "peak" << peak << "rms" << rms;
                file.strip(TagLib::MPEG::File::AllTags);
                file.setProperties(basic);
                if (measured) {
                    const auto putLevel = [&](const char *key, double value) {
                        auto *frame = new TagLib::ID3v2::UserTextIdentificationFrame(TagLib::String::UTF8);
                        frame->setDescription(key);
                        frame->setText(TagLib::String(QByteArray::number(value, 'f', 8).constData(), TagLib::String::Latin1));
                        file.ID3v2Tag(true)->addFrame(frame);
                    };
                    putLevel("LMP_SAMPLE_PEAK", peak);
                    putLevel("LMP_RMS_AMPLITUDE", rms);
                    auto *revision = new TagLib::ID3v2::UserTextIdentificationFrame(TagLib::String::UTF8);
                    revision->setDescription("LMP_LEVELS_REVISION");
                    revision->setText("7");
                    file.ID3v2Tag(true)->addFrame(revision);
                } else {
                    qWarning() << "USB audio level analysis failed:" << source << levelError;
                }
                const auto preserveLevel = [&](const char *owner, const TagLib::ByteVector &payload) {
                    if (payload.size() != 4) return;
                    auto *frame = new TagLib::ID3v2::PrivateFrame;
                    frame->setOwner(owner);
                    frame->setData(payload);
                    file.ID3v2Tag(true)->addFrame(frame);
                };
                preserveLevel("PeakValue", peakPayload);
                preserveLevel("AverageLevel", averagePayload);
                ok = file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripOthers, TagLib::ID3v2::v3);
                if (ok) {
                    TagLib::MPEG::File check(name.constData(), false);
                    auto *tag = check.ID3v2Tag(false);
                    ok = tag && TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_SAMPLE_PEAK")
                             && TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_RMS_AMPLITUDE");
                }
            } else {
                // Do not mutate files that have no readable MPEG audio frames.
                ok = true;
            }
        }
        if (!ok) {
            QFile::remove(temporary);
            if (error) *error = QStringLiteral("Could not optimize synchronized MP3 metadata.");
            return false;
        }
    }
    if (cancelled(cancel)) {
        QFile::remove(temporary);
        if (error) *error = QStringLiteral("Sync cancelled.");
        return false;
    }
    qInfo() << "SYNC local staging" << destination << "ms" << stageClock.elapsed();
    return true;
}

bool writePreparedMedia(const QString &temporary, const QString &destination, qint64 *copied, std::atomic<bool> *cancel, QString *error, qint64 maxFileBytes, qint64 reservedBytes, bool *spaceLimited, const std::function<bool()> &valid)
{
    if (!valid()) return false;
    QElapsedTimer stageClock;
    stageClock.start();
    const qint64 stagedBytes = QFileInfo(temporary).size();
    const QString destDir = QFileInfo(destination).absolutePath();
    const bool replacing = QFileInfo(destination).isFile() && !QFileInfo(destination).isSymLink();
    bool reclaimed = false;
    if (!canStageMedia(destDir, stagedBytes, reservedBytes, replacing)) {
        if (!(replacing && reclaimDestinationForStage(destination, stagedBytes, error))) {
            *spaceLimited = true;
            if (error && error->isEmpty()) {
                *error = replacing
                    ? QStringLiteral("Not enough free space to replace this track.")
                    : QStringLiteral("Skipped to keep space free for manifest recovery.");
            } else if (error && !replacing) {
                *error = QStringLiteral("Skipped to keep space free for manifest recovery.");
            }
            return false;
        }
        reclaimed = true;
    }
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) {
        if (error) *error = QStringLiteral("Could not create the destination directory.");
        return false;
    }
    QFile ready(temporary);
    QSaveFile target(destination);
    target.setDirectWriteFallback(false);
    if (!ready.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Could not open staged media or device output.");
        return false;
    }
    if ((maxFileBytes > 0 && ready.size() > maxFileBytes)
        || (!reclaimed && !canStageMedia(destDir, ready.size(), reservedBytes, replacing))) {
        if (error) *error = QStringLiteral("Insufficient space for final staged media.");
        *spaceLimited = true;
        return false;
    }
    while (!ready.atEnd()) {
        if (cancelled(cancel)) { target.cancelWriting(); if (error) *error = QStringLiteral("Sync cancelled."); return false; }
        const auto block = ready.read(1024 * 1024);
        if (block.isEmpty() || target.write(block) != block.size()) { target.cancelWriting(); if (error) *error = QStringLiteral("Device write failed."); return false; }
    }
    if (cancelled(cancel)) { target.cancelWriting(); if (error) *error = QStringLiteral("Sync cancelled."); return false; }
    if (!valid()) { target.cancelWriting(); return false; }
    if (!target.commit()) { if (error) *error = target.errorString(); return false; }
    if (copied) *copied += ready.size();
    qInfo() << "SYNC USB transfer" << destination << "bytes" << ready.size() << "ms" << stageClock.elapsed();
    return true;
}

bool copyContents(const QString &source, const QString &destination, qint64 *copied, std::atomic<bool> *cancel, QString *error, bool simplifyMp3Tags, int compressionKbps, qint64 maxFileBytes, qint64 reservedBytes, bool *spaceLimited, bool reuseEncoded, const std::function<bool()> &valid)
{
    QTemporaryFile staged;
    return prepareMedia(source, destination, staged, cancel, error, simplifyMp3Tags, compressionKbps, maxFileBytes, reuseEncoded)
        && writePreparedMedia(staged.fileName(), destination, copied, cancel, error, maxFileBytes, reservedBytes, spaceLimited, valid);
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

} // namespace

bool recalculateAudioMetadata(const QString &path, std::atomic<bool> *cancel, QString *error)
{
    const QFileInfo original(path);
    const auto fail = [&](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (!original.isFile() || original.isSymLink() ||
        original.suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) != 0)
        return fail(QStringLiteral("Expected a regular MP3 file."));
    if (cancelled(cancel)) return fail(QStringLiteral("Cancelled."));
    if (currentAudioLevels(path)) { qInfo() << "METADATA already current" << path; return true; }
    double peak = 0, rms = 0;
    if (!measureOutputLevels(path, cancel, peak, rms, error)) { qWarning() << "METADATA analysis failed" << path << (error ? *error : QString()); return false; }
    qInfo() << "METADATA measured" << path << "peak" << peak << "rms" << rms;

    // Stage on the same filesystem; leave the original intact on failure.
    QTemporaryFile staged(original.absolutePath() + QStringLiteral("/.lmp-levels-XXXXXX"));
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly) || !staged.open())
        return fail(QStringLiteral("Could not stage audio metadata."));
    while (!input.atEnd()) {
        if (cancelled(cancel)) return fail(QStringLiteral("Cancelled."));
        const QByteArray block = input.read(1024 * 1024);
        if (block.isEmpty() || staged.write(block) != block.size())
            return fail(QStringLiteral("Could not copy audio for metadata update."));
    }
    input.close();
    if (!staged.flush()) return fail(staged.errorString());
    staged.close();
    const QByteArray name = QFile::encodeName(staged.fileName());
    {
        TagLib::MPEG::File file(name.constData(), true);
        if (!file.isValid() || !file.audioProperties())
            return fail(QStringLiteral("Invalid MPEG audio."));
        auto *tag = file.ID3v2Tag(true);
        const auto replaceLevel = [&](const char *key, double value) {
            while (auto *old = TagLib::ID3v2::UserTextIdentificationFrame::find(tag, key))
                tag->removeFrame(old);
            auto *frame = new TagLib::ID3v2::UserTextIdentificationFrame(TagLib::String::UTF8);
            frame->setDescription(key);
            frame->setText(TagLib::String(QByteArray::number(value, 'f', 8).constData(), TagLib::String::Latin1));
            tag->addFrame(frame);
        };
        replaceLevel("LMP_SAMPLE_PEAK", peak);
        replaceLevel("LMP_RMS_AMPLITUDE", rms);
        while (auto *old = TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_LEVELS_REVISION")) tag->removeFrame(old);
        auto *revision = new TagLib::ID3v2::UserTextIdentificationFrame(TagLib::String::UTF8);
        revision->setDescription("LMP_LEVELS_REVISION");
        revision->setText("7");
        tag->addFrame(revision);
        if (!file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v3))
            return fail(QStringLiteral("Could not save audio levels."));
    }
    {
        TagLib::MPEG::File check(name.constData(), false);
        auto *tag = check.ID3v2Tag(false);
        if (!tag || !TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_SAMPLE_PEAK") ||
            !TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "LMP_RMS_AMPLITUDE"))
            return fail(QStringLiteral("Audio level verification failed."));
    }
    if (!currentAudioLevels(staged.fileName())) return fail(QStringLiteral("Audio revision verification failed."));
    const QFileInfo current(path);
    if (cancelled(cancel) || current.isSymLink() || current.size() != original.size() ||
        current.lastModified() != original.lastModified())
        return fail(QStringLiteral("Cancelled or original file changed."));
    if (!QFile::setPermissions(staged.fileName(), original.permissions()) &&
        QFileInfo(staged.fileName()).permissions() != original.permissions())
        return fail(QStringLiteral("Could not preserve file permissions."));
    if (std::rename(name.constData(), QFile::encodeName(path).constData()) != 0)
        return fail(QStringLiteral("Could not replace audio metadata."));
    return true;
}

bool syncSourceIsMusic(const QString &path)
{
    if (!isAudioPath(path)) return false;
    const QString extension = QFileInfo(path).suffix().toLower();
    if (extension != QLatin1String("mp4") && extension != QLatin1String("m4a")
        && extension != QLatin1String("asf") && extension != QLatin1String("wma")) return true;
    if (!gst_is_initialized()) gst_init(nullptr, nullptr);
    GstDiscoverer *discoverer = gst_discoverer_new(3 * GST_SECOND, nullptr);
    if (!discoverer) return false;
    const auto uri = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toEncoded();
    GstDiscovererInfo *info = gst_discoverer_discover_uri(discoverer, uri.constData(), nullptr);
    bool music = false;
    if (info && gst_discoverer_info_get_result(info) == GST_DISCOVERER_OK) {
        GList *audio = gst_discoverer_info_get_audio_streams(info);
        GList *video = gst_discoverer_info_get_video_streams(info);
        music = audio != nullptr;
        for (const GList *stream = video; stream; stream = stream->next) {
            if (!gst_discoverer_video_info_is_image(GST_DISCOVERER_VIDEO_INFO(stream->data))) music = false;
        }
        gst_discoverer_stream_info_list_free(audio);
        gst_discoverer_stream_info_list_free(video);
    }
    const bool conclusive = info && gst_discoverer_info_get_result(info) == GST_DISCOVERER_OK;
    if (info) gst_discoverer_info_unref(info);
    g_object_unref(discoverer);
    if (conclusive && music) return true;
    // Independently inspect container streams when GStreamer cannot classify
    // WMA/MP4 or mistakes embedded artwork for a moving video stream.
    QProcess probe;
    probe.start(QStringLiteral("ffprobe"), {QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-show_entries"), QStringLiteral("stream=codec_type:stream_disposition=attached_pic"),
        QStringLiteral("-of"), QStringLiteral("json"), QFileInfo(path).absoluteFilePath()});
    if (!probe.waitForStarted(1000) || !probe.waitForFinished(5000)) {
        probe.kill();
        probe.waitForFinished(1000);
        return music;
    }
    if (probe.exitStatus() != QProcess::NormalExit || probe.exitCode() != 0) return music;
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(probe.readAllStandardOutput(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) return music;
    bool audio = false;
    for (const auto &value : doc.object().value(QStringLiteral("streams")).toArray()) {
        const auto stream = value.toObject();
        const auto type = stream.value(QStringLiteral("codec_type")).toString();
        if (type == QLatin1String("audio")) audio = true;
        if (type == QLatin1String("video") &&
            stream.value(QStringLiteral("disposition")).toObject().value(QStringLiteral("attached_pic")).toInt() != 1)
            return false;
    }
    return audio;
}

SyncReport executeSyncPlan(const QString &deviceRoot,
                           const SyncPlan &plan,
                           const std::function<void(const SyncProgress &)> &progress,
                           std::atomic<bool> *cancel)
{
    SyncReport report;
    report.partnershipId = plan.partnershipId;
    auto logOutcome = qScopeGuard([&] {
        qInfo() << "SYNC result" << deviceRoot << "copied" << report.copied << "unchanged" << report.unchanged
                << "removed" << report.removed << "errors" << report.errors << "cancelled" << report.cancelled
                << report.fatalError;
        if (!report.fatalError.isEmpty()) qWarning() << "SYNC failed" << deviceRoot << report.fatalError;
        for (const auto &notice : report.notices) qInfo() << "SYNC notice" << notice;
    });
    qInfo() << "SYNC start" << deviceRoot << "copies" << plan.copies.size() << "unchanged" << plan.unchanged.size()
            << "removals" << plan.removals.size() << "artwork" << plan.artwork.size();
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

    QElapsedTimer validationTimer;
    validationTimer.start();
    // Cache only during the read-only baseline scan. All mutation paths
    // continue to resolve and validate their destination independently.
    const QString scanRoot = QFileInfo(deviceRoot).canonicalFilePath();
    const auto mount = plan.expectedMount ? plan.expectedMount : currentMountId(scanRoot);
    auto attached = [&] {
        if (mount && currentMountId(deviceRoot) == mount) return true;
        report.fatalError = QStringLiteral("Device disconnected or replaced.");
        return false;
    };
    if (!attached()) return report;
    // Pin the root and cache encoded parent prefixes only. The kernel checks
    // the entire walk atomically for each leaf, even after a parent rename.
    int rootFd = ::open(QFile::encodeName(scanRoot).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC);
    auto closeRoot = qScopeGuard([&] { if (rootFd >= 0) ::close(rootFd); });
    if (rootFd < 0) { report.fatalError = QStringLiteral("Cannot open device root."); return report; }
    struct statx pinned {};
    if (::statx(rootFd, "", AT_EMPTY_PATH, STATX_MNT_ID, &pinned) || pinned.stx_mnt_id != mount) {
        report.fatalError = QStringLiteral("Device changed before validation.");
        return report;
    }
    QHash<QString, QByteArray> prefixes;
    QHash<QString, qint64> lengths;
    auto baselineFilePresent = [&](const ManifestTrack &track) {
        const auto &relative = track.relativePath;
        if (relative.isEmpty() || relative.startsWith(QLatin1String("..")) ||
            QDir::isAbsolutePath(relative) || relative.contains(QChar::Null) ||
            QDir::cleanPath(relative) != relative) return false;
        const int start = relative.lastIndexOf(QLatin1Char('/')) + 1;
        const QString parent = relative.left(start);
        auto prefix = prefixes.find(parent);
        if (prefix == prefixes.end()) prefix = prefixes.insert(parent, QFile::encodeName(parent));
        const auto path = *prefix + QFile::encodeName(relative.mid(start));
        struct open_how how {};
        how.flags = O_PATH | O_CLOEXEC;
        how.resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV;
        const int fd = ::syscall(SYS_openat2, rootFd, path.constData(), &how, sizeof(how));
        if (fd < 0) {
            if (errno != ENOENT && errno != ENOTDIR)
                report.fatalError = QStringLiteral("Cannot safely validate %1").arg(relative);
            return false;
        }
        struct stat st {};
        const bool ok = !::fstat(fd, &st) && S_ISREG(st.st_mode);
        ::close(fd);
        if (ok) lengths.insert(relative, st.st_size);
        if (track.destinationBytes > 0) return ok && st.st_size == track.destinationBytes;
        return ok && (track.sizeBytes <= 0 || st.st_size > 0)
            && (track.compressionKbps || track.metadataRevision || !track.sizeBytes || track.sizeBytes == st.st_size);
    };
    int checked = 0;
    const int count = int(plan.baseline.tracks.size());
    QHash<QString, bool> baselinePresence;
    QHash<QString, ManifestTrack> saved;
    for (const ManifestTrack &track : plan.baseline.tracks) {
        if (cancelled(cancel)) { report.cancelled = true; return report; }
        bool present = baselinePresence.value(track.relativePath, false);
        if (!baselinePresence.contains(track.relativePath)) {
            present = baselineFilePresent(track);
            if (!report.fatalError.isEmpty()) return report;
            baselinePresence.insert(track.relativePath, present);
        }
        ++checked;
        if (progress && (checked == 1 || checked % 64 == 0 || checked == count))
            progress({QStringLiteral("Validating unchanged tracks"), track.relativePath, checked, count,
                      0, 0, int(25LL * checked / count)});
        if (present) {
            saved.insert(track.libraryKey, track);
        }
    }

    if (scanRoot.isEmpty() || QFileInfo(deviceRoot).canonicalFilePath() != scanRoot) {
        report.fatalError = QStringLiteral("Device root changed during validation.");
        return report;
    }
    ::close(rootFd);
    rootFd = -1;
    if (cancelled(cancel)) { report.cancelled = true; return report; }
    if (!attached()) return report;
    qInfo() << "SYNC baseline validation ms" << validationTimer.elapsed() << "entries" << baselinePresence.size();
    validationTimer.restart();

    const QString journalPath = QDir(deviceRoot).filePath(QStringLiteral(".LMPSync.journal"));
    const QString markerPath = QDir(deviceRoot).filePath(QStringLiteral(".LMPSync.pending"));
    const bool transaction = !plan.copies.isEmpty() || !plan.removals.isEmpty()
        || saved.size() != plan.baseline.tracks.size() || plan.baseline.partnershipId.isEmpty()
        || QFileInfo::exists(markerPath) || QFileInfo::exists(journalPath)
        || std::any_of(plan.unchanged.cbegin(), plan.unchanged.cend(), [&](const auto &item) {
            return !baselinePresence.value(item.relativePath);
        });
    if (transaction) {
        // Consolidate a recovered baseline before starting a new transaction.
        if (QFileInfo::exists(markerPath) || plan.baseline.partnershipId.isEmpty()) {
            Manifest baseline = plan.baseline;
            baseline.partnershipId = plan.partnershipId;
            baseline.deviceName = plan.deviceName;
            const QString name = plan.relationshipFile.isEmpty() ? QStringLiteral("WMPInfo.xml") : plan.relationshipFile;
            if (!writeManifest(deviceRoot, baseline, &report.fatalError, name)) return report;
        }
        if (QFileInfo::exists(journalPath) && !QFile::remove(journalPath)) {
            report.fatalError = QStringLiteral("Could not clear previous sync journal.");
            return report;
        }
        { QFile journal(journalPath);
          if (!journal.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
              report.fatalError = journal.errorString(); return report;
          }
        }
        if (!markManifestPending(deviceRoot, &report.fatalError)) return report;
    }
    qInfo() << "SYNC journal setup ms" << validationTimer.restart();
    QElapsedTimer phaseTimer;
    phaseTimer.start();
    QString lastPhase;
    int total = plan.removals.size() + plan.copies.size() + plan.artwork.size() + plan.playlists.size() + 1;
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
        tick.percent = 25 + static_cast<int>((qint64(completed) * 75) / tick.total);
        if (lastPhase != phase) {
            if (!lastPhase.isEmpty()) qInfo() << "SYNC phase ms" << lastPhase << phaseTimer.restart();
            lastPhase = phase;
        }

        if (progress) {
            progress(tick);
        }
    };

    bool stop = false;
    QSet<QString> removedPaths;
    auto remove = [&](const PlannedRemoval &removal) {
        if (!attached() || cancelled(cancel)) { stop = true; return; }
        removedPaths.insert(QDir::cleanPath(removal.relativePath).toCaseFolded());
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
            const auto found = saved.find(removal.libraryKey);
            if (found != saved.end() && found->relativePath.compare(removal.relativePath, Qt::CaseInsensitive) == 0)
                saved.erase(found);
        } else if (QFile::remove(full)) {
            item.status = SyncStatus::Removed;
            item.message = syncStatusText(SyncStatus::Removed);
            report.removed++;
            const auto found = saved.find(removal.libraryKey);
            if (found != saved.end() && found->relativePath.compare(removal.relativePath, Qt::CaseInsensitive) == 0)
                saved.erase(found);
            pruneEmptyParents(deviceRoot, full);
        } else {
            item.status = SyncStatus::Error;
            item.message = QStringLiteral("Could not remove %1.").arg(removal.relativePath);
            report.errors++;
        }
        report.items.append(item);
        ++completed;
        emitProgress(QStringLiteral("Removing"), removal.relativePath);
    };
    QSet<QString> replacing;
    for (const auto &copy : plan.copies) replacing.insert(copy.libraryKey);
    QList<PlannedRemoval> deferred;
    for (const auto &removal : plan.removals) {
        if (cancelled(cancel)) {
            stop = true;
            report.cancelled = true;
            break;
        }
        if (replacing.contains(removal.libraryKey)) deferred.append(removal);
        else remove(removal);
    }

    qInfo() << "SYNC removals ms" << validationTimer.restart();
    if (storageAvailableBytes(deviceRoot) < plan.reservedBytes && !deferred.isEmpty()) {
        qInfo() << "SYNC reclaiming deferred removals" << deferred.size()
                << "available" << storageAvailableBytes(deviceRoot) << "reserve" << plan.reservedBytes;
        for (const auto &removal : deferred) {
            if (cancelled(cancel)) {
                stop = true;
                report.cancelled = true;
                break;
            }
            remove(removal);
        }
        deferred.clear();
    }
    QHash<QString, QString> pathByKey;
    QList<PlannedCopy> repairs;
    qInfo() << "SYNC unchanged validation started" << plan.unchanged.size()
            << "available" << storageAvailableBytes(deviceRoot) << "reserve" << plan.reservedBytes;
    int unchangedChecked = 0;
    for (const SyncItemResult &kept : plan.unchanged) {
        QString error;
        if (cancelled(cancel)) { stop = true; report.cancelled = true; break; }
        if (!attached()) return report;
        bool present;
        if (!removedPaths.contains(kept.relativePath.toCaseFolded()) && baselinePresence.contains(kept.relativePath)) {
            present = baselinePresence.value(kept.relativePath);
        } else {
            const QString full = resolvedDevicePath(deviceRoot, kept.relativePath, &error);
            present = !full.isEmpty() && QFileInfo(full).isFile();
        }
        if (present) {
            const QString full = resolvedDevicePath(deviceRoot, kept.relativePath, &error);
            if (plan.compressionKbps > 0 && !full.isEmpty() && mp3ExceedsCompression(full, plan.compressionKbps)) {
                present = false;
            } else {
                pathByKey.insert(kept.libraryKey, kept.relativePath);
                report.items.append(kept);
                report.unchanged++;
                ++unchangedChecked;
                if (progress && (unchangedChecked == 1 || unchangedChecked % 64 == 0
                                 || unchangedChecked == plan.unchanged.size())) {
                    emitProgress(QStringLiteral("Checking unchanged tracks"), kept.relativePath);
                }
                continue;
            }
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
        ++unchangedChecked;
        if (progress && (unchangedChecked == 1 || unchangedChecked % 64 == 0
                         || unchangedChecked == plan.unchanged.size())) {
            emitProgress(QStringLiteral("Checking unchanged tracks"), kept.relativePath);
        }
    }
    if (!repairs.isEmpty())
        qInfo() << "SYNC unchanged repairs" << repairs.size() << "compression" << plan.compressionKbps;
    for (const SyncItemResult &item : plan.skipped) {
        if (cancelled(cancel)) break;
        report.items.append(item);
        report.skipped++;
    }

    QList<PlannedCopy> copies = plan.copies;
    copies.append(repairs);
    total += repairs.size();
    struct Prepared {
        std::shared_ptr<QTemporaryFile> file;
        QString error;
        bool ok = false;
        bool sourceVerified = false;
    };
    qInfo() << "SYNC unchanged validation ms" << validationTimer.elapsed();
    const int workers = copies.isEmpty() ? 0 : std::max(1, std::min(3, QThread::idealThreadCount() - 1));
    qInfo() << "SYNC preparation workers" << workers << "USB writers" << 1 << "staging slots" << workers + 1;
    std::deque<std::future<Prepared>> pending;
    qsizetype submitted = 0;
    auto submit = [&]() {
        if (submitted >= copies.size() || cancelled(cancel)) return;
        const auto copy = copies.at(submitted++);
        const QString full = resolvedDevicePath(deviceRoot, copy.relativePath, nullptr);
        const auto prior = saved.constFind(copy.libraryKey);
        const bool legacy = prior != saved.cend() && prior->metadataRevision > 0 && prior->metadataRevision < 7;
        pending.emplace_back(std::async(std::launch::async, [&, copy, full, legacy]() {
            Prepared result;
            if (legacy || full.isEmpty() || cancelled(cancel)) return result;
            if (!QFileInfo::exists(copy.sourcePath) || !syncSourceIsMusic(copy.sourcePath)) return result;
            result.sourceVerified = true;
            result.file = std::make_shared<QTemporaryFile>();
            result.ok = prepareMedia(copy.sourcePath, full, *result.file, cancel, &result.error,
                                     plan.simplifyMp3Tags, plan.compressionKbps, plan.maxFileBytes, false);
            return result;
        }));
    };
    if (workers) emitProgress(QStringLiteral("Preparing tracks"), QString());
    if (!stop) for (int i = 0; i < workers; ++i) submit();
    for (const PlannedCopy &copy : copies) {
        if (stop || cancelled(cancel)) {
            stop = true;
            report.cancelled = true;
            break;
        }
        if (pending.empty()) break;
        if (plan.compressionKbps && pending.front().wait_for(std::chrono::milliseconds(200)) != std::future_status::ready)
            emitProgress(QStringLiteral("Converting tracks"), copy.title);
        Prepared prepared = pending.front().get();
        if (cancelled(cancel)) { report.cancelled = stop = true; break; }
        if (!attached()) return report;
        emitProgress(QStringLiteral("Copying tracks"), copy.title);
        pending.pop_front();
        // Refill before writing: the three preparation slots can run while
        // this single consumer commits the previous staged file to USB.
        submit();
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
        } else if (asfFileIsEncrypted(copy.sourcePath)) {
            item.status = SyncStatus::Error;
            item.message = drmEncryptedTrackMessage();
            report.errors++;
        } else if (!prepared.sourceVerified && !syncSourceIsMusic(copy.sourcePath)) {
            item.status = SyncStatus::Error;
            item.message = QStringLiteral("The source could not be verified as music.");
            report.errors++;
        } else {
            QString copyError;
            bool spaceLimited = false;
            const auto prior = saved.constFind(copy.libraryKey);
            const bool reuseEncoded = prior != saved.cend() && plan.simplifyMp3Tags &&
                prior->metadataRevision > 0 && prior->metadataRevision < 7 &&
                prior->relativePath == copy.relativePath && prior->sourceMtime == copy.sourceMtime &&
                prior->sizeBytes == QFileInfo(copy.sourcePath).size() &&
                prior->compressionKbps == plan.compressionKbps && QFileInfo(full).isFile() &&
                !QFileInfo(full).isSymLink() && QFileInfo(full).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0;
            auto valid = [&] {
                return attached() && resolvedDevicePath(deviceRoot, copy.relativePath, &copyError) == full;
            };
            bool success = false;
            if (reuseEncoded && prior->metadataRevision == 6)
                success = recalculateAudioMetadata(full, cancel, &copyError);
            else if (prepared.file && !reuseEncoded) {
                copyError = prepared.error;
                success = prepared.ok && writePreparedMedia(prepared.file->fileName(), full, &bytesCopied, cancel,
                    &copyError, plan.maxFileBytes, plan.reservedBytes, &spaceLimited, valid);
            } else
                success = copyContents(copy.sourcePath, full, &bytesCopied, cancel, &copyError, plan.simplifyMp3Tags,
                    plan.compressionKbps, plan.maxFileBytes, plan.reservedBytes, &spaceLimited, reuseEncoded, valid);
            if (success) {
                item.status = SyncStatus::Copied;
                item.message = syncStatusText(SyncStatus::Copied);
                report.copied++;
                ManifestTrack track;
                track.libraryKey = copy.libraryKey;
                track.relativePath = copy.relativePath;
                track.destinationBytes = QFileInfo(full).size();
                track.sizeBytes = QFileInfo(copy.sourcePath).size();
                track.sourceMtime = copy.sourceMtime;
                track.compressionKbps = plan.compressionKbps;
                if (plan.simplifyMp3Tags && QFileInfo(copy.relativePath).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0) track.metadataRevision = 7;
                track.playlistName = copy.playlistName;
                track.title = copy.title;
                lengths.remove(track.relativePath);
                saved.insert(track.libraryKey, track);
                if (!attached()) return report;
                if (!appendManifestJournal(deviceRoot, plan.partnershipId, track, &report.fatalError)) {
                    ++report.errors;
                    stop = true;
                }
                pathByKey.insert(copy.libraryKey, copy.relativePath);
            } else if (spaceLimited) {
                item.status = SyncStatus::SkippedNoSpace;
                item.message = copyError;
                report.skipped++;
            } else if (copyError == QLatin1String("Sync cancelled.")) {
                item.status = SyncStatus::Error;
                item.message = copyError;
                report.cancelled = true;
                stop = true;
                report.errors++;
            } else {
                item.status = SyncStatus::Error;
                item.message = (copyError.contains(QLatin1String("gst-launch"))
                                || copyError.contains(QLatin1String("failed:")))
                    ? sanitizeSyncError(QString(), copyError) : copyError;
                if (asfFileIsEncrypted(copy.sourcePath)) item.message = drmEncryptedTrackMessage();
                report.errors++;
            }
        }
        report.items.append(item);
        ++completed;
        emitProgress(QStringLiteral("Copying tracks"), copy.title.isEmpty() ? copy.relativePath : copy.title);
        if (stop) {
            break;
        }
    }

    pending.clear(); // Join outstanding preparation before finalizing the device.
    for (const auto &removal : deferred) {
        if (stop || cancelled(cancel)) break;
        const auto replacement = pathByKey.value(removal.libraryKey);
        if (!replacement.isEmpty() && replacement.compare(removal.relativePath, Qt::CaseInsensitive) != 0)
            remove(removal);
    }

    if (!stop) {
        if (!plan.artwork.isEmpty()) emitProgress(QStringLiteral("Synchronizing artwork"), QString());
        for (const PlannedArt &art : plan.artwork) {
            if (!attached()) return report;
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
            QFile current(full);
            const bool unchanged = current.open(QIODevice::ReadOnly) && current.size() == art.jpeg.size()
                && current.readAll() == art.jpeg;
            current.close();
            QSaveFile file(full);
            const bool replacingArt = QFileInfo(full).isFile() && !QFileInfo(full).isSymLink();
            if (!unchanged && !canStageMedia(QFileInfo(full).absolutePath(), art.jpeg.size(), plan.reservedBytes, replacingArt)) {
                ++report.skipped;
            } else if (unchanged || (QDir().mkpath(QFileInfo(full).absolutePath())
                                     && file.open(QIODevice::WriteOnly) && file.write(art.jpeg) == art.jpeg.size() && attached() && file.commit())) {
                ManifestTrack track;
                track.libraryKey = art.libraryKey;
                track.relativePath = art.relativePath;
                track.sizeBytes = art.jpeg.size();
                track.title = QFileInfo(art.relativePath).fileName();
                saved.insert(track.libraryKey, track);
            } else {
                ++report.errors;
            }
            ++completed;
            emitProgress(QStringLiteral("Synchronizing artwork"), art.relativePath);
        }
    }

    QHash<QString, ManifestPlaylist> playlists;
    for (const auto &entry : plan.baseline.playlists) {
        const QString full = resolvedDevicePath(deviceRoot, entry.relativePath, nullptr);
        if (!full.isEmpty() && QFileInfo(full).isFile()) playlists.insert(entry.relativePath.toLower(), entry);
    }
    if (!stop) {
        if (!plan.playlists.isEmpty()) emitProgress(QStringLiteral("Synchronizing playlists"), QString());
        for (const PlannedPlaylist &playlist : plan.playlists) {
            if (!attached()) return report;
            if (cancelled(cancel)) {
                report.cancelled = true;
                stop = true;
                break;
            }
            QStringList srcs;
            for (const QString &key : playlist.libraryKeys) {
                if (cancelled(cancel)) break;
                const auto found = pathByKey.constFind(key);
                if (found != pathByKey.cend()) {
                    srcs.append(deviceMediaSrc(*found));
                }
            }
            QString error;
            if (cancelled(cancel)) { report.cancelled = stop = true; break; }
            const QString full = resolvedDevicePath(deviceRoot, playlist.relativePath, &error);
            if (full.isEmpty()) {
                report.errors++;
            } else {
                const auto bytes = wplDocument(playlist.name, srcs).toUtf8();
                QFile old(full);
                const bool unchanged = old.open(QIODevice::ReadOnly) && old.size() == bytes.size() && old.readAll() == bytes;
                old.close();
                QSaveFile file(full);
                const bool replacingPlaylist = QFileInfo(full).isFile() && !QFileInfo(full).isSymLink();
                if (!unchanged && !canStageMedia(QFileInfo(full).absolutePath(), bytes.size(), plan.reservedBytes, replacingPlaylist)) {
                    ++report.skipped;
                } else if (unchanged || (QDir().mkpath(QFileInfo(full).absolutePath())
                                         && file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && attached() && file.commit())) {
                    ManifestPlaylist savedPlaylist;
                    savedPlaylist.name = playlist.name;
                    savedPlaylist.relativePath = playlist.relativePath;
                    playlists.insert(savedPlaylist.relativePath.toLower(), savedPlaylist);
                } else {
                    report.errors++;
                }
            }
            ++completed;
            emitProgress(QStringLiteral("Synchronizing playlists"), playlist.name);
        }
    }

    if (plan.orderDirectories && !stop) {
        emitProgress(QStringLiteral("Checking playback order"), QString());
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
            if (!attached()) return report;
            if (cancelled(cancel)) { report.cancelled = true; stop = true; break; }
            const QString full = folder.isEmpty() ? QFileInfo(deviceRoot).canonicalFilePath() : resolvedDevicePath(deviceRoot, folder, nullptr);
            if (full.isEmpty()) { ++report.errors; continue; }
            QString orderError;
            if (!orderDirectoryForPlayback(full, byDirectory.value(folder), &orderError)) {
                report.notices.append(orderError);
            }
        }
    }

    // Remove only unowned numbered siblings that are byte-identical to an owned MP3.
    // Never remove a manifest-owned path, a symlink, or a different recording.
    if (!stop && !cancelled(cancel)) {
        QSet<QString> owned;
        for (const auto &track : saved) owned.insert(track.relativePath.toCaseFolded());
        const QRegularExpression numbered(QStringLiteral(" \\([0-9]+\\)$"));
        int duplicates = 0;
        emitProgress(QStringLiteral("Checking duplicate files"), QString());
        QHash<QString, QMultiHash<QString, QString>> index;
        for (const auto &track : saved) {
            if (cancelled(cancel)) break;
            if (!track.relativePath.endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive)) continue;
            const QFileInfo info(track.relativePath);
            index[info.path()].insert(info.completeBaseName().remove(numbered).toCaseFolded(), track.relativePath);
        }
        for (auto it = index.cbegin(); it != index.cend() && !cancelled(cancel); ++it) {
            const auto directory = it.key() == QLatin1String(".") ? scanRoot : resolvedDevicePath(deviceRoot, it.key(), nullptr);
            if (directory.isEmpty()) continue;
            QDirIterator entries(directory, QDir::Files | QDir::NoSymLinks);
            while (!cancelled(cancel) && entries.hasNext()) {
                const auto candidate = entries.nextFileInfo();
                if (!candidate.fileName().endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive)) continue;
                QString stem = candidate.completeBaseName();
                if (!numbered.match(stem).hasMatch()) continue;
                const auto relative = QDir(scanRoot).relativeFilePath(candidate.absoluteFilePath());
                if (owned.contains(relative.toCaseFolded())) continue;
                for (const auto &source : it.value().values(stem.remove(numbered).toCaseFolded())) {
                    if (cancelled(cancel)) break;
                    const auto full = resolvedDevicePath(deviceRoot, source, nullptr);
                    if (full.isEmpty() || resolvedDevicePath(deviceRoot, relative, nullptr) != candidate.absoluteFilePath()) continue;
                    if (!identicalFiles(full, candidate.absoluteFilePath(), cancel) || cancelled(cancel)) continue;
                    if (!attached()) return report;
                    if (resolvedDevicePath(deviceRoot, relative, nullptr) == candidate.absoluteFilePath()
                        && QFile::remove(candidate.absoluteFilePath())) { ++duplicates; ++report.removed; }
                    else { ++report.errors; report.notices.append(QStringLiteral("Could not remove duplicate: %1").arg(relative)); }
                    break;
                }
            }
        }
        if (duplicates) report.notices.append(QStringLiteral("Removed %1 verified identical numbered duplicates.").arg(duplicates));
    }

    if (cancelled(cancel)) report.cancelled = true;
    if (!attached()) return report;

    QStringList flushTargets;
    QSet<QString> flushSeen;
    auto rememberFlush = [&](const QString &path) {
        if (path.isEmpty() || flushSeen.contains(path)) return;
        flushSeen.insert(path);
        flushTargets.append(path);
        const QString parent = QFileInfo(path).absolutePath();
        if (!parent.isEmpty() && parent != scanRoot && !flushSeen.contains(parent)
            && parent.startsWith(scanRoot)) {
            flushSeen.insert(parent);
            flushTargets.append(parent);
        }
    };
    if (!report.cancelled) {
        for (const auto &item : report.items) {
            if (item.status != SyncStatus::Copied) continue;
            rememberFlush(resolvedDevicePath(deviceRoot, item.relativePath, nullptr));
        }
        for (const auto &track : saved) {
            if (!track.libraryKey.startsWith(QLatin1String("lmp:art:"))) continue;
            rememberFlush(resolvedDevicePath(deviceRoot, track.relativePath, nullptr));
        }
        for (auto it = playlists.cbegin(); it != playlists.cend(); ++it) {
            rememberFlush(resolvedDevicePath(deviceRoot, it.value().relativePath, nullptr));
        }
        if (QFileInfo::exists(journalPath)) rememberFlush(journalPath);
    }

    const bool needsFlush = !report.cancelled
        && (report.copied || report.removed || transaction || !plan.artwork.isEmpty() || !plan.playlists.isEmpty()
            || !flushTargets.isEmpty());
    if (needsFlush) {
        total += flushTargets.size() + 1;
        qInfo() << "SYNC flush started" << deviceRoot << "files" << flushTargets.size();
        for (int i = 0; i < flushTargets.size(); ++i) {
            if (cancelled(cancel)) {
                report.cancelled = true;
                break;
            }
            if (!attached()) return report;
            const QString &path = flushTargets.at(i);
            emitProgress(QStringLiteral("Flushing writes"), path);
            const FlushOutcome flushed = flushPathBounded(path, 120000, cancel);
            if (flushed.cancelled) {
                report.cancelled = true;
                break;
            }
            if (!flushed.ok) {
                report.fatalError = flushed.message;
                qWarning() << "SYNC flush failed" << path << flushed.message;
                report.notices.append(flushed.message);
                if (transaction && !QFileInfo::exists(markerPath)) {
                    QString pendingError;
                    markManifestPending(deviceRoot, &pendingError);
                }
                emitProgress(QStringLiteral("Flushing writes"), path);
                return report;
            }
            ++completed;
            emitProgress(QStringLiteral("Flushing writes"), path);
        }
        if (!report.cancelled && report.fatalError.isEmpty()) {
            emitProgress(QStringLiteral("Flushing writes"), scanRoot);
            const FlushOutcome synced = flushDeviceBounded(scanRoot, mount, 120000, cancel);
            if (synced.cancelled) {
                report.cancelled = true;
            } else if (!synced.ok) {
                report.fatalError = synced.message;
                qWarning() << "SYNC flush failed" << scanRoot << synced.message;
                report.notices.append(synced.message);
                if (transaction && !QFileInfo::exists(markerPath)) {
                    QString pendingError;
                    markManifestPending(deviceRoot, &pendingError);
                }
                return report;
            } else {
                ++completed;
            }
        }
        if (report.cancelled || !report.fatalError.isEmpty()) {
            emitProgress(report.cancelled ? QStringLiteral("Cancelled") : QStringLiteral("Flushing writes"), QString());
            return report;
        }
        qInfo() << "SYNC flush complete" << deviceRoot << "files" << flushTargets.size();
    }

    emitProgress(QStringLiteral("Updating manifest"), QString());
    Manifest manifest;
    manifest.version = QStringLiteral("1.0");
    manifest.partnershipId = plan.partnershipId;
    manifest.deviceName = plan.deviceName;
    manifest.playlists = playlists.values();
    manifest.tracks = saved.values();
    std::sort(manifest.tracks.begin(), manifest.tracks.end(), [](const auto &a, const auto &b) {
        return a.relativePath < b.relativePath;
    });
    std::sort(manifest.playlists.begin(), manifest.playlists.end(), [](const auto &a, const auto &b) {
        return a.relativePath < b.relativePath;
    });
    const QString relationship = plan.relationshipFile.isEmpty() ? QStringLiteral("WMPInfo.xml") : plan.relationshipFile;
    QString manifestError;
    if (!attached()) return report;
    if (!writeManifest(deviceRoot, manifest, &manifestError, relationship)) {
        report.errors++;
        if (report.fatalError.isEmpty()) {
            report.fatalError = manifestError;
        }
    } else {
        if (transaction && !QFile::remove(journalPath) && QFileInfo::exists(journalPath)) {
            ++report.errors;
            report.notices.append(QStringLiteral("Could not remove consolidated sync journal."));
        }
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
    if (plan.simplifyMp3Tags && !report.cancelled) {
        qint64 sourceBytes = 0;
        qint64 deviceBytes = 0;
        for (const auto &track : saved) {
            if (track.libraryKey.startsWith(QLatin1String("lmp:art:"))) continue;
            if (cancelled(cancel)) break;
            if (lengths.contains(track.relativePath)) {
                sourceBytes += track.sizeBytes;
                deviceBytes += lengths.value(track.relativePath);
                continue;
            }
            const QString full = resolvedDevicePath(deviceRoot, track.relativePath, nullptr);
            if (full.isEmpty() || !QFileInfo(full).isFile()) continue;
            sourceBytes += track.sizeBytes;
            deviceBytes += QFileInfo(full).size();
        }
        report.notices.append(QStringLiteral("USB compatibility report: %1 copied, %2 unchanged, %3 skipped, %4 errors. Music source bytes: %5; device bytes: %6; net savings: %7.")
            .arg(report.copied).arg(report.unchanged).arg(report.skipped).arg(report.errors)
            .arg(sourceBytes).arg(deviceBytes).arg(sourceBytes - deviceBytes));
        if (!plan.filesystemNotice.isEmpty()) report.notices.append(plan.filesystemNotice);
    }
    report.notices.append(plan.notices);
    for (const auto &item : report.items) {
        if (item.status == SyncStatus::Copied || item.status == SyncStatus::Unchanged || item.status == SyncStatus::Removed) continue;
        report.notices.append(QStringLiteral("%1 — %2: %3")
            .arg(item.title.isEmpty() ? item.relativePath : item.title,
                 syncStatusText(item.status),
                 item.status == SyncStatus::Error
                     && (item.message.contains(QLatin1String("gst-launch")) || item.message.contains(QLatin1Char('\n')))
                     ? sanitizeSyncError(QString(), item.message) : item.message));
    }
    if (!report.cancelled && report.fatalError.isEmpty()
        && (report.copied || report.removed || transaction || !plan.artwork.isEmpty() || !plan.playlists.isEmpty())) {
        const QString manifestPath = resolvedDevicePath(deviceRoot, relationship, nullptr);
        if (!manifestPath.isEmpty()) {
            emitProgress(QStringLiteral("Flushing writes"), manifestPath);
            const FlushOutcome flushed = flushPathBounded(manifestPath, 120000, cancel);
            if (flushed.cancelled) {
                report.cancelled = true;
            } else if (!flushed.ok) {
                report.fatalError = flushed.message;
                qWarning() << "SYNC flush failed" << manifestPath << flushed.message;
                report.notices.append(flushed.message);
            }
        }
        if (!report.cancelled && report.fatalError.isEmpty()) {
            const FlushOutcome synced = flushDeviceBounded(scanRoot, mount, 120000, cancel);
            if (synced.cancelled) report.cancelled = true;
            else if (!synced.ok) {
                report.fatalError = synced.message;
                qWarning() << "SYNC flush failed" << scanRoot << synced.message;
                report.notices.append(synced.message);
            }
        }
        if (!report.fatalError.isEmpty() && !QFileInfo::exists(markerPath)) {
            QString pendingError;
            if (!markManifestPending(deviceRoot, &pendingError) && !pendingError.isEmpty()) {
                report.notices.append(pendingError);
            } else {
                qInfo() << "MANIFEST pending after flush failure" << deviceRoot;
            }
        }
    }
    emitProgress(QStringLiteral("Releasing device resources"), QString());
    if (!report.cancelled && report.fatalError.isEmpty()) completed = total;
    emitProgress(report.cancelled ? QStringLiteral("Cancelled") : QStringLiteral("Done"), QString());
    return report;
}

} // namespace lmp
