// SPDX-License-Identifier: GPL-3.0-or-later

#include "CoverArt.h"
#include "MediaLibrary.h"
#include "Metadata.h"
#include "CdRip.h"
#include "Session.h"
#include "Database.h"
#include "Settings.h"
#include "Dlna.h"
#include "StreamServer.h"
#include "DeviceProbe.h"
#include "UsbReformat.h"
#include "Manifest.h"
#include "Naming.h"
#include "Paths.h"
#include "PlaylistResolve.h"
#include "Playlists.h"
#include "Volume.h"
#include "PlaybackEngine.h"

#include <QImage>
#include <QSignalSpy>

#include <gst/gst.h>
#include "Scanner.h"
#include "Search.h"
#include "SyncExecute.h"
#include "SyncLog.h"
#include "AudioLevels.h"
#include <limits>
#include "SyncPlan.h"
#include "TagReader.h"
#include "Vehicle.h"
#include "Visualizer.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QHostAddress>
#include <QTcpSocket>
#include <QTcpServer>
#include <QDir>
#include <QFile>
#include <QDateTime>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <QUrlQuery>
#include <QtTest>

#include <textidentificationframe.h>
#include <wavfile.h>
#include <mpegfile.h>
#include <mpegheader.h>

#include <QStringEncoder>
#include <QScopeGuard>
#include <QThread>
#include <atomic>
#include <chrono>
#include <future>

class TestAudioLevels : public QObject {
    Q_OBJECT
private slots:
    void knownSignals()
    {
        for (float amplitude : {0.0f, 0.5f, 1.0f, 1.25f}) {
            lmp::AudioLevels constant, sine;
            for (int i = 0; i < 1024; ++i) {
                QVERIFY(constant.add(amplitude));
                QVERIFY(sine.add(float(amplitude * std::sin(2.0 * std::acos(-1.0) * i / 1024))));
            }
            double peak = -1, rms = -1;
            QVERIFY(constant.result(peak, rms));
            QCOMPARE(peak, double(amplitude));
            QCOMPARE(rms, double(amplitude));
            QVERIFY(sine.result(peak, rms));
            QCOMPARE(peak, double(amplitude));
            QVERIFY(std::abs(rms - amplitude / std::sqrt(2.0)) < 1e-7);
        }
    }
    void rejectsInvalidSamplesAndKeepsNegativeOvershoot()
    {
        lmp::AudioLevels levels;
        double peak = 0, rms = 0;
        QVERIFY(!levels.result(peak, rms));
        QVERIFY(!levels.add(std::numeric_limits<float>::infinity()));
        QVERIFY(!levels.add(std::numeric_limits<float>::quiet_NaN()));
        QVERIFY(levels.add(-1.25f));
        QVERIFY(levels.add(0.0f));
        QVERIFY(levels.result(peak, rms));
        QCOMPARE(peak, 1.25);
        QVERIFY(std::abs(rms - 1.25 / std::sqrt(2.0)) < 1e-7);
    }
};

class TestNaming : public QObject {
    Q_OBJECT
private slots:
    void replacesInvalidCharacters()
    {
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("AC/DC")), QStringLiteral("AC_DC"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("A:B*C?")), QStringLiteral("A_B_C_"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("Quote\"Here")), QStringLiteral("Quote_Here"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("A\x01""B")), QStringLiteral("A_B"));
    }

    void stripsTrailingDotsAndSpaces()
    {
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("Album.")), QStringLiteral("Album"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("Hello ")), QStringLiteral("Hello"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("...")), QString());
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("   ")), QString());
    }

    void rewritesDotDotAndReservedNames()
    {
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("..")), QStringLiteral(".._"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral(".")), QStringLiteral("._"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("CON")), QStringLiteral("CON_"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("com1")), QStringLiteral("com1_"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("LPT9")), QStringLiteral("LPT9_"));
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("COM10")), QStringLiteral("COM10"));
    }

    void keepsUnicode()
    {
        QCOMPARE(lmp::sanitizeComponent(QStringLiteral("Björk")), QStringLiteral("Björk"));
    }

    void laysOutAlbumArtistAlbumAndTrack()
    {
        lmp::TrackMeta meta;
        meta.albumArtist = QStringLiteral("Album Artist");
        meta.artist = QStringLiteral("Track Artist");
        meta.album = QStringLiteral("The Album");
        meta.title = QStringLiteral("Song");
        meta.trackNumber = 3;
        meta.extension = QStringLiteral("mp3");
        QSet<QString> used;
        QCOMPARE(lmp::assignTrackRelativePath(meta, used),
                 QStringLiteral("Music/Album Artist/The Album/03 Song.mp3"));
    }

    void fallsBackWhenTagsAreMissing()
    {
        lmp::TrackMeta meta;
        meta.artist = QStringLiteral("Singer");
        meta.title = QStringLiteral("Only");
        meta.extension = QStringLiteral(".flac");
        QSet<QString> used;
        QCOMPARE(lmp::assignTrackRelativePath(meta, used),
                 QStringLiteral("Music/Singer/Unknown Album/Only.flac"));

        lmp::TrackMeta empty;
        empty.extension = QStringLiteral("wav");
        empty.sourcePath = QStringLiteral("/library/My File.wav");
        used.clear();
        QCOMPARE(lmp::assignTrackRelativePath(empty, used),
                 QStringLiteral("Music/Unknown Artist/Unknown Album/My File.wav"));
    }

    void numbersCollidingNames()
    {
        lmp::TrackMeta first;
        first.title = QStringLiteral("Song");
        first.album = QStringLiteral("Album");
        first.artist = QStringLiteral("Artist");
        first.trackNumber = 1;
        first.extension = QStringLiteral("mp3");
        lmp::TrackMeta second = first;
        QSet<QString> used;
        const QString a = lmp::assignTrackRelativePath(first, used);
        const QString b = lmp::assignTrackRelativePath(second, used);
        QCOMPARE(a, QStringLiteral("Music/Artist/Album/01 Song.mp3"));
        QCOMPARE(b, QStringLiteral("Music/Artist/Album/01 Song (2).mp3"));
    }

    void avoidsBlockedPaths()
    {
        lmp::TrackMeta meta;
        meta.title = QStringLiteral("Song");
        meta.album = QStringLiteral("Album");
        meta.artist = QStringLiteral("Artist");
        meta.trackNumber = 1;
        meta.extension = QStringLiteral("mp3");
        QSet<QString> used;
        used.insert(QStringLiteral("music/artist/album/01 song.mp3"));
        QCOMPARE(lmp::assignTrackRelativePath(meta, used),
                 QStringLiteral("Music/Artist/Album/01 Song (2).mp3"));
    }
};

class TestPlaylists : public QObject {
    Q_OBJECT
private slots:
    void wplDocumentMatchesFormat()
    {
        const QString xml = lmp::wplDocument(QStringLiteral("Road"),
                                             {QStringLiteral("..\\Music\\Artist\\Album\\01 Song.mp3")});
        QCOMPARE(xml, QStringLiteral(
                     "<?wpl version=\"1.0\"?>\n"
                     "<smil>\n"
                     "    <head>\n"
                     "        <meta name=\"Generator\" content=\"Linux Media Player -- 1.0\"/>\n"
                     "        <meta name=\"ItemCount\" content=\"1\"/>\n"
                     "        <author/>\n"
                     "        <title>Road</title>\n"
                     "    </head>\n"
                     "    <body>\n"
                     "        <seq>\n"
                     "            <media src=\"..\\Music\\Artist\\Album\\01 Song.mp3\"/>\n"
                     "        </seq>\n"
                     "    </body>\n"
                     "</smil>\n"));
    }

    void wplEscapesAndRoundTrips()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString mediaDir = dir.path() + QStringLiteral("/Music/A & B");
        QVERIFY(QDir().mkpath(mediaDir));
        const QString song = mediaDir + QStringLiteral("/01 Song.mp3");
        QFile file(song);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
        file.close();
        const QString playlistDir = dir.path() + QStringLiteral("/Playlists");
        QVERIFY(QDir().mkpath(playlistDir));
        const QString wpl = playlistDir + QStringLiteral("/Mix.wpl");
        QString error;
        QVERIFY(lmp::writeWplFile(wpl, QStringLiteral("A & B"),
                                  {QStringLiteral("..\\Music\\A & B\\01 Song.mp3")}, &error));
        const lmp::PlaylistDocument doc = lmp::readPlaylistFile(wpl);
        QCOMPARE(doc.error, QString());
        QCOMPARE(doc.name, QStringLiteral("A & B"));
        QCOMPARE(doc.entries.size(), 1);
        QCOMPARE(QFileInfo(doc.entries.first().path).absoluteFilePath(), QFileInfo(song).absoluteFilePath());
    }

    void readsUtf16M3u()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString song = dir.path() + QStringLiteral("/song.mp3");
        QFile audio(song);
        QVERIFY(audio.open(QIODevice::WriteOnly));
        audio.write("x");
        audio.close();
        const QString text = QStringLiteral("#EXTM3U\n#EXTINF:4,Artist - Title\nsong.mp3\n");
        QStringEncoder encoder(QStringEncoder::Utf16LE);
        QByteArray bytes("\xff\xfe", 2);
        bytes.append(encoder(text));
        const QString m3u = dir.path() + QStringLiteral("/list.m3u");
        QFile file(m3u);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes);
        file.close();
        const lmp::PlaylistDocument doc = lmp::readPlaylistFile(m3u);
        QCOMPARE(doc.entries.size(), 1);
        QCOMPARE(doc.entries.first().title, QStringLiteral("Artist - Title"));
        QCOMPARE(doc.entries.first().durationSeconds, 4);
        QCOMPARE(QFileInfo(doc.entries.first().path).absoluteFilePath(), QFileInfo(song).absoluteFilePath());
    }
};

class TestSync : public QObject {
    Q_OBJECT
private slots:
    void journalRecoveryAndReplacement()
    {
        QTemporaryDir device;
        lmp::Manifest manifest;
        manifest.partnershipId = QStringLiteral("recover");
        QString error;
        QVERIFY(lmp::writeManifest(device.path(), manifest, &error));
        lmp::ManifestTrack track;
        track.libraryKey = QStringLiteral("key");
        track.relativePath = QStringLiteral("song.mp3");
        track.destinationBytes = 20;
        writeBytes(device.filePath(track.relativePath), 20);
        QVERIFY(lmp::markManifestPending(device.path(), &error));
        QVERIFY(lmp::appendManifestJournal(device.path(), manifest.partnershipId, track, &error));
        QFile journal(device.filePath(QStringLiteral(".LMPSync.journal")));
        QVERIFY(journal.open(QIODevice::Append));
        journal.write("{\"partial");
        journal.close();
        const auto recovered = lmp::readManifest(device.path());
        QVERIFY2(recovered.error.isEmpty(), qPrintable(recovered.error));
        QCOMPARE(recovered.manifest.tracks.size(), 1);
        QCOMPARE(recovered.manifest.tracks.first().destinationBytes, qint64(20));
        lmp::SyncPlan plan;
        plan.baseline = recovered.manifest;
        plan.partnershipId = manifest.partnershipId;
        plan.expectedMount = lmp::currentMountId(device.path()) + 1;
        const auto before = readAll(journal.fileName());
        QVERIFY(!lmp::executeSyncPlan(device.path(), plan, {}, nullptr).fatalError.isEmpty());
        QCOMPARE(readAll(journal.fileName()), before);
        plan.expectedMount = lmp::currentMountId(device.path());
        QVERIFY(lmp::executeSyncPlan(device.path(), plan, {}, nullptr).fatalError.isEmpty());
        QVERIFY(!journal.exists());
        QCOMPARE(lmp::readManifest(device.path()).manifest.tracks.size(), 1);
    }

    void discoveryAndMountIdentity()
    {
        lmp::invalidateDevices();
        const auto busy = QStringLiteral("org.freedesktop.UDisks2.Error.DeviceBusy");
        QVERIFY(lmp::canOfferForceUnmount(busy, false, false));
        QVERIFY(!lmp::canOfferForceUnmount(busy, true, false));
        QVERIFY(!lmp::canOfferForceUnmount(busy, false, true));
        QVERIFY(!lmp::canOfferForceUnmount(QStringLiteral("Permission denied"), false, false));
        const auto before = lmp::discoveryStats();
        std::vector<std::future<QList<lmp::VolumeInfo>>> calls;
        for (int i = 0; i < 12; ++i)
            calls.push_back(std::async(std::launch::async, lmp::probeVolumes));
        for (auto &call : calls) call.get();
        const auto after = lmp::discoveryStats();
        QCOMPARE(after.executions - before.executions, quint64(1));
        QCOMPARE(after.hits - before.hits, quint64(11));
        lmp::invalidateDevices();
        lmp::probeVolumes();
        QCOMPARE(lmp::discoveryStats().executions, after.executions + 1);
        QTemporaryDir dir;
        const auto id = lmp::currentMountId(dir.path());
        QVERIFY(id);
        QVERIFY(!lmp::flushDevice(dir.path(), id + 1));
        QVERIFY(dir.remove());
        QCOMPARE(lmp::currentMountId(dir.path()), quint64(0));
    }

    void boundedFlushReportsProgressAndHonorsCancel()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("track.mp3"));
        QFile out(file);
        QVERIFY(out.open(QIODevice::WriteOnly));
        QCOMPARE(out.write("audio"), 5);
        out.close();
        const auto flushed = lmp::flushPathBounded(file, 5000, nullptr);
        QVERIFY2(flushed.ok, qPrintable(flushed.message));
        const auto missing = lmp::flushPathBounded(dir.filePath(QStringLiteral("missing.mp3")), 5000, nullptr);
        QVERIFY(!missing.ok);
        QVERIFY(missing.message.contains(QStringLiteral("missing.mp3")));
        QVERIFY(missing.sysError != 0);

        lmp::setFlushStallForTest(400);
        std::atomic<bool> cancel{false};
        auto future = std::async(std::launch::async, [&] {
            return lmp::flushPathBounded(file, 5000, &cancel);
        });
        QThread::msleep(50);
        cancel.store(true);
        const auto cancelled = future.get();
        lmp::setFlushStallForTest(0);
        QVERIFY(cancelled.cancelled);
        QVERIFY(cancelled.message.contains(QStringLiteral("cancelled"), Qt::CaseInsensitive));

        lmp::setFlushStallForTest(400);
        const auto timedOut = lmp::flushDeviceBounded(dir.path(), lmp::currentMountId(dir.path()), 50, nullptr);
        lmp::setFlushStallForTest(0);
        QVERIFY(timedOut.timedOut);
        QVERIFY(timedOut.message.contains(QStringLiteral("Timed out")));
    }

    void syncFlushesBeforeManifestCommit()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        const QString song = library.filePath(QStringLiteral("song.mp3"));
        writeBytes(song, 8192);
        lmp::TrackMeta track;
        track.libraryKey = song;
        track.sourcePath = song;
        track.title = QStringLiteral("Song");
        track.extension = QStringLiteral("mp3");
        track.sizeBytes = 8192;
        track.sourceMtime = QFileInfo(song).lastModified().toSecsSinceEpoch();
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("flush-order");
        const auto plan = lmp::buildSyncPlan({track}, {}, options);
        QStringList phases;
        const auto report = lmp::executeSyncPlan(device.path(), plan, [&](const lmp::SyncProgress &tick) {
            phases.append(tick.phase);
        }, nullptr);
        QVERIFY2(report.fatalError.isEmpty(), qPrintable(report.fatalError));
        const int flushAt = phases.indexOf(QStringLiteral("Flushing writes"));
        const int manifestAt = phases.indexOf(QStringLiteral("Updating manifest"));
        QVERIFY(flushAt >= 0);
        QVERIFY(manifestAt >= 0);
        QVERIFY(flushAt < manifestAt);
        QVERIFY(QFileInfo::exists(device.filePath(QStringLiteral("WMPInfo.xml")))
                || QFileInfo::exists(device.filePath(QStringLiteral(".LMPSync.xml"))));
    }

    void benchmarkUnchangedAndCancel()
    {
        QTemporaryDir device;
        lmp::SyncPlan plan;
        plan.partnershipId = plan.baseline.partnershipId = QStringLiteral("bench");
        for (int i = 0; i < 10000; ++i) {
            const QString dir = QStringLiteral("Music/%1").arg(i/16);
            if (!(i % 16)) QVERIFY(QDir(device.path()).mkpath(dir));
            lmp::ManifestTrack entry;
            entry.libraryKey = QString::number(i);
            entry.relativePath = dir + QLatin1Char('/') + entry.libraryKey + QStringLiteral(".mp3");
            entry.sizeBytes = 8;
            writeBytes(device.filePath(entry.relativePath), 8);
            plan.baseline.tracks.append(entry);
            lmp::SyncItemResult item;
            item.libraryKey = entry.libraryKey;
            item.relativePath = entry.relativePath;
            item.status = lmp::SyncStatus::Unchanged;
            plan.unchanged.append(item);
        }
        QString error;
        QVERIFY(lmp::writeManifest(device.path(), plan.baseline, &error, QStringLiteral("WMPInfo.xml")));
        QElapsedTimer timer;
        timer.start();
        qint64 validation = -1;
        const auto result = lmp::executeSyncPlan(device.path(), plan, [&](const auto &tick) {
            if (tick.total == 10000 && tick.completed == tick.total) validation = timer.elapsed();
        }, nullptr);
        qInfo() << "BENCH 10000 validation ms" << validation << "total ms" << timer.elapsed();
        QVERIFY(validation >= 0 && validation < 10000);
        QVERIFY2(result.fatalError.isEmpty(), qPrintable(result.fatalError));
        QCOMPARE(result.unchanged, 10000);
        QCOMPARE(result.copied, 0);
        std::atomic<bool> cancel{false};
        auto stopped = lmp::executeSyncPlan(device.path(), plan, [&](const auto &) {
            timer.restart();
            cancel.store(true);
        }, &cancel);
        QVERIFY(stopped.cancelled && timer.elapsed() < 1000);
        QVERIFY(!QFile::exists(device.filePath(QStringLiteral(".LMPSync.pending"))));
        const auto folder = device.filePath(QStringLiteral("Music/0"));
        const auto moved = folder + QStringLiteral(".old");
        bool swapped = false;
        const auto unsafe = lmp::executeSyncPlan(device.path(), plan, [&](const auto &) {
            if (!swapped) swapped = QDir().rename(folder, moved) && QFile::link(moved, folder);
        }, nullptr);
        QVERIFY(swapped && !unsafe.fatalError.isEmpty());
    }

    void truncatedDestinationIsRepaired()
    {
        QTemporaryDir library, device;
        const auto source = library.filePath(QStringLiteral("sample.mp3"));
        writeBytes(source, 8192);
        const auto track = meta(source, 8192);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("repair");
        const auto first = lmp::buildSyncPlan({track}, {}, options);
        QCOMPARE(lmp::executeSyncPlan(device.path(), first, {}, nullptr).copied, 1);
        const auto target = device.filePath(first.copies.first().relativePath);
        writeBytes(target, 32);
        const auto next = lmp::buildSyncPlan({track}, lmp::readManifest(device.path()).manifest, options);
        QCOMPARE(lmp::executeSyncPlan(device.path(), next, {}, nullptr).copied, 1);
        QCOMPARE(readAll(source), readAll(target));
    }

    void incrementalDuplicateCleanupPreservesMusicAndCounts()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid() && device.isValid());
        const QString source = library.filePath(QStringLiteral("song.mp3"));
        writeBytes(source, 32768);
        const auto track = meta(source, 32768);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("incremental");
        const auto first = lmp::buildSyncPlan({track}, {}, options);
        QCOMPARE(first.copies.size(), 1);
        QCOMPARE(lmp::executeSyncPlan(device.path(), first, {}, nullptr).copied, 1);
        const QString original = device.filePath(first.copies.first().relativePath);
        const QFileInfo info(original);
        const QString duplicate = info.absolutePath() + QLatin1Char('/') + info.completeBaseName() + QStringLiteral(" (2).mp3");
        const QString distinct = info.absolutePath() + QLatin1Char('/') + info.completeBaseName() + QStringLiteral(" (3).mp3");
        QVERIFY(QFile::copy(original, duplicate));
        writeBytes(distinct, 123);
        const auto baseline = lmp::readManifest(device.path());
        QVERIFY(baseline.error.isEmpty());
        const auto next = lmp::buildSyncPlan({track}, baseline.manifest, options);
        QCOMPARE(next.copies.size(), 0);
        QCOMPARE(next.unchanged.size(), 1);
        const auto report = lmp::executeSyncPlan(device.path(), next, {}, nullptr);
        QCOMPARE(report.copied, 0);
        QCOMPARE(report.unchanged, 1);
        QCOMPARE(report.removed, 1);
        QCOMPARE(report.errors, 0);
        QVERIFY(!QFile::exists(duplicate));
        QCOMPARE(readAll(distinct).size(), 123);
        QCOMPARE(readAll(original), readAll(source));
        const auto finalManifest = lmp::readManifest(device.path());
        QVERIFY(finalManifest.error.isEmpty());
        const auto again = lmp::executeSyncPlan(device.path(), lmp::buildSyncPlan({track}, finalManifest.manifest, options), {}, nullptr);
        QCOMPARE(again.copied, 0);
        QCOMPARE(again.unchanged, 1);
        QCOMPARE(again.removed, 0);
        QCOMPARE(again.errors, 0);
    }

    void concurrentJobsCancelIndependently()
    {
        QTemporaryDir library;
        QTemporaryDir first;
        QTemporaryDir second;
        QVERIFY(library.isValid() && first.isValid() && second.isValid());
        const QString source = library.filePath(QStringLiteral("song.mp3"));
        writeBytes(source, 32768);
        const auto track = meta(source, 32768);
        lmp::SyncOptions a;
        a.partnershipId = QStringLiteral("first");
        lmp::SyncOptions b;
        b.partnershipId = QStringLiteral("second");
        std::atomic<bool> cancelA{true};
        std::atomic<bool> cancelB{false};
        auto runA = std::async(std::launch::async, [&] {
            return lmp::executeSyncPlan(first.path(), lmp::buildSyncPlan({track}, {}, a), {}, &cancelA);
        });
        auto runB = std::async(std::launch::async, [&] {
            return lmp::executeSyncPlan(second.path(), lmp::buildSyncPlan({track}, {}, b), {}, &cancelB);
        });
        QVERIFY(runA.get().cancelled);
        const auto report = runB.get();
        QCOMPARE(report.copied, 1);
        QVERIFY(!report.cancelled);
        QCOMPARE(lmp::readManifest(first.path()).manifest.tracks.size(), 0);
        QCOMPARE(lmp::readManifest(second.path()).manifest.tracks.size(), 1);
    }

    void leavesRoomForManifestWhenPlanningAndStagingCopies()
    {
        constexpr qint64 GB = 1000000000;
        QCOMPARE(lmp::manifestReserveBytes(32 * GB), 320000000LL);
        QCOMPARE(lmp::manifestReserveBytes(100 * GB), GB);
        QCOMPARE(lmp::manifestReserveBytes(128 * GB), GB);
        QCOMPARE(lmp::manifestReserveBytes(101), 2);
        QCOMPARE(lmp::manifestReserveBytes(0), 0);

        QTemporaryDir drive;
        QTemporaryDir library;
        QVERIFY(drive.isValid() && library.isValid());
        const QString source = library.filePath(QStringLiteral("song.mp3"));
        writeBytes(source, 32);
        const auto track = meta(source, 32);
        lmp::SyncOptions options;
        options.capacityBytes = 32 * GB;
        auto plan = lmp::buildSyncPlan({track}, {}, options);
        QCOMPARE(plan.budgetBytes, 32 * GB - 320000000LL);
        QCOMPARE(plan.copies.size(), 1);
        // Simulate losing the planned headroom between planning and staging.
        plan.reservedBytes = QStorageInfo(drive.path()).bytesAvailable();
        QVERIFY(plan.reservedBytes > 0);
        const auto report = lmp::executeSyncPlan(drive.path(), plan, {}, nullptr);
        QCOMPARE(report.copied, 0);
        QCOMPARE(report.skipped, 1);
        QCOMPARE(report.items.first().status, lmp::SyncStatus::SkippedNoSpace);
        QVERIFY(lmp::readManifest(drive.path()).error.isEmpty());
        QVERIFY(!QFile::exists(drive.filePath(plan.copies.first().relativePath)));
        QVERIFY(!QFile::exists(drive.filePath(QStringLiteral("Music"))));
    }

    void backsUpManifestLocallyWhenDeviceBackupFails()
    {
        QTemporaryDir drive;
        QTemporaryDir local;
        QVERIFY(drive.isValid() && local.isValid());
        const QString source = drive.filePath(QStringLiteral("WMPInfo.xml"));
        const QString occupied = drive.filePath(QStringLiteral("WMPInfo.xml.rebuild-test"));
        const QString fallback = local.filePath(QStringLiteral("backups/WMPInfo.xml"));
        writeBytes(source, 32);
        writeBytes(occupied, 64);
        QString error;
        QCOMPARE(lmp::backupManifestFile(source, occupied, fallback, &error), fallback);
        QVERIFY(error.isEmpty());
        QCOMPARE(readAll(fallback), readAll(source));
        QCOMPARE(readAll(occupied).size(), 64);
        QVERIFY(lmp::backupManifestFile(source, occupied, fallback, &error).isEmpty());
        QVERIFY(error.contains(QStringLiteral("Device backup")));
        QVERIFY(error.contains(QStringLiteral("Local backup")));
        QCOMPARE(readAll(source).size(), 32);
    }

    void forceReplacesTheOldManifestWithoutDeletingMusic()
    {
        QTemporaryDir drive;
        QVERIFY(drive.isValid());
        const QString music = drive.filePath(QStringLiteral("song.mp3"));
        writeBytes(music, 32);
        lmp::Manifest previous;
        previous.partnershipId = QStringLiteral("old");
        QVERIFY(lmp::writeManifest(drive.path(), previous, nullptr));
        QVERIFY(QFile::setPermissions(drive.filePath(QStringLiteral("WMPInfo.xml")), QFileDevice::ReadOwner));
        lmp::Manifest replacement;
        replacement.partnershipId = QStringLiteral("new");
        QVERIFY(lmp::writeManifest(drive.path(), replacement, nullptr, QStringLiteral("WMPInfo.xml"), false));
        QCOMPARE(lmp::readManifest(drive.path()).manifest.partnershipId, replacement.partnershipId);
        QVERIFY(!QFile::exists(drive.filePath(QStringLiteral("WMPInfo.xml.bak"))));
        QCOMPARE(readAll(music).size(), 32);
    }

    void rebuildsCorruptManifestFromMusic()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid() && device.isValid());
        const QString source = library.filePath(QStringLiteral("song.mp3"));
        writeBytes(source, 32);
        auto track = meta(source, 32);
        track.playlistName = QStringLiteral("Test playlist");
        track.artworkJpeg = QByteArray::fromHex("ffd8ffd9");
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner");
        const auto plan = lmp::buildSyncPlan({track}, {}, options);
        QCOMPARE(lmp::executeSyncPlan(device.path(), plan, {}, nullptr).copied, 1);
        const QString path = device.filePath(plan.copies.first().relativePath);
        QVERIFY(lmp::markManifestPending(device.path(), nullptr));
        QVERIFY(!lmp::readManifest(device.path()).error.isEmpty());
        writeBytes(device.filePath(QStringLiteral("WMPInfo.xml")), 12);
        writeBytes(device.filePath(QStringLiteral("Music/personal.jpg")), 32);
        QVERIFY(!lmp::readManifest(device.path()).error.isEmpty());
        QList<int> progress;
        lmp::Manifest recovered = lmp::reconstructManifest(device.path(), {track}, {}, nullptr, options,
            [&](int percent, const QString &phase) {
                QVERIFY(!phase.isEmpty());
                if (!progress.isEmpty()) QVERIFY(percent >= progress.last());
                progress.append(percent);
            });
        QVERIFY(progress.contains(40));
        QCOMPARE(progress.last(), 95);
        std::atomic<bool> cancel{false};
        const auto interrupted = lmp::reconstructManifest(device.path(), {track}, {}, &cancel, options,
            [&](int percent, const QString &) { if (percent == 40) cancel.store(true); });
        QVERIFY(cancel.load());
        QVERIFY(interrupted.tracks.isEmpty());
        QCOMPARE(recovered.tracks.size(), 3);
        QCOMPARE(recovered.playlists.size(), 1);
        QCOMPARE(recovered.tracks.first().relativePath, plan.copies.first().relativePath);
        QCOMPARE(recovered.tracks.first().libraryKey, track.libraryKey);
        recovered.partnershipId = options.partnershipId;
        QVERIFY(lmp::writeManifest(device.path(), recovered, nullptr));
        QVERIFY(lmp::readManifest(device.path()).error.isEmpty());
        QCOMPARE(readAll(path), readAll(source));
        QVERIFY(QFile::exists(device.filePath(QStringLiteral("Music/personal.jpg"))));
    }

    void buickConvertsWavAndReusesShortenedTrack()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid() && device.isValid());
        const QString source = library.filePath(QStringLiteral("input sound.wav"));
        QByteArray wav("RIFF");
        QDataStream writer(&wav, QIODevice::Append);
        writer.setByteOrder(QDataStream::LittleEndian);
        const QByteArray samples(44100 * 2, char(0));
        writer << quint32(36 + samples.size());
        writer.writeRawData("WAVEfmt ", 8);
        writer << quint32(16) << quint16(1) << quint16(1) << quint32(44100) << quint32(88200)
               << quint16(2) << quint16(16);
        writer.writeRawData("data", 4);
        writer << quint32(samples.size());
        writer.writeRawData(samples.constData(), samples.size());
        QFile file(source);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(wav), wav.size());
        file.close();
        auto track = meta(source, wav.size());
        track.extension = QStringLiteral("wav");
        track.durationMs = 1000;
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("buick");
        options.vehicle = lmp::buickRegal2013Profile();
        options.vehicle.maxNameLength = 16;
        auto picture = track;
        picture.sourcePath = library.filePath(QStringLiteral("personal.jpg"));
        picture.libraryKey = picture.sourcePath;
        writeBytes(picture.sourcePath, 32);
        const auto plan = lmp::applyVehicleProfile(lmp::buildSyncPlan({track, picture}, {}, options), options.vehicle);
        QCOMPARE(plan.compressionKbps, 128);
        QCOMPARE(plan.copies.size(), 1);
        QVERIFY(plan.copies.first().relativePath.endsWith(QStringLiteral(".mp3")));
        const auto report = lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QVERIFY2(report.copied == 1, report.items.isEmpty() ? qPrintable(report.fatalError) : qPrintable(report.items.first().message));
        const auto encodedPath = QFile::encodeName(device.filePath(plan.copies.first().relativePath));
        TagLib::MPEG::File encoded(encodedPath.constData(), false);
        int frames = 0;
        for (auto offset = encoded.firstFrameOffset(); offset >= 0; offset = encoded.nextFrameOffset(offset + 1)) {
            TagLib::MPEG::Header frame(&encoded, offset, false);
            QVERIFY(frame.isValid());
            QCOMPARE(frame.bitrate(), 128);
            ++frames;
        }
        QVERIFY(frames > 20);
        const QString deviceSong = device.filePath(plan.copies.first().relativePath);
        const QByteArray before = readAll(deviceSong);
        std::atomic<bool> cancelled{true};
        QString levelError;
        QVERIFY(!lmp::recalculateAudioMetadata(deviceSong, &cancelled, &levelError));
        QCOMPARE(readAll(deviceSong), before);
        cancelled.store(false);
        // A native float MP3 decoder may not be installed on every build host.
        // In that case the original file must remain untouched.
        if (lmp::recalculateAudioMetadata(deviceSong, &cancelled, &levelError)) {
            TagLib::MPEG::File updated(encodedPath.constData(), false);
            const auto first = updated.firstFrameOffset();
            const auto last = updated.lastFrameOffset();
            QVERIFY(first >= 0 && last >= first);
            const QByteArray after = readAll(deviceSong);
            const auto oldFirst = encoded.firstFrameOffset();
            const auto oldLast = encoded.lastFrameOffset();
            QCOMPARE(after.mid(first, last - first), before.mid(oldFirst, oldLast - oldFirst));
        } else {
            QCOMPARE(readAll(deviceSong), before);
            qWarning() << "Native float MP3 recalculation unavailable:" << levelError;
        }
        QCOMPARE(readAll(source), wav);
        const auto loaded = lmp::readManifest(device.path());
        QVERIFY(loaded.error.isEmpty());
        const auto again = lmp::applyVehicleProfile(lmp::buildSyncPlan({track}, loaded.manifest, options), options.vehicle);
        QCOMPARE(again.copies.size(), 0);
        QCOMPARE(again.unchanged.size(), 1);
        QVERIFY(again.removals.isEmpty());
    }

    void copiesIntoWmpLayoutAndSkipsUnchanged()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid());
        QVERIFY(device.isValid());
        const QString source = library.path() + QStringLiteral("/song.mp3");
        writeBytes(source, 32);

        lmp::TrackMeta track = meta(source, 32);
        track.artworkJpeg = QByteArray::fromHex("ffd8ffd9");
        track.playlistName = QStringLiteral("Road");
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner-1");
        options.deviceName = QStringLiteral("Stick");

        const lmp::SyncPlan plan = lmp::buildSyncPlan({track}, {}, options);
        QCOMPARE(plan.fatalError, QString());
        QCOMPARE(plan.copies.size(), 1);
        QCOMPARE(plan.copies.first().relativePath, QStringLiteral("Music/The Band/Debut/01 Song.mp3"));
        QCOMPARE(plan.playlists.size(), 1);
        QCOMPARE(plan.artwork.size(), 2);

        const lmp::SyncReport report = lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QCOMPARE(report.fatalError, QString());
        QCOMPARE(report.copied, 1);
        const QString song = device.path() + QStringLiteral("/Music/The Band/Debut/01 Song.mp3");
        QVERIFY(QFile::exists(song));
        QFile art(device.path() + QStringLiteral("/Music/The Band/Debut/Folder.jpg"));
        QVERIFY(art.open(QIODevice::ReadOnly));
        QCOMPARE(art.readAll(), QByteArray::fromHex("ffd8ffd9"));
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/Music/The Band/Debut/AlbumArtSmall.jpg")));
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/Playlists/Road.wpl")));
        const QString wpl = QString::fromUtf8(readAll(device.path() + QStringLiteral("/Playlists/Road.wpl")));
        QVERIFY(wpl.contains(QStringLiteral("..\\Music\\The Band\\Debut\\01 Song.mp3")));
        QVERIFY(wpl.startsWith(QStringLiteral("<?wpl version=\"1.0\"?>")));

        const lmp::ManifestLoad loaded = lmp::readManifest(device.path());
        QVERIFY(loaded.error.isEmpty());
        QVERIFY(loaded.exists);
        const lmp::SyncPlan again = lmp::buildSyncPlan({track}, loaded.manifest, options);
        QCOMPARE(again.copies.size(), 0);
        QCOMPARE(again.unchanged.size(), 1);
        QCOMPARE(again.removals.size(), 0);
        const lmp::SyncReport second = lmp::executeSyncPlan(device.path(), again, {}, nullptr);
        QCOMPARE(second.copied, 0);
        QCOMPARE(second.unchanged, 1);
        QVERIFY(QFile::exists(song));
        art.close();
        track.artworkJpeg = QByteArray::fromHex("ffd801ffd9");
        track.playlistName = QStringLiteral("Travel");
        const auto update = lmp::buildSyncPlan({track}, loaded.manifest, options);
        const auto refreshed = lmp::executeSyncPlan(device.path(), update, {}, nullptr);
        QCOMPARE(refreshed.copied, 0);
        QCOMPARE(refreshed.unchanged, 1);
        QCOMPARE(readAll(art.fileName()), track.artworkJpeg);
        QVERIFY(QFile::exists(device.filePath(QStringLiteral("Playlists/Travel.wpl"))));
        QVERIFY(!QFile::exists(device.filePath(QStringLiteral("Playlists/Road.wpl"))));
    }

    void recopiesWhenSourceChangesAndDeletesWhenRemoved()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        const QString source = library.path() + QStringLiteral("/song.mp3");
        writeBytes(source, 16);
        lmp::TrackMeta track = meta(source, 16);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner-1");
        lmp::executeSyncPlan(device.path(), lmp::buildSyncPlan({track}, {}, options), {}, nullptr);
        lmp::Manifest manifest = lmp::readManifest(device.path()).manifest;

        track.sourceMtime += 50;
        const lmp::SyncPlan changed = lmp::buildSyncPlan({track}, manifest, options);
        QCOMPARE(changed.copies.size(), 1);
        QCOMPARE(lmp::executeSyncPlan(device.path(), changed, {}, nullptr).copied, 1);

        manifest = lmp::readManifest(device.path()).manifest;
        const lmp::SyncPlan removed = lmp::buildSyncPlan({}, manifest, options);
        QVERIFY(removed.removals.size() >= 1);
        const lmp::SyncReport report = lmp::executeSyncPlan(device.path(), removed, {}, nullptr);
        QVERIFY(report.removed >= 1);
        QVERIFY(!QFile::exists(device.path() + QStringLiteral("/Music/The Band/Debut/01 Song.mp3")));
    }

    void repairsADeletedDeviceFile()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        const QString source = library.path() + QStringLiteral("/song.mp3");
        writeBytes(source, 8);
        lmp::TrackMeta track = meta(source, 8);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner-1");
        lmp::executeSyncPlan(device.path(), lmp::buildSyncPlan({track}, {}, options), {}, nullptr);
        const QString song = device.path() + QStringLiteral("/Music/The Band/Debut/01 Song.mp3");
        QVERIFY(QFile::remove(song));
        const lmp::Manifest manifest = lmp::readManifest(device.path()).manifest;
        const lmp::SyncPlan plan = lmp::buildSyncPlan({track}, manifest, options);
        QCOMPARE(plan.unchanged.size(), 1);
        const lmp::SyncReport report = lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QCOMPARE(report.copied, 1);
        QVERIFY(QFile::exists(song));
    }

    void leavesUnmanagedFilesAlone()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(QDir().mkpath(device.path() + QStringLiteral("/Notes")));
        const QString note = device.path() + QStringLiteral("/Notes/readme.txt");
        writeBytes(note, 4);
        const QString source = library.path() + QStringLiteral("/song.mp3");
        writeBytes(source, 8);
        lmp::TrackMeta track = meta(source, 8);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner-1");
        options.blockedRelativePaths = {QStringLiteral("Notes/readme.txt")};
        lmp::executeSyncPlan(device.path(), lmp::buildSyncPlan({track}, {}, options), {}, nullptr);
        const lmp::SyncPlan clear = lmp::buildSyncPlan({}, lmp::readManifest(device.path()).manifest, options);
        lmp::executeSyncPlan(device.path(), clear, {}, nullptr);
        QVERIFY(QFile::exists(note));
        QCOMPARE(readAll(note).size(), 4);
    }

    void doesNotClobberAnUnmanagedFileAtTheTargetPath()
    {
        QTemporaryDir device;
        QVERIFY(QDir().mkpath(device.path() + QStringLiteral("/Music/The Band/Debut")));
        const QString occupied = device.path() + QStringLiteral("/Music/The Band/Debut/01 Song.mp3");
        writeBytes(occupied, 3);
        QTemporaryDir library;
        const QString source = library.path() + QStringLiteral("/song.mp3");
        writeBytes(source, 9);
        lmp::TrackMeta track = meta(source, 9);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner-1");
        options.blockedRelativePaths = {QStringLiteral("Music/The Band/Debut/01 Song.mp3")};
        const lmp::SyncPlan plan = lmp::buildSyncPlan({track}, {}, options);
        QCOMPARE(plan.copies.first().relativePath, QStringLiteral("Music/The Band/Debut/01 Song (2).mp3"));
        lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QCOMPARE(readAll(occupied).size(), 3);
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/Music/The Band/Debut/01 Song (2).mp3")));
    }

    void refusesPathsThatEscapeTheDevice()
    {
        QTemporaryDir device;
        QTemporaryDir outside;
        const QString victim = outside.path() + QStringLiteral("/secret.txt");
        writeBytes(victim, 4);
        lmp::SyncPlan plan;
        plan.partnershipId = QStringLiteral("partner-1");
        lmp::PlannedRemoval removal;
        removal.libraryKey = QStringLiteral("evil");
        removal.relativePath = QStringLiteral("../") + QFileInfo(victim).fileName();
        // A relative path with .. must be rejected even when it would lexically
        // resolve somewhere else. Use an explicit parent reference.
        removal.relativePath = QStringLiteral("../secret.txt");
        plan.removals.append(removal);
        const QString root = device.path();
        // Place a symlink inside the device that points at the outside file.
        QFile::link(victim, root + QStringLiteral("/linked.txt"));
        lmp::PlannedRemoval linked;
        linked.libraryKey = QStringLiteral("link");
        linked.relativePath = QStringLiteral("linked.txt");
        plan.removals.append(linked);

        const lmp::SyncReport report = lmp::executeSyncPlan(root, plan, {}, nullptr);
        QVERIFY(QFile::exists(victim));
        QCOMPARE(readAll(victim).size(), 4);
        QVERIFY(report.errors >= 1);
    }

    void reservesSpaceAndHonorsPriority()
    {
        lmp::TrackMeta first = sized(QStringLiteral("big"), 600);
        first.playlistPriority = 0;
        first.playlistName = QStringLiteral("First");
        lmp::TrackMeta second = sized(QStringLiteral("small"), 400);
        second.playlistPriority = 1;
        second.playlistName = QStringLiteral("Second");
        lmp::SyncOptions options;
        options.capacityBytes = 600;
        options.partnershipId = QStringLiteral("partner-1");
        const lmp::SyncPlan plan = lmp::buildSyncPlan({second, first}, {}, options);
        QCOMPARE(plan.budgetBytes, 594);
        QCOMPARE(plan.copies.size(), 1);
        QCOMPARE(plan.copies.first().libraryKey, QStringLiteral("small"));
        QCOMPARE(plan.skipped.size(), 1);
        QCOMPARE(plan.skipped.first().libraryKey, QStringLiteral("big"));
        QCOMPARE(plan.skipped.first().message, QStringLiteral("Will not fit"));
    }

    void higherPriorityWinsTheBudget()
    {
        lmp::TrackMeta high = sized(QStringLiteral("high"), 600);
        high.playlistPriority = 0;
        high.playlistName = QStringLiteral("High");
        lmp::TrackMeta low = sized(QStringLiteral("low"), 500);
        low.playlistPriority = 1;
        low.playlistName = QStringLiteral("Low");
        lmp::SyncOptions options;
        options.capacityBytes = 1000;
        options.partnershipId = QStringLiteral("partner-1");
        const lmp::SyncPlan plan = lmp::buildSyncPlan({low, high}, {}, options);
        QCOMPARE(plan.copies.size(), 1);
        QCOMPARE(plan.copies.first().libraryKey, QStringLiteral("high"));
        QCOMPARE(plan.skipped.first().libraryKey, QStringLiteral("low"));
    }

    void shuffleFillsOnlyWhenTheSetDoesNotFit()
    {
        QList<lmp::TrackMeta> tracks;
        for (int i = 0; i < 3; ++i) {
            tracks.append(sized(QStringLiteral("t%1").arg(i), 400));
        }
        lmp::SyncOptions fitting;
        fitting.capacityBytes = 5000;
        fitting.shuffleWhatSyncs = true;
        fitting.shuffleSeed = 2;
        fitting.partnershipId = QStringLiteral("partner-1");
        const lmp::SyncPlan all = lmp::buildSyncPlan(tracks, {}, fitting);
        QCOMPARE(all.copies.size(), 3);
        QCOMPARE(all.skipped.size(), 0);

        lmp::SyncOptions tight = fitting;
        tight.capacityBytes = 500;
        const lmp::SyncPlan once = lmp::buildSyncPlan(tracks, {}, tight);
        const lmp::SyncPlan twice = lmp::buildSyncPlan(tracks, {}, tight);
        QCOMPARE(once.copies.size(), 1);
        QCOMPARE(once.copies.first().libraryKey, twice.copies.first().libraryKey);
        bool differed = false;
        for (quint32 seed = 1; seed < 30 && !differed; ++seed) {
            tight.shuffleSeed = seed;
            const lmp::SyncPlan sample = lmp::buildSyncPlan(tracks, {}, tight);
            QCOMPARE(sample.copies.size(), 1);
            QVERIFY(sample.copies.first().sizeBytes <= 500);
            if (sample.copies.first().libraryKey != once.copies.first().libraryKey) {
                differed = true;
            }
        }
        QVERIFY(differed);
    }

    void rejectsAForeignPartnership()
    {
        lmp::Manifest manifest;
        manifest.partnershipId = QStringLiteral("other-pc");
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("this-pc");
        const lmp::SyncPlan refused = lmp::buildSyncPlan({}, manifest, options);
        QVERIFY(!refused.fatalError.isEmpty());
        QTemporaryDir device;
        const lmp::SyncReport report = lmp::executeSyncPlan(device.path(), refused, {}, nullptr);
        QCOMPARE(report.fatalError, refused.fatalError);
        QVERIFY(!QFile::exists(device.path() + QStringLiteral("/WMPInfo.xml")));

        options.takeOver = true;
        const lmp::SyncPlan adopted = lmp::buildSyncPlan({}, manifest, options);
        QCOMPARE(adopted.fatalError, QString());
        QCOMPARE(adopted.partnershipId, QStringLiteral("this-pc"));
    }

    void renamesWhenTagsChangeThePath()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        const QString source = library.path() + QStringLiteral("/song.mp3");
        writeBytes(source, 12);
        lmp::TrackMeta track = meta(source, 12);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner-1");
        lmp::executeSyncPlan(device.path(), lmp::buildSyncPlan({track}, {}, options), {}, nullptr);
        lmp::Manifest manifest = lmp::readManifest(device.path()).manifest;
        track.album = QStringLiteral("Later");
        const lmp::SyncPlan moved = lmp::buildSyncPlan({track}, manifest, options);
        QCOMPARE(moved.copies.size(), 1);
        QCOMPARE(moved.copies.first().relativePath, QStringLiteral("Music/The Band/Later/01 Song.mp3"));
        QVERIFY(!moved.removals.isEmpty());
        lmp::executeSyncPlan(device.path(), moved, {}, nullptr);
        QVERIFY(!QFile::exists(device.path() + QStringLiteral("/Music/The Band/Debut/01 Song.mp3")));
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/Music/The Band/Later/01 Song.mp3")));
    }

    void syncLogHidesDiscoveryAndListsTrackErrors()
    {
        const QStringList raw = {
            QStringLiteral("2026-12-25T12:00:00 INFO default DISCOVERY requests/hits/processes/ms 12 11 1 4"),
            QStringLiteral("2026-12-25T12:00:01 INFO default SYNC start /run/media/andrew/BUICK copies 2"),
            QStringLiteral("2026-12-25T12:00:02 INFO default SYNC notice Heartland — Error: /usr/bin/gst-launch-1.0 failed: ERROR: from element /GstASFDemux:asfdemux0: The stream is encrypted and decryption is not supported.\\nAdditional debug info:\\ngstasfdemux.c(4616)\\nstreaming stopped, reason error (-5)\\nERROR: pipeline doesn't want to preroll."),
            QStringLiteral("2026-12-25T12:00:03 INFO default SYNC phase ms Copying tracks 18"),
            QStringLiteral("2026-12-25T12:00:30 INFO default DISCOVERY requests/hits/processes/ms 13 12 1 4"),
        };
        const QStringList filtered = lmp::filterSyncLogLines(raw);
        QCOMPARE(filtered.size(), 3);
        QVERIFY(filtered.join(QLatin1Char('\n')).contains(QStringLiteral("SYNC start")));
        QVERIFY(!filtered.join(QLatin1Char('\n')).contains(QStringLiteral("DISCOVERY")));
        QVERIFY(filtered.at(1).contains(QStringLiteral("This file is DRM-encrypted and cannot be converted.")));
        QVERIFY(!filtered.at(1).contains(QStringLiteral("gstasfdemux.c")));

        lmp::SyncReport report;
        report.copied = 1;
        report.errors = 1;
        lmp::SyncItemResult failed;
        failed.title = QStringLiteral("Heartland");
        failed.status = lmp::SyncStatus::Error;
        failed.message = QStringLiteral("/usr/bin/gst-launch-1.0 failed: ERROR: from element /GstPipeline:pipeline0/GstASFDemux:asfdemux0: The stream is encrypted and decryption is not supported.\nAdditional debug info:\ngstasfdemux.c(4616)\nstreaming stopped, reason error (-5)\nERROR: pipeline doesn't want to preroll.");
        report.items.append(failed);
        const QString view = lmp::formatSyncLog(&report, raw);
        QVERIFY(view.contains(QStringLiteral("Heartland — Error: This file is DRM-encrypted and cannot be converted.")));
        QVERIFY(view.contains(QStringLiteral("SYNC start")));
        QVERIFY(!view.contains(QStringLiteral("DISCOVERY requests")));
        QVERIFY(!view.contains(QStringLiteral("gstasfdemux.c")));
        QVERIFY(view.indexOf(QStringLiteral("Tracks with errors")) < view.indexOf(QStringLiteral("Sync activity")));
    }

    void sanitizesEncryptedWmaErrorsAndDetectsAsfDrm()
    {
        const QString raw = QStringLiteral(
            "ERROR: from element /GstPipeline:pipeline0/GstURIDecodeBin:uridecodebin0/GstDecodeBin:decodebin0/GstASFDemux:asfdemux0: The stream is encrypted and decryption is not supported.\n"
            "Additional debug info:\n"
            "gstasfdemux.c(4616): gst_asf_demux_process_chunk (): /GstPipeline:pipeline0/GstURIDecodeBin:uridecodebin0/GstDecodeBin:decodebin0/GstASFDemux:asfdemux0:\n"
            "streaming stopped, reason error (-5)\n"
            "ERROR: pipeline doesn't want to preroll.\n");
        QCOMPARE(lmp::sanitizeSyncError(QStringLiteral("/usr/bin/gst-launch-1.0"), raw),
                 lmp::drmEncryptedTrackMessage());

        QTemporaryDir library;
        QVERIFY(library.isValid());
        const QString encrypted = library.filePath(QStringLiteral("locked.wma"));
        QVERIFY(writeEncryptedAsf(encrypted));
        QVERIFY(lmp::asfFileIsEncrypted(encrypted));
        const QString plain = library.filePath(QStringLiteral("plain.wma"));
        QVERIFY(writePlainAsfHeader(plain));
        QVERIFY(!lmp::asfFileIsEncrypted(plain));
        QVERIFY(!lmp::asfFileIsEncrypted(library.filePath(QStringLiteral("song.mp3"))));
    }

    void drmEncryptedWmaFailsCleanlyAndSyncContinues()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid() && device.isValid());
        const QString wav = library.filePath(QStringLiteral("ok.wav"));
        QVERIFY(writeSilenceWav(wav));
        const QString locked = library.filePath(QStringLiteral("locked.wma"));
        QVERIFY(writeEncryptedAsf(locked));

        auto good = meta(wav, QFileInfo(wav).size());
        good.extension = QStringLiteral("wav");
        good.title = QStringLiteral("Open Track");
        good.durationMs = 1000;
        auto bad = meta(locked, QFileInfo(locked).size());
        bad.libraryKey = locked;
        bad.extension = QStringLiteral("wma");
        bad.title = QStringLiteral("Locked Track");
        bad.trackNumber = 2;
        bad.durationMs = 1000;

        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("drm");
        options.compressionKbps = 96;
        const auto plan = lmp::buildSyncPlan({good, bad}, {}, options);
        QCOMPARE(plan.copies.size(), 2);
        const auto report = lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QVERIFY2(report.fatalError.isEmpty(), qPrintable(report.fatalError));
        QCOMPARE(report.copied, 1);
        QCOMPARE(report.errors, 1);
        QVERIFY(!report.cancelled);
        bool sawDrm = false;
        for (const auto &item : report.items) {
            if (item.title == QLatin1String("Locked Track")) {
                QCOMPARE(item.status, lmp::SyncStatus::Error);
                QCOMPARE(item.message, lmp::drmEncryptedTrackMessage());
                sawDrm = true;
            }
        }
        QVERIFY(sawDrm);
        const QString notices = report.notices.join(QLatin1Char('\n'));
        QVERIFY(notices.contains(QStringLiteral("Locked Track — Error: This file is DRM-encrypted and cannot be converted.")));
        QVERIFY(!notices.contains(QStringLiteral("gstasfdemux")));
        QVERIFY(!notices.contains(QStringLiteral("pipeline doesn't want to preroll")));
        QVERIFY(lmp::readManifest(device.path()).error.isEmpty());
        QVERIFY(QFile::exists(device.filePath(plan.copies.first().relativePath))
                || QFile::exists(device.filePath(plan.copies.last().relativePath)));
    }

    void compressesHigherBitrateMp3ToConfiguredRate()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid() && device.isValid());
        const QString wav = library.filePath(QStringLiteral("source.wav"));
        QVERIFY(writeSilenceWav(wav, 2));
        const QString mp3 = library.filePath(QStringLiteral("source.mp3"));
        QVERIFY(encodeMp3(wav, mp3, 320));
        QVERIFY(lmp::mp3BitrateKbps(mp3) > 96);

        auto track = meta(mp3, QFileInfo(mp3).size());
        track.bitrate = lmp::mp3BitrateKbps(mp3);
        track.durationMs = 2000;
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("compress");
        options.compressionKbps = 96;
        const auto plan = lmp::buildSyncPlan({track}, {}, options);
        QCOMPARE(plan.compressionKbps, 96);
        QCOMPARE(plan.copies.size(), 1);
        const auto report = lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QVERIFY2(report.copied == 1, report.items.isEmpty() ? qPrintable(report.fatalError) : qPrintable(report.items.first().message));
        const QString dest = device.filePath(plan.copies.first().relativePath);
        QVERIFY(lmp::mp3BitrateKbps(dest) > 0);
        QVERIFY(lmp::mp3BitrateKbps(dest) <= 104);
        QVERIFY(!lmp::mp3ExceedsCompression(dest, 96));
        QVERIFY(QFileInfo(dest).size() < QFileInfo(mp3).size());

        const auto loaded = lmp::readManifest(device.path());
        QVERIFY(loaded.error.isEmpty());
        QCOMPARE(loaded.manifest.tracks.first().compressionKbps, 96);
        auto again = lmp::buildSyncPlan({track}, loaded.manifest, options);
        QCOMPARE(again.copies.size(), 0);
        QCOMPARE(again.unchanged.size(), 1);

        options.compressionKbps = 128;
        // Destination is already 96 kbps, so raising the target does not recopy
        // solely because the configured rate changed upward after a 96 kbps encode.
        auto raised = lmp::buildSyncPlan({track}, loaded.manifest, options);
        QCOMPARE(raised.copies.size(), 1);

        options.compressionKbps = 96;
        QVERIFY(QFile::remove(dest));
        QVERIFY(QFile::copy(mp3, dest));
        auto stale = loaded.manifest;
        for (auto &saved : stale.tracks) {
            if (saved.relativePath == plan.copies.first().relativePath)
                saved.destinationBytes = QFileInfo(dest).size();
        }
        QVERIFY(lmp::writeManifest(device.path(), stale, nullptr));
        const auto stalePlan = lmp::buildSyncPlan({track}, stale, options);
        QCOMPARE(stalePlan.copies.size(), 0);
        QCOMPARE(stalePlan.unchanged.size(), 1);
        const auto healed = lmp::executeSyncPlan(device.path(), stalePlan, {}, nullptr);
        QVERIFY2(healed.copied == 1, healed.items.isEmpty() ? qPrintable(healed.fatalError) : qPrintable(healed.items.first().message));
        QVERIFY(lmp::mp3BitrateKbps(dest) > 0);
        QVERIFY(!lmp::mp3ExceedsCompression(dest, 96));
    }

    void reportsLiveAvailableDeviceSpace()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        qint64 capacity = 0, used = 0;
        QVERIFY(lmp::readDeviceSpace(dir.path(), &capacity, &used));
        QVERIFY(capacity > 0);
        QVERIFY(used >= 0);
        QVERIFY(used <= capacity);
        const QStorageInfo storage(dir.path());
        QCOMPARE(capacity, storage.bytesTotal());
        QCOMPARE(capacity - used, storage.bytesAvailable());
        const qint64 twentyNineGiB = 29LL * 1024 * 1024 * 1024;
        QCOMPARE(lmp::manifestReserveBytes(twentyNineGiB), twentyNineGiB / 100 + 1);
    }

    void replacesExistingTrackWhenReserveExceedsFreeSpace()
    {
        QTemporaryDir drive;
        QTemporaryDir library;
        QVERIFY(drive.isValid() && library.isValid());
        const QString source = library.filePath(QStringLiteral("song.mp3"));
        writeBytes(source, 32);
        auto track = meta(source, 32);
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("replace-reserve");
        const auto first = lmp::executeSyncPlan(drive.path(), lmp::buildSyncPlan({track}, {}, options), {}, nullptr);
        QCOMPARE(first.copied, 1);
        const auto loaded = lmp::readManifest(drive.path());
        QVERIFY(loaded.error.isEmpty());

        writeBytes(source, 48);
        track.sizeBytes = 48;
        track.sourceMtime = QFileInfo(source).lastModified().toSecsSinceEpoch();
        auto plan = lmp::buildSyncPlan({track}, loaded.manifest, options);
        QCOMPARE(plan.copies.size(), 1);
        plan.reservedBytes = QStorageInfo(drive.path()).bytesAvailable();
        QVERIFY(plan.reservedBytes > 0);
        const auto report = lmp::executeSyncPlan(drive.path(), plan, {}, nullptr);
        QVERIFY2(report.fatalError.isEmpty(), qPrintable(report.fatalError));
        QCOMPARE(report.copied, 1);
        QCOMPARE(report.skipped, 0);
        QCOMPARE(QFileInfo(drive.filePath(plan.copies.first().relativePath)).size(), 48);

        QTemporaryDir emptyDrive;
        auto fresh = lmp::buildSyncPlan({track}, {}, options);
        fresh.reservedBytes = QStorageInfo(emptyDrive.path()).bytesAvailable();
        const auto skipped = lmp::executeSyncPlan(emptyDrive.path(), fresh, {}, nullptr);
        QCOMPARE(skipped.copied, 0);
        QCOMPARE(skipped.skipped, 1);
    }

    void removesStaleDuplicateManifestPaths()
    {
        QTemporaryDir drive;
        QTemporaryDir library;
        QVERIFY(drive.isValid() && library.isValid());
        const QString source = library.filePath(QStringLiteral("song.mp3"));
        writeBytes(source, 32);
        auto track = meta(source, 32);
        track.artworkJpeg = QByteArray::fromHex("ffd8ffd9");
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("stale-paths");
        QCOMPARE(lmp::executeSyncPlan(drive.path(), lmp::buildSyncPlan({track}, {}, options), {}, nullptr).copied, 1);

        auto loaded = lmp::readManifest(drive.path());
        QVERIFY(loaded.error.isEmpty());
        int music = 0;
        int artwork = 0;
        for (const auto &entry : loaded.manifest.tracks) {
            if (entry.libraryKey.startsWith(QLatin1String("lmp:art:"))) ++artwork;
            else ++music;
        }
        QCOMPARE(music, 1);
        QCOMPARE(artwork, 2);
        QCOMPARE(loaded.manifest.tracks.size(), 3);

        const QString livePath = loaded.manifest.tracks.first().libraryKey.startsWith(QLatin1String("lmp:art:"))
            ? loaded.manifest.tracks.at(1).relativePath
            : loaded.manifest.tracks.first().relativePath;
        QString musicPath = livePath;
        for (const auto &entry : loaded.manifest.tracks) {
            if (!entry.libraryKey.startsWith(QLatin1String("lmp:art:"))) musicPath = entry.relativePath;
        }
        const QString stalePath = QStringLiteral("Music/The Band/Debut/01 Old Song.mp3");
        QVERIFY(QFile::copy(drive.filePath(musicPath), drive.filePath(stalePath)));
        lmp::Manifest dirty = loaded.manifest;
        lmp::ManifestTrack stale;
        stale.libraryKey = track.libraryKey;
        stale.relativePath = stalePath;
        stale.sizeBytes = 32;
        stale.sourceMtime = track.sourceMtime;
        stale.title = track.title;
        dirty.tracks.append(stale);
        lmp::ManifestTrack missing;
        missing.libraryKey = QStringLiteral("missing-track");
        missing.relativePath = QStringLiteral("Music/Gone/Gone/01 Gone.mp3");
        missing.title = QStringLiteral("Gone");
        dirty.tracks.append(missing);
        QVERIFY(lmp::writeManifest(drive.path(), dirty, nullptr));

        loaded = lmp::readManifest(drive.path());
        QCOMPARE(loaded.manifest.tracks.size(), 5);
        const auto plan = lmp::buildSyncPlan({track}, loaded.manifest, options);
        QCOMPARE(plan.unchanged.size() + plan.copies.size(), 1);
        bool sawStale = false;
        bool sawMissing = false;
        for (const auto &removal : plan.removals) {
            if (removal.relativePath == stalePath) sawStale = true;
            if (removal.relativePath == missing.relativePath) sawMissing = true;
        }
        QVERIFY(sawStale);
        QVERIFY(sawMissing);
        const auto report = lmp::executeSyncPlan(drive.path(), plan, {}, nullptr);
        QVERIFY2(report.fatalError.isEmpty(), qPrintable(report.fatalError));
        QVERIFY(!QFile::exists(drive.filePath(stalePath)));
        QVERIFY(QFile::exists(drive.filePath(musicPath)));
        const auto cleaned = lmp::readManifest(drive.path());
        QCOMPARE(cleaned.manifest.tracks.size(), 3);
        for (const auto &entry : cleaned.manifest.tracks) {
            QVERIFY(entry.relativePath != stalePath);
            QVERIFY(entry.libraryKey != missing.libraryKey);
        }
    }

    void vehiclePlanRemovesStaleManifestPaths()
    {
        lmp::TrackMeta track = meta(QStringLiteral("/music/song.mp3"), 32);
        track.libraryKey = QStringLiteral("song-key");
        lmp::Manifest manifest;
        manifest.partnershipId = QStringLiteral("partner");
        lmp::ManifestTrack current;
        current.libraryKey = track.libraryKey;
        current.relativePath = QStringLiteral("Music/The Band/Debut/01 Song.mp3");
        current.sizeBytes = 32;
        current.sourceMtime = track.sourceMtime;
        current.compressionKbps = 128;
        current.metadataRevision = 7;
        current.title = track.title;
        lmp::ManifestTrack stale = current;
        stale.relativePath = QStringLiteral("Music/The Band/Debut/01 Song Old.mp3");
        manifest.tracks = {current, stale};
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner");
        options.compressionKbps = 128;
        auto plan = lmp::buildSyncPlan({track}, manifest, options);
        plan = lmp::applyVehicleProfile(plan, lmp::buickRegal2013Profile());
        bool sawStale = false;
        for (const auto &removal : plan.removals) {
            if (removal.relativePath == stale.relativePath) sawStale = true;
            QVERIFY(removal.relativePath != current.relativePath);
        }
        QVERIFY(sawStale);
        QCOMPARE(plan.unchanged.size() + plan.copies.size(), 1);
    }

    void syncLogShowsFailedAndIncompleteRuns()
    {
        const QStringList incomplete = {
            QStringLiteral("2026-12-25T17:32:38.869 [INFO] pid=1 default SYNC start \"/run/media/andrew/BUICK\" copies 245 unchanged 7109 removals 42"),
            QStringLiteral("2026-12-25T17:32:39.139 [INFO] pid=1 default SYNC removals ms 0"),
        };
        const QString unfinished = lmp::formatSyncLog(nullptr, incomplete);
        QVERIFY(unfinished.contains(QStringLiteral("The last sync did not finish.")));
        QVERIFY(!unfinished.contains(QStringLiteral("No completed sync is stored for this device in the current session.")));
        QVERIFY(unfinished.contains(QStringLiteral("SYNC removals ms 0")));

        const QStringList failedLines = incomplete + QStringList{
            QStringLiteral("2026-12-25T17:32:39.200 [ERROR] pid=1 default SYNC failed /run/media/andrew/BUICK Device disconnected or replaced."),
        };
        const QString failedView = lmp::formatSyncLog(nullptr, failedLines);
        QVERIFY(failedView.contains(QStringLiteral("The last sync failed.")));
        QVERIFY(failedView.contains(QStringLiteral("SYNC failed")));
        QVERIFY(failedView.contains(QStringLiteral("Device disconnected or replaced.")));
        QVERIFY(!failedView.contains(QStringLiteral("No completed sync is stored for this device in the current session.")));

        const QString running = lmp::formatSyncLog(nullptr, incomplete, true);
        QVERIFY(running.contains(QStringLiteral("A sync is running for this device.")));

        lmp::SyncReport failed;
        failed.fatalError = QStringLiteral("Device disconnected or replaced.");
        failed.errors = 1;
        const QString stored = lmp::formatSyncLog(&failed, failedLines);
        QVERIFY(stored.contains(QStringLiteral("Device disconnected or replaced.")));
        QVERIFY(stored.contains(QStringLiteral("Errors: 1")));
        QVERIFY(stored.contains(QStringLiteral("SYNC failed")));
        QVERIFY(!stored.contains(QStringLiteral("No completed sync is stored for this device in the current session.")));
    }

    void syncAndManifestLinesArePersistedAndRecognized()
    {
        QVERIFY(lmp::isSyncLogLine(QStringLiteral("2026-12-27T12:00:00 INFO default SYNC start /media/USB copies 2")));
        QVERIFY(lmp::isSyncLogLine(QStringLiteral("2026-12-27T12:00:01 INFO default MANIFEST committed /media/USB/.LMPSync.xml")));
        QVERIFY(lmp::isSyncLogLine(QStringLiteral("2026-12-27T12:00:02 WARN default SYNC failed /media/USB Device disconnected or replaced.")));
        QVERIFY(!lmp::isSyncLogLine(QStringLiteral("2026-12-27T12:00:03 INFO default DISCOVERY changed volumes 1 added USB /media/USB")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray previous = qgetenv("LMP_DATA_DIR");
        qputenv("LMP_DATA_DIR", dir.path().toUtf8());
        const auto restore = qScopeGuard([&] {
            if (previous.isEmpty()) qunsetenv("LMP_DATA_DIR");
            else qputenv("LMP_DATA_DIR", previous);
        });

        const QString syncLine = QStringLiteral("2026-12-27T12:00:00.000 [INFO] pid=1 default SYNC result /media/USB copied 1 unchanged 0 removed 0 errors 0 cancelled false");
        const QString manifestLine = QStringLiteral("2026-12-27T12:00:01.000 [INFO] pid=1 default MANIFEST write /media/USB WMPInfo.xml tracks 1 playlists 0");
        lmp::persistUserLogLine(syncLine);
        lmp::persistUserLogLine(manifestLine);

        QFile file(lmp::userSyncLogPath());
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString stored = QString::fromUtf8(file.readAll());
        QVERIFY(stored.contains(QStringLiteral("SYNC result")));
        QVERIFY(stored.contains(QStringLiteral("MANIFEST write")));

        const QStringList loaded = lmp::loadSyncLogLines();
        QVERIFY(loaded.contains(syncLine));
        QVERIFY(loaded.contains(manifestLine));
        const QString view = lmp::formatSyncLog(nullptr, loaded);
        QVERIFY(view.contains(QStringLiteral("SYNC result")));
        QVERIFY(view.contains(QStringLiteral("MANIFEST write")));
    }

    void logsFatalSyncErrorsWhenDeviceIsRejected()
    {
        QTemporaryDir device;
        QVERIFY(device.isValid());
        lmp::SyncPlan plan;
        plan.partnershipId = QStringLiteral("fatal-log");
        plan.expectedMount = lmp::currentMountId(device.path()) + 1;
        const auto report = lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QVERIFY(!report.fatalError.isEmpty());
        QCOMPARE(report.fatalError, QStringLiteral("Device disconnected or replaced."));
    }

private:
    static void writeBytes(const QString &path, int count)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            QFAIL("could not create a fixture file");
        }
        file.write(QByteArray(count, 'a'));
    }

    static QByteArray readAll(const QString &path)
    {
        QFile file(path);
        file.open(QIODevice::ReadOnly);
        return file.readAll();
    }

    static bool writeSilenceWav(const QString &path, int seconds = 1)
    {
        QByteArray wav("RIFF");
        QDataStream writer(&wav, QIODevice::Append);
        writer.setByteOrder(QDataStream::LittleEndian);
        const QByteArray samples(44100 * 2 * seconds, char(0));
        writer << quint32(36 + samples.size());
        writer.writeRawData("WAVEfmt ", 8);
        writer << quint32(16) << quint16(1) << quint16(1) << quint32(44100) << quint32(88200)
               << quint16(2) << quint16(16);
        writer.writeRawData("data", 4);
        writer << quint32(samples.size());
        writer.writeRawData(samples.constData(), samples.size());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(wav) != wav.size()) return false;
        return true;
    }

    static bool encodeMp3(const QString &wav, const QString &mp3, int kbps)
    {
        QProcess lame;
        lame.start(QStringLiteral("/usr/bin/lame"),
                   {QStringLiteral("--silent"), QStringLiteral("--cbr"), QStringLiteral("-b"),
                    QString::number(kbps), wav, mp3});
        return lame.waitForFinished(15000) && lame.exitStatus() == QProcess::NormalExit && lame.exitCode() == 0
            && QFileInfo::exists(mp3);
    }

    static QByteArray asfGuid(quint32 first, quint16 second, quint16 third, const char tail[8])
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

    static bool writeAsfHeader(const QString &path, bool encrypted)
    {
        QByteArray fileBytes = asfGuid(0x75B22630, 0x668E, 0x11CF, "\xA6\xD9\x00\xAA\x00\x62\xCE\x6C");
        QByteArray object;
        if (encrypted) {
            object = asfGuid(0x2211B3FB, 0xBD23, 0x11D2, "\xB4\xB7\x00\xA0\xC9\x55\xFC\x6E");
            QDataStream objectStream(&object, QIODevice::Append);
            objectStream.setByteOrder(QDataStream::LittleEndian);
            objectStream << quint64(24);
        }
        QDataStream stream(&fileBytes, QIODevice::Append);
        stream.setByteOrder(QDataStream::LittleEndian);
        stream << quint64(30 + object.size());
        stream << quint32(encrypted ? 1 : 0);
        stream << quint8(1) << quint8(2);
        fileBytes.append(object);
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(fileBytes) == fileBytes.size();
    }

    static bool writeEncryptedAsf(const QString &path) { return writeAsfHeader(path, true); }
    static bool writePlainAsfHeader(const QString &path) { return writeAsfHeader(path, false); }

    static lmp::TrackMeta meta(const QString &source, int size)
    {
        lmp::TrackMeta track;
        track.libraryKey = source;
        track.sourcePath = source;
        track.title = QStringLiteral("Song");
        track.artist = QStringLiteral("Singer");
        track.albumArtist = QStringLiteral("The Band");
        track.album = QStringLiteral("Debut");
        track.trackNumber = 1;
        track.extension = QStringLiteral("mp3");
        track.sizeBytes = size;
        track.sourceMtime = QFileInfo(source).lastModified().toSecsSinceEpoch();
        return track;
    }

    static lmp::TrackMeta sized(const QString &key, int size)
    {
        lmp::TrackMeta track;
        track.libraryKey = key;
        track.sourcePath = QStringLiteral("/library/") + key + QStringLiteral(".mp3");
        track.title = key;
        track.artist = QStringLiteral("Artist");
        track.album = QStringLiteral("Album");
        track.extension = QStringLiteral("mp3");
        track.sizeBytes = size;
        track.sourceMtime = 10;
        return track;
    }
};

class TestLibrary : public QObject {
    Q_OBJECT
private slots:
    void storesTracksPlaylistsAndDevices()
    {
        QTemporaryDir dir;
        lmp::Database db;
        QString error;
        QVERIFY2(db.open(dir.path() + QStringLiteral("/library.db"), &error), qPrintable(error));
        const qint64 folder = db.addFolder(dir.path());
        QVERIFY(folder > 0);

        lmp::TrackRecord track;
        track.folderId = folder;
        track.path = dir.path() + QStringLiteral("/a.mp3");
        track.title = QStringLiteral("Alpha");
        track.artist = QStringLiteral("Ada");
        track.albumArtist = QStringLiteral("Ada");
        track.album = QStringLiteral("Ones");
        track.genre = QStringLiteral("Jazz");
        track.trackNumber = 1;
        track.year = 2020;
        QVERIFY(db.upsertTrack(track) > 0);
        lmp::TrackRecord other = track;
        other.path = dir.path() + QStringLiteral("/b.mp3");
        other.title = QStringLiteral("Beta");
        other.trackNumber = 2;
        QVERIFY(db.upsertTrack(other) > 0);
        QCOMPARE(db.allTracks().size(), 2);
        QCOMPARE(db.tracksForGenre(QStringLiteral("Jazz")).size(), 2);
        QCOMPARE(db.searchTracks(QStringLiteral("Alp")).size(), 1);

        const qint64 playlist = db.createPlaylist(QStringLiteral("Road"), &error);
        QVERIFY(playlist > 0);
        QVERIFY(db.addToPlaylist(playlist, db.trackByPath(track.path).id));
        QVERIFY(db.addToPlaylist(playlist, db.trackByPath(other.path).id));
        QVERIFY(db.addToPlaylist(playlist, db.trackByPath(track.path).id));
        QCOMPARE(db.playlistItems(playlist).size(), 3);
        QVERIFY(db.movePlaylistItem(playlist, 2, 0));
        QCOMPARE(db.playlistItems(playlist).first().track.title, QStringLiteral("Alpha"));
        const qint64 alpha = db.trackByPath(track.path).id;
        const qint64 beta = db.trackByPath(other.path).id;
        QVERIFY(db.insertPlaylistTracks(playlist, {beta, alpha}, true));
        QVERIFY(db.insertPlaylistTracks(playlist, {alpha, beta}, false));
        const auto items = db.playlistItems(playlist);
        QCOMPARE(items.first().track.id, beta);
        QCOMPARE(items.at(1).track.id, alpha);
        QCOMPARE(items.at(items.size() - 2).track.id, alpha);
        QCOMPARE(items.last().track.id, beta);

        QVERIFY(db.syncFolder(folder, {track}));
        QCOMPARE(db.allTracks().size(), 1);

        lmp::DeviceRecord device;
        device.volumeKey = QStringLiteral("ABCD-1234");
        device.displayName = QStringLiteral("Kingston");
        device.reservedPercent = 15;
        device.shuffleWhatSyncs = true;
        device.autoSync = true;
        device.partnershipId = QStringLiteral("partner-1");
        QVERIFY(db.saveDevice(device));
        QCOMPARE(db.device(device.volumeKey).reservedPercent, 15);
        QVERIFY(db.device(device.volumeKey).shuffleWhatSyncs);
        QVERIFY(db.setDevicePlaylists(device.volumeKey, {{playlist, 0}}));
        QCOMPARE(db.devicePlaylists(device.volumeKey).first().name, QStringLiteral("Road"));
        QVERIFY(db.setDeviceSyncFolders(device.volumeKey, {folder}));
        QVERIFY(db.rekeyDevice(device.volumeKey, QStringLiteral("NEW-UUID")));
        QVERIFY(!db.hasDevice(device.volumeKey));
        QCOMPARE(db.device(QStringLiteral("NEW-UUID")).displayName, QStringLiteral("Kingston"));
        QCOMPARE(db.device(QStringLiteral("NEW-UUID")).partnershipId, QStringLiteral("partner-1"));
        QCOMPARE(db.devicePlaylists(QStringLiteral("NEW-UUID")).first().name, QStringLiteral("Road"));
        QCOMPARE(db.deviceSyncFolders(QStringLiteral("NEW-UUID")), QList<qint64>{folder});

        const QList<lmp::Database::AlbumGroup> missing = db.albumsMissingArt();
        QCOMPARE(missing.size(), 1);
        QCOMPARE(missing.first().album, QStringLiteral("Ones"));
        QCOMPARE(missing.first().missingArt, 1);
        QVERIFY(db.setAlbumArtwork(QStringLiteral("Ada"), QStringLiteral("Ones"), QStringLiteral("/cache/cover.jpg")));
        QCOMPARE(db.albumArtworkPath(QStringLiteral("Ada"), QStringLiteral("Ones")), QStringLiteral("/cache/cover.jpg"));
        QVERIFY(db.albumsMissingArt().isEmpty());
    }

    void readsWavTags()
    {
        QTemporaryDir dir;
        const QString path = dir.path() + QStringLiteral("/clip.wav");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(wavPcm(8000, 1));
        file.close();

        TagLib::RIFF::WAV::File wav(QFile::encodeName(path).constData());
        QVERIFY(wav.isValid());
        auto *tag = wav.ID3v2Tag();
        tag->setTitle("Hello");
        tag->setArtist("Singer");
        tag->setAlbum("Record");
        tag->setGenre("Jazz");
        tag->setYear(1999);
        tag->setTrack(7);
        auto *albumArtist = new TagLib::ID3v2::TextIdentificationFrame("TPE2", TagLib::String::UTF8);
        albumArtist->setText(TagLib::String("The Band"));
        tag->addFrame(albumArtist);
        auto *disc = new TagLib::ID3v2::TextIdentificationFrame("TPOS", TagLib::String::UTF8);
        disc->setText(TagLib::String("2/3"));
        tag->addFrame(disc);
        QVERIFY(wav.save());

        const lmp::Tags tags = lmp::readTags(path);
        QVERIFY(tags.ok);
        QCOMPARE(tags.title, QStringLiteral("Hello"));
        QCOMPARE(tags.artist, QStringLiteral("Singer"));
        QCOMPARE(tags.albumArtist, QStringLiteral("The Band"));
        QCOMPARE(tags.album, QStringLiteral("Record"));
        QCOMPARE(tags.genre, QStringLiteral("Jazz"));
        QCOMPARE(tags.year, 1999);
        QCOMPARE(tags.trackNumber, 7);
        QCOMPARE(tags.discNumber, 2);
        QVERIFY(tags.durationMs >= 900);

        const lmp::ScanResult scanned = lmp::scanTree(dir.path(), nullptr, {});
        QCOMPARE(scanned.tracks.size(), 1);
        QCOMPARE(scanned.tracks.first().tags.title, QStringLiteral("Hello"));
    }

    void dataDirHonorsOverride()
    {
        qputenv("LMP_DATA_DIR", "/tmp/lmp-test-data");
        QCOMPARE(lmp::dataDirectory(), QStringLiteral("/tmp/lmp-test-data"));
        qunsetenv("LMP_DATA_DIR");
        QVERIFY(lmp::dataDirectory().endsWith(QStringLiteral("/lmp")));
    }

private:
    static QByteArray wavPcm(int sampleRate, int seconds)
    {
        const int samples = sampleRate * seconds;
        const int dataSize = samples * 2;
        QByteArray bytes;
        auto u32 = [&](quint32 value) {
            bytes.append(char(value & 0xff));
            bytes.append(char((value >> 8) & 0xff));
            bytes.append(char((value >> 16) & 0xff));
            bytes.append(char((value >> 24) & 0xff));
        };
        auto u16 = [&](quint16 value) {
            bytes.append(char(value & 0xff));
            bytes.append(char((value >> 8) & 0xff));
        };
        bytes.append("RIFF");
        u32(36 + dataSize);
        bytes.append("WAVE");
        bytes.append("fmt ");
        u32(16);
        u16(1);
        u16(1);
        u32(sampleRate);
        u32(sampleRate * 2);
        u16(2);
        u16(16);
        bytes.append("data");
        u32(dataSize);
        bytes.append(QByteArray(dataSize, '\0'));
        return bytes;
    }
};

class TestDevices : public QObject {
    Q_OBJECT
private slots:
    void parsesMountsAndLsblk()
    {
        const auto mounts = lmp::parseProcMounts(
            QStringLiteral("/dev/sdb1 /run/media/user/My\\040Disk vfat rw 0 0\n"));
        QCOMPARE(mounts.size(), 1);
        QCOMPARE(mounts.first().mountPoint, QStringLiteral("/run/media/user/My Disk"));
        QCOMPARE(mounts.first().fsType, QStringLiteral("vfat"));
        QCOMPARE(lmp::diskParentName(QStringLiteral("sdb1")), QStringLiteral("sdb"));
        QCOMPARE(lmp::diskParentName(QStringLiteral("nvme0n1p2")), QStringLiteral("nvme0n1"));
        QCOMPARE(lmp::diskParentName(QStringLiteral("mmcblk0p1")), QStringLiteral("mmcblk0"));
        QVERIFY(lmp::looksRemovable(false, false, QStringLiteral("usb"), false, QString()));
        QVERIFY(!lmp::looksRemovable(false, false, QStringLiteral("sata"), false, QString()));
        QVERIFY(lmp::mountPointExcluded(QStringLiteral("/")));
        QVERIFY(!lmp::mountPointExcluded(QStringLiteral("/run/media/user/DISK")));
        QVERIFY(!lmp::filesystemEligible(QStringLiteral("tmpfs")));
        QVERIFY(lmp::filesystemEligible(QStringLiteral("exfat")));

        const QByteArray json = R"({
          "blockdevices": [{
            "name": "sdb", "path": "/dev/sdb", "type": "disk", "rm": true, "tran": "usb",
            "mountpoint": null,
            "children": [{
              "name": "sdb1", "path": "/dev/sdb1", "type": "part", "rm": true, "tran": "usb",
              "fstype": "vfat", "fsver": "FAT32", "label": "KINGSTON", "uuid": "ABCD-1234",
              "mountpoint": "/run/media/user/KINGSTON"
            }]
          }]
        })";
        const auto volumes = lmp::parseLsblkJson(json);
        QCOMPARE(volumes.size(), 1);
        QCOMPARE(volumes.first().volumeKey, QStringLiteral("ABCD-1234"));
        QCOMPARE(volumes.first().label, QStringLiteral("KINGSTON"));
        QCOMPARE(lmp::fat32Status(volumes.first().fsType, volumes.first().fsVersion), lmp::Fat32Status::Verified);
        QCOMPARE(lmp::fat32Status(QStringLiteral("vfat"), {}), lmp::Fat32Status::Unknown);
        QCOMPARE(lmp::fat32Status(QStringLiteral("vfat"), QStringLiteral("FAT16")), lmp::Fat32Status::Incompatible);
        QCOMPARE(lmp::fat32Status(QStringLiteral("exfat"), {}), lmp::Fat32Status::Incompatible);
        QCOMPARE(volumes.first().parentDevice, QStringLiteral("/dev/sdb"));
        QCOMPARE(volumes.first().mountPoint, QStringLiteral("/run/media/user/KINGSTON"));
    }

    void discoverySnapshotChangeDetection()
    {
        lmp::VolumeInfo first;
        first.volumeKey = QStringLiteral("ABCD-1234");
        first.label = QStringLiteral("KINGSTON");
        first.mountPoint = QStringLiteral("/run/media/user/KINGSTON");
        first.devicePath = QStringLiteral("/dev/sdb1");
        first.mountId = 11;
        lmp::VolumeInfo second = first;
        second.usedBytes = 4096;
        QVERIFY(!lmp::discoveryVolumesChanged({first}, {second}));
        second.mountId = 12;
        QVERIFY(lmp::discoveryVolumesChanged({first}, {second}));
        QVERIFY(lmp::discoveryVolumesChanged({first}, {}));
        const QString added = lmp::discoveryChangeMessage({}, {first});
        QVERIFY(added.contains(QStringLiteral("DISCOVERY changed")));
        QVERIFY(added.contains(QStringLiteral("added")));
        QVERIFY(added.contains(QStringLiteral("KINGSTON")));
        const QString removed = lmp::discoveryChangeMessage({first}, {});
        QVERIFY(removed.contains(QStringLiteral("removed")));
    }

    void usbReformatEligibilityAndSettingsKeys()
    {
        QCOMPARE(lmp::udisksFormatType(QStringLiteral("vfat")), QStringLiteral("vfat"));
        QCOMPARE(lmp::udisksFormatType(QStringLiteral("msdos")), QStringLiteral("vfat"));
        QCOMPARE(lmp::udisksFormatType(QStringLiteral("FAT32")), QStringLiteral("vfat"));
        QCOMPARE(lmp::udisksFormatType(QStringLiteral("exfat")), QStringLiteral("exfat"));
        QCOMPARE(lmp::preservedVolumeLabel(QStringLiteral(" BUICK ")), QStringLiteral("BUICK"));

        lmp::VolumeInfo stick;
        stick.volumeKey = QStringLiteral("ABCD-1234");
        stick.label = QStringLiteral("BUICK");
        stick.mountPoint = QStringLiteral("/run/media/andrew/BUICK");
        stick.devicePath = QStringLiteral("/dev/sdb1");
        stick.parentDevice = QStringLiteral("/dev/sdb");
        stick.fsType = QStringLiteral("vfat");
        stick.capacityBytes = 16LL * 1024 * 1024 * 1024;
        stick.removable = true;
        QCOMPARE(lmp::usbReformatConfirmToken(stick), QStringLiteral("BUICK"));
        QVERIFY(lmp::usbReformatConfirmationMatches(QStringLiteral("BUICK"), stick));
        QVERIFY(!lmp::usbReformatConfirmationMatches(QStringLiteral("buick"), stick));
        const QString warning = lmp::usbReformatWarningText(stick);
        QVERIFY(warning.contains(QStringLiteral("ALL data")));
        QVERIFY(warning.contains(QStringLiteral("/dev/sdb1")));
        QVERIFY(warning.contains(QStringLiteral("BUICK")));
        QVERIFY(warning.contains(QStringLiteral("vfat")));

        lmp::VolumeInfo folder = stick;
        folder.volumeKey = QStringLiteral("folder:/tmp/sync");
        QVERIFY(!lmp::usbReformatEligibility(folder, {}).allowed);

        lmp::VolumeInfo internal = stick;
        internal.removable = false;
        QVERIFY(!lmp::usbReformatEligibility(internal, {}).allowed);

        lmp::VolumeInfo missing = stick;
        missing.devicePath = QStringLiteral("/dev/lmp-missing-usb");
        QVERIFY(!lmp::usbReformatEligibility(missing, {}).allowed);

        QTemporaryDir library;
        stick.mountPoint = library.path();
        QVERIFY(lmp::pathIsOnVolume(library.filePath(QStringLiteral("Music")), stick));
        const auto libraryCheck = lmp::usbReformatEligibility(stick, {library.path()});
        QVERIFY(!libraryCheck.allowed);
        if (QFileInfo::exists(QStringLiteral("/dev/sdb1"))) {
            QVERIFY(libraryCheck.reason.contains(QStringLiteral("library")));
        }

        const QString denied = lmp::usbReformatDbusError(
            QStringLiteral("org.freedesktop.UDisks2.Error.NotAuthorized"),
            QStringLiteral("Not authorized to perform operation"));
        QVERIFY(denied.contains(QStringLiteral("authorization"), Qt::CaseInsensitive));
        QVERIFY(denied.contains(QStringLiteral("denied"), Qt::CaseInsensitive));
    }

    void discoveryLogsOnChangeAndErrorButNotUnchangedPolls()
    {
        struct Restore {
            QtMessageHandler previous = nullptr;
            ~Restore()
            {
                qInstallMessageHandler(previous);
                lmp::setDiscoveryErrorForTest({});
                lmp::invalidateDevices();
            }
        } restore;
        static QStringList captured;
        captured.clear();
        restore.previous = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &, const QString &message) {
            const char *level = type == QtWarningMsg ? "WARN" : type == QtInfoMsg ? "INFO" : type == QtDebugMsg ? "DEBUG" : "OTHER";
            captured.append(QString::fromLatin1(level) + QLatin1Char(' ') + message);
        });

        auto discoveryInfo = [] {
            int count = 0;
            for (const QString &line : captured) {
                if (line.startsWith(QLatin1String("INFO ")) && line.contains(QLatin1String("DISCOVERY "))) ++count;
            }
            return count;
        };
        auto discoveryWarn = [] {
            int count = 0;
            for (const QString &line : captured) {
                if (line.startsWith(QLatin1String("WARN ")) && line.contains(QLatin1String("DISCOVERY failed"))) ++count;
            }
            return count;
        };
        auto discoveryDebug = [] {
            int count = 0;
            for (const QString &line : captured) {
                if (line.contains(QLatin1String("DISCOVERY requests/hits/processes/ms"))) ++count;
            }
            return count;
        };

        lmp::setDiscoveryErrorForTest({});
        lmp::resetDiscoveryLogForTest();
        lmp::invalidateDevices();
        lmp::probeVolumes();
        const int afterFirst = discoveryInfo();
        QVERIFY(afterFirst >= 1);
        QCOMPARE(discoveryDebug(), 0);

        lmp::probeVolumes();
        QCOMPARE(discoveryInfo(), afterFirst);
        QCOMPARE(discoveryDebug(), 0);

        lmp::invalidateDevices();
        lmp::probeVolumes();
        QCOMPARE(discoveryInfo(), afterFirst);
        QCOMPARE(discoveryDebug(), 0);

        qputenv("LMP_DISCOVERY_DEBUG", "1");
        lmp::probeVolumes();
        QVERIFY(discoveryDebug() >= 1);
        qunsetenv("LMP_DISCOVERY_DEBUG");

        lmp::setDiscoveryErrorForTest(QStringLiteral("simulated discovery failure"));
        lmp::invalidateDevices();
        lmp::probeVolumes();
        QCOMPARE(discoveryWarn(), 1);
        lmp::invalidateDevices();
        lmp::probeVolumes();
        QCOMPARE(discoveryWarn(), 1);

        lmp::setDiscoveryErrorForTest({});
        lmp::invalidateDevices();
        lmp::probeVolumes();
        QVERIFY(discoveryInfo() > afterFirst);
    }
};

class TestCoverArt : public QObject {
    Q_OBJECT
private slots:
    void buildsMusicBrainzQuery()
    {
        const QUrl url = lmp::musicBrainzReleaseSearchUrl(QStringLiteral("AC/DC"), QStringLiteral("Say \"Hi\""));
        QCOMPARE(url.host(), QStringLiteral("musicbrainz.org"));
        const QUrlQuery query(url);
        QCOMPARE(query.queryItemValue(QStringLiteral("fmt")), QStringLiteral("json"));
        QCOMPARE(query.queryItemValue(QStringLiteral("limit")), QStringLiteral("8"));
        QCOMPARE(query.queryItemValue(QStringLiteral("query")),
                 QStringLiteral("release:\"Say \\\"Hi\\\"\" AND artist:\"AC/DC\""));
        QCOMPARE(lmp::coverArtFrontUrl(QStringLiteral("abc")).toString(),
                 QStringLiteral("https://coverartarchive.org/release/abc/front-500"));
        QVERIFY(lmp::coverArtUserAgent().startsWith("LinuxMediaPlayer/"));
        QVERIFY(lmp::coverArtUserAgent().contains("github.com/azwieg103/lmp"));
    }

    void prefersAReleaseWithFrontCover()
    {
        const QByteArray json = R"({
          "releases": [
            {"id":"no-art","title":"Kind of Blue","score":100,"date":"1959-08-17",
             "artist-credit":[{"name":"Miles Davis"}],
             "release-group":{"primary-type":"Single"},
             "cover-art-archive":{"front":false}},
            {"id":"with-art","title":"Kind of Blue","score":80,"date":"1959-08-17",
             "artist-credit":[{"name":"Miles Davis"}],
             "release-group":{"primary-type":"Album"},
             "cover-art-archive":{"front":true}}
          ]
        })";
        QString error;
        const auto matches = lmp::parseMusicBrainzReleases(json, &error);
        QCOMPARE(error, QString());
        QCOMPARE(matches.size(), 2);
        QCOMPARE(matches.first().mbid, QStringLiteral("with-art"));
        QCOMPARE(matches.first().hasFront, true);
    }

    void downloadsTheFrontCoverAndFallsThroughA404()
    {
        QList<QUrl> urls;
        QByteArray seenAgent;
        lmp::CoverArtClient client([&](const QUrl &url, const QByteArray &agent) {
            urls.append(url);
            seenAgent = agent;
            lmp::HttpResponse response;
            response.status = 200;
            if (url.host() == QLatin1String("musicbrainz.org")) {
                response.body = R"({"releases":[
                  {"id":"missing","title":"Blue","score":100,"artist-credit":[{"name":"A"}],
                   "release-group":{"primary-type":"Album"},"cover-art-archive":{"front":true}},
                  {"id":"present","title":"Blue","score":90,"artist-credit":[{"name":"A"}],
                   "release-group":{"primary-type":"Album"},"cover-art-archive":{"front":true}}
                ]})";
            } else if (url.path().contains(QLatin1String("missing"))) {
                response.status = 404;
            } else {
                response.body = QByteArray("jpeg-bytes");
                response.contentType = QStringLiteral("image/jpeg");
            }
            return response;
        });
        const lmp::ArtResult result = client.lookupBest(QStringLiteral("A"), QStringLiteral("Blue"));
        QVERIFY(result.found);
        QCOMPARE(result.match.mbid, QStringLiteral("present"));
        QCOMPARE(result.image, QByteArray("jpeg-bytes"));
        QCOMPARE(seenAgent, lmp::coverArtUserAgent());
        QCOMPARE(urls.size(), 3);
        QVERIFY(urls.at(1).toString().contains(QLatin1String("/release/missing/front-500")));
        QVERIFY(urls.at(2).toString().contains(QLatin1String("/release/present/front-500")));
    }

    void choosesAlbumsThatAreNewOrIncomplete()
    {
        QVERIFY(lmp::albumNeedsOnlineInfo(true, 0, 0));
        QVERIFY(lmp::albumNeedsOnlineInfo(false, 2, 0));
        QVERIFY(lmp::albumNeedsOnlineInfo(false, 0, 1));
        QVERIFY(!lmp::albumNeedsOnlineInfo(false, 0, 0));
    }

    void lookupKeepsTheReleaseWhenTheCoverIsMissing()
    {
        lmp::CoverArtClient client([](const QUrl &url, const QByteArray &) {
            lmp::HttpResponse response;
            response.status = 200;
            if (url.host() == QLatin1String("musicbrainz.org")) {
                response.body = R"({"releases":[
                  {"id":"bare","title":"Blue","score":100,"date":"1959-08-17","artist-credit":[{"name":"A"}],
                   "release-group":{"primary-type":"Album"},"cover-art-archive":{"front":true}}
                ]})";
            } else {
                response.status = 404;
            }
            return response;
        });
        const lmp::ArtResult result = client.lookupBest(QStringLiteral("A"), QStringLiteral("Blue"));
        QVERIFY(!result.found);
        QCOMPARE(result.match.mbid, QStringLiteral("bare"));
        QCOMPARE(result.match.date, QStringLiteral("1959-08-17"));
    }

    void pacesRequestsOneSecondApart()
    {
        lmp::RequestPacer pacer;
        pacer.setIntervalMs(1000);
        qint64 now = 5000;
        QList<qint64> slept;
        pacer.setClock([&] { return now; });
        pacer.setSleeper([&](qint64 ms) {
            slept.append(ms);
            now += ms;
        });
        pacer.acquire();
        pacer.acquire();
        QCOMPARE(slept, QList<qint64>{1000});
        slept.clear();
        now += 1000;
        pacer.acquire();
        QVERIFY(slept.isEmpty());
    }
};

class TestDlna : public QObject {
    Q_OBJECT
private slots:
    void sendsVideoUriAndPlayToRenderer()
    {
        QTemporaryDir videos;
        QVERIFY(videos.isValid());
        const QString path = videos.filePath(QStringLiteral("sample video.mp4"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("video") > 0);
        file.close();
        QTcpServer receiver;
        QVERIFY(receiver.listen(QHostAddress::LocalHost));
        QList<lmp::HttpRequest> calls;
        connect(&receiver, &QTcpServer::newConnection, &receiver, [&] {
            auto *socket = receiver.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket, buffer = QByteArray()]() mutable {
                buffer.append(socket->readAll());
                const auto request = lmp::parseHttpRequest(buffer);
                if (!request.complete) return;
                calls.append(request);
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();
            });
        });
        lmp::StreamServer server(nullptr);
        server.setMediaFolders({}, videos.path(), false);
        QVERIFY(server.start(0));
        lmp::DlnaRenderer renderer;
        renderer.name = QStringLiteral("Test renderer");
        renderer.controlUrl = QStringLiteral("http://127.0.0.1:%1/control").arg(receiver.serverPort());
        QSignalSpy messages(&server, &lmp::StreamServer::statusMessage);
        server.playVideoTo(renderer, path);
        QTRY_COMPARE(calls.size(), 2);
        QVERIFY(lmp::httpHeader(calls.first(), QStringLiteral("soapaction")).contains(QStringLiteral("SetAVTransportURI")));
        QVERIFY(calls.first().body.contains("video/mp4"));
        QVERIFY(calls.first().body.contains("sample%20video.mp4"));
        QVERIFY(lmp::httpHeader(calls.at(1), QStringLiteral("soapaction")).contains(QStringLiteral("#Play")));
        QTRY_VERIFY(!messages.isEmpty());
        server.stop();
    }

    void allowsOnlyLocalDevicesUnlessListed()
    {
        lmp::StreamPolicy policy;
        QVERIFY(lmp::streamAccessAllowed(QStringLiteral("192.168.1.20"), policy));
        QVERIFY(lmp::streamAccessAllowed(QStringLiteral("10.1.2.3"), policy));
        QVERIFY(lmp::streamAccessAllowed(QStringLiteral("172.16.0.4"), policy));
        QVERIFY(lmp::streamAccessAllowed(QStringLiteral("::ffff:192.168.0.8"), policy));
        QVERIFY(!lmp::streamAccessAllowed(QStringLiteral("8.8.8.8"), policy));
        QVERIFY(!lmp::streamAccessAllowed(QStringLiteral("172.32.0.1"), policy));
        policy.denied = {QStringLiteral("192.168.1.20")};
        QVERIFY(!lmp::streamAccessAllowed(QStringLiteral("192.168.1.20"), policy));
        policy.allowAllLocal = false;
        policy.allowed = {QStringLiteral("203.0.113.9")};
        QVERIFY(lmp::streamAccessAllowed(QStringLiteral("203.0.113.9"), policy));
        QVERIFY(!lmp::streamAccessAllowed(QStringLiteral("192.168.1.21"), policy));
    }

    void rejectsRemoteModificationAndServesABrowse()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/song.mp3");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray bytes("audio-bytes");
        file.write(bytes);
        file.close();

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(dir.path() + QStringLiteral("/library.db"), &error), qPrintable(error));
        lmp::TrackRecord track;
        track.path = path;
        track.title = QStringLiteral("Blue Train");
        track.artist = QStringLiteral("John Coltrane");
        track.albumArtist = track.artist;
        track.album = QStringLiteral("Blue Train");
        track.genre = QStringLiteral("Jazz");
        track.folderId = db.addFolder(dir.path());
        const qint64 id = db.upsertTrack(track);
        QVERIFY(id > 0);

        lmp::StreamPolicy policy;
        const QByteArray destroy =
            "<?xml version=\"1.0\"?>"
            "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
            "<u:DestroyObject xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">"
            "<ObjectID>track/1</ObjectID></u:DestroyObject></s:Body></s:Envelope>";
        lmp::HttpRequest denied = lmp::parseHttpRequest(
            "POST /control/contentdirectory HTTP/1.1\r\nHost: 127.0.0.1\r\n"
            "Content-Type: text/xml\r\nSOAPAction: \"urn:schemas-upnp-org:service:ContentDirectory:1#DestroyObject\"\r\n"
            "Content-Length: " + QByteArray::number(destroy.size()) + "\r\n\r\n" + destroy);
        const lmp::DlnaHttpResult blocked = lmp::handleDlnaRequest(
            &db, denied, QStringLiteral("192.168.1.20"), policy, QStringLiteral("Zwiegnet LMP"),
            QStringLiteral("uuid"), QStringLiteral("http://127.0.0.1:9"), 1);
        QCOMPARE(blocked.status, 500);
        QVERIFY(blocked.body.contains("Invalid Action"));
        QFile still(path);
        QVERIFY(still.open(QIODevice::ReadOnly));
        QCOMPARE(still.readAll(), bytes);

        const QByteArray browse =
            "<?xml version=\"1.0\"?>"
            "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
            "<u:Browse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">"
            "<ObjectID>0</ObjectID><BrowseFlag>BrowseDirectChildren</BrowseFlag>"
            "<StartingIndex>0</StartingIndex><RequestedCount>0</RequestedCount>"
            "</u:Browse></s:Body></s:Envelope>";
        lmp::HttpRequest list = lmp::parseHttpRequest(
            "POST /control/contentdirectory HTTP/1.1\r\nHost: 127.0.0.1\r\n"
            "SOAPAction: \"urn:schemas-upnp-org:service:ContentDirectory:1#Browse\"\r\n"
            "Content-Length: " + QByteArray::number(browse.size()) + "\r\n\r\n" + browse);
        const lmp::DlnaHttpResult listed = lmp::handleDlnaRequest(
            &db, list, QStringLiteral("127.0.0.1"), policy, QStringLiteral("Zwiegnet LMP"),
            QStringLiteral("uuid"), QStringLiteral("http://127.0.0.1:9"), 1);
        QCOMPARE(listed.status, 200);
        QVERIFY(QString::fromUtf8(listed.body).contains(QStringLiteral("All Music")));
        QVERIFY(QString::fromUtf8(listed.body).contains(QStringLiteral("Artist")));
        QVERIFY(QString::fromUtf8(listed.body).contains(QStringLiteral("Playlists")));

        lmp::HttpRequest media = lmp::parseHttpRequest(
            "GET /media/" + QByteArray::number(id) + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
        const lmp::DlnaHttpResult audio = lmp::handleDlnaRequest(
            &db, media, QStringLiteral("127.0.0.1"), policy, QStringLiteral("Zwiegnet LMP"),
            QStringLiteral("uuid"), QStringLiteral("http://127.0.0.1:9"), 1);
        QCOMPARE(audio.status, 200);
        QCOMPARE(audio.filePath, QFileInfo(path).absoluteFilePath());
        QCOMPARE(audio.length, bytes.size());

        lmp::HttpRequest outsider = lmp::parseHttpRequest("GET /description.xml HTTP/1.1\r\nHost: x\r\n\r\n");
        QCOMPARE(lmp::handleDlnaRequest(&db, outsider, QStringLiteral("8.8.8.8"), policy, QStringLiteral("Zwiegnet LMP"),
                                        QStringLiteral("uuid"), QStringLiteral("http://127.0.0.1:9"), 1).status, 403);

        const QByteArray description = lmp::dlnaDeviceDescription(QStringLiteral("Zwiegnet LMP"), QStringLiteral("uuid"),
                                                                  QStringLiteral("http://127.0.0.1:9"));
        QVERIFY(description.contains("MediaServer"));
        QVERIFY(description.contains("Zwiegnet LMP"));
        QVERIFY(QFile::exists(path));
    }

    void parsesSuffixAndOpenEndedByteRanges()
    {
        const lmp::ByteRange suffix = lmp::parseByteRange(QStringLiteral("bytes=-500"), 1000);
        QVERIFY(suffix.present);
        QCOMPARE(suffix.start, 500);
        QCOMPARE(suffix.end, 999);

        const lmp::ByteRange whole = lmp::parseByteRange(QStringLiteral("bytes=-500"), 100);
        QVERIFY(whole.present);
        QCOMPARE(whole.start, 0);
        QCOMPARE(whole.end, 99);

        const lmp::ByteRange openEnded = lmp::parseByteRange(QStringLiteral("bytes=200-"), 1000);
        QVERIFY(openEnded.present);
        QCOMPARE(openEnded.start, 200);
        QCOMPARE(openEnded.end, 999);

        const lmp::ByteRange closed = lmp::parseByteRange(QStringLiteral("bytes=0-499"), 1000);
        QVERIFY(closed.present);
        QCOMPARE(closed.start, 0);
        QCOMPARE(closed.end, 499);

        QVERIFY(!lmp::parseByteRange(QStringLiteral("bytes=-0"), 1000).present);
        QVERIFY(!lmp::parseByteRange(QStringLiteral("bytes=-10"), 0).present);
        QVERIFY(!lmp::parseByteRange(QStringLiteral("bytes=1000-"), 1000).present);
        QVERIFY(!lmp::parseByteRange(QStringLiteral("bytes=50-10"), 1000).present);
    }
};

class TestSettings : public QObject {
    Q_OBJECT
private slots:
    void roundTripsAndRejectsBadValues()
    {
        lmp::Settings settings = lmp::Settings::defaults();
        QCOMPARE(settings.streamName, QStringLiteral("Zwiegnet LMP"));
        QVERIFY(settings.rescanOnStartup);
        QVERIFY(settings.scanPicturesOnStartup);
        QVERIFY(settings.scanVideosOnStartup);
        QVERIFY(settings.onlineArtLookup);
        QVERIFY(settings.updateAlbumInfoAfterScan);
        QVERIFY(settings.gapless);
        QVERIFY(settings.showVideoWhenAvailable);
        QVERIFY(settings.neverDeletesSourceFiles());
        settings.streamPort = 80;
        QVERIFY(!settings.validate().isEmpty());
        settings.streamPort = 50555;
        settings.ripPattern = QStringLiteral("nope");
        QVERIFY(!settings.validate().isEmpty());
        settings.ripPattern = QStringLiteral("%albumartist%/%track% %title%");
        QVERIFY(settings.validate().isEmpty());
        QStringList errors;
        const lmp::Settings loaded = lmp::Settings::fromIni(settings.toIni(), &errors);
        QVERIFY(errors.isEmpty());
        QCOMPARE(loaded.streamName, settings.streamName);
        QCOMPARE(loaded.ripPattern, settings.ripPattern);
        QCOMPARE(loaded.streamPort, 50555);
        QCOMPARE(loaded.theme, QStringLiteral("zwiegnet-blue"));
    }

    void discIdAndRipPattern()
    {
        lmp::CdToc toc;
        const int offsets[] = {150, 18901, 39738, 59516, 80977, 104876, 134112};
        for (int i = 0; i < 7; ++i) {
            lmp::CdTrack track;
            track.number = i + 1;
            track.offsetSectors = offsets[i];
            toc.tracks.append(track);
        }
        toc.leadoutSectors = 201687;
        QCOMPARE(lmp::musicBrainzDiscId(toc), QStringLiteral("V4AGzz2SSf7rsqQOPxLaJFLP2gk-"));
        lmp::CdTrack named;
        named.number = 3;
        named.title = QStringLiteral("Blue");
        named.albumArtist = QStringLiteral("Miles");
        named.album = QStringLiteral("Kind");
        QCOMPARE(lmp::expandRipPattern(QStringLiteral("%albumartist%/%album%/%track% %title%"), named, QStringLiteral("flac")),
                 QStringLiteral("Miles/Kind/03 Blue.flac"));
        const lmp::RipPlan plan = lmp::planRip(QStringLiteral("/music"), QStringLiteral("%title%"), QStringLiteral("wav"), 5, named);
        QVERIFY(plan.outputPath.endsWith(QStringLiteral("Blue.wav")));
        QVERIFY(lmp::planRip(QStringLiteral("/music"), QStringLiteral("%title%"), QStringLiteral("nope"), 5, named).error.size() > 0);
    }
};

class TestLibrarySafety : public QObject {
    Q_OBJECT
private slots:
    void scanDoesNotModifySourceFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/keep.mp3");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray bytes("not-a-real-frame-but-still-the-file");
        file.write(bytes);
        file.close();
        const QFileInfo before(path);
        const qint64 size = before.size();
        const QDateTime modified = before.lastModified();

        const lmp::ScanResult result = lmp::scanTree(dir.path(), nullptr, {});
        QCOMPARE(result.tracks.size(), 1);
        QCOMPARE(result.tracks.first().path, QFileInfo(path).absoluteFilePath());

        QFile still(path);
        QVERIFY(still.open(QIODevice::ReadOnly));
        QCOMPARE(still.readAll(), bytes);
        const QFileInfo after(path);
        QCOMPARE(after.size(), size);
        QCOMPARE(after.lastModified(), modified);
    }

    void scanFollowsLinkedFoldersAndStopsOnSymlinkLoops()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString album = dir.path() + QStringLiteral("/album");
        QVERIFY(QDir().mkpath(album));
        const QString track = album + QStringLiteral("/keep.mp3");
        QFile file(track);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("linked-library-track");
        file.close();
        QVERIFY(QFile::link(album, dir.path() + QStringLiteral("/linked-album")));
        QVERIFY(QFile::link(dir.path(), dir.path() + QStringLiteral("/loop")));

        auto future = std::async(std::launch::async, [&] {
            return lmp::scanTree(dir.path(), nullptr, {});
        });
        QVERIFY2(future.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                 "scan stalled on a symlink loop");
        const lmp::ScanResult result = future.get();
        QVERIFY(!result.cancelled);
        QStringList paths;
        for (const auto &entry : result.tracks) {
            paths.append(entry.path);
        }
        QVERIFY(paths.contains(QFileInfo(track).absoluteFilePath()));
        QVERIFY(paths.contains(QFileInfo(dir.path() + QStringLiteral("/linked-album/keep.mp3")).absoluteFilePath()));
    }

    void libraryRemovalDoesNotTouchSourceFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/keep.mp3");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray bytes("keep-me");
        file.write(bytes);
        file.close();

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(dir.path() + QStringLiteral("/library.db"), &error), qPrintable(error));
        const qint64 folder = db.addFolder(dir.path());
        lmp::TrackRecord track;
        track.folderId = folder;
        track.path = path;
        track.title = QStringLiteral("Keep");
        track.artist = QStringLiteral("Ada");
        const qint64 id = db.upsertTrack(track);
        QVERIFY(id > 0);
        const qint64 playlist = db.createPlaylist(QStringLiteral("Road"), &error);
        QVERIFY(db.addToPlaylist(playlist, id));
        QCOMPARE(db.playlistItems(playlist).size(), 1);
        QVERIFY(db.removePlaylistItem(db.playlistItems(playlist).first().itemId));
        QVERIFY(db.removeTrack(id));
        QVERIFY(db.syncFolder(folder, {}));
        QVERIFY(db.removeFolder(folder));

        QFile still(path);
        QVERIFY(still.open(QIODevice::ReadOnly));
        QCOMPARE(still.readAll(), bytes);
    }

    void albumInfoFillsOnlyMissingYearAndDoesNotTouchTheFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/keep.mp3");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray bytes("still-here");
        file.write(bytes);
        file.close();

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(dir.path() + QStringLiteral("/library.db"), &error), qPrintable(error));
        lmp::TrackRecord track;
        track.folderId = db.addFolder(dir.path());
        track.path = path;
        track.title = QStringLiteral("Keep");
        track.artist = QStringLiteral("Ada");
        track.albumArtist = QStringLiteral("Ada");
        track.album = QStringLiteral("Ones");
        track.year = 0;
        QVERIFY(db.upsertTrack(track) > 0);
        QVERIFY(db.setAlbumArtworkIfMissing(QStringLiteral("Ada"), QStringLiteral("Ones"), QStringLiteral("/cache/a.jpg")));
        QCOMPARE(db.albumArtworkPath(QStringLiteral("Ada"), QStringLiteral("Ones")), QStringLiteral("/cache/a.jpg"));
        QVERIFY(db.setAlbumArtworkIfMissing(QStringLiteral("Ada"), QStringLiteral("Ones"), QStringLiteral("/cache/b.jpg")));
        QCOMPARE(db.albumArtworkPath(QStringLiteral("Ada"), QStringLiteral("Ones")), QStringLiteral("/cache/a.jpg"));
        QVERIFY(db.setAlbumYearIfMissing(QStringLiteral("Ada"), QStringLiteral("Ones"), 1959));
        QCOMPARE(db.trackByPath(path).year, 1959);
        QVERIFY(db.setAlbumYearIfMissing(QStringLiteral("Ada"), QStringLiteral("Ones"), 1999));
        QCOMPARE(db.trackByPath(path).year, 1959);

        QFile still(path);
        QVERIFY(still.open(QIODevice::ReadOnly));
        QCOMPARE(still.readAll(), bytes);
    }

    void folderSyncKeepsGrowingAndRespectsTheVehicleCap()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid());
        QVERIFY(device.isValid());
        const QString first = library.path() + QStringLiteral("/a.mp3");
        const QString second = library.path() + QStringLiteral("/b.mp3");
        const QString third = library.path() + QStringLiteral("/c.mp3");
        for (const QString &path : {first, second, third}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QFileInfo(path).baseName().toUtf8() + "udio");
        }

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(library.path() + QStringLiteral("/library.db"), &error), qPrintable(error));
        const qint64 folder = db.addFolder(library.path());
        lmp::TrackRecord record;
        record.folderId = folder;
        record.path = first;
        record.title = QStringLiteral("Alpha");
        record.albumArtist = QStringLiteral("Ada");
        record.album = QStringLiteral("Ones");
        record.trackNumber = 1;
        QVERIFY(db.upsertTrack(record) > 0);
        record.path = second;
        record.title = QStringLiteral("Beta");
        record.trackNumber = 2;
        QVERIFY(db.upsertTrack(record) > 0);

        lmp::DeviceRecord deviceRecord;
        deviceRecord.volumeKey = QStringLiteral("STICK");
        deviceRecord.displayName = QStringLiteral("Car");
        QVERIFY(db.saveDevice(deviceRecord));
        QVERIFY(db.setDeviceSyncFolders(QStringLiteral("STICK"), {folder}));
        QCOMPARE(db.deviceSyncFolders(QStringLiteral("STICK")), QList<qint64>{folder});

        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner");
        options.deviceName = QStringLiteral("Car");
        QList<lmp::TrackMeta> tracks;
        int order = 0;
        for (const lmp::TrackRecord &row : db.tracksForFolder(folder)) {
            lmp::TrackMeta meta;
            meta.libraryKey = row.path;
            meta.sourcePath = row.path;
            meta.title = row.title;
            meta.albumArtist = row.albumArtist;
            meta.artist = row.albumArtist;
            meta.album = row.album;
            meta.trackNumber = row.trackNumber;
            meta.extension = QStringLiteral("mp3");
            meta.sizeBytes = 5;
            meta.sourceMtime = 1;
            meta.playlistName = QStringLiteral("Music");
            meta.orderInPlaylist = order++;
            tracks.append(meta);
        }
        QCOMPARE(tracks.size(), 2);
        const lmp::SyncPlan firstPlan = lmp::buildSyncPlan(tracks, {}, options);
        QCOMPARE(lmp::executeSyncPlan(device.path(), firstPlan, {}, nullptr).copied, 2);
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/Music/Ada/Ones/01 Alpha.mp3")));
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/Music/Ada/Ones/02 Beta.mp3")));
        QVERIFY(QFile::exists(first));

        record.path = third;
        record.title = QStringLiteral("Gamma");
        record.trackNumber = 3;
        QVERIFY(db.upsertTrack(record) > 0);
        tracks.clear();
        order = 0;
        for (const lmp::TrackRecord &row : db.tracksForFolder(folder)) {
            lmp::TrackMeta meta;
            meta.libraryKey = row.path;
            meta.sourcePath = row.path;
            meta.title = row.title;
            meta.albumArtist = row.albumArtist;
            meta.artist = row.albumArtist;
            meta.album = row.album;
            meta.trackNumber = row.trackNumber;
            meta.extension = QStringLiteral("mp3");
            meta.sizeBytes = 5;
            meta.sourceMtime = 1;
            meta.playlistName = QStringLiteral("Music");
            meta.orderInPlaylist = order++;
            tracks.append(meta);
        }
        const lmp::SyncPlan grown = lmp::buildSyncPlan(tracks, lmp::readManifest(device.path()).manifest, options);
        QCOMPARE(grown.copies.size(), 1);
        QCOMPARE(lmp::executeSyncPlan(device.path(), grown, {}, nullptr).copied, 1);
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/Music/Ada/Ones/03 Gamma.mp3")));
        QVERIFY(QFile::exists(third));

        lmp::VehicleProfile profile = lmp::typicalVehicleProfile();
        profile.maxTracks = 1;
        const lmp::SyncPlan limited = lmp::applyVehicleProfile(lmp::buildSyncPlan(tracks, {}, options), profile);
        QCOMPARE(limited.copies.size(), 1);
        QCOMPARE(limited.skipped.size(), 2);
        QCOMPARE(limited.skipped.first().message, QStringLiteral("Exceeds vehicle limit"));
    }
};

class TestVisualizer : public QObject {
    Q_OBJECT
private slots:
    void silenceAndFullScale()
    {
        const QVector<float> silent = lmp::barLevels({-80.f, -90.f});
        QVERIFY(qAbs(silent.at(0)) < 0.001f);
        QVERIFY(qAbs(silent.at(1)) < 0.001f);
        QVERIFY(qAbs(lmp::spectrumEnergy(silent)) < 0.001f);
        QVERIFY(qAbs(lmp::barLevels({0.f}).first() - 1.f) < 0.001f);
    }

    void midpointIsHalf()
    {
        const float level = lmp::barLevels({-40.f}).first();
        QVERIFY(level > 0.49f);
        QVERIFY(level < 0.51f);
        QVERIFY(qAbs(lmp::spectrumEnergy({0.25f, 0.75f}) - 0.5f) < 0.001f);
    }

    void emptyInputStaysEmpty()
    {
        QVERIFY(lmp::barLevels({}).isEmpty());
        QVERIFY(qAbs(lmp::spectrumEnergy({})) < 0.001f);
    }
};

class TestVehicle : public QObject {
    Q_OBJECT
private slots:
    void leavesANormalPlanAlone()
    {
        lmp::TrackMeta track = song(QStringLiteral("The Band"), QStringLiteral("Debut"), 1, QStringLiteral("Song"));
        track.artworkJpeg = QByteArray::fromHex("ffd8ffd9");
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner");
        const lmp::SyncPlan built = lmp::buildSyncPlan({track}, {}, options);
        lmp::VehicleProfile off;
        const lmp::SyncPlan plan = lmp::applyVehicleProfile(built, off);
        QCOMPARE(plan.playlists.size(), 1);
        QCOMPARE(plan.artwork.size(), 2);
        QCOMPARE(plan.relationshipFile, QString());
    }

    void flattensSplitsAndShortens()
    {
        QList<lmp::TrackMeta> tracks;
        for (int number = 1; number <= 5; ++number) {
            tracks.append(song(QStringLiteral("The Band"), QStringLiteral("Debut"), number,
                               QStringLiteral("This Title Is Long %1").arg(number)));
        }
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner");
        lmp::SyncPlan plan = lmp::buildSyncPlan(tracks, {}, options);
        lmp::VehicleProfile profile = lmp::typicalVehicleProfile();
        profile.maxFilesPerFolder = 2;
        profile.maxDepth = 3;
        profile.maxNameLength = 16;
        plan = lmp::applyVehicleProfile(plan, profile);
        QCOMPARE(plan.copies.size(), 5);
        QCOMPARE(plan.playlists.size(), 0);
        QCOMPARE(plan.artwork.size(), 0);
        QCOMPARE(plan.relationshipFile, QStringLiteral(".LMPSync.xml"));
        QVERIFY(plan.orderDirectories);
        QStringList paths;
        for (const lmp::PlannedCopy &copy : plan.copies) {
            paths.append(copy.relativePath);
            QVERIFY2(!copy.relativePath.contains(QStringLiteral("This Title Is Long")), qPrintable(copy.relativePath));
            const QStringList parts = copy.relativePath.split(QLatin1Char('/'));
            QVERIFY(parts.size() <= 3);
            for (const QString &part : parts) {
                QVERIFY(part.size() <= 16);
            }
        }
        QCOMPARE(paths.at(0), QStringLiteral("Music/The Band - Debut/01 This Titl.mp3"));
        QCOMPARE(paths.at(1), QStringLiteral("Music/The Band - Debut/02 This Titl.mp3"));
        QCOMPARE(paths.at(2), QStringLiteral("Music/The Band - D (2)/03 This Titl.mp3"));
        QCOMPARE(paths.at(3), QStringLiteral("Music/The Band - D (2)/04 This Titl.mp3"));
        QCOMPARE(paths.at(4), QStringLiteral("Music/The Band - D (3)/05 This Titl.mp3"));
        QVERIFY(plan.notices.join(QLatin1Char(' ')).contains(QStringLiteral("Split")));
    }

    void warnsInsteadOfExceedingTheTrackCap()
    {
        QList<lmp::TrackMeta> tracks;
        tracks.append(song(QStringLiteral("A"), QStringLiteral("One"), 1, QStringLiteral("Keep")));
        tracks.append(song(QStringLiteral("B"), QStringLiteral("Two"), 1, QStringLiteral("Keep Too")));
        tracks.append(song(QStringLiteral("C"), QStringLiteral("Three"), 1, QStringLiteral("Drop")));
        tracks.append(song(QStringLiteral("D"), QStringLiteral("Four"), 1, QStringLiteral("Drop Too")));
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner");
        lmp::VehicleProfile profile = lmp::typicalVehicleProfile();
        profile.maxTracks = 2;
        const lmp::SyncPlan plan = lmp::applyVehicleProfile(lmp::buildSyncPlan(tracks, {}, options), profile);
        QCOMPARE(plan.copies.size(), 2);
        QCOMPARE(plan.skipped.size(), 2);
        QCOMPARE(plan.skipped.first().message, QStringLiteral("Exceeds vehicle limit"));
        QCOMPARE(plan.copies.first().relativePath, QStringLiteral("Music/A/One/01 Keep.mp3"));
        QCOMPARE(plan.copies.last().relativePath, QStringLiteral("Music/B/Two/01 Keep Too.mp3"));
        QVERIFY(plan.notices.first().startsWith(QStringLiteral("Warning:")));
    }

    void writesHiddenRelationshipAndSkipsNonAudio()
    {
        QTemporaryDir library;
        QTemporaryDir device;
        QVERIFY(library.isValid());
        QVERIFY(device.isValid());
        const QString source = library.path() + QStringLiteral("/song.mp3");
        QFile file(source);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(16, 'a'));
        file.close();

        lmp::TrackMeta track = song(QStringLiteral("The Band"), QStringLiteral("Debut"), 1, QStringLiteral("Song"));
        track.sourcePath = source;
        track.sizeBytes = 16;
        track.artworkJpeg = QByteArray::fromHex("ffd8ffd9");
        lmp::SyncOptions options;
        options.partnershipId = QStringLiteral("partner-car");
        options.deviceName = QStringLiteral("Car");
        lmp::SyncPlan plan = lmp::applyVehicleProfile(lmp::buildSyncPlan({track}, {}, options), lmp::strictVehicleProfile());
        const lmp::SyncReport report = lmp::executeSyncPlan(device.path(), plan, {}, nullptr);
        QCOMPARE(report.fatalError, QString());
        QCOMPARE(report.copied, 1);
        QVERIFY(QFile::exists(device.path() + QStringLiteral("/.LMPSync.xml")));
        QVERIFY(!QFile::exists(device.path() + QStringLiteral("/WMPInfo.xml")));
        QVERIFY(!QFile::exists(device.path() + QStringLiteral("/Playlists/Road.wpl")));
        QVERIFY(!QFile::exists(device.path() + QStringLiteral("/Music/The Band - Debut/Folder.jpg")));
        const lmp::ManifestLoad loaded = lmp::readManifest(device.path());
        QVERIFY(loaded.exists);
        QCOMPARE(loaded.manifest.partnershipId, QStringLiteral("partner-car"));
        QCOMPARE(loaded.manifest.tracks.size(), 1);

        QStringList created;
        const QString folder = device.path() + QStringLiteral("/Music/The Band - Debut");
        QVERIFY(lmp::orderDirectoryForPlayback(folder, {QStringLiteral("01 Song.mp3")}, nullptr, &created));
        QCOMPARE(created, QStringList({QStringLiteral("01 Song.mp3")}));
    }

    void rewritesDirectoryEntriesInRequestedOrder()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        for (const char *name : {"c.mp3", "a.mp3", "b.mp3"}) {
            QFile file(dir.path() + QLatin1Char('/') + QString::fromLatin1(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(name);
        }
        QStringList created;
        QVERIFY(lmp::orderDirectoryForPlayback(dir.path(),
                                               {QStringLiteral("a.mp3"), QStringLiteral("b.mp3"), QStringLiteral("c.mp3")},
                                               nullptr, &created));
        QCOMPARE(created, QStringList({QStringLiteral("a.mp3"), QStringLiteral("b.mp3"), QStringLiteral("c.mp3")}));
        QVERIFY(QFile::exists(dir.path() + QStringLiteral("/b.mp3")));
    }

    void keepsTracksWhenWritingPlaybackOrderBackFails()
    {
        QTemporaryDir parent;
        QVERIFY(parent.isValid());
        const QString album = parent.filePath(QStringLiteral("album"));
        QVERIFY(QDir().mkpath(album));
        const QStringList names = {QStringLiteral("a.mp3"), QStringLiteral("b.mp3"), QStringLiteral("c.mp3")};
        for (const QString &name : names) {
            QFile file(QDir(album).filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(name.toUtf8()), qint64(name.size()));
        }

        QProcess child;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("LD_PRELOAD"), QString::fromUtf8(LMP_FAIL_REORDER_MOVEBACK_LIB));
        child.setProcessEnvironment(env);
        child.start(QString::fromUtf8(LMP_REORDER_MOVEBACK_CHECK), {album});
        QVERIFY(child.waitForFinished(30000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() == 0,
                 (child.readAllStandardError() + child.readAllStandardOutput()).constData());

        for (const QString &name : names) {
            const QString inAlbum = QDir(album).filePath(name);
            const QString inStage = parent.filePath(QStringLiteral(".lmp-reorder/") + name);
            QVERIFY2(QFile::exists(inAlbum) || QFile::exists(inStage), qPrintable(name));
            QFile kept(QFile::exists(inAlbum) ? inAlbum : inStage);
            QVERIFY(kept.open(QIODevice::ReadOnly));
            QCOMPARE(kept.readAll(), name.toUtf8());
        }
    }

    void storesTheProfileAndUpgradesAnOlderDatabase()
    {
        QTemporaryDir dir;
        const QString path = dir.path() + QStringLiteral("/library.db");
        {
            QSqlDatabase raw = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("vehicle-old"));
            raw.setDatabaseName(path);
            QVERIFY(raw.open());
            QSqlQuery query(raw);
            QVERIFY(query.exec(QStringLiteral(
                "CREATE TABLE devices (volume_key TEXT PRIMARY KEY, display_name TEXT,"
                " reserved_percent INTEGER NOT NULL DEFAULT 0, shuffle_what_syncs INTEGER NOT NULL DEFAULT 0,"
                " auto_sync INTEGER NOT NULL DEFAULT 0, partnership_id TEXT, mount_hint TEXT)")));
            QVERIFY(query.exec(QStringLiteral("INSERT INTO devices(volume_key, display_name) VALUES ('OLD', 'Legacy')")));
            raw.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("vehicle-old"));

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(path, &error), qPrintable(error));
        lmp::DeviceRecord legacy = db.device(QStringLiteral("OLD"));
        QCOMPARE(legacy.displayName, QStringLiteral("Legacy"));
        QVERIFY(!legacy.vehicleEnabled);
        QCOMPARE(legacy.vehicleMaxTracks, 2500);

        lmp::DeviceRecord device;
        device.volumeKey = QStringLiteral("CAR");
        device.displayName = QStringLiteral("Head unit");
        lmp::storeVehicleProfile(device, lmp::strictVehicleProfile());
        QVERIFY(db.saveDevice(device));
        const lmp::DeviceRecord loaded = db.device(QStringLiteral("CAR"));
        QVERIFY(loaded.vehicleEnabled);
        QCOMPARE(loaded.vehicleMaxFiles, 255);
        QCOMPARE(loaded.vehicleMaxFolders, 255);
        QCOMPARE(loaded.vehicleMaxTracks, 999);
        QCOMPARE(loaded.vehicleMaxDepth, 3);
        QCOMPARE(loaded.vehicleMaxName, 32);
        QVERIFY(loaded.vehicleSkipPlaylists);
        QVERIFY(loaded.vehicleHideRelationship);
    }

private:
    static lmp::TrackMeta song(const QString &artist, const QString &album, int number, const QString &title)
    {
        lmp::TrackMeta track;
        track.libraryKey = artist + QLatin1Char('/') + album + QLatin1Char('/') + QString::number(number);
        track.sourcePath = QStringLiteral("/music/") + track.libraryKey + QStringLiteral(".mp3");
        track.title = title;
        track.artist = artist;
        track.albumArtist = artist;
        track.album = album;
        track.trackNumber = number;
        track.extension = QStringLiteral("mp3");
        track.sizeBytes = 1000;
        track.sourceMtime = 10;
        track.playlistName = QStringLiteral("Road");
        track.playlistPriority = 0;
        track.orderInPlaylist = number;
        return track;
    }
};

class TestMediaLibrary : public QObject {
    Q_OBJECT
private slots:
    void incrementalIndexRefreshesNestedDirectories()
    {
        QTemporaryDir media;
        QTemporaryDir cache;
        QVERIFY(media.isValid() && cache.isValid());
        QVERIFY(QDir(media.path()).mkpath(QStringLiteral("nested")));
        const auto first = media.filePath(QStringLiteral("nested/first.jpg"));
        const auto second = media.filePath(QStringLiteral("nested/second.jpg"));
        auto touch = [](const QString &path) { QFile file(path); return file.open(QIODevice::WriteOnly); };
        QVERIFY(touch(first));
        const auto extensions = lmp::pictureExtensions();
        QCOMPARE(lmp::indexMediaFiles(cache.path(), media.path(), extensions, true), QStringList{first});
        QCOMPARE(lmp::indexMediaFiles(cache.path(), media.path(), extensions, true), QStringList{first});
        QTest::qWait(10);
        QVERIFY(QFile::remove(first));
        QVERIFY(touch(second));
        QCOMPARE(lmp::indexMediaFiles(cache.path(), media.path(), extensions, true), QStringList{second});
        QVERIFY(lmp::indexMediaFiles(cache.path(), media.path(), extensions, false).isEmpty());
    }

    void videosStayAtTheTopLevelUnlessAsked()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        const QString nested = root + QStringLiteral("/holiday");
        QVERIFY(QDir().mkpath(nested));
        const QByteArray payload("unchanged-bytes");
        const auto write = [&payload](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(payload) == payload.size();
        };
        QVERIFY(write(root + QStringLiteral("/top.jpg")));
        QVERIFY(write(root + QStringLiteral("/clip.mp4")));
        QVERIFY(write(nested + QStringLiteral("/deep.jpg")));
        QVERIFY(write(nested + QStringLiteral("/deep.mp4")));
        QVERIFY(write(root + QStringLiteral("/notes.txt")));
        QVERIFY(write(root + QStringLiteral("/.hidden.jpg")));
        const QFileInfo before(root + QStringLiteral("/clip.mp4"));
        const qint64 size = before.size();
        const QDateTime modified = before.lastModified();

        const QStringList pictures = lmp::listMediaFiles(root, lmp::pictureExtensions(), true);
        const QStringList topVideos = lmp::listMediaFiles(root, lmp::videoExtensions(), false);
        const QStringList allVideos = lmp::listMediaFiles(root, lmp::videoExtensions(), true);
        QCOMPARE(pictures.size(), 2);
        QCOMPARE(topVideos, QStringList({root + QStringLiteral("/clip.mp4")}));
        QCOMPARE(allVideos.size(), 2);
        QVERIFY(!topVideos.contains(nested + QStringLiteral("/deep.mp4")));
        QCOMPARE(lmp::resolveMediaFolder(QString(), true).isEmpty(), false);
        QCOMPARE(lmp::resolveMediaFolder(root, false), QFileInfo(root).absoluteFilePath());
        QVERIFY(lmp::mediaFileAllowed(root + QStringLiteral("/top.jpg"), root, root, false));
        QVERIFY(lmp::mediaFileAllowed(nested + QStringLiteral("/deep.jpg"), root, root, false));
        QVERIFY(!lmp::mediaFileAllowed(nested + QStringLiteral("/deep.mp4"), root, root, false));
        QVERIFY(lmp::mediaFileAllowed(nested + QStringLiteral("/deep.mp4"), root, root, true));
        QVERIFY(!lmp::mediaFileAllowed(root + QStringLiteral("/notes.txt"), root, root, true));

        const QFileInfo after(root + QStringLiteral("/clip.mp4"));
        QCOMPARE(after.size(), size);
        QCOMPARE(after.lastModified(), modified);

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(root + QStringLiteral("/library.db"), &error), qPrintable(error));
        const QByteArray soap =
            "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
            "<u:Browse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">"
            "<ObjectID>videos</ObjectID><BrowseFlag>BrowseDirectChildren</BrowseFlag>"
            "<StartingIndex>0</StartingIndex><RequestedCount>0</RequestedCount>"
            "</u:Browse></s:Body></s:Envelope>";
        const QByteArray browse =
            "POST /control/contentdirectory HTTP/1.1\r\nHost: 127.0.0.1\r\n"
            "SOAPAction: \"urn:schemas-upnp-org:service:ContentDirectory:1#Browse\"\r\n"
            "Content-Length: " + QByteArray::number(soap.size()) + "\r\n\r\n" + soap;
        lmp::HttpRequest request = lmp::parseHttpRequest(browse);
        request.complete = true;
        const lmp::DlnaHttpResult listed = lmp::handleDlnaRequest(
            &db, request, QStringLiteral("127.0.0.1"), {}, QStringLiteral("Zwiegnet LMP"),
            QStringLiteral("uuid"), QStringLiteral("http://127.0.0.1:9"), 1, root, root, false);
        QCOMPARE(listed.status, 200);
        const QString body = QString::fromUtf8(listed.body);
        QVERIFY(body.contains(QStringLiteral("clip.mp4")));
        QVERIFY(body.contains(QStringLiteral("videoItem")));
        QVERIFY(!body.contains(QStringLiteral("deep.mp4")));

        const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(root + QStringLiteral("/top.jpg")));
        lmp::HttpRequest picture = lmp::parseHttpRequest(
            "GET /library/" + encoded.toUtf8() + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
        const lmp::DlnaHttpResult image = lmp::handleDlnaRequest(
            &db, picture, QStringLiteral("127.0.0.1"), {}, QStringLiteral("Zwiegnet LMP"),
            QStringLiteral("uuid"), QStringLiteral("http://127.0.0.1:9"), 1, root, root, false);
        QCOMPARE(image.status, 200);
        QCOMPARE(image.filePath, QFileInfo(root + QStringLiteral("/top.jpg")).absoluteFilePath());
        QFile still(root + QStringLiteral("/top.jpg"));
        QVERIFY(still.open(QIODevice::ReadOnly));
        QCOMPARE(still.readAll(), payload);
    }

    void rejectsSymlinkedSubdirectoryOutsideRoot()
    {
        QTemporaryDir pictures;
        QTemporaryDir videos;
        QTemporaryDir outside;
        QVERIFY(pictures.isValid() && videos.isValid() && outside.isValid());

        const QByteArray secret("outside-secret");
        const auto write = [](const QString &path, const QByteArray &payload) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(payload) == payload.size();
        };
        QVERIFY(write(pictures.path() + QStringLiteral("/inside.jpg"), QByteArray("inside-picture")));
        QVERIFY(write(videos.path() + QStringLiteral("/inside.mp4"), QByteArray("inside-video")));
        QVERIFY(write(outside.path() + QStringLiteral("/secret.jpg"), secret));
        QVERIFY(write(outside.path() + QStringLiteral("/secret.mp4"), secret));
        QVERIFY(QFile::link(outside.path(), pictures.path() + QStringLiteral("/escape")));
        QVERIFY(QFile::link(outside.path(), videos.path() + QStringLiteral("/escape")));

        const QString escapedPicture = pictures.path() + QStringLiteral("/escape/secret.jpg");
        const QString escapedVideo = videos.path() + QStringLiteral("/escape/secret.mp4");
        QVERIFY(QFileInfo::exists(escapedPicture));
        QVERIFY(QFileInfo::exists(escapedVideo));
        QVERIFY(!lmp::mediaFileAllowed(escapedPicture, pictures.path(), videos.path(), true));
        QVERIFY(!lmp::mediaFileAllowed(escapedVideo, pictures.path(), videos.path(), true));
        QVERIFY(lmp::mediaFileAllowed(pictures.path() + QStringLiteral("/inside.jpg"), pictures.path(), videos.path(), true));
        QVERIFY(lmp::mediaFileAllowed(videos.path() + QStringLiteral("/inside.mp4"), pictures.path(), videos.path(), true));

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(pictures.path() + QStringLiteral("/library.db"), &error), qPrintable(error));
        const auto fetch = [&](const QString &path) {
            const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(path));
            lmp::HttpRequest request = lmp::parseHttpRequest(
                "GET /library/" + encoded.toUtf8() + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
            return lmp::handleDlnaRequest(&db, request, QStringLiteral("127.0.0.1"), {},
                                          QStringLiteral("Zwiegnet LMP"), QStringLiteral("uuid"),
                                          QStringLiteral("http://127.0.0.1:9"), 1, pictures.path(),
                                          videos.path(), true);
        };
        QCOMPARE(fetch(escapedPicture).status, 404);
        QCOMPARE(fetch(escapedVideo).status, 404);
        const lmp::DlnaHttpResult allowed = fetch(pictures.path() + QStringLiteral("/inside.jpg"));
        QCOMPARE(allowed.status, 200);
        QCOMPARE(allowed.filePath, QFileInfo(pictures.path() + QStringLiteral("/inside.jpg")).absoluteFilePath());
        QFile leftover(outside.path() + QStringLiteral("/secret.jpg"));
        QVERIFY(leftover.open(QIODevice::ReadOnly));
        QCOMPARE(leftover.readAll(), secret);
    }
};

class TestVideoMatch : public QObject {
    Q_OBJECT
private slots:
    void findsACompanionAndALibraryTitle()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString audio = dir.path() + QStringLiteral("/Swordfish.mp3");
        const QString video = dir.path() + QStringLiteral("/Swordfish.mp4");
        QFile audioFile(audio);
        QVERIFY(audioFile.open(QIODevice::WriteOnly));
        audioFile.write("audio");
        audioFile.close();
        QFile videoFile(video);
        QVERIFY(videoFile.open(QIODevice::WriteOnly));
        videoFile.write("video");
        videoFile.close();
        QCOMPARE(lmp::companionVideoForAudio(audio), QFileInfo(video).absoluteFilePath());
        const QString libraryClip = dir.path() + QStringLiteral("/Miles Davis So What.mkv");
        QFile libraryFile(libraryClip);
        QVERIFY(libraryFile.open(QIODevice::WriteOnly));
        libraryFile.write("clip");
        libraryFile.close();
        const QString matched = lmp::videoMatchingTitle({libraryClip}, QStringLiteral("Miles Davis"), QStringLiteral("So What"));
        QCOMPARE(matched, QFileInfo(libraryClip).absoluteFilePath());
        QVERIFY(lmp::videoMatchingTitle({libraryClip}, QStringLiteral("Miles Davis"), QStringLiteral("Blue in Green")).isEmpty());
        const QString official = dir.path() + QStringLiteral("/Mean To Me (Official Video).mp4");
        QFile officialFile(official);
        QVERIFY(officialFile.open(QIODevice::WriteOnly));
        officialFile.write("mv");
        officialFile.close();
        QCOMPARE(lmp::videoMatchingTitle({official}, QStringLiteral("Joanie Sommers"), QStringLiteral("Mean To Me")),
                 QFileInfo(official).absoluteFilePath());
        const QString uri = lmp::thumbnailFileUri(video);
        QVERIFY(uri.startsWith(QStringLiteral("file:")));
        QVERIFY(uri.contains(QStringLiteral("Swordfish.mp4")));
        QCOMPARE(lmp::freedesktopThumbnail(video), QString());
        QVERIFY(lmp::lmpThumbnailPath(dir.path(), video).endsWith(QStringLiteral(".png")));
    }
};

class TestMetadata : public QObject {
    Q_OBJECT
private slots:
    void parsesAReleaseAndPlansHighAndLowConfidence()
    {
        const QByteArray json =
            "{\"id\":\"rel-1\",\"title\":\"Kind of Blue\",\"date\":\"1959-08-17\","
            "\"artist-credit\":[{\"name\":\"Miles Davis\"}],"
            "\"tags\":[{\"count\":4,\"name\":\"jazz\"},{\"count\":1,\"name\":\"instrumental\"}],"
            "\"media\":[{\"position\":1,\"tracks\":["
            "{\"position\":1,\"title\":\"So What\",\"length\":562000,\"recording\":{\"title\":\"So What\",\"artist-credit\":[{\"name\":\"Miles Davis\"}]}},"
            "{\"position\":2,\"title\":\"Freddie Freeloader\",\"length\":589000,\"recording\":{\"title\":\"Freddie Freeloader\",\"artist-credit\":[{\"name\":\"Miles Davis\"}]}}"
            "]}]}";
        QString error;
        const lmp::CatalogRelease release = lmp::parseMusicBrainzRelease(json, &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(release.title, QStringLiteral("Kind of Blue"));
        QCOMPARE(release.artist, QStringLiteral("Miles Davis"));
        QCOMPARE(release.year, 1959);
        QCOMPARE(release.genre, QStringLiteral("jazz"));
        QCOMPARE(release.tracks.size(), 2);

        lmp::LocalTrackInfo first;
        first.id = 1;
        first.title = QStringLiteral("so what");
        first.artist = QStringLiteral("Miles Davis");
        first.albumArtist = QStringLiteral("Miles Davis");
        first.album = QStringLiteral("Kind of Blue");
        first.durationMs = 562100;
        lmp::LocalTrackInfo second = first;
        second.id = 2;
        second.title = QStringLiteral("Track 2");
        second.durationMs = 589200;
        const lmp::MetadataPlan strong = lmp::planAlbumInfo({first, second}, {release}, {});
        QCOMPARE(strong.automatic.size(), 2);
        QVERIFY(strong.review.isEmpty());
        QCOMPARE(strong.automatic.last().fields.title, QStringLiteral("Freddie Freeloader"));
        QVERIFY(strong.automatic.first().confidence >= lmp::kMetadataAutoConfidence);

        second.album = QStringLiteral("Blue");
        first.album = QStringLiteral("Blue");
        const lmp::MetadataPlan weaker = lmp::planAlbumInfo({first, second}, {release}, {});
        QVERIFY(weaker.automatic.isEmpty());
        QCOMPARE(weaker.review.size(), 2);
        QVERIFY(weaker.review.first().confidence >= lmp::kMetadataReviewConfidence);
        QVERIFY(weaker.review.first().confidence < lmp::kMetadataAutoConfidence);

        lmp::FingerprintHit hit;
        hit.trackId = 9;
        hit.score = 96;
        hit.title = QStringLiteral("So What");
        hit.artist = QStringLiteral("Miles Davis");
        hit.album = QStringLiteral("Kind of Blue");
        lmp::LocalTrackInfo lonely;
        lonely.id = 9;
        lonely.title = QStringLiteral("Completely Different");
        lonely.artist = QStringLiteral("Someone");
        lonely.album = QStringLiteral("Elsewhere");
        const lmp::MetadataPlan fingerprint = lmp::planAlbumInfo({lonely}, {}, {hit});
        QCOMPARE(fingerprint.automatic.size(), 0);
        QCOMPARE(fingerprint.review.size(), 1);
        QCOMPARE(fingerprint.review.first().fields.title, QStringLiteral("So What"));

        const QByteArray acoust =
            "{\"status\":\"ok\",\"results\":[{\"score\":0.96,\"recordings\":[{\"title\":\"So What\","
            "\"artists\":[{\"name\":\"Miles Davis\"}],\"releasegroups\":[{\"id\":\"rg\",\"title\":\"Kind of Blue\"}]}]}]}";
        const QList<lmp::FingerprintHit> parsed = lmp::parseAcoustIdLookup(acoust, &error);
        QCOMPARE(parsed.size(), 1);
        QCOMPARE(parsed.first().score, 96);
        QCOMPARE(parsed.first().album, QStringLiteral("Kind of Blue"));
        const lmp::FpcalcResult fp = lmp::parseFpcalcJson("{\"duration\":134.4,\"fingerprint\":\"ABC\"}");
        QVERIFY(fp.ok);
        QCOMPARE(fp.fingerprint, QStringLiteral("ABC"));
        QCOMPARE(fp.durationSeconds, 134);
    }

    void applyUpdatesTheLibraryAndLeavesTheFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/keep.mp3");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray bytes("do-not-delete-or-rewrite");
        file.write(bytes);
        file.close();

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(dir.path() + QStringLiteral("/library.db"), &error), qPrintable(error));
        lmp::TrackRecord track;
        track.folderId = db.addFolder(dir.path());
        track.path = path;
        track.title = QStringLiteral("Track 2");
        track.artist = QStringLiteral("Miles Davis");
        track.albumArtist = track.artist;
        track.album = QStringLiteral("Kind of Blue");
        track.genre = QStringLiteral("jazz");
        track.year = 1959;
        track.durationMs = 589200;
        const qint64 id = db.upsertTrack(track);
        QVERIFY(id > 0);

        lmp::InfoProposal proposal;
        proposal.trackId = id;
        proposal.confidence = 100;
        proposal.fields.title = QStringLiteral("Freddie Freeloader");
        proposal.fields.artist = track.artist;
        proposal.fields.albumArtist = track.albumArtist;
        proposal.fields.album = track.album;
        proposal.fields.genre = track.genre;
        proposal.fields.year = 1959;
        proposal.fields.trackNumber = 2;
        proposal.fields.discNumber = 1;
        QVERIFY2(lmp::applyInfoProposal(&db, proposal, false, &error), qPrintable(error));
        QCOMPARE(db.track(id).title, QStringLiteral("Freddie Freeloader"));
        QCOMPARE(db.metadataReviews(QStringLiteral("applied")).size(), 1);
        QFile still(path);
        QVERIFY(still.open(QIODevice::ReadOnly));
        QCOMPARE(still.readAll(), bytes);
        still.close();

        QVERIFY(lmp::revertTrackInfo(&db, id, false, &error));
        QCOMPARE(db.track(id).title, QStringLiteral("Track 2"));
        QVERIFY(!db.trackOriginal(id).found);
        QVERIFY(still.open(QIODevice::ReadOnly));
        QCOMPARE(still.readAll(), bytes);
    }
};

class TestSearch : public QObject {
    Q_OBJECT
private slots:
    void matchesEveryWordAcrossFields()
    {
        QVERIFY(lmp::matchesQuery({QStringLiteral("So What"), QStringLiteral("Miles Davis")}, QString()));
        QVERIFY(lmp::matchesQuery({QStringLiteral("So What"), QStringLiteral("Miles Davis")}, QStringLiteral("  ")));
        QVERIFY(lmp::matchesQuery({QStringLiteral("So What"), QStringLiteral("Miles Davis")}, QStringLiteral("miles")));
        QVERIFY(lmp::matchesQuery({QStringLiteral("So What"), QStringLiteral("Miles Davis")}, QStringLiteral("WHAT miles")));
        QVERIFY(!lmp::matchesQuery({QStringLiteral("So What"), QStringLiteral("Miles Davis")}, QStringLiteral("coltrane")));
        QVERIFY(!lmp::matchesQuery({QStringLiteral("Freddie Freeloader")}, QStringLiteral("freddie blue")));
    }
};

class TestSecondLaunch : public QObject {
    Q_OBJECT
private slots:
    void corruptDatabaseIsReplaced()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/library.db");
        QFile garbage(path);
        QVERIFY(garbage.open(QIODevice::WriteOnly));
        garbage.write("this is not sqlite");
        garbage.close();

        lmp::Database db;
        QString error;
        QVERIFY2(db.open(path, &error), qPrintable(error));
        QVERIFY(db.isOpen());
        QVERIFY(db.addFolder(dir.path()) > 0);
        QVERIFY(QFile::exists(path + QStringLiteral(".broken")));
    }

    void startsTwiceAndPlaysWithoutAWindowedVideoSink()
    {
        const QString lmp = QCoreApplication::applicationDirPath() + QStringLiteral("/lmp");
        if (!QFileInfo::exists(lmp)) {
            QSKIP("lmp is not beside lmp-tests");
        }
        QTemporaryDir home;
        QVERIFY(home.isValid());
        const QString data = home.path() + QStringLiteral("/data");
        const QString config = home.path() + QStringLiteral("/config");
        const QString cache = home.path() + QStringLiteral("/cache");
        QVERIFY(QDir().mkpath(data));
        QVERIFY(QDir().mkpath(config));
        QVERIFY(QDir().mkpath(cache));
        const QString wav = home.path() + QStringLiteral("/song.wav");
        QFile audio(wav);
        QVERIFY(audio.open(QIODevice::WriteOnly));
        audio.write(wavFile());
        audio.close();
        const QString shot = home.path() + QStringLiteral("/shot.png");

        QVERIFY2(runLmp(lmp, {QStringLiteral("--screenshot"), shot}, data, config, cache) == 0, "first launch failed");
        QVERIFY(QFile::exists(shot));
        QByteArray playbackLog;
        QVERIFY2(runLmp(lmp, {QStringLiteral("--play"), wav}, data, config, cache, &playbackLog) == 0, "playback launch failed");
        QVERIFY2(!playbackLog.contains("pad problem"), playbackLog.constData());
        QVERIFY2(!playbackLog.contains("Internal GStreamer error"), playbackLog.constData());
        QVERIFY2(runLmp(lmp, {QStringLiteral("--play"), wav}, data, config, cache) == 0, "second playback launch failed");

        QFile library(data + QStringLiteral("/library.db"));
        QVERIFY(library.open(QIODevice::WriteOnly | QIODevice::Truncate));
        library.write("not a database");
        library.close();
        QFile settings(config + QStringLiteral("/lmp.conf"));
        QVERIFY(settings.open(QIODevice::WriteOnly | QIODevice::Truncate));
        settings.write(QByteArray("\0broken-settings", 16));
        settings.close();
        QVERIFY2(runLmp(lmp, {QStringLiteral("--play"), wav}, data, config, cache) == 0,
                 "launch with corrupt library and settings failed");

        lmp::Database recovered;
        QString error;
        QVERIFY2(recovered.open(data + QStringLiteral("/library.db"), &error), qPrintable(error));
        QVERIFY(QFile::exists(data + QStringLiteral("/library.db.broken"))
                || QDir(data).entryList({QStringLiteral("library.db.broken*")}).size() > 0);
    }

private:
    static QByteArray wavFile()
    {
        const int rate = 8000;
        const QByteArray pcm(rate * 2, '\0');
        QByteArray file;
        QDataStream stream(&file, QIODevice::WriteOnly);
        stream.setByteOrder(QDataStream::LittleEndian);
        stream.writeRawData("RIFF", 4);
        stream << quint32(36 + pcm.size());
        stream.writeRawData("WAVE", 4);
        stream.writeRawData("fmt ", 4);
        stream << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2) << quint16(2) << quint16(16);
        stream.writeRawData("data", 4);
        stream << quint32(pcm.size());
        file.append(pcm);
        return file;
    }

    static int runLmp(const QString &program, const QStringList &args, const QString &data, const QString &config,
                      const QString &cache, QByteArray *errorOut = nullptr)
    {
        QProcess process;
        process.setProcessChannelMode(QProcess::SeparateChannels);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        env.insert(QStringLiteral("LMP_DATA_DIR"), data);
        env.insert(QStringLiteral("LMP_CONFIG_DIR"), config);
        env.insert(QStringLiteral("LMP_CACHE_DIR"), cache);
        env.insert(QStringLiteral("LMP_NO_RESCAN"), QStringLiteral("1"));
        env.insert(QStringLiteral("ASAN_OPTIONS"), QStringLiteral("detect_leaks=0:halt_on_error=1:abort_on_error=1"));
        process.setProcessEnvironment(env);
        process.start(program, args);
        if (!process.waitForStarted(5000) || !process.waitForFinished(20000)) {
            process.kill();
            process.waitForFinished(2000);
            const QByteArray err = process.readAllStandardError();
            if (errorOut) {
                *errorOut = err;
            }
            qWarning("%s", err.constData());
            return -1;
        }
        const QByteArray err = process.readAllStandardError();
        if (errorOut) {
            *errorOut = err;
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            qWarning("%s", err.constData());
            return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : 128;
        }
        return 0;
    }
};

class TestSession : public QObject {
    Q_OBJECT
private slots:
    void styleAndSinksAreSharedByGnomeAndKde()
    {
        QCOMPARE(lmp::widgetStyleName(), QStringLiteral("Fusion"));
        const QStringList audio = lmp::preferredAudioSinks();
        QVERIFY(audio.contains(QStringLiteral("autoaudiosink")));
        QVERIFY(audio.contains(QStringLiteral("pipewiresink")));
        QVERIFY(audio.contains(QStringLiteral("pulsesink")));
        QVERIFY(audio.indexOf(QStringLiteral("autoaudiosink")) < audio.indexOf(QStringLiteral("fakesink")));
        QVERIFY(lmp::videoSinkNeedsNativeWindow(QStringLiteral("xvimagesink")));
        QVERIFY(lmp::videoSinkNeedsNativeWindow(QStringLiteral("waylandsink")));
        QVERIFY(lmp::videoSinkNeedsNativeWindow(QStringLiteral("gtkwaylandsink")));
        QVERIFY(lmp::videoSinkNeedsNativeWindow(QStringLiteral("glimagesink")));
        QVERIFY(!lmp::videoSinkNeedsNativeWindow(QStringLiteral("appsink")));
        QVERIFY(!lmp::videoSinkNeedsNativeWindow(QStringLiteral("fakesink")));
    }
};

class TestLibraryPersistence : public QObject {
    Q_OBJECT
private slots:
    void folderAndTracksSurviveReopen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.path() + QStringLiteral("/library.db");
        const QString song = dir.path() + QStringLiteral("/Song.mp3");
        QFile file(song);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("audio");
        file.close();
        {
            lmp::Database db;
            QString error;
            QVERIFY2(db.open(dbPath, &error), qPrintable(error));
            const qint64 folder = db.addFolder(dir.path());
            QVERIFY(folder > 0);
            lmp::TrackRecord track;
            track.folderId = folder;
            track.path = song;
            track.title = QStringLiteral("Song");
            track.artist = QStringLiteral("brett");
            track.albumArtist = QStringLiteral("Brett");
            track.album = QStringLiteral("Gold");
            track.mtimeSecs = 10;
            track.sizeBytes = 5;
            QVERIFY(db.upsertTrack(track) > 0);
            QString playlistError;
            const qint64 playlist = db.createPlaylist(QStringLiteral("Road"), &playlistError);
            QVERIFY(playlist > 0);
            QVERIFY(db.addToPlaylist(playlist, db.trackByPath(song).id));
            lmp::Database::PlaylistGap gap;
            gap.sourcePath = QStringLiteral("C:/Music/Missing.mp3");
            gap.title = QStringLiteral("Missing");
            QVERIFY(db.addPlaylistGap(playlist, gap));
        }
        lmp::Database again;
        QString error;
        QVERIFY2(again.open(dbPath, &error), qPrintable(error));
        QCOMPARE(again.folders().size(), 1);
        QCOMPARE(again.allTracks().size(), 1);
        QCOMPARE(again.tracksForArtist(QStringLiteral("BRETT")).size(), 1);
        QCOMPARE(again.playlists().size(), 1);
        QCOMPARE(again.playlistItems(again.playlists().first().id).size(), 1);
        QCOMPARE(again.playlistGaps(again.playlists().first().id).size(), 1);
        QVERIFY(again.syncFolder(again.folders().first().id, {}));
        QCOMPARE(again.allTracks().size(), 1);
        QVERIFY(!lmp::libraryFileErrorIsCorrupt(QStringLiteral("no such column: play_count")));
        QVERIFY(lmp::libraryFileErrorIsCorrupt(QStringLiteral("file is not a database")));
    }

    void windowsWplResolvesWithoutAHardCodedHome()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString song = dir.path() + QStringLiteral("/Artist/Album/01 Song.mp3");
        QVERIFY(QDir().mkpath(QFileInfo(song).absolutePath()));
        QFile audio(song);
        QVERIFY(audio.open(QIODevice::WriteOnly));
        audio.write("x");
        audio.close();
        const QString playlistDir = dir.path() + QStringLiteral("/Playlists");
        QVERIFY(QDir().mkpath(playlistDir));
        const QString wpl = playlistDir + QStringLiteral("/Mix.wpl");
        QFile file(wpl);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("<?wpl version=\"1.0\"?><smil><body><seq>"
                   "<media src=\"C:\\Listener\\Music\\Artist\\Album\\01 Song.mp3\"/>"
                   "<media src=\"\\\\nas\\share\\Artist\\Album\\01 Song.mp3\"/>"
                   "<media src=\"..\\Artist\\Album\\01 Song.wma\"/>"
                   "<media src=\"C:\\Listener\\Music\\A &amp; B\\O&apos;Brien.mp3\" trackTitle=\"O'Brien\" trackArtist=\"A &amp; B\"/>"
                   "</seq></body></smil>");
        file.close();
        const lmp::PlaylistDocument document = lmp::readPlaylistFile(wpl);
        QCOMPARE(document.entries.size(), 4);
        lmp::LibraryTrackRef library;
        library.id = 7;
        library.path = song;
        library.title = QStringLiteral("Song");
        library.artist = QStringLiteral("Artist");
        library.album = QStringLiteral("Album");
        library.durationMs = 180000;
        const auto resolved = lmp::resolvePlaylist(document, wpl, {library}, {}, [](const QString &path) {
            return QFileInfo::exists(path);
        });
        QCOMPARE(resolved.size(), 4);
        QVERIFY2(resolved.at(0).best.path.endsWith(QStringLiteral("01 Song.mp3")), qPrintable(resolved.at(0).best.reason));
        QVERIFY(resolved.at(0).best.confidence >= 75);
        QVERIFY(resolved.at(1).best.confidence >= 75);
        QCOMPARE(QFileInfo(resolved.at(2).best.path).absoluteFilePath(), QFileInfo(song).absoluteFilePath());
        QVERIFY(resolved.at(3).source.contains(QStringLiteral("O'Brien")) || resolved.at(3).normalized.contains(QStringLiteral("O'Brien")));
        const QString prefix = lmp::longestCommonPathPrefix({resolved.at(0).normalized, resolved.at(3).normalized});
        QVERIFY2(prefix.contains(QStringLiteral("Listener/Music"), Qt::CaseInsensitive), qPrintable(prefix));
        const QString rewritten = lmp::applyRewrites(resolved.at(0).normalized, {{prefix, dir.path()}});
        QVERIFY2(QFileInfo(rewritten).absoluteFilePath() == QFileInfo(song).absoluteFilePath()
                     || rewritten.endsWith(QStringLiteral("Artist/Album/01 Song.mp3")),
                 qPrintable(rewritten));
    }

    void groupsPlaylistsWithTheSameSongsOrName()
    {
        lmp::PlaylistSnapshot first;
        first.id = 1;
        first.name = QStringLiteral("Road");
        first.filePath = QStringLiteral("/data/Music/Playlists/Road.wpl");
        first.trackPaths = {QStringLiteral("/music/a.mp3"), QStringLiteral("/music/b.mp3")};
        lmp::PlaylistSnapshot copy = first;
        copy.id = 2;
        copy.filePath = QStringLiteral("/home/Music/Playlists/Road.wpl");
        lmp::PlaylistSnapshot other;
        other.id = 3;
        other.name = QStringLiteral("Road");
        other.filePath = QStringLiteral("/tmp/Road.m3u");
        other.trackPaths = {QStringLiteral("/music/c.mp3")};
        const QList<lmp::DuplicatePlaylistGroup> groups = lmp::duplicatePlaylistGroups({first, copy, other});
        QVERIFY(groups.size() >= 2);
        QCOMPARE(groups.first().reason, QStringLiteral("Same songs"));
        QCOMPARE(groups.first().indexes, QList<int>({0, 1}));
        const QString directory = lmp::playlistSaveDirectory();
        QVERIFY(directory.endsWith(QStringLiteral("Playlists")));
        QVERIFY(QFileInfo(directory).isDir());
    }
};

class TestVideoFrames : public QObject {
    Q_OBJECT
private slots:
    void generatedPictureReachesTheAppsink()
    {
        gst_init(nullptr, nullptr);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("bars.ogg"));
        const QByteArray pipeline = QByteArray("videotestsrc num-buffers=8 pattern=smpte ! videoconvert ! theoraenc ! oggmux ! filesink location=\"")
            + QFile::encodeName(path) + '"';
        GError *error = nullptr;
        GstElement *bin = gst_parse_launch(pipeline.constData(), &error);
        if (!bin || error) {
            if (error) {
                g_error_free(error);
            }
            if (bin) {
                gst_object_unref(bin);
            }
            QSKIP("videotestsrc/theoraenc is not installed");
        }
        gst_element_set_state(bin, GST_STATE_PLAYING);
        GstBus *bus = gst_element_get_bus(bin);
        GstMessage *message = gst_bus_timed_pop_filtered(
            bus, 20 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_ERROR | GST_MESSAGE_EOS));
        QByteArray failure;
        if (!message || GST_MESSAGE_TYPE(message) != GST_MESSAGE_EOS) {
            if (message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
                GError *gstError = nullptr;
                gst_message_parse_error(message, &gstError, nullptr);
                failure = gstError ? gstError->message : "encode failed";
                if (gstError) {
                    g_error_free(gstError);
                }
            } else {
                failure = "timed out encoding the test video";
            }
        }
        if (message) {
            gst_message_unref(message);
        }
        gst_element_set_state(bin, GST_STATE_NULL);
        gst_object_unref(bus);
        gst_object_unref(bin);
        QVERIFY2(failure.isEmpty(), failure.constData());
        QVERIFY(QFileInfo::exists(path));

        lmp::PlaybackEngine engine;
        engine.setOutputDevice(QStringLiteral("fakesink"));
        QSignalSpy frames(&engine, &lmp::PlaybackEngine::videoFrameReady);
        engine.playVideo(path);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 1, 8000);
        const QImage image = frames.at(0).at(0).value<QImage>();
        QVERIFY(!image.isNull());
        QVERIFY(image.width() >= 16);
        QVERIFY(image.height() >= 16);
        QTRY_VERIFY_WITH_TIMEOUT(engine.hasVideo(), 2000);
    }
};

class TestVolume : public QObject {
    Q_OBJECT
private slots:
    void staysLinearThroughUnityAndCubicAboveIt()
    {
        QCOMPARE(lmp::playbackGainForPercent(0), 0.0);
        QCOMPARE(lmp::playbackGainForPercent(50), 0.5);
        QCOMPARE(lmp::playbackGainForPercent(100), 1.0);
        QVERIFY(lmp::playbackGainForPercent(150) > 1.0);
        QCOMPARE(lmp::playbackGainForPercent(200), 8.0);
        QCOMPARE(lmp::mprisVolumeForPercent(150), 1.5);
        QVERIFY(lmp::volumeCeilingAllowed(200));
        QVERIFY(!lmp::volumeCeilingAllowed(180));
    }
};

int main(int argc, char **argv)
{
    // Qt 6.10 refuses QSqlDatabase unless a QCoreApplication already exists.
    // Each QTest::qExec creates and destroys its own application, and a second
    // one in the same process does not satisfy that check.
    QCoreApplication app(argc, argv);
    int status = 0;
    TestAudioLevels audioLevels;
    status |= QTest::qExec(&audioLevels, argc, argv);
    TestNaming naming;
    status |= QTest::qExec(&naming, argc, argv);
    TestPlaylists playlists;
    status |= QTest::qExec(&playlists, argc, argv);
    TestSync sync;
    status |= QTest::qExec(&sync, argc, argv);
    TestLibrary library;
    status |= QTest::qExec(&library, argc, argv);
    TestDevices devices;
    status |= QTest::qExec(&devices, argc, argv);
    TestCoverArt covers;
    status |= QTest::qExec(&covers, argc, argv);
    TestVehicle vehicle;
    status |= QTest::qExec(&vehicle, argc, argv);
    TestVisualizer visualizer;
    status |= QTest::qExec(&visualizer, argc, argv);
    TestLibrarySafety librarySafety;
    status |= QTest::qExec(&librarySafety, argc, argv);
    TestDlna dlna;
    status |= QTest::qExec(&dlna, argc, argv);
    TestSettings settingsModel;
    status |= QTest::qExec(&settingsModel, argc, argv);
    TestMetadata metadata;
    status |= QTest::qExec(&metadata, argc, argv);
    TestMediaLibrary mediaLibrary;
    status |= QTest::qExec(&mediaLibrary, argc, argv);
    TestVideoMatch videoMatch;
    status |= QTest::qExec(&videoMatch, argc, argv);
    TestSearch search;
    status |= QTest::qExec(&search, argc, argv);
    TestSecondLaunch secondLaunch;
    status |= QTest::qExec(&secondLaunch, argc, argv);
    TestSession session;
    status |= QTest::qExec(&session, argc, argv);
    TestLibraryPersistence persistence;
    status |= QTest::qExec(&persistence, argc, argv);
    TestVolume volumeGain;
    status |= QTest::qExec(&volumeGain, argc, argv);
    TestVideoFrames videoFrames;
    status |= QTest::qExec(&videoFrames, argc, argv);
    return status;
}

#include "test_main.moc"
