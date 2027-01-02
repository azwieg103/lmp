#include <QTreeWidgetItemIterator>
#include <QDebug>
#include <QElapsedTimer>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include "Mpris.h"

#include "Session.h"

#include "CoverArtService.h"
#include "MetadataService.h"
#include "CdRip.h"
#include "NowPlayingView.h"
#include "OptionsDialog.h"
#include "StreamServer.h"
#include "Dialogs.h"
#include "Manifest.h"
#include "Naming.h"
#include "MediaLibrary.h"
#include "Paths.h"
#include "PlaybackEngine.h"
#include "PlaylistResolve.h"
#include "Playlists.h"
#include "Search.h"
#include "SyncExecute.h"
#include "SyncLog.h"
#include "SyncPlan.h"
#include "UDisksReformat.h"
#include "UsbReformat.h"
#include "TagReader.h"
#include "Thumbnails.h"
#include "Vehicle.h"
#include "TransportBar.h"

#include <QActionGroup>
#include <QApplication>
#include <QDataStream>
#include <QGuiApplication>
#include <QScreen>
#include <QShowEvent>
#include <QBuffer>
#include <QCloseEvent>
#include <QCheckBox>
#include <QColor>
#include <QDateTime>
#include <QSet>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QEvent>
#include <QKeyEvent>
#include <QHash>
#include <QStyle>
#include <QUrl>
#include <QHeaderView>
#include <QScrollArea>
#include <QSizePolicy>
#include <QToolButton>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QPlainTextEdit>
#include <QImage>
#include <QImageReader>
#include <QListView>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPointer>
#include <QMessageBox>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QProcess>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSettings>
#include <QSignalBlocker>
#include <QStorageInfo>
#include <QResizeEvent>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QDBusConnection>
#include <sys/stat.h>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QStatusBar>
#include <QSystemTrayIcon>
#include <QThread>
#include <QThreadPool>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <QtConcurrent>

#include <algorithm>
#include <exception>

namespace lmp {
namespace {

void desktopNotification(const QString &summary, const QString &body, const QString &artPath);

const char *kTrackMime = "application/x-lmp-track-ids";

QPixmap zwiegnetMark(int height)
{
    const QPixmap source(QStringLiteral(":/brand/lmp-icon.png"));
    if (source.isNull() || height <= 0) {
        return {};
    }
    return source.scaledToHeight(height, Qt::SmoothTransformation);
}

QString theme()
{
    return QStringLiteral(
        "QMainWindow { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #12386e, stop:1 #071833); }"
        "QMenuBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3d86e0, stop:0.45 #1a56b0, stop:1 #0e3a78);"
        " color: white; border-bottom: 1px solid #9ec7ff; }"
        "QMenuBar::item { padding: 5px 12px; background: transparent; color: white; }"
        "QMenuBar::item:selected { background: rgba(255, 255, 255, 70); }"
        "QMenu { background: #f7f7f7; color: #111111; }"
        "QMenu::item:selected { background: #1e4f9c; color: white; }"
        "#header { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #5aa2f2, stop:0.18 #1e6fd4, stop:0.55 #0e3a78, stop:1 #0a2754);"
        " border-bottom: 3px solid #11E365; }"
        "#brand { color: white; font-weight: 700; font-size: 15px; }"
        "#viewTitle { color: white; font-size: 16px; }"
        "#transport { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3d86e0, stop:0.12 #12386e, stop:1 #061833);"
        " border-top: 1px solid #d6e8ff; }"
        "#transport QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f4f8ff, stop:0.22 #7eb6ff, stop:0.5 #1e6fd4, stop:1 #0a2754);"
        " color: white; border: 1px solid #d6e8ff; border-radius: 6px; padding: 2px 8px; }"
        "#transport QPushButton:hover, #transport QPushButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:0.3 #9ec7ff, stop:1 #1e6fd4); }"
        "#sideTransport { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3d86e0, stop:0.12 #12386e, stop:1 #061833);"
        " border-top: 1px solid #d6e8ff; }"
        "#sideTransport QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f4f8ff, stop:0.22 #7eb6ff, stop:0.5 #1e6fd4, stop:1 #0a2754);"
        " color: white; border: 1px solid #d6e8ff; border-radius: 6px; padding: 2px 8px; }"
        "#sideTransport QPushButton:hover, #sideTransport QPushButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:0.3 #9ec7ff, stop:1 #1e6fd4); }"
        "QTreeWidget, QTableWidget { background: #12386e; color: #f4f7fb; alternate-background-color: #16407a;"
        " gridline-color: #1d4d8c; selection-background-color: #1e6fd4; selection-color: white; }"
        "QHeaderView::section { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #1e6fd4, stop:1 #0e3a78);"
        " color: #e8eef8; padding: 4px; border: none; }"
        "QLabel, QCheckBox, QRadioButton, QGroupBox { color: #EAF2FF; }"
        "QLabel:disabled, QCheckBox:disabled, QRadioButton:disabled, QPushButton:disabled,"
        " QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QPlainTextEdit:disabled { color: #C5D4EE; }"
        "QCheckBox::indicator, QRadioButton::indicator { width: 16px; height: 16px; border: 1px solid #d6e8ff;"
        " background: #0a2754; border-radius: 3px; }"
        "QCheckBox::indicator:checked, QRadioButton::indicator:checked { background: #5aa2f2; border: 1px solid #EAF2FF; }"
        "QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { border-color: #C5D4EE; background: #12386e; }"
        "QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit, QTextEdit, QListWidget {"
        " background: #0a2754; color: #EAF2FF; border: 1px solid #7eb6ff; border-radius: 4px; padding: 4px;"
        " selection-background-color: #1e6fd4; selection-color: white; }"
        "QComboBox QAbstractItemView, QSpinBox, QAbstractSpinBox { background: #0a2754; color: #EAF2FF; }"
        "#librarySearch { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #8ec2ff, stop:0.14 #3d8eef, stop:0.48 #1456a8, stop:1 #0a2754);"
        " color: #f4f7fb; border: 1px solid #d6e8ff; border-radius: 9px; padding: 2px 10px;"
        " selection-background-color: #11E365; selection-color: #071833; }"
        "#librarySearch:focus { border: 1px solid #11E365; }"
        "#searchScope { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #4b97ef, stop:0.45 #1456a8, stop:1 #0a2754);"
        " color: white; border: 1px solid #d6e8ff; border-radius: 9px; padding: 2px 8px; }"
        "#searchScope::drop-down { border: none; width: 16px; }"
        "#searchScope QAbstractItemView { background: #0e3a78; color: white; selection-background-color: #1e6fd4; selection-color: white; }"
        "QTabWidget::pane { background: #12386e; border: 1px solid #1d4d8c; }"
        "QTabBar::tab { background: #0e3a78; color: #d6e4f5; padding: 7px 16px; }"
        "QTabBar::tab:selected { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #5aa2f2, stop:1 #1e6fd4); color: white; }"
        "QMainWindow QLabel { color: #e8eef8; }"
        "QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3d86e0, stop:0.48 #1e6fd4, stop:0.52 #0e3a78, stop:1 #071833);"
        " color: white; border: 1px solid #9ec7ff; border-radius: 4px; padding: 4px 10px; }"
        "QPushButton:hover, QPushButton:checked { background: #1e6fd4; }"
        "QSlider::groove:horizontal { height: 8px; background: #061833; border: 1px solid #9ec7ff; border-radius: 4px; }"
        "QSlider::sub-page:horizontal { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #d6e8ff, stop:0.45 #5aa2f2, stop:1 #0e3a78);"
        " border: 1px solid #d6e8ff; border-radius: 4px; }"
        "QSlider::add-page:horizontal { background: #061833; border-radius: 4px; }"
        "QSlider::handle:horizontal { width: 16px; height: 16px; margin: -6px 0;"
        " background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:0.45 #7eb6ff, stop:1 #1e6fd4);"
        " border: 1px solid #EAF2FF; border-radius: 8px; }"
        "QProgressBar { background: #0a2754; border: 1px solid #1e6fd4; color: white; text-align: center; border-radius: 3px; }"
        "QProgressBar::chunk { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #0a6b38, stop:0.55 #11E365, stop:1 #d8ffe8); }"
        "QStatusBar { background: #061833; color: #e8eef8; }"
        "QSplitter::handle { background: #0a2754; }"
        "QDialog, QMessageBox { background: #0e3a78; color: #EAF2FF; }"
        "QDialog QLabel, QDialog QCheckBox, QDialog QRadioButton, QMessageBox QLabel { color: #EAF2FF; }"
        "QToolTip { background: #0a2754; color: #EAF2FF; border: 1px solid #7eb6ff; }");
}

QPixmap mediaPlaceholder()
{
    QPixmap pixmap(180, 120);
    pixmap.fill(QColor(QStringLiteral("#0a2754")));
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 210));
    QPolygon triangle;
    triangle << QPoint(78, 40) << QPoint(78, 80) << QPoint(114, 60);
    painter.drawPolygon(triangle);
    return pixmap;
}

QPixmap withPlayOverlay(const QImage &image)
{
    QPixmap canvas(180, 120);
    canvas.fill(QColor(QStringLiteral("#071833")));
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPixmap frame = QPixmap::fromImage(image.scaled(180, 120, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    painter.drawPixmap((180 - frame.width()) / 2, (120 - frame.height()) / 2, frame);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 110));
    painter.drawEllipse(QPoint(90, 60), 24, 24);
    painter.setBrush(Qt::white);
    QPolygon triangle;
    triangle << QPoint(82, 48) << QPoint(82, 72) << QPoint(104, 60);
    painter.drawPolygon(triangle);
    return canvas;
}

QString artForTrack(const TrackRecord &track)
{
    if (!track.artworkPath.isEmpty() && QFileInfo::exists(track.artworkPath)) {
        return track.artworkPath;
    }
    if (!track.path.isEmpty()) {
        const QString beside = coverFileInDirectory(QFileInfo(track.path).absolutePath());
        if (!beside.isEmpty()) {
            return beside;
        }
    }
    return {};
}

QPixmap mosaicOf(const QStringList &paths, const QSize &size)
{
    QPixmap canvas(size);
    canvas.fill(QColor(QStringLiteral("#0a2754")));
    QPainter painter(&canvas);
    const int cells = qMin(4, paths.size());
    if (cells <= 1) {
        QPixmap one;
        if (!paths.isEmpty()) {
            one.load(paths.first());
        }
        if (!one.isNull()) {
            painter.drawPixmap(0, 0, one.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        return canvas;
    }
    const int halfW = size.width() / 2;
    const int halfH = size.height() / 2;
    for (int i = 0; i < cells; ++i) {
        QPixmap one(paths.at(i));
        if (one.isNull()) {
            continue;
        }
        const QRect target((i % 2) * halfW, (i / 2) * halfH, halfW, halfH);
        painter.drawPixmap(target, one.scaled(target.size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
    }
    return canvas;
}

QString formatClock(qint64 ms)
{
    if (ms < 0) {
        ms = 0;
    }
    const qint64 seconds = ms / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
}

void filterTableRows(QTableWidget *table, const QString &query)
{
    if (!table) {
        return;
    }
    for (int row = 0; row < table->rowCount(); ++row) {
        QStringList fields;
        for (int column = 0; column < table->columnCount(); ++column) {
            if (const QTableWidgetItem *item = table->item(row, column)) {
                fields.append(item->text());
            }
        }
        table->setRowHidden(row, !matchesQuery(fields, query));
    }
}

QString formatBytes(qint64 bytes)
{
    double value = bytes < 0 ? 0 : static_cast<double>(bytes);
    const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    const int precision = (unit == 0 || value >= 10.0) ? 0 : 1;
    return QString::number(value, 'f', precision) + QLatin1Char(' ') + QString::fromLatin1(units[unit]);
}

QList<qint64> idsFromMime(const QMimeData *mime)
{
    QList<qint64> ids;
    if (!mime || !mime->hasFormat(QLatin1String(kTrackMime))) {
        return ids;
    }
    const QList<QByteArray> parts = mime->data(QLatin1String(kTrackMime)).split(',');
    for (const QByteArray &part : parts) {
        if (!part.isEmpty()) {
            ids.append(part.toLongLong());
        }
    }
    return ids;
}

class TrackTable : public QTableWidget {
public:
    explicit TrackTable(QWidget *parent = nullptr)
        : QTableWidget(parent)
    {
        setSelectionBehavior(QAbstractItemView::SelectRows);
        setSelectionMode(QAbstractItemView::ExtendedSelection);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setAlternatingRowColors(true);
        setDragEnabled(true);
        setDragDropMode(QAbstractItemView::DragOnly);
        verticalHeader()->setVisible(false);
        horizontalHeader()->setStretchLastSection(true);
        setShowGrid(false);
    }

protected:
    QMimeData *mimeData(const QList<QTableWidgetItem *> &items) const override
    {
        QStringList ids;
        QSet<int> rows;
        for (QTableWidgetItem *item : items) {
            if (!item || rows.contains(item->row()) || !this->item(item->row(), 0)) {
                continue;
            }
            rows.insert(item->row());

        }
        auto orderedRows = rows.values();
        std::sort(orderedRows.begin(), orderedRows.end());
        QByteArrayList paths;
        for (int row : orderedRows) {
            const auto *item = this->item(row, 0);
            ids.append(item->data(Qt::UserRole).toString());
            paths.append(item->data(Qt::UserRole + 2).toString().toUtf8());
        }
        auto *mime = new QMimeData;
        mime->setData(QLatin1String(kTrackMime), ids.join(QLatin1Char(',')).toUtf8());
        mime->setData(QStringLiteral("application/x-lmp-track-paths"), paths.join(char(0)));
        mime->setData(QStringLiteral("application/x-lmp-playlist-name"), property("playlistName").toString().toUtf8());
        return mime;
    }
};

class DropList : public QTableWidget {
    Q_OBJECT
public:
    explicit DropList(QWidget *parent = nullptr)
        : QTableWidget(parent)
    {
        setSelectionBehavior(QAbstractItemView::SelectRows);
        setSelectionMode(QAbstractItemView::ExtendedSelection);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setAlternatingRowColors(true);
        setAcceptDrops(true);
        verticalHeader()->setVisible(false);
        horizontalHeader()->setStretchLastSection(true);
        setShowGrid(false);
    }

signals:
    void tracksDropped(const QList<qint64> &ids, const QString &playlistName);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kTrackMime))) {
            event->acceptProposedAction();
        }
    }
    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(kTrackMime))) {
            event->acceptProposedAction();
        }
    }
    void dropEvent(QDropEvent *event) override
    {
        emit tracksDropped(idsFromMime(event->mimeData()),
                           QString::fromUtf8(event->mimeData()->data(QStringLiteral("application/x-lmp-playlist-name"))));
        event->acceptProposedAction();
    }
};

TrackMeta toMeta(const TrackRecord &track, QHash<QString, QByteArray> *artwork = nullptr)
{
    TrackMeta meta;
    meta.libraryKey = track.path;
    meta.sourcePath = track.path;
    meta.title = track.title;
    meta.artist = track.artist;
    meta.albumArtist = track.albumArtist;
    meta.album = track.album;
    meta.genre = track.genre;
    meta.trackNumber = track.trackNumber;
    meta.durationMs = track.durationMs;
    meta.bitrate = track.bitrate;
    meta.discNumber = track.discNumber;
    meta.extension = QFileInfo(track.path).suffix();
    const QFileInfo info(track.path);
    meta.sizeBytes = info.exists() ? info.size() : track.sizeBytes;
    meta.sourceMtime = info.exists() ? info.lastModified().toSecsSinceEpoch() : track.mtimeSecs;
    if (artwork && !track.artworkPath.isEmpty()) {
        auto found = artwork->constFind(track.artworkPath);
        if (found == artwork->cend()) {
            QImageReader reader(track.artworkPath);
            reader.setAutoTransform(true);
            const QSize source = reader.size();
            if (source.isValid() && (source.width() > 300 || source.height() > 300))
                reader.setScaledSize(source.scaled(300, 300, Qt::KeepAspectRatio));
            QImage image = reader.read();
            QByteArray jpeg;
            QBuffer buffer(&jpeg);
            if (!image.isNull() && buffer.open(QIODevice::WriteOnly)) {
                if (image.width() > 300 || image.height() > 300)
                    image = image.scaled(300, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                image.save(&buffer, "JPEG", 75);
            }
            artwork->insert(track.artworkPath, jpeg);
        }
        meta.artworkJpeg = artwork->value(track.artworkPath);
    }
    return meta;
}

bool syncTargetsOverlap(const QString &first, const QString &second)
{
    if (first.isEmpty() || second.isEmpty()) return false;
    return first == second || first.startsWith(second + QLatin1Char('/')) || second.startsWith(first + QLatin1Char('/'));
}

QStringList blockedFiles(const QString &root, const Manifest &manifest, qint64 *managedBytes, const std::atomic<bool> *cancel)
{
    QSet<QString> managed;
    qint64 bytes = 0;
    for (const auto &track : manifest.tracks)
        managed.insert(QDir::cleanPath(track.relativePath).toLower());
    for (const auto &playlist : manifest.playlists)
        managed.insert(QDir::cleanPath(playlist.relativePath).toLower());
    managed.insert(QStringLiteral("wmpinfo.xml"));
    managed.insert(QStringLiteral(".lmpsync.xml"));
    QStringList blocked;
    const QDir directory(root);
    QDirIterator iterator(root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (iterator.hasNext() && !cancel->load()) {
        const QString full = iterator.next();
        const QString relative = QDir::cleanPath(directory.relativeFilePath(full));
        if (!managed.contains(relative.toLower())) blocked.append(relative);
        else if (!iterator.fileInfo().isSymLink() && iterator.fileInfo().isFile())
            bytes += iterator.fileInfo().size();
    }
    if (managedBytes) *managedBytes = bytes;
    return blocked;
}

SyncReport runSyncJob(const QString &root, const QList<TrackMeta> &tracks, const Manifest &manifest, SyncOptions options,
                      const VolumeInfo &volume, const std::function<void(const SyncProgress &)> &progress, std::atomic<bool> *cancel)
{
    QElapsedTimer stageTimer;
    stageTimer.start();
    qInfo() << "SYNC device enumeration started" << root;
    qint64 usedBytes = volume.usedBytes;
    readDeviceSpace(root, &options.capacityBytes, &usedBytes);
    qint64 managed = 0;
    options.blockedRelativePaths = blockedFiles(root, manifest, &managed, cancel);
    if (cancel->load()) { SyncReport report; report.cancelled = true; return report; }
    qInfo() << "SYNC device enumeration ms" << stageTimer.restart();
    options.unmanagedBytes = usedBytes > managed ? usedBytes - managed : 0;
    const QString filesystem = volume.fsType.isEmpty()
        ? QString::fromLatin1(QStorageInfo(root).fileSystemType()) : volume.fsType;
    const auto fat = fat32Status(filesystem, volume.fsVersion);
    if (filesystem == QLatin1String("vfat") || filesystem == QLatin1String("msdos"))
        options.maxFileBytes = 0xffffffffLL;
    SyncPlan plan = buildSyncPlan(tracks, manifest, options, cancel);
    qInfo() << "SYNC plan construction ms" << stageTimer.restart();
    if (options.vehicle.enabled && plan.fatalError.isEmpty()) {
        plan = applyVehicleProfile(std::move(plan), options.vehicle, cancel);
        qInfo() << "SYNC vehicle planning ms" << stageTimer.restart();
        switch (fat) {
        case Fat32Status::Verified:
            plan.filesystemNotice = QStringLiteral("Buick compatibility: FAT32 verified.");
            break;
        case Fat32Status::Incompatible:
            plan.filesystemNotice = QStringLiteral("Warning: The Buick preset expects FAT32. Detected %1 %2.")
                                        .arg(filesystem, volume.fsVersion).trimmed();
            break;
        case Fat32Status::Unknown:
            plan.filesystemNotice = QStringLiteral("Buick compatibility: FAT32 could not be verified for this target.");
            break;
        }
    }
    if (!plan.fatalError.isEmpty()) {
        SyncReport report;
        report.fatalError = plan.fatalError;
        report.partnershipId = options.partnershipId;
        return report;
    }
    if (cancel->load()) { SyncReport report; report.cancelled = true; return report; }
    if (!deviceCurrent(volume)) {
        SyncReport report;
        report.fatalError = QStringLiteral("Device removed or replaced. Refresh and try again.");
        return report;
    }
    plan.expectedMount = volume.mountId;
    SyncReport report = executeSyncPlan(root, plan, progress, cancel);
    if (report.partnershipId.isEmpty()) {
        report.partnershipId = plan.partnershipId;
    }
    return report;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Linux Media Player"));
    resize(1180, 740);
    player_ = new PlaybackEngine(this);
    mpris_ = new MprisService(this);
    connect(mpris_, &MprisService::volumeRequested, this, &MainWindow::setVolume);
    covers_ = new CoverArtService(&db_, this);
    connect(covers_, &CoverArtService::statusMessage, this, &MainWindow::setStatus);
    connect(covers_, &CoverArtService::artworkUpdated, this, &MainWindow::refreshCover);
    connect(covers_, &CoverArtService::artistInfoReady, this, [this](const QString &artist, const QString &summary, const QString &imagePath, const QString &attribution) {
        if (queuePos_ < 0 || queuePos_ >= order_.size()) {
            return;
        }
        const QString current = queue_.at(order_.at(queuePos_)).artist;
        if (!current.isEmpty() && current.compare(artist, Qt::CaseInsensitive) != 0) {
            return;
        }
        if (artistBio_) {
            artistBio_->setText(summary.isEmpty() ? QStringLiteral("No artist summary yet.") : summary);
        }
        if (artistCredit_) {
            artistCredit_->setText(attribution.isEmpty() ? QStringLiteral("Source: MusicBrainz and Wikipedia") : attribution);
        }
        if (artistImage_) {
            QPixmap face(imagePath);
            if (face.isNull()) {
                artistImage_->setPixmap({});
                artistImage_->setText(QStringLiteral("No photo"));
            } else {
                artistImage_->setText({});
                artistImage_->setPixmap(face.scaled(artistImage_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        }
    });
    metadata_ = new MetadataService(&db_, this);
    connect(metadata_, &MetadataService::statusMessage, this, &MainWindow::setStatus);
    connect(metadata_, &MetadataService::libraryChanged, this, [this] {
        if (!closing_) {
            rebuildLibraryTree();
        }
    });
    buildUi();
    connect(player_, &PlaybackEngine::videoFrameReady, nowPlaying_, &NowPlayingView::setVideoFrame);
    buildMenus();
    loadSettings();
    openLibrary();
    connect(player_, &PlaybackEngine::positionChanged, this, &MainWindow::onPosition);
    connect(player_, &PlaybackEngine::stateChanged, this, &MainWindow::onState);
    connect(player_, &PlaybackEngine::endOfStream, this, &MainWindow::onPlaybackEnded);
    connect(player_, &PlaybackEngine::errorOccurred, this, &MainWindow::onPlayerError);
    connect(player_, &PlaybackEngine::spectrumUpdated, nowPlaying_, &NowPlayingView::setMagnitudes, Qt::QueuedConnection);
    connect(player_, &PlaybackEngine::videoFrameReady, nowPlaying_, &NowPlayingView::setVideoFrame, Qt::QueuedConnection);
    connect(player_, &PlaybackEngine::videoAvailabilityChanged, this, [this](bool hasVideo) {
        if (hasVideo) {
            centerVideo_ = true;
            if (nowPlaying_) {
                nowPlaying_->setVideoMode(true);
            }
            if (nowPlayingCover_ && sideVideo_.isNull()) {
                nowPlayingCover_->setText(QStringLiteral("Video"));
            }
            return;
        }
        centerVideo_ = false;
        if (!playingVideo_ && nowPlaying_) {
            nowPlaying_->setVideoMode(false);
        }
    });
    connect(player_, &PlaybackEngine::videoFrameReady, this, [this](const QImage &frame) {
        if (frame.isNull()) {
            return;
        }
        centerVideo_ = true;
        if (nowPlaying_) {
            nowPlaying_->setVideoMode(true);
        }
        sideVideo_ = frame;
        if (!nowPlayingActive_ && !videoFullscreen_) {
            fitMiniPlayer();
        }
    });
    connect(&scanWatcher_, &QFutureWatcher<QList<ScanResult>>::finished, this, [this] {
        if (closing_) {
            return;
        }
        const QList<Database::Folder> folders = db_.folders();
        const QList<ScanResult> results = scanWatcher_.result();
        for (int i = 0; i < results.size() && i < folders.size(); ++i) {
            if (results.at(i).cancelled) {
                continue;
            }
            QList<TrackRecord> records;
            for (const ScannedTrack &scanned : results.at(i).tracks) {
                TrackRecord record;
                record.folderId = folders.at(i).id;
                record.path = scanned.path;
                record.title = scanned.tags.title;
                record.artist = scanned.tags.artist;
                record.albumArtist = scanned.tags.albumArtist;
                record.album = scanned.tags.album;
                record.genre = scanned.tags.genre;
                record.composer = scanned.tags.composer;
                record.year = scanned.tags.year;
                record.trackNumber = scanned.tags.trackNumber;
                record.discNumber = scanned.tags.discNumber;
                record.durationMs = scanned.tags.durationMs;
                record.bitrate = scanned.tags.bitrate;
                record.sizeBytes = scanned.sizeBytes;
                record.mtimeSecs = scanned.mtimeSecs;
                record.artworkPath = artworkFile(scanned.tags.picture);
                records.append(record);
            }
            db_.syncFolder(folders.at(i).id, records);
            if (watcher_) {
                watcher_->addPaths(results.at(i).directories);
            }
        }
        db_.pruneMissingLooseTracks();
        scanning_ = false;
        rebuildLibraryTree();
        setStatus(QStringLiteral("Library updated"));
        const VolumeInfo volume = currentVolume();
        if (!volume.volumeKey.isEmpty() && !syncJobs_.contains(volume.volumeKey) && syncJobs_.size() < 2) {
            const DeviceRecord device = db_.device(volume.volumeKey);
            if (device.syncEntireLibrary || !db_.deviceSyncFolders(volume.volumeKey).isEmpty()) {
                startSync({}, true, true);
            }
        }
        if (covers_ && preferences_.onlineArtLookup && preferences_.updateAlbumInfoAfterScan) {
            covers_->setEnabled(true);
            covers_->updateAfterScan(albumKeysBeforeScan_);
        }
        if (metadata_ && preferences_.onlineArtLookup && preferences_.updateAlbumInfoAfterScan) {
            metadata_->setWriteTags(preferences_.writeTagsToFiles);
            metadata_->setAcoustidClient(preferences_.acoustidClient);
            metadata_->updateAll();
        }
    });
    rebuildLibraryTree();
    importDiscoveredPlaylists();
    if (qEnvironmentVariable("LMP_NO_RESCAN") != QLatin1String("1") && preferences_.rescanOnStartup) {
        rescan();
        scanMediaLibraries(preferences_.scanPicturesOnStartup, preferences_.scanVideosOnStartup);
    } else if (covers_ && preferences_.onlineArtLookup) {
        covers_->setEnabled(true);
        covers_->updateMissing();
    }
    auto bus = QDBusConnection::systemBus();
    const auto service = QStringLiteral("org.freedesktop.UDisks2");
    for (const auto &signal : {QStringLiteral("InterfacesAdded"), QStringLiteral("InterfacesRemoved")})
        bus.connect(service, QString(), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                    signal, this, SLOT(devicesChanged()));
    bus.connect(service, QString(), QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"), this, SLOT(udisksPropertiesChanged(QString,QVariantMap,QStringList)));
    deviceTimer_->setTimerType(Qt::PreciseTimer);
    deviceTimer_->start(30000);
    stream_ = new StreamServer(&db_, this);
    connect(stream_, &StreamServer::statusMessage, this, &MainWindow::setStatus);
    connect(stream_, &StreamServer::renderersChanged, this, &MainWindow::refreshPlayTo);
    applyStreamSettings();
    setupTray();
    if (preferences_.startupView == 0) {
        showLibrary();
    } else {
        showNowPlaying();
    }
}

MainWindow::~MainWindow() = default;

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!closing_) qInfo() << "APPLICATION close requested";
    closing_ = true;
    deviceTimer_->stop();
    if (browseCancel_) browseCancel_->store(true);
    cancelScan_.store(true);
    for (const auto &job : syncJobs_) job->cancel.store(true);
    // Keep the GUI event loop alive while workers finish their cancellation.
    // Completion callbacks own watcher cleanup and must not be blocked here.
    if (scanWatcher_.isRunning() || !syncJobs_.isEmpty() || deviceProbeRunning_ || ejecting_ || reformatting_) {
        event->ignore();
        setStatus(QStringLiteral("Cancelling background tasks before exit…"));
        QTimer::singleShot(150, this, [this] { close(); });
        return;
    }
    saveSettings();
    if (stream_) {
        stream_->stop();
    }
    player_->stop();
    QMainWindow::closeEvent(event);
}

void MainWindow::buildUi()
{
    qApp->setStyle(widgetStyleName());
    QPalette palette;
    const QColor text(QStringLiteral("#EAF2FF"));
    const QColor disabled(QStringLiteral("#C5D4EE"));
    palette.setColor(QPalette::Window, QColor(QStringLiteral("#12386e")));
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, QColor(QStringLiteral("#0a2754")));
    palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#16407a")));
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::Button, QColor(QStringLiteral("#0e3a78")));
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::BrightText, Qt::white);
    palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#1e6fd4")));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#0a2754")));
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::PlaceholderText, disabled);
    palette.setColor(QPalette::Disabled, QPalette::WindowText, disabled);
    palette.setColor(QPalette::Disabled, QPalette::Text, disabled);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabled);
    qApp->setPalette(palette);
    qApp->setStyleSheet(theme());
    auto *headerBar = new QWidget(this);
    headerBar->setObjectName(QStringLiteral("header"));
    auto *headerLayout = new QHBoxLayout(headerBar);
    headerLayout->setContentsMargins(12, 7, 12, 7);
    headerLayout->setSpacing(8);
    auto *logo = new QLabel(headerBar);
    logo->setPixmap(zwiegnetMark(26));
    logo->setFixedSize(26, 26);
    logo->setAlignment(Qt::AlignCenter);
    logo->setStyleSheet(QStringLiteral("background: transparent;"));
    auto *brand = new QLabel(QStringLiteral("ZWIEGNET"), headerBar);
    brand->setObjectName(QStringLiteral("brand"));
    header_ = new QLabel(QStringLiteral("Library"), headerBar);
    header_->setObjectName(QStringLiteral("viewTitle"));
    headerLayout->addWidget(logo);
    headerLayout->addWidget(brand);
    headerLayout->addSpacing(18);
    headerLayout->addWidget(header_);
    headerLayout->addStretch(1);
    searchScope_ = new QComboBox(headerBar);
    searchScope_->setObjectName(QStringLiteral("searchScope"));
    searchScope_->addItem(QStringLiteral("This view"));
    searchScope_->addItem(QStringLiteral("Library"));
    searchScope_->setCurrentIndex(1);
    searchScope_->setFixedWidth(118);
    searchScope_->setFixedHeight(28);
    searchScope_->setToolTip(QStringLiteral("Search this view, or the whole music library"));
    search_ = new QLineEdit(headerBar);
    search_->setObjectName(QStringLiteral("librarySearch"));
    search_->setPlaceholderText(QStringLiteral("Search"));
    search_->setClearButtonEnabled(true);
    search_->setFixedWidth(250);
    search_->setFixedHeight(28);
    search_->setToolTip(QStringLiteral("Filter the current view as you type. Choose Library to search every song."));
    filterChip_ = new QToolButton(headerBar);
    filterChip_->setObjectName(QStringLiteral("filterChip"));
    filterChip_->setVisible(false);
    filterChip_->setToolTip(QStringLiteral("Clear the view filter"));
    headerLayout->addWidget(searchScope_, 0, Qt::AlignVCenter);
    headerLayout->addWidget(search_, 0, Qt::AlignVCenter);
    headerLayout->addWidget(filterChip_);
    connect(filterChip_, &QToolButton::clicked, this, [this] { search_->clear(); });
    setWindowIcon(QIcon(zwiegnetMark(64)));
    emptyLabel_ = new QLabel(QStringLiteral("No music in the library. Use File → Add folder to library."), this);
    emptyLabel_->setWordWrap(true);
    emptyLabel_->setStyleSheet(QStringLiteral("color: #d6e4f5; padding: 8px;"));
    tracks_ = new TrackTable(this);
    mediaGrid_ = new QListWidget(this);
    mediaGrid_->setViewMode(QListView::IconMode);
    mediaGrid_->setResizeMode(QListView::Adjust);
    mediaGrid_->setMovement(QListView::Static);
    mediaGrid_->setSpacing(8);
    mediaGrid_->setWordWrap(true);
    mediaGrid_->setIconSize(QSize(180, 120));
    mediaGrid_->setGridSize(QSize(200, 176));
    mediaGrid_->setViewMode(QListView::IconMode);
    mediaGrid_->hide();
    thumbPool_ = new QThreadPool(this);
    thumbPool_->setMaxThreadCount(2);
    auto *previewTimer = new QTimer(this);
    connect(previewTimer, &QTimer::timeout, this, &MainWindow::loadVisibleMediaPreviews);
    previewTimer->start(100);
    tracks_->setColumnCount(7);
    tracks_->setHorizontalHeaderLabels({QStringLiteral("#"), QStringLiteral("Title"), QStringLiteral("Artist"),
                                         QStringLiteral("Album"), QStringLiteral("Genre"), QStringLiteral("Year"),
                                         QStringLiteral("Time")});
    nav_ = new QTreeWidget(this);
    nav_->setHeaderHidden(true);
    nav_->setMinimumWidth(210);

    auto *play = new DropList(this);
    auto *burn = new DropList(this);
    auto *sync = new DropList(this);
    playList_ = play;
    burnList_ = burn;
    syncList_ = sync;
    playList_->setColumnCount(2);
    playList_->setHorizontalHeaderLabels({QStringLiteral("Title"), QStringLiteral("Artist")});
    burnList_->setColumnCount(2);
    burnList_->setHorizontalHeaderLabels({QStringLiteral("Title"), QStringLiteral("Artist")});
    syncList_->setColumnCount(3);
    syncList_->setHorizontalHeaderLabels({QStringLiteral("Title"), QStringLiteral("Playlist"), QStringLiteral("Status")});

    auto *tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("sideTabs"));
    sideTabs_ = tabs;
    auto *playPage = new QWidget(this);
    auto *burnPage = new QWidget(this);
    auto *syncPage = new QWidget(this);
    nowPlayingCover_ = new QLabel(playPage);
    nowPlayingCover_->setAlignment(Qt::AlignCenter);
    nowPlayingCover_->setScaledContents(false);
    nowPlayingCover_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    nowPlayingCover_->setText(QStringLiteral("No art"));
    auto *playLayout = new QVBoxLayout(playPage);
    playLayout->setContentsMargins(0, 0, 0, 0);
    playLayout->setSpacing(0);
    miniSlot_ = new QWidget(playPage);
    miniSlot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    miniLayout_ = new QVBoxLayout(miniSlot_);
    miniLayout_->setContentsMargins(0, 0, 0, 0);
    miniLayout_->setSpacing(0);
    nowTitle_ = new QLabel(playPage);
    nowArtist_ = new QLabel(playPage);
    nowAlbum_ = new QLabel(playPage);
    nowDetails_ = new QLabel(playPage);
    nowTitle_->setStyleSheet(QStringLiteral("color: #EAF2FF; font-weight: 700;"));
    nowArtist_->setStyleSheet(QStringLiteral("color: #EAF2FF;"));
    nowAlbum_->setStyleSheet(QStringLiteral("color: #C5D4EE;"));
    nowDetails_->setStyleSheet(QStringLiteral("color: #C5D4EE;"));
    transport_ = new TransportBar(playPage);
    fullNowPlaying_ = new QPushButton(QStringLiteral("Visualization"), playPage);
    miniLayout_->addWidget(nowPlayingCover_);
    playLayout->addWidget(miniSlot_);
    auto *meta = new QVBoxLayout;
    meta->setContentsMargins(8, 6, 8, 0);
    meta->setSpacing(1);
    meta->addWidget(nowTitle_);
    meta->addWidget(nowArtist_);
    meta->addWidget(nowAlbum_);
    meta->addWidget(nowDetails_);
    playLayout->addLayout(meta);
    playLayout->addWidget(transport_->seekRow());
    playLayout->addWidget(transport_->buttonRow());
    connect(fullNowPlaying_, &QPushButton::clicked, this, &MainWindow::showNowPlaying);
    nowPlayingCover_->installEventFilter(this);
    playList_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    playLayout->addWidget(playList_, 1);
    playLayout->addWidget(fullNowPlaying_);
    trackInfoToggle_ = new QToolButton(playPage);
    trackInfoToggle_->setText(QStringLiteral("Track info"));
    trackInfoToggle_->setCheckable(true);
    trackInfoToggle_->setChecked(true);
    trackInfoToggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    trackInfoToggle_->setArrowType(Qt::DownArrow);
    trackInfoBody_ = new QWidget(playPage);
    auto *infoLayout = new QVBoxLayout(trackInfoBody_);
    infoLayout->setContentsMargins(4, 4, 4, 4);
    trackInfoArt_ = new QLabel(trackInfoBody_);
    trackInfoArt_->setFixedSize(160, 160);
    trackInfoArt_->setAlignment(Qt::AlignCenter);
    trackInfoArt_->setText(QStringLiteral("No art"));
    trackInfoText_ = new QLabel(trackInfoBody_);
    trackInfoText_->setWordWrap(true);
    trackInfoText_->setTextFormat(Qt::RichText);
    trackInfoText_->setTextInteractionFlags(Qt::TextBrowserInteraction);
    artistImage_ = new QLabel(trackInfoBody_);
    artistImage_->setFixedSize(72, 72);
    artistImage_->setAlignment(Qt::AlignCenter);
    artistBio_ = new QLabel(trackInfoBody_);
    artistBio_->setWordWrap(true);
    artistCredit_ = new QLabel(QStringLiteral("Source: MusicBrainz and Wikipedia"), trackInfoBody_);
    artistCredit_->setStyleSheet(QStringLiteral("color: #C5D4EE;"));
    auto *updateInfo = new QLabel(QStringLiteral("<a href=\"update\">Update info</a>"), trackInfoBody_);
    updateInfo->setTextFormat(Qt::RichText);
    updateInfo->setTextInteractionFlags(Qt::TextBrowserInteraction);
    updateInfo->setOpenExternalLinks(false);
    infoLayout->addWidget(trackInfoArt_, 0, Qt::AlignHCenter);
    infoLayout->addWidget(trackInfoText_);
    infoLayout->addWidget(artistImage_, 0, Qt::AlignLeft);
    infoLayout->addWidget(artistBio_);
    infoLayout->addWidget(artistCredit_);
    infoLayout->addWidget(updateInfo);
    infoScroll_ = new QScrollArea(playPage);
    auto *infoScroll = static_cast<QScrollArea *>(infoScroll_);
    infoScroll->setWidget(trackInfoBody_);
    infoScroll->setWidgetResizable(true);
    infoScroll->setFrameShape(QFrame::NoFrame);
    trackInfoToggle_->hide();
    infoScroll->hide();
    connect(trackInfoToggle_, &QToolButton::toggled, this, [this, infoScroll](bool open) {
        trackInfoToggle_->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        infoScroll->setVisible(open);
    });
    connect(updateInfo, &QLabel::linkActivated, this, [this] {
        if (queuePos_ < 0 || queuePos_ >= order_.size() || !covers_) {
            return;
        }
        const QueueItem &item = queue_.at(order_.at(queuePos_));
        const TrackRecord track = item.trackId > 0 ? db_.track(item.trackId) : TrackRecord{};
        const QString artist = track.albumArtist.isEmpty() ? item.artist : track.albumArtist;
        if (!track.album.isEmpty()) {
            updateAlbumArt(artist.isEmpty() ? item.artist : artist, track.album, false);
        }
        covers_->requestArtist(item.artist.isEmpty() ? artist : item.artist, true);
    });
    auto *playButtons = new QHBoxLayout;
    playButtons->setContentsMargins(8, 4, 8, 4);
    auto *clearPlay = new QPushButton(QStringLiteral("Clear"), playPage);
    playButtons->addWidget(clearPlay);
    playButtons->addStretch(1);
    playLayout->addLayout(playButtons);
    playLayout->addWidget(transport_->mixRow());

    auto *burnLayout = new QVBoxLayout(burnPage);
    burnLayout->setContentsMargins(6, 6, 6, 6);
    burnLayout->addWidget(new QLabel(QStringLiteral("Burn list"), burnPage));
    burnLayout->addWidget(burnList_);
    auto *burnButtons = new QHBoxLayout;
    auto *startBurn = new QPushButton(QStringLiteral("Start Burn"), burnPage);
    auto *clearBurn = new QPushButton(QStringLiteral("Clear"), burnPage);
    auto *exportBurn = new QPushButton(QStringLiteral("Export M3U"), burnPage);
    burnButtons->addWidget(startBurn);
    burnButtons->addWidget(exportBurn);
    burnButtons->addWidget(clearBurn);
    burnLayout->addLayout(burnButtons);

    auto *syncLayout = new QVBoxLayout(syncPage);
    syncLayout->setContentsMargins(6, 6, 6, 6);
    deviceCombo_ = new QComboBox(syncPage);
    spaceLabel_ = new QLabel(QStringLiteral("No device"), syncPage);
    spaceLabel_->setWordWrap(true);
    syncProgress_ = new QProgressBar(syncPage);
    syncProgress_->setRange(0, 100);
    syncProgress_->setValue(0);
    syncLayout->addWidget(deviceCombo_);
    syncLayout->addWidget(spaceLabel_);
    syncLayout->addWidget(syncList_, 1);
    syncActivity_ = new QLabel(syncPage);
    syncActivity_->setTextFormat(Qt::PlainText);
    syncActivity_->setWordWrap(true);
    syncLayout->addWidget(syncActivity_);
    syncLayout->addWidget(syncProgress_);
    auto *syncButtons = new QHBoxLayout;
    auto *start = new QPushButton(QStringLiteral("Start Sync"), syncPage);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), syncPage);
    syncStart_ = start;
    syncCancelButton_ = cancel;
    refreshSyncActivity();
    auto *syncLog = new QPushButton(QStringLiteral("Sync Log"), syncPage);
    auto *setup = new QPushButton(QStringLiteral("Set Up Sync"), syncPage);
    auto *compatibility = new QPushButton(QStringLiteral("Compatibility Report"), syncPage);
    connect(compatibility, &QPushButton::clicked, this, [this] {
        const auto key = currentVolume().volumeKey;
        if (!syncReports_.contains(key)) {
            QMessageBox::information(this, QStringLiteral("Compatibility Report"),
                QStringLiteral("Complete a sync for this device to view its report."));
            return;
        }
        const auto report = syncReports_.value(key);
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("USB Compatibility Report"));
        dialog.resize(760, 480);
        auto *layout = new QVBoxLayout(&dialog);
        auto *details = new QPlainTextEdit(&dialog);
        details->setReadOnly(true);
        QString summary = QStringLiteral("Copied: %1 | Unchanged: %2 | Removed: %3 | Skipped: %4 | Errors: %5")
            .arg(report.copied).arg(report.unchanged).arg(report.removed).arg(report.skipped).arg(report.errors);
        if (report.cancelled) summary += QStringLiteral("\nSync cancelled.");
        if (!report.fatalError.isEmpty()) summary += QStringLiteral("\n") + report.fatalError;
        details->setPlainText(summary + QStringLiteral("\n\n") + report.notices.join(QLatin1Char('\n')));
        layout->addWidget(details);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        auto *exportCsv = buttons->addButton(QStringLiteral("Export CSV"), QDialogButtonBox::ActionRole);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(exportCsv, &QPushButton::clicked, &dialog, [&] {
            const QString path = QFileDialog::getSaveFileName(&dialog, QStringLiteral("Export Compatibility Report"),
                QStringLiteral("compatibility-report.csv"), QStringLiteral("CSV files (*.csv)"));
            if (path.isEmpty()) return;
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                QMessageBox::warning(&dialog, QStringLiteral("Export"), file.errorString());
                return;
            }
            const auto quote = [](QString value) {
                if (!value.isEmpty() && QStringLiteral("=+-@\\t\\r").contains(value.front())) value.prepend(QLatin1Char('\''));
                value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
                return QStringLiteral("\"") + value + QStringLiteral("\"");
            };
            QByteArray csv("Title,Source,Destination,Status,Reason\r\n");
            for (const auto &item : report.items) {
                csv += (QStringList{quote(item.title), quote(item.sourcePath), quote(item.relativePath),
                    quote(syncStatusText(item.status)), quote(item.message)}.join(QLatin1Char(',')) + QStringLiteral("\r\n")).toUtf8();
            }
            if (file.write(csv) != csv.size() || !file.flush())
                QMessageBox::warning(&dialog, QStringLiteral("Export"), file.errorString());
        });
        layout->addWidget(buttons);
        dialog.exec();
    });
    syncButtons->addWidget(start);
    syncButtons->addWidget(cancel);
    syncButtons->addWidget(syncLog);
    syncButtons->addWidget(setup);
    syncButtons->addWidget(compatibility);
    syncLayout->addLayout(syncButtons);

    tabs->addTab(playPage, QStringLiteral("Now Playing"));
    tabs->addTab(burnPage, QStringLiteral("Burn"));
    auto *ripPage = new QWidget(this);
    auto *ripLayout = new QVBoxLayout(ripPage);
    ripDevice_ = new QComboBox(ripPage);
    ripTable_ = new QTableWidget(ripPage);
    ripTable_->setColumnCount(4);
    ripTable_->setHorizontalHeaderLabels({QStringLiteral("#"), QStringLiteral("Title"), QStringLiteral("Artist"), QStringLiteral("Album")});
    auto *ripButtons = new QHBoxLayout;
    auto *readCd = new QPushButton(QStringLiteral("Read CD"), ripPage);
    auto *ripNow = new QPushButton(QStringLiteral("Rip CD"), ripPage);
    ripButtons->addWidget(readCd);
    ripButtons->addWidget(ripNow);
    ripButtons->addStretch(1);
    ripLayout->addWidget(new QLabel(QStringLiteral("Audio CD"), ripPage));
    ripLayout->addWidget(ripDevice_);
    ripLayout->addWidget(ripTable_, 1);
    ripLayout->addLayout(ripButtons);
    for (const QString &device : audioCdDevices()) {
        ripDevice_->addItem(device);
    }
    if (ripDevice_->count() == 0) {
        ripDevice_->addItem(QStringLiteral("No CD drive found"));
    }
    tabs->addTab(syncPage, QStringLiteral("Sync"));
    tabs->addTab(ripPage, QStringLiteral("Rip"));
    tabs->setMinimumWidth(280);

    playlistUp_ = new QPushButton(QStringLiteral("Move up"), this);
    playlistDown_ = new QPushButton(QStringLiteral("Move down"), this);
    playlistRemove_ = new QPushButton(QStringLiteral("Remove"), this);
    auto *libraryButtons = new QHBoxLayout;
    libraryButtons->addWidget(playlistUp_);
    libraryButtons->addWidget(playlistDown_);
    libraryButtons->addWidget(playlistRemove_);
    libraryButtons->addStretch(1);
    playlistUp_->setVisible(false);
    playlistDown_->setVisible(false);
    playlistRemove_->setVisible(false);

    libraryCover_ = new QLabel(this);
    libraryCover_->setFixedSize(160, 160);
    libraryCover_->setAlignment(Qt::AlignCenter);
    libraryCover_->setText(QStringLiteral("No art"));
    libraryButtonBar_ = new QWidget(this);
    libraryButtonBar_->setLayout(libraryButtons);
    browseStrip_ = new AlbumStrip(this);
    libraryPage_ = new QWidget(this);
    libraryLayout_ = new QVBoxLayout(libraryPage_);
    libraryLayout_->setContentsMargins(0, 0, 0, 0);
    libraryLayout_->addWidget(browseStrip_, 0);
    libraryLayout_->addWidget(libraryCover_, 0);
    libraryLayout_->addWidget(emptyLabel_, 0);
    deviceGroup_ = new QComboBox(this);
    deviceGroup_->addItems({QStringLiteral("All device music"), QStringLiteral("Artist"), QStringLiteral("Album"),
                            QStringLiteral("Genre"), QStringLiteral("Folder")});
    deviceValue_ = new QComboBox(this);
    auto *deviceFilters = new QHBoxLayout;
    deviceFilters->addWidget(deviceGroup_);
    deviceFilters->addWidget(deviceValue_, 1);
    deviceFilterBar_ = new QWidget(this);
    deviceFilterBar_->setLayout(deviceFilters);
    deviceFilterBar_->hide();
    libraryLayout_->addWidget(deviceFilterBar_);
    connect(deviceGroup_, &QComboBox::currentIndexChanged, this, [this] { updateDeviceGroups(); reloadTracks(); });
    connect(deviceValue_, &QComboBox::currentIndexChanged, this, [this] { reloadTracks(); });
    categoryGrid_ = new QListWidget(this);
    categoryGrid_->setViewMode(QListView::IconMode);
    categoryGrid_->setMovement(QListView::Static);
    categoryGrid_->setResizeMode(QListView::Adjust);
    categoryGrid_->setIconSize(QSize(80, 80));
    categoryGrid_->setGridSize(QSize(128, 112));
    categoryGrid_->setWordWrap(true);
    categoryGrid_->hide();
    categoryGrid_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(categoryGrid_, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        const auto *item = categoryGrid_->itemAt(point);
        if (!item) return;
        const QString label = item->text();
        QList<TrackRecord> tracks;
        if (navRole_ == QLatin1String("artists")) tracks = db_.tracksForArtist(label);
        else if (navRole_ == QLatin1String("albums")) tracks = db_.tracksForAlbum(label);
        else if (navRole_ == QLatin1String("genres")) tracks = db_.tracksForGenre(label);
        QList<qint64> ids;
        for (const auto &track : tracks) ids.append(track.id);
        if (ids.isEmpty()) return;
        QMenu menu(this);
        populatePlaylistMenu(menu, [ids] { return ids; });
        menu.exec(categoryGrid_->viewport()->mapToGlobal(point));
    });
    libraryLayout_->addWidget(categoryGrid_, 1);
    connect(categoryGrid_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        auto *parent = nav_->currentItem();
        if (!parent || !item) return;
        for (int i = 0; i < parent->childCount(); ++i)
            if (parent->child(i)->text(0) == item->text()) { nav_->setCurrentItem(parent->child(i)); return; }
    });
    libraryLayout_->addWidget(tracks_, 1);
    libraryLayout_->addWidget(mediaGrid_, 1);
    libraryLayout_->addWidget(libraryButtonBar_, 0);
    connect(mediaGrid_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (!item) {
            return;
        }
        const QString path = item->data(Qt::UserRole).toString();
        if (mode_ == ViewMode::Pictures) {
            showPictureViewer(pictureFiles_.indexOf(item->data(Qt::UserRole).toString()));
        } else if (mode_ == ViewMode::Videos) {
            playVideoPath(path);
        }
    });
    connect(browseStrip_, &AlbumStrip::albumClicked, this, [this](const QString &album) {
        artistAlbum_ = album;
        browseStrip_->selectAlbum(album);
        reloadTracks();
    });
    connect(browseStrip_, &AlbumStrip::albumPlayed, this, [this](const QString &album) {
        artistAlbum_ = album;
        reloadTracks();
        if (tracks_->rowCount() > 0) {
            playRow(0);
        }
    });
    auto albumMenu = [this](const QString &artist, const QString &album, const QPoint &pos) {
        QList<qint64> tracks;
        for (const auto &track : db_.tracksForArtist(artist))
            if (track.album.compare(album, Qt::CaseInsensitive) == 0) tracks.append(track.id);
        if (tracks.isEmpty()) return;
        QMenu menu(this);
        menu.addAction(QStringLiteral("Play"), this, [this, tracks] {
            queue_.clear();
            order_.clear();
            queuePos_ = -1;
            addTracksToQueue(tracks, true);
        });
        menu.addAction(QStringLiteral("Add to Now Playing"), this, [this, tracks] { addTracksToQueue(tracks, false); });
        menu.addAction(QStringLiteral("Add to Sync"), this, [this, tracks] { addTracksToSync(tracks, QString()); });
        populatePlaylistMenu(menu, [tracks] { return tracks; });
        menu.addAction(QStringLiteral("Find album art"), this, [this, artist, album] { updateAlbumArt(artist, album, false); });
        menu.addAction(QStringLiteral("Update info"), this, [this, artist, album] { findAlbumInfo(artist, album); });
        menu.exec(pos);
    };
    connect(browseStrip_, &AlbumStrip::albumMenuRequested, this, [this, albumMenu](const QString &album, const QPoint &pos) {
        albumMenu(filter_, album, pos);
    });
    connect(browseStrip_, &AlbumStrip::userScrolled, this, &MainWindow::noteUserScrolled);

    nowPlaying_ = new NowPlayingView(this);
    playingStrip_ = new AlbumStrip(this);
    nowPlayingPage_ = new QWidget(this);
    nowPlayingLayout_ = new QVBoxLayout(nowPlayingPage_);
    nowPlayingLayout_->setContentsMargins(0, 0, 0, 0);
    nowPlayingLayout_->addWidget(nowPlaying_, 1);
    videoOverlay_ = new QWidget(nowPlayingPage_);
    videoOverlay_->setObjectName(QStringLiteral("videoOverlay"));
    auto *overlayLayout = new QHBoxLayout(videoOverlay_);
    auto *rewind = new QPushButton(QStringLiteral("−10s"), videoOverlay_);
    auto *overlayPlay = new QPushButton(QStringLiteral("Play/Pause"), videoOverlay_);
    auto *forward = new QPushButton(QStringLiteral("+10s"), videoOverlay_);
    rewind->setAutoRepeat(true);
    forward->setAutoRepeat(true);
    overlayLayout->addWidget(rewind);
    overlayLayout->addWidget(overlayPlay);
    overlayLayout->addWidget(forward);
    overlayLayout->addStretch(1);
    videoOverlay_->hide();
    overlayTimer_ = new QTimer(this);
    overlayTimer_->setSingleShot(true);
    overlayTimer_->setInterval(2500);
    connect(overlayTimer_, &QTimer::timeout, videoOverlay_, &QWidget::hide);
    connect(rewind, &QPushButton::clicked, this, [this] { skipBy(-10000); });
    connect(forward, &QPushButton::clicked, this, [this] { skipBy(10000); });
    connect(overlayPlay, &QPushButton::clicked, this, &MainWindow::playPause);
    nowPlaying_->setMouseTracking(true);
    nowPlaying_->installEventFilter(this);
    connect(playingStrip_, &AlbumStrip::albumClicked, browseStrip_, &AlbumStrip::albumClicked);
    connect(playingStrip_, &AlbumStrip::albumPlayed, browseStrip_, &AlbumStrip::albumPlayed);
    connect(playingStrip_, &AlbumStrip::albumMenuRequested, this, [this, albumMenu](const QString &album, const QPoint &pos) {
        if (queuePos_ < 0 || queuePos_ >= order_.size()) return;
        const auto track = db_.track(queue_.at(order_.at(queuePos_)).trackId);
        albumMenu(track.albumArtist.isEmpty() ? track.artist : track.albumArtist, album, pos);
    });
    connect(playingStrip_, &AlbumStrip::userScrolled, this, &MainWindow::noteUserScrolled);
    centerStack_ = new QStackedWidget(this);
    centerStack_->addWidget(nowPlayingPage_);
    centerStack_->addWidget(libraryPage_);

    auto *leftPane = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(nav_, 1);
    nav_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    mainSplitter_ = new QSplitter(this);
    mainSplitter_->setChildrenCollapsible(true);
    mainSplitter_->addWidget(leftPane);
    mainSplitter_->addWidget(centerStack_);
    mainSplitter_->addWidget(tabs);
    mainSplitter_->setStretchFactor(1, 1);
    tracks_->viewport()->installEventFilter(this);
    playList_->viewport()->installEventFilter(this);
    nav_->setAcceptDrops(true);
    nav_->viewport()->setAcceptDrops(true);
    nav_->viewport()->installEventFilter(this);
    mediaGrid_->installEventFilter(this);

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(headerBar);
    layout->addWidget(mainSplitter_, 1);
    setCentralWidget(central);

    watcher_ = new QFileSystemWatcher(this);
    deviceTimer_ = new QTimer(this);
    rescanTimer_ = new QTimer(this);
    rescanTimer_->setSingleShot(true);
    connect(deviceTimer_, &QTimer::timeout, this, [this] {
        if (deviceProbeRunning_ || closing_ || ejecting_ || refreshPending_) return;
        invalidateDevices();
        refreshDevices();
    });
    connect(rescanTimer_, &QTimer::timeout, this, &MainWindow::rescan);
    connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!rescanTimer_->isActive()) {
            rescanTimer_->start(1500);
        }
    });
    connect(search_, &QLineEdit::textChanged, this, &MainWindow::onSearchChanged);
    connect(searchScope_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        onSearchChanged(search_->text());
    });
    connect(sideTabs_, &QTabWidget::currentChanged, this, [this](int) {
        updateSearchChrome();
        filterSideLists();
    });
    auto *volumeUp = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Up), this);
    auto *volumeDown = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Down), this);
    connect(volumeUp, &QShortcut::activated, this, [this] { setVolume(player_->volume() + 5); });
    connect(volumeDown, &QShortcut::activated, this, [this] { setVolume(player_->volume() - 5); });
    auto *videoFull = new QShortcut(QKeySequence(Qt::Key_F), this);
    connect(videoFull, &QShortcut::activated, this, [this] {
        if (playingVideo_ || centerVideo_) {
            toggleVideoFullScreen();
        }
    });
    auto *leaveFull = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(leaveFull, &QShortcut::activated, this, [this] {
        if (videoFullscreen_) {
            toggleVideoFullScreen();
        }
    });
    auto *find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, this, [this] {
        search_->setFocus();
        search_->selectAll();
    });
    updateSearchChrome();
    connect(nav_, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onNavChanged);
    connect(tracks_, &QTableWidget::itemSelectionChanged, this, &MainWindow::refreshCover);
    connect(tracks_, &QTableWidget::itemDoubleClicked, this, [this](QTableWidgetItem *item) {
        if (!item) {
            return;
        }
        QTableWidgetItem *idItem = tracks_->item(item->row(), 0);
        const qint64 id = idItem ? idItem->data(Qt::UserRole).toLongLong() : 0;
        const bool alreadyPlaying = queuePos_ >= 0 && queuePos_ < order_.size() && id > 0
            && queue_.at(order_.at(queuePos_)).trackId == id;
        if (alreadyPlaying) {
            showNowPlaying();
            return;
        }
        playRow(item->row());
    });
    connect(play, &DropList::tracksDropped, this, [this](const QList<qint64> &ids, const QString &) {
        addTracksToQueue(ids, true);
    });
    connect(burn, &DropList::tracksDropped, this, [this](const QList<qint64> &ids, const QString &) {
        addTracksToBurn(ids);
    });
    connect(sync, &DropList::tracksDropped, this, [this](const QList<qint64> &ids, const QString &playlist) {
        addTracksToSync(ids, playlist);
    });
    connect(transport_, &TransportBar::playPauseClicked, this, &MainWindow::playPause);
    connect(transport_, &TransportBar::stopClicked, this, &MainWindow::stop);
    connect(transport_, &TransportBar::previousClicked, this, &MainWindow::previous);
    connect(transport_, &TransportBar::rewindClicked, this, [this] { skipBy(-10000); });
    connect(transport_, &TransportBar::rewindFiveClicked, this, [this] { skipBy(-5000); });
    connect(transport_, &TransportBar::forwardFiveClicked, this, [this] { skipBy(5000); });
    connect(transport_, &TransportBar::forwardClicked, this, [this] { skipBy(10000); });
    connect(transport_, &TransportBar::nextClicked, this, &MainWindow::next);
    connect(transport_, &TransportBar::seekRequested, this, &MainWindow::seekTo);
    connect(transport_, &TransportBar::volumeChanged, this, &MainWindow::setVolume);
    connect(transport_, &TransportBar::muteToggled, this, [this] {
        player_->setMuted(!player_->isMuted());
        transport_->setMuted(player_->isMuted());
    });
    connect(transport_, &TransportBar::shuffleToggled, this, &MainWindow::toggleShuffle);
    connect(transport_, &TransportBar::repeatClicked, this, &MainWindow::cycleRepeat);
    connect(clearPlay, &QPushButton::clicked, this, [this] {
        queue_.clear();
        order_.clear();
        queuePos_ = -1;
        player_->stop();
        refillPlayList();
    });
    connect(clearBurn, &QPushButton::clicked, this, [this] { burnList_->setRowCount(0); });
    connect(readCd, &QPushButton::clicked, this, &MainWindow::lookupCd);
    connect(ripNow, &QPushButton::clicked, this, &MainWindow::startRip);
    connect(startBurn, &QPushButton::clicked, this, [this] {
        QMessageBox::information(this, QStringLiteral("Burn"),
                                 QStringLiteral("Optical-disc burning is not implemented. Export the burn list as an M3U "
                                                "playlist if you want to keep it."));
    });
    connect(exportBurn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export burn list"), QString(),
                                                          QStringLiteral("M3U playlist (*.m3u *.m3u8)"));
        if (path.isEmpty()) {
            return;
        }
        QList<PlaylistEntry> entries;
        for (int row = 0; row < burnList_->rowCount(); ++row) {
            PlaylistEntry entry;
            entry.path = burnList_->item(row, 0)->data(Qt::UserRole + 1).toString();
            entry.title = burnList_->item(row, 0)->text();
            entries.append(entry);
        }
        QString error;
        if (!writeM3uFile(path, entries, &error)) {
            QMessageBox::warning(this, QStringLiteral("Export"), error);
        }
    });
    connect(start, &QPushButton::clicked, this, [this] { startSync(); });
    connect(cancel, &QPushButton::clicked, this, &MainWindow::cancelSync);
    connect(syncLog, &QPushButton::clicked, this, [this] {
        const auto key = currentVolume().volumeKey;
        const SyncReport *report = syncReports_.contains(key) ? &syncReports_[key] : nullptr;
        const bool syncInProgress = syncJobs_.contains(key);
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("Sync Log"));
        dialog.resize(760, 520);
        auto *layout = new QVBoxLayout(&dialog);
        auto *details = new QPlainTextEdit(&dialog);
        details->setReadOnly(true);
        details->setPlainText(formatSyncLog(report, loadSyncLogLines(), syncInProgress));
        layout->addWidget(details);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        auto *refresh = buttons->addButton(QStringLiteral("Refresh"), QDialogButtonBox::ActionRole);
        connect(refresh, &QPushButton::clicked, &dialog, [this, details, key] {
            const SyncReport *current = syncReports_.contains(key) ? &syncReports_[key] : nullptr;
            details->setPlainText(formatSyncLog(current, loadSyncLogLines(), syncJobs_.contains(key)));
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);
        dialog.exec();
    });
    connect(setup, &QPushButton::clicked, this, &MainWindow::setupSync);
    connect(deviceCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onDeviceCombo);
    connect(playlistUp_, &QPushButton::clicked, this, &MainWindow::movePlaylistItemUp);
    connect(playlistDown_, &QPushButton::clicked, this, &MainWindow::movePlaylistItemDown);
    connect(playlistRemove_, &QPushButton::clicked, this, &MainWindow::removeSelectedPlaylistItems);
    nav_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(nav_, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *item = nav_->itemAt(pos);
        if (!item) {
            return;
        }
        const QString role = item->data(0, Qt::UserRole).toString();
        QMenu menu(this);
        if (role == QLatin1String("library") || role == QLatin1String("music")) {
            const VolumeInfo volume = currentVolume();
            const bool syncingLibrary = !volume.volumeKey.isEmpty() && db_.device(volume.volumeKey).syncEntireLibrary;
            menu.addAction(syncingLibrary ? QStringLiteral("Stop syncing entire library")
                                          : QStringLiteral("Sync entire library"),
                           this, [this, syncingLibrary] {
                               if (syncingLibrary) {
                                   VolumeInfo current = currentVolume();
                                   if (current.volumeKey.isEmpty()) {
                                       return;
                                   }
                                   rememberDevice(current);
                                   DeviceRecord device = db_.device(current.volumeKey);
                                   device.syncEntireLibrary = false;
                                   db_.saveDevice(device);
                                   startSync({}, true, true);
                                   return;
                               }
                               syncEntireLibrary();
                           });
        } else if (role == QLatin1String("pictures") || role == QLatin1String("videos")) {
            menu.addAction(QStringLiteral("Refresh"), this, [this, role] {
                scanMediaLibraries(role == QLatin1String("pictures"), role == QLatin1String("videos"));
            });
        } else if (role == QLatin1String("device")) {
            const QString key = item->data(0, Qt::UserRole + 1).toString();
            const DeviceRecord device = db_.device(key);
            const bool configured = device.syncEntireLibrary || !db_.devicePlaylists(key).isEmpty()
                                    || !db_.deviceSyncFolders(key).isEmpty();
            auto *sync = menu.addAction(QStringLiteral("Sync Device"), this, [this, key] {
                const int index = deviceCombo_->findData(key);
                if (index < 0 || syncJobs_.contains(key)) {
                    return;
                }
                deviceCombo_->setCurrentIndex(index);
                loadPlaylistsIntoSyncList();
                startSync({}, false, true);
            });
            sync->setEnabled(configured && !syncJobs_.contains(key) && syncJobs_.size() < 2);
            auto *rebuild = menu.addAction(QStringLiteral("Rebuild Sync Manifest"), this, [this, key] {
                const int index = deviceCombo_->findData(key);
                if (index < 0) return;
                deviceCombo_->setCurrentIndex(index);
                rebuildSyncManifest();
            });
            rebuild->setEnabled(!syncJobs_.contains(key));
            auto *forceRebuild = menu.addAction(QStringLiteral("Force Rebuild Sync Manifest…"), this, [this, key] {
                const int index = deviceCombo_->findData(key);
                if (index < 0) return;
                deviceCombo_->setCurrentIndex(index);
                rebuildSyncManifest(true);
            });
            forceRebuild->setEnabled(!syncJobs_.contains(key));
            auto *levels = menu.addAction(QStringLiteral("Recalculate Audio Metadata…"), this, [this, key] {
                const int index = deviceCombo_->findData(key);
                if (index < 0) return;
                deviceCombo_->setCurrentIndex(index);
                recalculateDeviceAudioMetadata();
            });
            levels->setEnabled(!syncJobs_.contains(key) && syncJobs_.size() < 2);
            menu.addSeparator();
            auto *eject = menu.addAction(QStringLiteral("Safely Eject Device"), this, [this, key] {
                const int index = deviceCombo_->findData(key);
                if (index < 0) {
                    return;
                }
                deviceCombo_->setCurrentIndex(index);
                ejectDevice();
            });
            eject->setEnabled(!syncJobs_.contains(key) && !key.startsWith(QLatin1String("folder:")));
        } else if (role == QLatin1String("folder")) {
            const qint64 folderId = item->data(0, Qt::UserRole + 1).toLongLong();
            const VolumeInfo volume = currentVolume();
            const bool synced = !volume.volumeKey.isEmpty() && db_.deviceSyncFolders(volume.volumeKey).contains(folderId);
            menu.addAction(synced ? QStringLiteral("Stop syncing this folder") : QStringLiteral("Sync this folder"),
                           this, [this, folderId, synced] { syncFolder(folderId, !synced); });
        } else if (role == QLatin1String("album")) {
            const QString album = item->data(0, Qt::UserRole + 1).toString();
            menu.addAction(QStringLiteral("Find album info"), this, [this, album] {
                const QList<Database::AlbumGroup> groups = groupsNamed(album);
                if (!groups.isEmpty()) {
                    findAlbumInfo(groups.first().albumArtist, groups.first().album);
                }
            });
            menu.addAction(QStringLiteral("Update album art"), this, [this, album] {
                for (const Database::AlbumGroup &group : groupsNamed(album)) {
                    updateAlbumArt(group.albumArtist, group.album, true);
                }
            });
        } else if (role == QLatin1String("playlist")) {
            const qint64 playlistId = item->data(0, Qt::UserRole + 1).toLongLong();
            menu.addAction(QStringLiteral("Rename..."), this, [this, playlistId] { renamePlaylistById(playlistId); });
            menu.addAction(QStringLiteral("Remove duplicate entries"), this, [this, playlistId] { removeDuplicateEntries(playlistId); });
            menu.addAction(QStringLiteral("Fix paths..."), this, [this, playlistId] { fixPlaylists(playlistId); });
            menu.addAction(QStringLiteral("Delete playlist"), this, [this, playlistId] { deletePlaylistById(playlistId); });
        } else if (role == QLatin1String("playlists")) {
            menu.addAction(QStringLiteral("New playlist..."), this, &MainWindow::createPlaylist);
        } else {
            return;
        }
        menu.exec(nav_->viewport()->mapToGlobal(pos));
    });
    mediaGrid_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(mediaGrid_, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        if (mode_ != ViewMode::Pictures && mode_ != ViewMode::Videos) {
            return;
        }
        QMenu menu(this);
        menu.addAction(QStringLiteral("Refresh"), this, [this] {
            scanMediaLibraries(mode_ == ViewMode::Pictures, mode_ == ViewMode::Videos);
        });
        const auto *entry = mediaGrid_->itemAt(pos);
        if (entry && mode_ == ViewMode::Videos && stream_->isRunning()) {
            const auto path = entry->data(Qt::UserRole).toString();
            auto *cast = menu.addMenu(QStringLiteral("Play To"));
            for (const auto &receiver : stream_->renderers()) {
                if (receiver.video) cast->addAction(receiver.name, this, [this, receiver, path] { stream_->playVideoTo(receiver, path); });
            }
            if (cast->isEmpty()) cast->addAction(QStringLiteral("Searching for video receivers…"))->setEnabled(false);
        }
        menu.exec(mediaGrid_->viewport()->mapToGlobal(pos));
    });
    tracks_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tracks_, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu menu(this);
        menu.addAction(QStringLiteral("Play"), this, [this] {
            const auto rows = tracks_->selectionModel()->selectedRows();
            if (!rows.isEmpty()) {
                playRow(rows.first().row());
            }
        });
        populatePlaylistMenu(menu, [this] { return playlistSelection(); });
        menu.addAction(QStringLiteral("Add to play queue"), this, [this] { addTracksToQueue(selectedTrackIds(), false); });
        menu.addAction(QStringLiteral("Add to Sync list"), this, [this] {
            addTracksToSync(selectedTrackIds(), tracks_->property("playlistName").toString());
        });
        menu.addAction(QStringLiteral("Add to Burn list"), this, [this] { addTracksToBurn(selectedTrackIds()); });
        menu.addAction(QStringLiteral("Find album art"), this, [this] {
            const QList<qint64> ids = selectedTrackIds();
            if (ids.isEmpty()) {
                return;
            }
            const TrackRecord track = db_.track(ids.first());
            const QString artist = track.albumArtist.isEmpty() ? track.artist : track.albumArtist;
            updateAlbumArt(artist, track.album, false);
        });
        menu.addAction(QStringLiteral("Find album info"), this, [this] {
            const QList<qint64> ids = selectedTrackIds();
            if (ids.isEmpty()) {
                return;
            }
            const TrackRecord track = db_.track(ids.first());
            const QString artist = track.albumArtist.isEmpty() ? track.artist : track.albumArtist;
            findAlbumInfo(artist, track.album);
        });
        menu.addAction(QStringLiteral("Update album art"), this, [this] {
            const QList<qint64> ids = selectedTrackIds();
            if (ids.isEmpty()) {
                return;
            }
            const TrackRecord track = db_.track(ids.first());
            const QString artist = track.albumArtist.isEmpty() ? track.artist : track.albumArtist;
            updateAlbumArt(artist, track.album, true);
        });
        if (mode_ == ViewMode::Recent) {
            menu.addAction(QStringLiteral("Clear history"), this, [this] {
                db_.clearPlayHistory();
                reloadTracks();
            });
        }
        menu.addSeparator();
        menu.addAction(QStringLiteral("Show in file manager"), this, &MainWindow::showInFolder);
        menu.addAction(QStringLiteral("Remove from library"), this, &MainWindow::removeFromLibrary);
        menu.exec(tracks_->viewport()->mapToGlobal(pos));
    });
    playList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(playList_, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        if (playList_->selectionModel()->selectedRows().isEmpty()) {
            if (auto *item = playList_->itemAt(point)) playList_->selectRow(item->row());
        }
        QMenu menu(this);
        populatePlaylistMenu(menu, [this] {
            QList<qint64> tracks;
            for (const auto &row : playList_->selectionModel()->selectedRows()) {
                if (row.row() >= order_.size()) continue;
                const auto &entry = queue_.at(order_.at(row.row()));
                const auto id = entry.trackId > 0 ? entry.trackId : devicePlaylistTrackId(entry.path);
                if (id > 0) tracks.append(id);
            }
            return tracks;
        });
        menu.exec(playList_->viewport()->mapToGlobal(point));
    });
    connect(playList_, &QTableWidget::itemDoubleClicked, this, [this](QTableWidgetItem *item) {
        if (!item || item->row() < 0 || item->row() >= order_.size()) {
            return;
        }
        if (item->row() == queuePos_) {
            showNowPlaying();
            return;
        }
        queuePos_ = item->row();
        playCurrent();
    });
    statusBar()->showMessage(QStringLiteral("Ready"));
}

void MainWindow::buildMenus()
{
    auto *file = menuBar()->addMenu(QStringLiteral("&File"));
    file->addAction(QStringLiteral("Add &folder to library..."), this, &MainWindow::addFolder);
    file->addAction(QStringLiteral("Add &files..."), this, &MainWindow::addFiles);
    file->addSeparator();
    file->addAction(QStringLiteral("&New playlist..."), this, &MainWindow::createPlaylist);
    file->addAction(QStringLiteral("&Import playlist..."), this, &MainWindow::importPlaylist);
    file->addAction(QStringLiteral("&Export playlist..."), this, &MainWindow::exportPlaylist);
    file->addSeparator();
    file->addAction(QStringLiteral("E&xit"), QKeySequence::Quit, this, &QWidget::close);

    auto *view = menuBar()->addMenu(QStringLiteral("&View"));
    view->addAction(QStringLiteral("&Visualization"), this, &MainWindow::showNowPlaying);
    view->addAction(QStringLiteral("&Library"), this, &MainWindow::showLibrary);
    view->addSeparator();
    view->addAction(QStringLiteral("Next &visualization"), QKeySequence(Qt::ALT | Qt::Key_Right), this, [this] {
        stepVisualization(1);
    });
    view->addAction(QStringLiteral("Previous visuali&zation"), QKeySequence(Qt::ALT | Qt::Key_Left), this, [this] {
        stepVisualization(-1);
    });
    view->addAction(QStringLiteral("&Full screen"), QKeySequence(Qt::Key_F11), this, &MainWindow::toggleFullScreen);
    if (nowPlaying_) {
        connect(nowPlaying_, &NowPlayingView::stepVisualization, this, &MainWindow::stepVisualization);
        connect(nowPlaying_, &NowPlayingView::menuRequested, this, &MainWindow::showVisualizationMenu);
    }
    auto *thumbnails = view->addAction(QStringLiteral("Music category thumbnails"));
    thumbnails->setCheckable(true);
    QSettings categorySettings(QStringLiteral("Zwiegnet"), QStringLiteral("LMP"));
    thumbnails->setChecked(categorySettings.value(QStringLiteral("music/categoryThumbnails"), false).toBool());
    categoryThumbnails_ = thumbnails->isChecked();
    connect(thumbnails, &QAction::toggled, this, [this](bool enabled) {
        categoryThumbnails_ = enabled;
        QSettings(QStringLiteral("Zwiegnet"), QStringLiteral("LMP")).setValue(QStringLiteral("music/categoryThumbnails"), enabled);
        reloadTracks();
    });
    view->addSeparator();
    view->addAction(QStringLiteral("&Refresh library"), this, &MainWindow::rescan);

    auto *play = menuBar()->addMenu(QStringLiteral("&Play"));
    play->addAction(QStringLiteral("&Play/Pause"), QKeySequence(Qt::Key_MediaTogglePlayPause), this, &MainWindow::playPause);
    play->addAction(QStringLiteral("&Stop"), QKeySequence(Qt::Key_MediaStop), this, &MainWindow::stop);
    play->addAction(QStringLiteral("&Next"), QKeySequence(Qt::Key_MediaNext), this, &MainWindow::next);
    play->addAction(QStringLiteral("P&revious"), QKeySequence(Qt::Key_MediaPrevious), this, &MainWindow::previous);
    play->addAction(QStringLiteral("&Rewind 10 seconds"), QKeySequence(Qt::SHIFT | Qt::Key_Left), this, [this] { skipBy(-10000); });
    play->addAction(QStringLiteral("&Forward 10 seconds"), QKeySequence(Qt::SHIFT | Qt::Key_Right), this, [this] { skipBy(10000); });
    play->addAction(QStringLiteral("Back 1 &minute"), QKeySequence(Qt::CTRL | Qt::Key_Left), this, [this] { skipBy(-60000); });
    play->addAction(QStringLiteral("Forward 1 m&inute"), QKeySequence(Qt::CTRL | Qt::Key_Right), this, [this] { skipBy(60000); });
    auto *speed = play->addMenu(QStringLiteral("Speed"));
    for (double rate : {0.5, 0.75, 1.0, 1.25, 1.5, 2.0}) {
        speed->addAction(QStringLiteral("%1x").arg(rate), this, [this, rate] { player_->setPlaybackRate(rate); });
    }
    for (QAction *action : play->actions()) {
        if (!action->shortcut().isEmpty()) {
            action->setShortcutContext(Qt::ApplicationShortcut);
        }
    }
    play->addSeparator();
    shuffleAction_ = play->addAction(QStringLiteral("&Shuffle"));
    shuffleAction_->setCheckable(true);
    connect(shuffleAction_, &QAction::toggled, this, &MainWindow::toggleShuffle);
    auto *repeatGroup = new QActionGroup(this);
    repeatOffAction_ = play->addAction(QStringLiteral("Repeat off"));
    repeatAllAction_ = play->addAction(QStringLiteral("Repeat all"));
    repeatOneAction_ = play->addAction(QStringLiteral("Repeat one"));
    for (QAction *action : {repeatOffAction_, repeatAllAction_, repeatOneAction_}) {
        action->setCheckable(true);
        repeatGroup->addAction(action);
    }
    repeatOffAction_->setChecked(true);
    connect(repeatOffAction_, &QAction::triggered, this, [this] { repeatMode_ = 0; transport_->setRepeatMode(0); });
    connect(repeatAllAction_, &QAction::triggered, this, [this] { repeatMode_ = 1; transport_->setRepeatMode(1); });
    connect(repeatOneAction_, &QAction::triggered, this, [this] { repeatMode_ = 2; transport_->setRepeatMode(2); });

    auto *streamMenu = menuBar()->addMenu(QStringLiteral("&Stream"));
    streamToggle_ = streamMenu->addAction(QStringLiteral("Turn on media &streaming"));
    streamToggle_->setCheckable(true);
    connect(streamToggle_, &QAction::toggled, this, &MainWindow::toggleStreaming);
    streamMenu->addAction(QStringLiteral("Server &name..."), this, &MainWindow::configureStreamName);
    streamMenu->addAction(QStringLiteral("&Allowed devices..."), this, &MainWindow::configureStreamAccess);
    playToMenu_ = streamMenu->addMenu(QStringLiteral("&Play To"));
    connect(playToMenu_, &QMenu::aboutToShow, this, [this] {
        refreshPlayTo();
        if (stream_ && stream_->isRunning()) {
            stream_->discoverRenderers();
        }
    });

    auto *tools = menuBar()->addMenu(QStringLiteral("&Tools"));
    tools->addAction(QStringLiteral("&Options..."), this, &MainWindow::options);
    tools->addAction(QStringLiteral("Update missing album &art"), this, &MainWindow::updateMissingArt);
    tools->addAction(QStringLiteral("Update &all album info"), this, &MainWindow::updateAllAlbumInfo);
    tools->addAction(QStringLiteral("&Review album info..."), this, &MainWindow::reviewAlbumInfo);
    tools->addAction(QStringLiteral("&Rescan library"), this, &MainWindow::rescan);
    tools->addAction(QStringLiteral("&Fix playlists..."), this, [this] { fixPlaylists(0); });
    tools->addAction(QStringLiteral("Find &duplicate playlists..."), this, &MainWindow::findDuplicatePlaylists);
    tools->addSeparator();
    tools->addAction(QStringLiteral("Sync entire &library"), this, &MainWindow::syncEntireLibrary);
    tools->addAction(QStringLiteral("Set up &sync..."), this, &MainWindow::setupSync);
    tools->addAction(QStringLiteral("Sync to &folder..."), this, &MainWindow::syncToFolder);
    tools->addAction(QStringLiteral("Safely &eject device"), this, &MainWindow::ejectDevice);

    auto *help = menuBar()->addMenu(QStringLiteral("&Help"));
    help->addAction(QStringLiteral("&Contents"), this, &MainWindow::help);
    help->addAction(QStringLiteral("&About"), this, &MainWindow::about);
}

namespace {

bool geometryLooksRestorable(const QByteArray &geometry)
{
    if (geometry.size() < 16) {
        return false;
    }
    QDataStream stream(geometry);
    stream.setVersion(QDataStream::Qt_4_0);
    quint32 magic = 0;
    quint16 major = 0;
    quint16 minor = 0;
    stream >> magic >> major >> minor;
    if (stream.status() != QDataStream::Ok || magic != 0x1D9D0CB || major > 8) {
        return false;
    }
    QRect frame;
    QRect normal;
    stream >> frame >> normal;
    if (stream.status() != QDataStream::Ok) {
        return false;
    }
    const auto sane = [](const QRect &rect) {
        return rect.width() >= 200 && rect.width() <= 10000 && rect.height() >= 150 && rect.height() <= 10000;
    };
    return sane(frame) || sane(normal);
}

} // namespace

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (pendingGeometry_.isEmpty()) {
        return;
    }
    const QByteArray geometry = pendingGeometry_;
    pendingGeometry_.clear();
    if (QGuiApplication::screens().isEmpty() || !QGuiApplication::primaryScreen()) {
        qWarning("Saved window geometry was not restored because no screen is available.");
        return;
    }
    if (!geometryLooksRestorable(geometry)) {
        qWarning("Saved window geometry was ignored because it is incomplete.");
        return;
    }
    restoreGeometry(geometry);
}

void MainWindow::loadSettings()
{
    ensureDirectory(configDirectory());
    const QString settingsPath = configDirectory() + QStringLiteral("/lmp.conf");
    QFile settingsFile(settingsPath);
    if (settingsFile.open(QIODevice::ReadOnly)) {
        const QByteArray raw = settingsFile.read(8192);
        settingsFile.close();
        if (raw.contains('\0')) {
            const QString aside = settingsPath + QStringLiteral(".broken");
            QFile::remove(aside);
            QFile::rename(settingsPath, aside);
            qWarning("Settings file %s is not text. Moved it aside and using defaults.", qPrintable(settingsPath));
            return;
        }
    }
    QSettings settings(settingsPath, QSettings::IniFormat);
    if (settings.status() != QSettings::NoError) {
        qWarning("Settings file %s could not be read. Using defaults.", qPrintable(settingsPath));
        return;
    }
    pendingGeometry_ = settings.value(QStringLiteral("geometry")).toByteArray();
    if (mainSplitter_ && settings.contains(QStringLiteral("mainSplitter"))) {
        mainSplitter_->restoreState(settings.value(QStringLiteral("mainSplitter")).toByteArray());
    }
    preferences_ = Settings::load(settings);
    if (covers_) {
        covers_->setEnabled(preferences_.onlineArtLookup);
    }
    shuffle_ = preferences_.shuffle;
    repeatMode_ = preferences_.repeatMode;
    transport_->setVolumeCeiling(preferences_.maxVolume);
    player_->setVolume(qMin(preferences_.volume, preferences_.maxVolume));
    player_->setGapless(preferences_.gapless);
    player_->setFadeInMs(preferences_.crossfade ? preferences_.crossfadeMs : 0);
    player_->setVolumeLeveling(preferences_.volumeLeveling);
    player_->setOutputDevice(preferences_.outputDevice);
    transport_->setVolume(player_->volume());
    if (mpris_) {
        mpris_->setVolumePercent(player_->volume());
    }
    transport_->setShuffle(shuffle_);
    transport_->setRepeatMode(repeatMode_);
    if (shuffleAction_) {
        shuffleAction_->setChecked(shuffle_);
    }
    applyVisualization(preferences_.visualization);
    syncSideControls();
}

void MainWindow::saveSettings()
{
    ensureDirectory(configDirectory());
    preferences_.volume = player_->volume();
    preferences_.shuffle = shuffle_;
    preferences_.repeatMode = repeatMode_;
    if (nowPlaying_) {
        preferences_.visualization = static_cast<int>(nowPlaying_->style());
    }
    preferences_.streamEnabled = stream_ && stream_->isRunning();
    if (stream_) {
        preferences_.streamName = stream_->friendlyName();
        preferences_.streamAllowAllLocal = stream_->policy().allowAllLocal;
        preferences_.streamAllowed = stream_->policy().allowed;
        preferences_.streamDenied = stream_->policy().denied;
    }
    QSettings store(configDirectory() + QStringLiteral("/lmp.conf"), QSettings::IniFormat);
    store.setValue(QStringLiteral("geometry"), saveGeometry());
    if (mainSplitter_) {
        store.setValue(QStringLiteral("mainSplitter"), mainSplitter_->saveState());
    }
    preferences_.save(store);
    store.sync();
}

void MainWindow::openLibrary()
{
    ensureDirectory(dataDirectory());
    ensureDirectory(cacheDirectory());
    QString error;
    if (!db_.open(libraryDatabasePath(), &error)) {
        qWarning("Library database could not be opened: %s", qPrintable(error));
        QMessageBox::critical(this, QStringLiteral("Library"), error);
        return;
    }
    ensureDefaultFolders();
    ensurePlaylistFolder();
}

QString MainWindow::artworkFile(const QByteArray &bytes) const
{
    if (bytes.isEmpty()) {
        return {};
    }
    ensureDirectory(cacheDirectory());
    const QString name = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex().left(16));
    const QString path = cacheDirectory() + QLatin1Char('/') + name + QStringLiteral(".img");
    if (!QFile::exists(path)) {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(bytes);
        }
    }
    return path;
}

void MainWindow::rebuildLibraryTree()
{
    const QString previous = nav_->currentItem() ? nav_->currentItem()->data(0, Qt::UserRole).toString() : QString();
    nav_->clear();
    deviceRoot_ = nullptr;
    auto *library = new QTreeWidgetItem(nav_, {QStringLiteral("Library")});
    library->setData(0, Qt::UserRole, QStringLiteral("library"));
    auto *recent = new QTreeWidgetItem(library, {QStringLiteral("Recently Played")});
    recent->setData(0, Qt::UserRole, QStringLiteral("recent"));
    auto *added = new QTreeWidgetItem(library, {QStringLiteral("Recently Added")});
    added->setData(0, Qt::UserRole, QStringLiteral("added"));
    auto *music = new QTreeWidgetItem(library, {QStringLiteral("Music")});
    music->setData(0, Qt::UserRole, QStringLiteral("music"));
    auto *artists = new QTreeWidgetItem(music, {QStringLiteral("Artist")});
    artists->setData(0, Qt::UserRole, QStringLiteral("artists"));
    for (const QString &name : db_.distinctArtists()) {
        auto *item = new QTreeWidgetItem(artists, {name});
        item->setData(0, Qt::UserRole, QStringLiteral("artist"));
        item->setData(0, Qt::UserRole + 1, name);
    }
    auto *albums = new QTreeWidgetItem(music, {QStringLiteral("Album")});
    albums->setData(0, Qt::UserRole, QStringLiteral("albums"));
    for (const QString &name : db_.distinctAlbums()) {
        auto *item = new QTreeWidgetItem(albums, {name});
        item->setData(0, Qt::UserRole, QStringLiteral("album"));
        item->setData(0, Qt::UserRole + 1, name);
    }
    auto *genres = new QTreeWidgetItem(music, {QStringLiteral("Genre")});
    genres->setData(0, Qt::UserRole, QStringLiteral("genres"));
    for (const QString &name : db_.distinctGenres()) {
        auto *item = new QTreeWidgetItem(genres, {name});
        item->setData(0, Qt::UserRole, QStringLiteral("genre"));
        item->setData(0, Qt::UserRole + 1, name);
    }
    auto *folders = new QTreeWidgetItem(library, {QStringLiteral("Folders")});
    folders->setData(0, Qt::UserRole, QStringLiteral("folders"));
    for (const Database::Folder &folder : db_.folders()) {
        auto *item = new QTreeWidgetItem(folders, {folder.path});
        item->setData(0, Qt::UserRole, QStringLiteral("folder"));
        item->setData(0, Qt::UserRole + 1, folder.id);
    }
    auto *pictures = new QTreeWidgetItem(library, {QStringLiteral("Pictures")});
    pictures->setData(0, Qt::UserRole, QStringLiteral("pictures"));
    auto *videos = new QTreeWidgetItem(library, {QStringLiteral("Videos")});
    videos->setData(0, Qt::UserRole, QStringLiteral("videos"));
    auto *playlists = new QTreeWidgetItem(library, {QString()});
    playlists->setData(0, Qt::UserRole, QStringLiteral("playlists"));
    auto *playlistHeader = new QWidget(nav_);
    auto *playlistHeaderLayout = new QHBoxLayout(playlistHeader);
    playlistHeaderLayout->setContentsMargins(2, 0, 2, 0);
    auto *playlistLabel = new QLabel(QStringLiteral("Playlists"), playlistHeader);
    auto *newPlaylistButton = new QToolButton(playlistHeader);
    newPlaylistButton->setText(QStringLiteral("+"));
    newPlaylistButton->setToolTip(QStringLiteral("New playlist"));
    newPlaylistButton->setAutoRaise(true);
    playlistHeaderLayout->addWidget(playlistLabel);
    playlistHeaderLayout->addStretch(1);
    playlistHeaderLayout->addWidget(newPlaylistButton);
    nav_->setItemWidget(playlists, 0, playlistHeader);
    connect(newPlaylistButton, &QToolButton::clicked, this, &MainWindow::createPlaylist);
    for (const PlaylistRecord &playlist : db_.playlists()) {
        auto *item = new QTreeWidgetItem(playlists, {playlist.name});
        item->setData(0, Qt::UserRole, QStringLiteral("playlist"));
        item->setData(0, Qt::UserRole + 1, playlist.id);
    }
    deviceRoot_ = new QTreeWidgetItem(nav_, {QStringLiteral("Devices")});
    deviceRoot_->setData(0, Qt::UserRole, QStringLiteral("devices"));
    library->setExpanded(true);
    music->setExpanded(true);
    artists->setExpanded(true);
    albums->setExpanded(true);
    genres->setExpanded(true);
    folders->setExpanded(true);
    playlists->setExpanded(true);
    deviceRoot_->setExpanded(true);
    rebuildDeviceList();
    refreshDevices();
    reloadTracks();
    Q_UNUSED(previous);
}

void MainWindow::udisksPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated)
{
    const bool filesystem = interface == QLatin1String("org.freedesktop.UDisks2.Filesystem");
    const bool block = interface == QLatin1String("org.freedesktop.UDisks2.Block");
    const bool drive = interface == QLatin1String("org.freedesktop.UDisks2.Drive");
    if (!filesystem && !block && !drive) return;
    const auto touched = [&](const char *name) {
        return changed.contains(QLatin1String(name)) || invalidated.contains(QLatin1String(name));
    };
    if (filesystem && !touched("MountPoints")) return;
    if (block && !touched("Device") && !touched("IdUUID") && !touched("IdLabel") && !touched("Drive")) return;
    if (drive && !touched("MediaAvailable") && !touched("MediaRemovable") && !touched("ConnectionBus")
        && !touched("Removable")) {
        return;
    }
    devicesChanged();
}

void MainWindow::devicesChanged()
{
    invalidateDevices();
    if (refreshPending_ || closing_) return;
    refreshPending_ = true;
    QTimer::singleShot(300, this, [this] {
        refreshPending_ = false;
        if (closing_) return;
        if (deviceProbeRunning_ || ejecting_) {
            devicesChanged();
            return;
        }
        refreshDevices();
    });
}

void MainWindow::refreshDevices()
{
    if (closing_ || ejecting_ || !deviceRoot_ || deviceProbeRunning_) return;
    deviceProbeRunning_ = true;
    auto *watcher = new QFutureWatcher<QList<VolumeInfo>>(this);
    connect(watcher, &QFutureWatcher<QList<VolumeInfo>>::finished, this, [this, watcher] {
        const auto volumes = watcher->result();
        watcher->deleteLater();
        deviceProbeRunning_ = false;
        if (closing_ || ejecting_) return;
        const auto identity = [](const QList<VolumeInfo> &items) {
            QMap<QString, QString> result;
            for (const auto &item : items) result.insert(item.volumeKey, item.mountPoint + QLatin1Char('|') + item.label + QLatin1Char('|') + QString::number(item.mountId));
            return result;
        };
        const auto topology = identity(volumes);
        const auto previous = identity(probedVolumes_);
        const bool changed = topology != previous;
        QHash<QString, quint64> mounts;
        for (const auto &v : volumes) mounts.insert(v.volumeKey, v.mountId);
        for (const auto &old : probedVolumes_) {
            if (old.mountId && mounts.value(old.volumeKey) != old.mountId) {
                if (auto job = syncJobs_.value(old.volumeKey)) job->cancel.store(true);
                autoSynced_.remove(old.volumeKey);
                if (browseCancel_) browseCancel_->store(true);
            }
        }
        probedVolumes_ = volumes;
        if (changed) rebuildDeviceList();
        for (const auto &volume : probedVolumes_) {
            if (syncJobs_.size() >= 2 || qEnvironmentVariable("LMP_NO_RESCAN") == QLatin1String("1")) break;
            if (autoSynced_.contains(volume.volumeKey) || syncJobs_.contains(volume.volumeKey)) continue;
            const auto device = db_.device(volume.volumeKey);
            if (!device.autoSync || (!device.syncEntireLibrary && db_.devicePlaylists(volume.volumeKey).isEmpty()
                                     && db_.deviceSyncFolders(volume.volumeKey).isEmpty())) continue;
            const int index = deviceCombo_->findData(volume.volumeKey);
            if (index < 0) continue;
            const QSignalBlocker blocker(deviceCombo_);
            const int previous = deviceCombo_->currentIndex();
            deviceCombo_->setCurrentIndex(index);
            qInfo() << "SYNC automatic trigger" << volume.mountPoint;
            startSync({}, false, true, false);
            deviceCombo_->setCurrentIndex(previous);
            if (syncJobs_.contains(volume.volumeKey)) autoSynced_.insert(volume.volumeKey);
        }
        autoSynced_.removeIf([&](const QString &key) { return !topology.contains(key); });
        refreshSyncActivity();
        updateSpaceLabel();
    });
    watcher->setFuture(QtConcurrent::run(probeVolumes));
}

void MainWindow::rebuildDeviceList()
{
    const QString selected = deviceCombo_->currentData().toString();
    const bool browsingDevice = nav_->currentItem() && navRole_ == QLatin1String("device");
    QSignalBlocker navigation(nav_);
    QSignalBlocker combo(deviceCombo_);
    while (deviceRoot_->childCount() > 0) delete deviceRoot_->takeChild(0);
    deviceCombo_->clear();
    for (const auto &volume : probedVolumes_ + manualVolumes_) {
        const QString label = volume.label + QStringLiteral(" (") + volume.mountPoint + QLatin1Char(')');
        auto *item = new QTreeWidgetItem(deviceRoot_, {label});
        item->setData(0, Qt::UserRole, QStringLiteral("device"));
        item->setData(0, Qt::UserRole + 1, volume.volumeKey);
        deviceCombo_->addItem(label, volume.volumeKey);
        if (browsingDevice && selected == volume.volumeKey) nav_->setCurrentItem(item);
    }
    if (deviceCombo_->count() == 0) deviceCombo_->addItem(QStringLiteral("No device"), QString());
    const int index = deviceCombo_->findData(selected);
    if (index >= 0) deviceCombo_->setCurrentIndex(index);
    deviceRoot_->setExpanded(true);
    if (selected != deviceCombo_->currentData().toString()) onDeviceCombo(deviceCombo_->currentIndex());
    else updateSpaceLabel();
}

VolumeInfo MainWindow::currentVolume() const
{
    const QString key = deviceCombo_ ? deviceCombo_->currentData().toString() : QString();
    for (const VolumeInfo &volume : probedVolumes_ + manualVolumes_) {
        if (volume.volumeKey == key) {
            return volume;
        }
    }
    return {};
}

void MainWindow::updateSpaceLabel()
{
    VolumeInfo volume = currentVolume();
    if (volume.mountPoint.isEmpty()) {
        spaceLabel_->setText(QStringLiteral("Connect a USB drive, or use Tools → Sync to folder."));
        return;
    }
    qint64 capacity = volume.capacityBytes;
    qint64 used = volume.usedBytes;
    if (readDeviceSpace(volume.mountPoint, &capacity, &used)) {
        volume.capacityBytes = capacity;
        volume.usedBytes = used;
        for (VolumeInfo &cached : probedVolumes_) {
            if (cached.volumeKey == volume.volumeKey) {
                cached.capacityBytes = capacity;
                cached.usedBytes = used;
            }
        }
        for (VolumeInfo &cached : manualVolumes_) {
            if (cached.volumeKey == volume.volumeKey) {
                cached.capacityBytes = capacity;
                cached.usedBytes = used;
            }
        }
    }
    const DeviceRecord device = db_.device(volume.volumeKey);
    const auto reserved = manifestReserveBytes(volume.capacityBytes);
    const qint64 free = volume.capacityBytes > volume.usedBytes ? volume.capacityBytes - volume.usedBytes : 0;
    spaceLabel_->setText(QStringLiteral("%1 — %2 free of %3, %4 reserved")
                             .arg(device.displayName.isEmpty() ? volume.label : device.displayName)
                             .arg(formatBytes(free), formatBytes(volume.capacityBytes))
                             .arg((volume.capacityBytes > 0 ? formatBytes(reserved) : QStringLiteral("1% up to 1 GB"))) + (device.syncEntireLibrary ? QStringLiteral(" — All music") : QString()));
}

void MainWindow::refreshMediaFiles()
{
    scanMediaLibraries(true, true);
}

void MainWindow::showMediaLibrary(bool pictures)
{
    browseStrip_->setAlbums({});
    libraryButtonBar_->hide();
    tracks_->hide();
    if (libraryCover_) {
        libraryCover_->hide();
    }
    mediaGrid_->show();
    mediaGrid_->clear();
    mediaGrid_->setViewMode(QListView::IconMode);
    mediaGrid_->setIconSize(QSize(180, 120));
    mediaGrid_->setGridSize(QSize(200, 176));
    const QStringList files = pictures ? pictureFiles_ : videoFiles_;
    const QString query = librarySearchActive() ? QString() : search_->text().trimmed();
    ++mediaGeneration_;
    const QIcon placeholder(mediaPlaceholder());
    for (const QString &path : files) {
        const QFileInfo info(path);
        if (!matchesQuery({info.completeBaseName(), info.fileName()}, query)) continue;
        auto *item = new QListWidgetItem(info.completeBaseName(), mediaGrid_);
        item->setData(Qt::UserRole, path);
        item->setIcon(placeholder);
        item->setTextAlignment(Qt::AlignHCenter);
        item->setSizeHint(QSize(200, 176));
    }
    header_->setText(pictures ? QStringLiteral("Pictures") : QStringLiteral("Videos"));
    emptyLabel_->setText(pictures ? QStringLiteral("No pictures in the Pictures folder.")
                                  : (preferences_.videoIncludeSubfolders
                                         ? QStringLiteral("No videos in the Videos folder.")
                                         : QStringLiteral("No videos in the top level of the Videos folder.")));
    emptyLabel_->setVisible(mediaGrid_->count() == 0);
}

void MainWindow::loadVisibleMediaPreviews()
{
    if (categoryGrid_->isVisible()) {
        const QRect visible = categoryGrid_->viewport()->rect();
        for (int row = 0; row < categoryGrid_->count(); ++row) {
            auto *item = categoryGrid_->item(row);
            const QString path = item->data(Qt::UserRole).toString();
            if (path.isEmpty() || !visible.intersects(categoryGrid_->visualItemRect(item))) continue;
            item->setData(Qt::UserRole, QVariant());
            QImageReader reader(path);
            const QSize source = reader.size();
            if (source.isValid()) reader.setScaledSize(source.scaled(80, 80, Qt::KeepAspectRatio));
            const auto thumbnail = reader.read();
            if (!thumbnail.isNull()) item->setIcon(QPixmap::fromImage(thumbnail));
        }
    }
    if (!mediaGrid_->isVisible() || previewsInFlight_ >= 2) return;
    const QRect visible = mediaGrid_->viewport()->rect();
    const bool pictures = mode_ == ViewMode::Pictures;
    const int generation = mediaGeneration_;
    const QString cacheRoot = cacheDirectory();
    for (int row = 0; row < mediaGrid_->count() && previewsInFlight_ < 2; ++row) {
        auto *item = mediaGrid_->item(row);
        if (item->data(Qt::UserRole + 1).toBool()
            || !visible.intersects(mediaGrid_->visualItemRect(item))) continue;
        item->setData(Qt::UserRole + 1, true);
        const QString path = item->data(Qt::UserRole).toString();
        auto *watcher = new QFutureWatcher<MediaPreview>(this);
        ++previewsInFlight_;
        connect(watcher, &QFutureWatcher<MediaPreview>::finished, this, [=] {
            const auto preview = watcher->result();
            watcher->deleteLater();
            --previewsInFlight_;
            if (generation != mediaGeneration_) return;
            auto *entry = mediaGrid_->item(row);
            if (!entry || entry->data(Qt::UserRole).toString() != path) return;
            if (!preview.image.isNull()) {
                entry->setIcon(pictures ? QPixmap::fromImage(preview.image) : withPlayOverlay(preview.image));
            }
            if (!pictures && preview.durationMs > 0)
                entry->setText(entry->text() + QLatin1Char('\n') + formatClock(preview.durationMs));
        });
        watcher->setFuture(QtConcurrent::run(thumbPool_, [path, cacheRoot, pictures] {
            return loadMediaPreview(path, cacheRoot, pictures);
        }));
    }
}

void MainWindow::showPictureViewer(int index)
{
    if (pictureFiles_.isEmpty() || index < 0 || index >= pictureFiles_.size()) {
        return;
    }
    const QStringList files = pictureFiles_;
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Pictures"));
    dialog.resize(900, 640);
    auto *layout = new QVBoxLayout(&dialog);
    auto *image = new QLabel(&dialog);
    image->setAlignment(Qt::AlignCenter);
    image->setMinimumSize(640, 420);
    layout->addWidget(image, 1);
    auto *buttons = new QHBoxLayout;
    auto *previous = new QPushButton(QStringLiteral("Previous"), &dialog);
    auto *next = new QPushButton(QStringLiteral("Next"), &dialog);
    auto *slideshow = new QPushButton(QStringLiteral("Slideshow"), &dialog);
    slideshow->setCheckable(true);
    auto *close = new QPushButton(QStringLiteral("Close"), &dialog);
    buttons->addWidget(previous);
    buttons->addWidget(next);
    buttons->addWidget(slideshow);
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    int current = index;
    const auto paint = [&] {
        const QString path = files.at(current);
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QSize source = reader.size();
        if (source.isValid()) reader.setScaledSize(source.scaled(image->size(), Qt::KeepAspectRatio));
        const QImage picture = reader.read();
        image->setPixmap(QPixmap::fromImage(picture));
        if (picture.isNull()) image->setText(QStringLiteral("Could not read this picture."));
        dialog.setWindowTitle(QFileInfo(path).fileName());
    };
    QTimer timer(&dialog);
    timer.setInterval(4000);
    connect(&timer, &QTimer::timeout, &dialog, [&] {
        current = (current + 1) % files.size();
        paint();
    });
    connect(previous, &QPushButton::clicked, &dialog, [&] {
        current = (current - 1 + files.size()) % files.size();
        paint();
    });
    connect(next, &QPushButton::clicked, &dialog, [&] {
        current = (current + 1) % files.size();
        paint();
    });
    connect(slideshow, &QPushButton::toggled, &dialog, [&](bool on) { on ? timer.start() : timer.stop(); });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    paint();
    dialog.exec();
}

void MainWindow::playVideoPath(const QString &path)
{
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        setStatus(QStringLiteral("That video is missing."));
        return;
    }
    playingVideo_ = true;
    centerVideo_ = true;
    videoPath_ = path;
    sideVideo_ = QImage();
    sideArtPath_.clear();
    if (nowPlayingCover_) {
        nowPlayingCover_->setPixmap({});
        nowPlayingCover_->setText(QStringLiteral("Video"));
    }
    nowPlayingTitle_ = QFileInfo(path).completeBaseName();
    header_->setText(nowPlayingTitle_);
    if (nowTitle_) {
        nowTitle_->setText(nowPlayingTitle_);
        nowArtist_->setText(QStringLiteral("Video"));
        nowAlbum_->clear();
        nowDetails_->clear();
    }
    showNowPlaying();
    if (nowPlaying_) {
        nowPlaying_->setTrack(nowPlayingTitle_, QString());
        nowPlaying_->setVideoMode(true);
    }
    player_->playVideo(path);
    if (mpris_) {
        mpris_->setPlaybackStatus(QStringLiteral("Playing"));
    }
}

bool MainWindow::librarySearchActive() const
{
    return searchScope_ && searchScope_->currentIndex() == 1 && search_ && !search_->text().trimmed().isEmpty();
}

void MainWindow::updateSearchChrome()
{
    if (!search_) {
        return;
    }
    QString hint = QStringLiteral("Search");
    if (searchScope_ && searchScope_->currentIndex() == 1) {
        hint = QStringLiteral("Search library");
    } else if (nowPlayingActive_) {
        hint = QStringLiteral("Search Now Playing");
    } else if (sideTabs_ && sideTabs_->currentIndex() == 1) {
        hint = QStringLiteral("Search burn");
    } else if (sideTabs_ && sideTabs_->currentIndex() == 2) {
        hint = QStringLiteral("Search sync");
    } else if (sideTabs_ && sideTabs_->currentIndex() == 3) {
        hint = QStringLiteral("Search rip");
    } else {
        switch (mode_) {
        case ViewMode::Artist:
            hint = QStringLiteral("Search this artist");
            break;
        case ViewMode::Album:
            hint = QStringLiteral("Search this album");
            break;
        case ViewMode::Genre:
            hint = QStringLiteral("Search this genre");
            break;
        case ViewMode::Playlist:
            hint = QStringLiteral("Search this playlist");
            break;
        case ViewMode::Pictures:
            hint = QStringLiteral("Search pictures");
            break;
        case ViewMode::Videos:
            hint = QStringLiteral("Search videos");
            break;
        case ViewMode::Device:
            hint = QStringLiteral("Search this device");
            break;
        case ViewMode::Recent:
            hint = QStringLiteral("Search recently played");
            break;
        case ViewMode::Added:
            hint = QStringLiteral("Search recently added");
            break;
        case ViewMode::All:
            hint = QStringLiteral("Search");
            break;
        }
    }
    search_->setPlaceholderText(hint);
}

void MainWindow::filterSideLists()
{
    const QString query = librarySearchActive() ? QString() : (search_ ? search_->text().trimmed() : QString());
    const int tab = sideTabs_ ? sideTabs_->currentIndex() : 0;
    filterTableRows(playList_, (tab == 0 || nowPlayingActive_) ? query : QString());
    filterTableRows(burnList_, tab == 1 ? query : QString());
    filterTableRows(syncList_, tab == 2 ? query : QString());
    filterTableRows(ripTable_, tab == 3 ? query : QString());
}

void MainWindow::reloadTracks()
{
    const bool librarySearch = librarySearchActive();
    categoryGrid_->hide();
    deviceFilterBar_->setVisible(!librarySearch && mode_ == ViewMode::Device);
    if (!librarySearch && categoryThumbnails_ && nav_->currentItem()
        && (navRole_ == QLatin1String("artists") || navRole_ == QLatin1String("albums") || navRole_ == QLatin1String("genres"))) {
        showCategoryThumbnails();
        return;
    }
    if (!librarySearch && (mode_ == ViewMode::Pictures || mode_ == ViewMode::Videos)) {
        showMediaLibrary(mode_ == ViewMode::Pictures);
        filterSideLists();
        return;
    }
    if (mediaGrid_) {
        mediaGrid_->hide();
    }
    tracks_->show();
    if (libraryCover_) {
        libraryCover_->show();
    }
    emptyLabel_->setText(QStringLiteral("No music in the library. Use File → Add folder to library."));
    tracks_->setRowCount(0);
    const bool playlistMode = mode_ == ViewMode::Playlist;
    libraryButtonBar_->setVisible(playlistMode);
    tracks_->setDragDropMode(playlistMode ? QAbstractItemView::DragDrop : QAbstractItemView::DragOnly);
    tracks_->viewport()->setAcceptDrops(playlistMode);
    playlistUp_->setVisible(playlistMode);
    playlistDown_->setVisible(playlistMode);
    playlistRemove_->setVisible(playlistMode);
    tracks_->setProperty("playlistName", QString());
    QList<TrackRecord> rows;
    QList<qint64> itemIds;
    const QString query = search_->text().trimmed();
    QList<qint64> playedAt;
    if (librarySearch) {
        rows = db_.searchTracks(query);
        header_->setText(QStringLiteral("Library"));
    } else if (mode_ == ViewMode::Recent) {
        for (const Database::HistoryEntry &entry : db_.recentPlays(100)) {
            rows.append(entry.track);
            playedAt.append(entry.playedAt);
        }
        header_->setText(QStringLiteral("Recently Played"));
        tracks_->setHorizontalHeaderItem(5, new QTableWidgetItem(QStringLiteral("Played")));
    } else if (mode_ == ViewMode::Added) {
        rows = db_.recentlyAdded(100);
        header_->setText(QStringLiteral("Recently Added"));
    } else if (mode_ == ViewMode::Artist) {
        rows = db_.tracksForArtist(filter_);
        header_->setText(filter_);
    } else if (mode_ == ViewMode::Album) {
        rows = db_.tracksForAlbum(filter_);
        header_->setText(filter_);
    } else if (mode_ == ViewMode::Genre) {
        rows = db_.tracksForGenre(filter_);
        header_->setText(filter_);
    } else if (mode_ == ViewMode::Playlist) {
        const auto items = db_.playlistItems(playlistId_);
        for (const PlaylistItemRecord &item : items) {
            rows.append(item.track);
            itemIds.append(item.itemId);
        }
        QString name;
        for (const PlaylistRecord &playlist : db_.playlists()) {
            if (playlist.id == playlistId_) {
                name = playlist.name;
                break;
            }
        }
        header_->setText(name.isEmpty() ? QStringLiteral("Playlist") : name);
        tracks_->setProperty("playlistName", name);
        for (const Database::PlaylistGap &gap : db_.playlistGaps(playlistId_)) {
            TrackRecord missing;
            missing.path = gap.sourcePath;
            missing.title = gap.title.isEmpty() ? QFileInfo(gap.sourcePath).fileName() + QStringLiteral(" (not found)") : gap.title;
            missing.artist = gap.artist;
            missing.album = gap.album;
            missing.durationMs = gap.durationSeconds > 0 ? static_cast<qint64>(gap.durationSeconds) * 1000 : 0;
            rows.append(missing);
        }
    } else if (mode_ == ViewMode::Device) {
        const VolumeInfo volume = currentVolume();
        header_->setText(volume.label.isEmpty() ? QStringLiteral("Device") : volume.label);
        if (deviceBrowseKey_ == volume.volumeKey) {
            rows = deviceTracks_;
            const int group = deviceGroup_->currentIndex();
            if (group && deviceValue_->currentIndex() > 0) {
                const QString value = deviceValue_->currentText();
                rows.removeIf([&](const TrackRecord &track) { return deviceGroupValue(track, group) != value; });
            }
        }
    } else if (navRole_ == QLatin1String("folder")) {
        rows = db_.tracksForFolder(filter_.toLongLong());
        header_->setText(nav_->currentItem() ? nav_->currentItem()->text(0) : QStringLiteral("Folder"));
    } else {
        rows = db_.allTracks();
        header_->setText(QStringLiteral("Library"));
        tracks_->setHorizontalHeaderItem(5, new QTableWidgetItem(QStringLiteral("Year")));
    }
    if (!librarySearch && !query.isEmpty()) {
        QList<TrackRecord> matched;
        QList<qint64> matchedIds;
        QList<qint64> matchedPlayed;
        for (int i = 0; i < rows.size(); ++i) {
            const TrackRecord &track = rows.at(i);
            const QString fileName = QFileInfo(track.path).fileName();
            if (!matchesQuery({track.title, track.artist, track.albumArtist, track.album, track.genre, track.composer,
                               fileName},
                              query)) {
                continue;
            }
            matched.append(track);
            if (i < itemIds.size()) {
                matchedIds.append(itemIds.at(i));
            }
            if (i < playedAt.size()) {
                matchedPlayed.append(playedAt.at(i));
            }
        }
        rows = matched;
        itemIds = matchedIds;
        playedAt = matchedPlayed;
    }
    if (mode_ == ViewMode::Artist && !artistAlbum_.isEmpty()) {
        QList<TrackRecord> albumRows;
        QList<qint64> albumIds;
        for (int i = 0; i < rows.size(); ++i) {
            if (rows.at(i).album.compare(artistAlbum_, Qt::CaseInsensitive) != 0) {
                continue;
            }
            albumRows.append(rows.at(i));
            if (i < itemIds.size()) {
                albumIds.append(itemIds.at(i));
            }
        }
        rows = albumRows;
        itemIds = albumIds;
    }
    if (navRole_ == QLatin1String("artists")) {
        header_->setText(QStringLiteral("Artist"));
    }
    tracks_->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const TrackRecord &track = rows.at(i);
        auto *number = new QTableWidgetItem(track.trackNumber > 0 ? QString::number(track.trackNumber) : QString());
        number->setData(Qt::UserRole, track.id);
        number->setData(Qt::UserRole + 1, i < itemIds.size() ? itemIds.at(i) : 0);
        number->setData(Qt::UserRole + 2, track.path);
        tracks_->setItem(i, 0, number);
        tracks_->setItem(i, 1, new QTableWidgetItem(track.title));
        tracks_->setItem(i, 2, new QTableWidgetItem(track.artist));
        tracks_->setItem(i, 3, new QTableWidgetItem(track.album));
        tracks_->setItem(i, 4, new QTableWidgetItem(track.genre));
        QString yearText = track.year > 0 ? QString::number(track.year) : QString();
        if (mode_ == ViewMode::Recent && i < playedAt.size() && playedAt.at(i) > 0) {
            yearText = QDateTime::fromSecsSinceEpoch(playedAt.at(i)).toString(QStringLiteral("yyyy-MM-dd hh:mm"));
        }
        tracks_->setItem(i, 5, new QTableWidgetItem(yearText));
        tracks_->setItem(i, 6, new QTableWidgetItem(formatClock(track.durationMs)));
    }
    tracks_->resizeColumnsToContents();
    if (libraryCover_) {
        libraryCover_->setVisible(mode_ == ViewMode::Album);
    }
    if (rows.isEmpty() && !query.isEmpty()) {
        emptyLabel_->setText(QStringLiteral("No songs match \"%1\". Clear the filter to see this view.").arg(query));
    } else {
        emptyLabel_->setText(QStringLiteral("No music in the library. Use File → Add folder to library."));
    }
    emptyLabel_->setVisible(rows.isEmpty());
    refreshAlbumStrips();
    highlightPlayingRow();
    if (nowPlayingActive_) {
        header_->setText(nowPlayingTitle_.isEmpty() ? QStringLiteral("Now Playing") : nowPlayingTitle_);
    }
    refreshCover();
    if (syncJobs_.isEmpty()) {
        if (!query.isEmpty()) {
            setStatus(QStringLiteral("%1 shown").arg(rows.size()));
        } else {
            setStatus(QStringLiteral("%1 tracks shown").arg(rows.size()));
        }
    }
    filterSideLists();
}

void MainWindow::fitMiniPlayer()
{
    if (!miniSlot_ || !nowPlayingCover_) {
        return;
    }
    const int width = qMax(160, miniSlot_->width() > 0 ? miniSlot_->width() : (sideTabs_ ? sideTabs_->width() : 220));
    const bool miniVideo = !nowPlayingActive_ && !videoFullscreen_ && (centerVideo_ || playingVideo_) && !sideVideo_.isNull();
    const double ratio = miniVideo ? static_cast<double>(sideVideo_.width()) / sideVideo_.height() : 1.0;
    const int height = qBound(96, static_cast<int>(width / ratio), 280);
    if (miniSlot_->height() != height) {
        miniSlot_->setFixedHeight(height);
    }
    const QSize box(width, height);
    QPixmap picture;
    if (miniVideo) {
        picture = QPixmap::fromImage(sideVideo_);
    } else if (!sideArtPath_.isEmpty()) {
        picture.load(sideArtPath_);
    }
    if (picture.isNull()) {
        nowPlayingCover_->setPixmap({});
        nowPlayingCover_->setText(centerVideo_ || playingVideo_ ? QStringLiteral("Video") : QStringLiteral("No art"));
        return;
    }
    nowPlayingCover_->setText({});
    nowPlayingCover_->setPixmap(picture.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void MainWindow::syncSideControls()
{
    if (sideVolume_ && transport_) {
        sideVolume_->blockSignals(true);
        sideVolume_->setValue(player_ ? player_->volume() : sideVolume_->value());
        sideVolume_->blockSignals(false);
    }
    if (sideShuffle_) {
        sideShuffle_->blockSignals(true);
        sideShuffle_->setChecked(shuffle_);
        sideShuffle_->blockSignals(false);
    }
    if (sideRepeat_) {
        sideRepeat_->setText(repeatMode_ == 1 ? QStringLiteral("Repeat all")
                             : repeatMode_ == 2 ? QStringLiteral("Repeat 1")
                                                : QStringLiteral("Repeat"));
    }
    if (sideMute_ && player_) {
        sideMute_->setText(player_->isMuted() ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    fitMiniPlayer();
    positionVideoOverlay();
}

void MainWindow::ensureDefaultFolders()
{
    if (!db_.isOpen() || !db_.folders().isEmpty()) {
        return;
    }
    db_.addFolder(QDir::cleanPath(QDir::homePath() + QStringLiteral("/Music")));
    const QFileInfo dataMusic(QStringLiteral("/data/Music"));
    if (dataMusic.isDir()) {
        db_.addFolder(dataMusic.absoluteFilePath());
    }
}

void MainWindow::placeBrowsing(bool)
{
    // The list, album row, and playlist buttons stay in the center. Nothing is moved under the tree.
}

void MainWindow::placePlayer(bool inCenter)
{
    if (!nowPlaying_) {
        return;
    }
    if (auto *parent = nowPlaying_->parentWidget()) {
        if (parent->layout()) {
            parent->layout()->removeWidget(nowPlaying_);
        }
    }
    if (inCenter && nowPlayingLayout_) {
        nowPlayingLayout_->insertWidget(0, nowPlaying_, 1);
    } else if (miniLayout_) {
        miniLayout_->insertWidget(0, nowPlaying_, 0);
    }
}

void MainWindow::refreshAlbumStrips()
{
    auto albumsFor = [this](const QString &artist) {
        QList<AlbumStrip::Album> albums;
        QHash<QString, int> index;
        if (artist.isEmpty()) {
            return albums;
        }
        for (const TrackRecord &track : db_.tracksForArtist(artist)) {
            const QString key = track.album.toLower();
            if (!index.contains(key)) {
                AlbumStrip::Album album;
                album.name = track.album;
                album.year = track.year;
                album.artPath = artForTrack(track);
                index.insert(key, albums.size());
                albums.append(album);
            }
            AlbumStrip::Album &album = albums[index.value(key)];
            ++album.tracks;
            if (album.year <= 0) {
                album.year = track.year;
            }
            if (album.artPath.isEmpty()) {
                album.artPath = artForTrack(track);
            }
        }
        return albums;
    };
    QString playingArtist;
    QString playingAlbum;
    if (queuePos_ >= 0 && queuePos_ < order_.size()) {
        const QueueItem &item = queue_.at(order_.at(queuePos_));
        const TrackRecord track = item.trackId > 0 ? db_.track(item.trackId) : TrackRecord{};
        playingArtist = track.albumArtist.isEmpty() ? (track.artist.isEmpty() ? item.artist : track.artist) : track.albumArtist;
        playingAlbum = track.album;
    }
    if (playingStrip_) {
        playingStrip_->setAlbums(albumsFor(playingArtist));
        playingStrip_->highlightAlbum(playingAlbum);
    }
    if (browseStrip_) {
        if (categoryThumbnails_ && mode_ == ViewMode::Artist && !filter_.isEmpty()) {
            browseStrip_->setAlbums(albumsFor(filter_));
            browseStrip_->selectAlbum(artistAlbum_);
            browseStrip_->highlightAlbum(playingArtist.compare(filter_, Qt::CaseInsensitive) == 0 ? playingAlbum : QString());
        } else {
            browseStrip_->setAlbums({});
        }
    }
}

void MainWindow::highlightPlayingRow()
{
    qint64 id = 0;
    QString path;
    if (queuePos_ >= 0 && queuePos_ < order_.size()) {
        id = queue_.at(order_.at(queuePos_)).trackId;
        path = queue_.at(order_.at(queuePos_)).path;
    }
    auto paint = [this, id, path](QTableWidget *table, int titleColumn, int idColumn) {
        if (!table) {
            return;
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            QTableWidgetItem *idItem = table->item(row, idColumn);
            QTableWidgetItem *title = table->item(row, titleColumn);
            if (!title) {
                continue;
            }
            const qint64 rowId = idItem ? idItem->data(Qt::UserRole).toLongLong() : 0;
            const QString rowPath = idItem ? idItem->data(Qt::UserRole + 2).toString() : QString();
            const bool current = (id > 0 && rowId == id) || (!path.isEmpty() && rowPath == path);
            QFont font = title->font();
            font.setBold(current);
            title->setFont(font);
            title->setIcon(current ? style()->standardIcon(QStyle::SP_MediaPlay) : QIcon());
            if (current && followPlayback()) {
                scrollFollowBusy_ = true;
                table->scrollToItem(title, QAbstractItemView::PositionAtCenter);
                scrollFollowBusy_ = false;
            }
        }
    };
    paint(tracks_, 1, 0);
    paint(playList_, 0, 0);
}

void MainWindow::noteUserScrolled()
{
    if (scrollFollowBusy_) {
        return;
    }
    followPausedUntil_ = QDateTime::currentMSecsSinceEpoch() + 10000;
}

bool MainWindow::followPlayback() const
{
    return QDateTime::currentMSecsSinceEpoch() >= followPausedUntil_;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (nowPlaying_ && watched == nowPlaying_) {
        if (event->type() == QEvent::MouseButtonDblClick && (playingVideo_ || centerVideo_)) {
            toggleVideoFullScreen();
            return true;
        }
        if (event->type() == QEvent::MouseMove && videoFullscreen_ && videoOverlay_) {
            positionVideoOverlay();
            videoOverlay_->show();
            if (overlayTimer_) {
                overlayTimer_->start();
            }
        }
    }
    if (mediaGrid_ && watched == mediaGrid_ && event->type() == QEvent::KeyPress && mode_ == ViewMode::Videos) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter || key->key() == Qt::Key_MediaPlay) {
            if (QListWidgetItem *item = mediaGrid_->currentItem()) {
                playVideoPath(item->data(Qt::UserRole).toString());
                return true;
            }
        }
    }
    if (nowPlayingCover_ && watched == nowPlayingCover_ && event->type() == QEvent::MouseButtonDblClick) {
        showNowPlaying();
        return true;
    }
    const bool viewport = (tracks_ && watched == tracks_->viewport()) || (playList_ && watched == playList_->viewport())
        || (nav_ && watched == nav_->viewport());
    if (viewport && (event->type() == QEvent::Wheel || event->type() == QEvent::MouseButtonPress)) {
        noteUserScrolled();
    }
    if (tracks_ && watched == tracks_->viewport() && mode_ == ViewMode::Playlist
        && (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop)) {
        auto *drop = static_cast<QDropEvent *>(event);
        if (!drop->mimeData()->hasFormat(QLatin1String(kTrackMime))) {
            return QMainWindow::eventFilter(watched, event);
        }
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        if (event->type() == QEvent::Drop) {
            if (drop->source() != tracks_) {
                dropOnPlaylist(playlistId_, header_->text(), drop->mimeData());
                return true;
            }
            const int from = tracks_->currentRow();
            int target = tracks_->indexAt(drop->position().toPoint()).row();
            if (target < 0) target = tracks_->rowCount() - 1;
            if (from < 0 || target < 0 || from == target) return true;
            const auto *source = tracks_->item(from, 0);
            const auto *destination = tracks_->item(target, 0);
            if (!source || !destination) return true;
            const auto sourceId = source->data(Qt::UserRole + 1).toLongLong();
            const auto destinationId = destination->data(Qt::UserRole + 1).toLongLong();
            const auto items = db_.playlistItems(playlistId_);
            int oldIndex = -1;
            int newIndex = -1;
            for (int i = 0; i < items.size(); ++i) {
                if (items.at(i).itemId == sourceId) oldIndex = i;
                if (items.at(i).itemId == destinationId) newIndex = i;
            }
            if (oldIndex >= 0 && newIndex >= 0 && db_.movePlaylistItem(playlistId_, oldIndex, newIndex)) {
                savePlaylistFile(playlistId_);
                reloadTracks();
                tracks_->selectRow(target);
            }
        }
        return true;
    }
    if (nav_ && watched == nav_->viewport()
        && (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop)) {
        auto *drop = static_cast<QDropEvent *>(event);
        const QList<QUrl> urls = drop->mimeData()->urls();
        bool playlist = false;
        QStringList paths;
        for (const QUrl &url : urls) {
            const QString path = url.toLocalFile();
            const QString suffix = QFileInfo(path).suffix().toLower();
            if (suffix == QLatin1String("wpl") || suffix == QLatin1String("m3u") || suffix == QLatin1String("m3u8")
                || suffix == QLatin1String("pls") || suffix == QLatin1String("zpl")) {
                playlist = true;
                paths.append(path);
            }
        }
        if (drop->mimeData()->hasFormat(QLatin1String(kTrackMime))) {
            QTreeWidgetItem *item = nav_->itemAt(drop->position().toPoint());
            if (!item || item->data(0, Qt::UserRole).toString() != QLatin1String("playlist")) {
                return QMainWindow::eventFilter(watched, event);
            }
            drop->setDropAction(Qt::CopyAction);
            drop->accept();
            if (event->type() == QEvent::Drop)
                dropOnPlaylist(item->data(0, Qt::UserRole + 1).toLongLong(), item->text(0), drop->mimeData());
            return true;
        }
        if (!playlist) {
            return QMainWindow::eventFilter(watched, event);
        }
        drop->acceptProposedAction();
        if (event->type() == QEvent::Drop) {
            importPlaylistFiles(paths, true);
        }
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::rememberPathMaps(const QStringList &oldPrefixes, const QStringList &newPrefixes)
{
    preferences_.pathMapOld = oldPrefixes;
    preferences_.pathMapNew = newPrefixes;
    saveSettings();
}

void MainWindow::importPlaylistFiles(const QStringList &paths, bool interactive)
{
    if (!db_.isOpen() || paths.isEmpty()) {
        return;
    }
    QList<LibraryTrackRef> catalog;
    for (const TrackRecord &track : db_.allTracks()) {
        LibraryTrackRef row;
        row.id = track.id;
        row.path = track.path;
        row.title = track.title;
        row.artist = track.artist;
        row.album = track.album;
        row.durationMs = track.durationMs;
        catalog.append(row);
    }
    QList<PathRewrite> rewrites;
    const int mapCount = qMin(preferences_.pathMapOld.size(), preferences_.pathMapNew.size());
    for (int i = 0; i < mapCount; ++i) {
        rewrites.append({preferences_.pathMapOld.at(i), preferences_.pathMapNew.at(i)});
    }
    QStringList suggestions;
    for (const Database::Folder &folder : db_.folders()) {
        suggestions.append(folder.path);
    }
    int imported = 0;
    int unresolved = 0;
    for (const QString &path : paths) {
        const QString absolute = QFileInfo(path).absoluteFilePath();
        if (!interactive && db_.playlistIdForSource(absolute) > 0) {
            continue;
        }
        const PlaylistDocument document = readPlaylistFile(absolute);
        if (!document.error.isEmpty() && document.entries.isEmpty()) {
            if (interactive) {
                QMessageBox::warning(this, QStringLiteral("Import"), document.error);
            }
            continue;
        }
        QList<ResolvedEntry> resolved = resolvePlaylist(document, absolute, catalog, rewrites, [](const QString &file) {
            return QFileInfo::exists(file);
        });
        QHash<int, QString> chosen;
        QSet<int> removed;
        bool needsChoice = false;
        for (const ResolvedEntry &entry : resolved) {
            if (entry.best.confidence < 75 || entry.best.path.isEmpty()) {
                needsChoice = true;
            }
        }
        if (interactive && needsChoice) {
            QList<RepairRow> rows;
            for (const ResolvedEntry &entry : resolved) {
                RepairRow row;
                row.playlistName = document.name;
                row.playlistFile = absolute;
                row.sourcePath = entry.source;
                row.title = entry.title;
                row.artist = entry.artist;
                row.album = entry.album;
                row.durationSeconds = entry.durationSeconds;
                row.chosenPath = entry.best.path;
                row.confidence = entry.best.confidence;
                row.reason = entry.best.reason;
                row.candidates = entry.candidates;
                rows.append(row);
            }
            PlaylistFixDialog dialog(rows, catalog, absolute, suggestions, rewrites, this);
            if (dialog.exec() != QDialog::Accepted) {
                continue;
            }
            rewrites = dialog.rewrites();
            QStringList oldPrefixes;
            QStringList newPrefixes;
            for (const PathRewrite &rewrite : rewrites) {
                oldPrefixes.append(rewrite.oldPrefix);
                newPrefixes.append(rewrite.newPrefix);
            }
            rememberPathMaps(oldPrefixes, newPrefixes);
            const QList<RepairRow> edited = dialog.rows();
            for (int i = 0; i < edited.size(); ++i) {
                if (edited.at(i).remove) {
                    removed.insert(i);
                } else if (!edited.at(i).chosenPath.isEmpty()) {
                    chosen.insert(i, edited.at(i).chosenPath);
                }
            }
        }
        QString name = document.name;
        QString error;
        qint64 id = -1;
        for (int suffix = 1; suffix < 100 && id < 0; ++suffix) {
            error.clear();
            const QString candidate = suffix == 1 ? name : name + QStringLiteral(" (%1)").arg(suffix);
            id = db_.createPlaylist(candidate, &error);
            if (id > 0) {
                name = candidate;
            }
        }
        if (id < 0) {
            if (interactive) {
                QMessageBox::warning(this, QStringLiteral("Import"), error);
            }
            continue;
        }
        db_.setPlaylistSource(id, absolute);
        for (int i = 0; i < resolved.size(); ++i) {
            if (removed.contains(i)) {
                continue;
            }
            const QString file = chosen.contains(i) ? chosen.value(i) : resolved.at(i).best.path;
            TrackRecord record = file.isEmpty() ? TrackRecord{} : db_.trackByPath(file);
            if (record.id <= 0 && !file.isEmpty() && QFileInfo::exists(file) && isAudioPath(file)) {
                const Tags tags = readTags(file);
                const QFileInfo info(file);
                record.path = info.absoluteFilePath();
                record.title = tags.title.isEmpty() ? info.completeBaseName() : tags.title;
                record.artist = tags.artist;
                record.albumArtist = tags.albumArtist;
                record.album = tags.album;
                record.genre = tags.genre;
                record.year = tags.year;
                record.trackNumber = tags.trackNumber;
                record.durationMs = tags.durationMs;
                record.sizeBytes = info.size();
                record.mtimeSecs = info.lastModified().toSecsSinceEpoch();
                record.id = db_.upsertTrack(record);
            }
            if (record.id > 0) {
                db_.addToPlaylist(id, record.id);
            } else {
                Database::PlaylistGap gap;
                gap.sourcePath = resolved.at(i).source;
                gap.title = resolved.at(i).title;
                gap.artist = resolved.at(i).artist;
                gap.album = resolved.at(i).album;
                gap.durationSeconds = resolved.at(i).durationSeconds;
                db_.addPlaylistGap(id, gap);
                ++unresolved;
            }
        }
        ++imported;
    }
    if (imported > 0) {
        rebuildLibraryTree();
    }
    if (imported > 0 || interactive) {
        setStatus(QStringLiteral("Imported %1 playlist(s), %2 unresolved").arg(imported).arg(unresolved));
    }
}

void MainWindow::importDiscoveredPlaylists()
{
    if (!db_.isOpen()) {
        return;
    }
    QStringList files;
    const QStringList patterns = {QStringLiteral("*.wpl"), QStringLiteral("*.m3u"), QStringLiteral("*.m3u8"),
                                  QStringLiteral("*.pls"), QStringLiteral("*.zpl")};
    for (const Database::Folder &folder : db_.folders()) {
        QDirIterator iterator(folder.path, patterns, QDir::Files, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            files.append(iterator.next());
        }
    }
    importPlaylistFiles(files, false);
}

void MainWindow::fixPlaylists(qint64 onlyPlaylistId)
{
    QList<LibraryTrackRef> catalog;
    for (const TrackRecord &track : db_.allTracks()) {
        LibraryTrackRef row;
        row.id = track.id;
        row.path = track.path;
        row.title = track.title;
        row.artist = track.artist;
        row.album = track.album;
        row.durationMs = track.durationMs;
        catalog.append(row);
    }
    QList<RepairRow> rows;
    for (const PlaylistRecord &playlist : db_.playlists()) {
        if (onlyPlaylistId > 0 && playlist.id != onlyPlaylistId) {
            continue;
        }
        for (const Database::PlaylistGap &gap : db_.playlistGaps(playlist.id)) {
            RepairRow row;
            row.playlistName = playlist.name;
            row.playlistId = playlist.id;
            row.gapId = gap.id;
            row.sourcePath = gap.sourcePath;
            row.title = gap.title;
            row.artist = gap.artist;
            row.album = gap.album;
            row.durationSeconds = gap.durationSeconds;
            rows.append(row);
        }
        for (const PlaylistItemRecord &item : db_.playlistItems(playlist.id)) {
            if (item.track.path.isEmpty() || QFileInfo::exists(item.track.path)) {
                continue;
            }
            RepairRow row;
            row.playlistName = playlist.name;
            row.playlistId = playlist.id;
            row.itemId = item.itemId;
            row.sourcePath = item.track.path;
            row.title = item.track.title;
            row.artist = item.track.artist;
            row.album = item.track.album;
            row.durationSeconds = item.track.durationMs > 0 ? static_cast<int>(item.track.durationMs / 1000) : -1;
            rows.append(row);
        }
    }
    if (rows.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Fix playlists"), QStringLiteral("No broken playlist entries were found."));
        return;
    }
    QStringList suggestions;
    for (const Database::Folder &folder : db_.folders()) {
        suggestions.append(folder.path);
    }
    QList<PathRewrite> rewrites;
    const int mapCount = qMin(preferences_.pathMapOld.size(), preferences_.pathMapNew.size());
    for (int i = 0; i < mapCount; ++i) {
        rewrites.append({preferences_.pathMapOld.at(i), preferences_.pathMapNew.at(i)});
    }
    PlaylistFixDialog dialog(rows, catalog, suggestions.isEmpty() ? QString() : suggestions.first(), suggestions, rewrites, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    QStringList oldPrefixes;
    QStringList newPrefixes;
    for (const PathRewrite &rewrite : dialog.rewrites()) {
        oldPrefixes.append(rewrite.oldPrefix);
        newPrefixes.append(rewrite.newPrefix);
    }
    rememberPathMaps(oldPrefixes, newPrefixes);
    int fixed = 0;
    int dropped = 0;
    for (const RepairRow &row : dialog.rows()) {
        if (row.remove) {
            if (row.gapId > 0) {
                db_.removePlaylistGap(row.gapId);
            } else if (row.itemId > 0) {
                db_.removePlaylistItem(row.itemId);
            }
            ++dropped;
            continue;
        }
        if (row.chosenPath.isEmpty() || !QFileInfo::exists(row.chosenPath)) {
            continue;
        }
        TrackRecord record = db_.trackByPath(row.chosenPath);
        if (record.id <= 0 && isAudioPath(row.chosenPath)) {
            const QFileInfo info(row.chosenPath);
            const Tags tags = readTags(row.chosenPath);
            record.path = info.absoluteFilePath();
            record.title = tags.title.isEmpty() ? info.completeBaseName() : tags.title;
            record.artist = tags.artist;
            record.album = tags.album;
            record.durationMs = tags.durationMs;
            record.sizeBytes = info.size();
            record.mtimeSecs = info.lastModified().toSecsSinceEpoch();
            record.id = db_.upsertTrack(record);
        }
        if (record.id <= 0) {
            continue;
        }
        if (row.gapId > 0) {
            db_.removePlaylistGap(row.gapId);
        } else if (row.itemId > 0) {
            db_.removePlaylistItem(row.itemId);
        }
        db_.addToPlaylist(row.playlistId, record.id);
        ++fixed;
    }
    rebuildLibraryTree();
    QMessageBox::information(this, QStringLiteral("Fix playlists"),
                             QStringLiteral("Updated %1 entries. Removed %2 entries. No music files were deleted.").arg(fixed).arg(dropped));
}

void MainWindow::showNowPlaying()
{
    libraryFillsCenter_ = false;
    nowPlayingActive_ = true;
    fitMiniPlayer();
    if (centerStack_ && nowPlayingPage_) {
        centerStack_->setCurrentWidget(nowPlayingPage_);
    }
    if (nowPlaying_) {
        nowPlaying_->setCompact(false);
        nowPlaying_->setMinimumHeight(0);
        nowPlaying_->setMaximumHeight(QWIDGETSIZE_MAX);
        nowPlaying_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    header_->setText(nowPlayingTitle_.isEmpty() ? QStringLiteral("Now Playing") : nowPlayingTitle_);
    updateSearchChrome();
    refreshAlbumStrips();
    highlightPlayingRow();
    filterSideLists();
}

void MainWindow::showLibrary()
{
    libraryFillsCenter_ = true;
    nowPlayingActive_ = false;
    fitMiniPlayer();
    if (centerStack_ && libraryPage_) {
        centerStack_->setCurrentWidget(libraryPage_);
    }
    header_->setText(QStringLiteral("Library"));
    updateSearchChrome();
    reloadTracks();
    highlightPlayingRow();
}

void MainWindow::showCategoryThumbnails()
{
    libraryButtonBar_->hide();
    tracks_->hide();
    mediaGrid_->hide();
    libraryCover_->hide();
    browseStrip_->setAlbums({});
    categoryGrid_->clear();
    auto *parent = nav_->currentItem();
    header_->setText(parent->text(0));
    const auto query = search_->text().trimmed();
    const QString role = navRole_;
    QHash<QString, QString> covers;
    for (const auto &track : db_.allTracks()) {
        const QString key = role == QLatin1String("albums") ? track.album
            : role == QLatin1String("genres") ? track.genre : track.artist;
        if (!covers.contains(key) && !track.artworkPath.isEmpty()) covers.insert(key, track.artworkPath);
    }
    for (int i = 0; i < parent->childCount(); ++i) {
        const QString label = parent->child(i)->text(0);
        if (!matchesQuery({label}, query)) continue;
        auto *item = new QListWidgetItem(label, categoryGrid_);
        item->setData(Qt::UserRole, covers.value(label));
        item->setIcon(style()->standardIcon(QStyle::SP_DirIcon));
    }
    categoryGrid_->sortItems();
    categoryGrid_->show();
    emptyLabel_->setVisible(categoryGrid_->count() == 0);
}

QString MainWindow::deviceGroupValue(const TrackRecord &track, int group) const
{
    QString value;
    switch (group) {
    case 1: value = track.artist; break;
    case 2: value = track.album; break;
    case 3: value = track.genre; break;
    case 4: value = QDir(currentVolume().mountPoint).relativeFilePath(QFileInfo(track.path).absolutePath()); break;
    }
    return value.isEmpty() ? QStringLiteral("Unknown") : value;
}

void MainWindow::updateDeviceGroups()
{
    const QSignalBlocker blocker(deviceValue_);
    const QString previous = deviceValue_->currentText();
    deviceValue_->clear();
    const int group = deviceGroup_->currentIndex();
    deviceValue_->setVisible(group != 0);
    if (!group) return;
    QSet<QString> distinct;
    for (const auto &track : deviceTracks_) distinct.insert(deviceGroupValue(track, group));
    auto values = distinct.values();
    values.sort(Qt::CaseInsensitive);
    deviceValue_->addItem(QStringLiteral("All"));
    deviceValue_->addItems(values);
    deviceValue_->setCurrentIndex(qMax(0, deviceValue_->findText(previous)));
}

void MainWindow::loadDeviceTracks()
{
    const auto volume = currentVolume();
    if (volume.mountPoint.isEmpty()) return;
    if (closing_ || ejecting_) return;
    if (browseCancel_) browseCancel_->store(true);
    const auto cancelled = browseCancel_ = std::make_shared<std::atomic<bool>>(false);
    ++activeBrowsers_;
    const int generation = ++deviceBrowseGeneration_;
    if (deviceBrowseKey_ != volume.volumeKey) {
        deviceTracks_.clear();
        updateDeviceGroups();
    }
    const QString databasePath = libraryDatabasePath();
    auto *watcher = new QFutureWatcher<QList<TrackRecord>>(this);
    connect(watcher, &QFutureWatcher<QList<TrackRecord>>::finished, this, [=] {
        const auto records = watcher->result();
        watcher->deleteLater();
        --activeBrowsers_;
        if (closing_ || cancelled->load() || generation != deviceBrowseGeneration_ || volume.volumeKey != currentVolume().volumeKey) return;
        deviceTracks_ = records;
        deviceBrowseKey_ = volume.volumeKey;
        updateDeviceGroups();
        if (mode_ == ViewMode::Device) reloadTracks();
    });
    watcher->setFuture(QtConcurrent::run([volume, databasePath, cancelled] {
        Database db;
        QString error;
        QHash<QString, TrackRecord> local;
        if (db.open(databasePath, &error))
            for (const auto &track : db.allTracks()) local.insert(track.path, track);
        const auto manifest = readManifest(volume.mountPoint).manifest;
        QHash<QString, ManifestTrack> managed;
        for (const auto &track : manifest.tracks) managed.insert(track.relativePath.toLower(), track);
        const QDir root(volume.mountPoint);
        QDirIterator files(volume.mountPoint, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        QList<TrackRecord> records;
        while (!cancelled->load() && files.hasNext()) {
            const QString path = files.next();
            if (!syncSourceIsMusic(path)) continue;
            const auto entry = managed.value(root.relativeFilePath(path).toLower());
            auto record = local.value(entry.libraryKey);
            if (record.id <= 0) {
                const auto tags = readTags(path);
                record.title = tags.title.isEmpty() ? files.fileInfo().completeBaseName() : tags.title;
                record.artist = tags.artist;
                record.albumArtist = tags.albumArtist;
                record.album = tags.album;
                record.genre = tags.genre;
                record.trackNumber = tags.trackNumber;
                record.discNumber = tags.discNumber;
                record.durationMs = tags.durationMs;
                record.bitrate = tags.bitrate;
            }
            record.path = path;
            record.sizeBytes = files.fileInfo().size();
            record.mtimeSecs = files.fileInfo().lastModified().toSecsSinceEpoch();
            records.append(record);
        }
        return records;
    }));
}

qint64 MainWindow::devicePlaylistTrackId(const QString &path)
{
    if (path.isEmpty()) return 0;
    for (const auto &track : deviceTracks_) {
        if (track.path != path || !QFileInfo(path).isFile()) continue;
        return track.id > 0 ? track.id : db_.upsertTrack(track);
    }
    return 0;
}

QList<qint64> MainWindow::playlistSelection()
{
    if (mode_ != ViewMode::Device || librarySearchActive()) return selectedTrackIds();
    QList<qint64> ids;
    for (const auto &row : tracks_->selectionModel()->selectedRows()) {
        const auto *item = tracks_->item(row.row(), 0);
        if (!item) continue;
        qint64 id = item->data(Qt::UserRole).toLongLong();
        if (id <= 0) id = devicePlaylistTrackId(item->data(Qt::UserRole + 2).toString());
        if (id > 0) ids.append(id);
    }
    return ids;
}

void MainWindow::populatePlaylistMenu(QMenu &menu, const std::function<QList<qint64>()> &selection)
{
    auto *playlists = menu.addMenu(QStringLiteral("Add to playlist"));
    playlists->addAction(QStringLiteral("New playlist…"), this, [this, selection] {
        createPlaylistFromTracks(selection());
    });
    playlists->addSeparator();
    for (const auto &playlist : db_.playlists()) {
        playlists->addAction(playlist.name, this, [this, selection, id = playlist.id] {
            addPlaylistTracks(id, selection(), false);
        });
    }
}

void MainWindow::addPlaylistTracks(qint64 playlistId, const QList<qint64> &tracks, bool prepend)
{
    if (tracks.isEmpty()) return;
    if (!db_.insertPlaylistTracks(playlistId, tracks, prepend)) {
        QMessageBox::warning(this, QStringLiteral("Playlist"), QStringLiteral("Could not add songs to the playlist."));
        return;
    }
    savePlaylistFile(playlistId);
    if (mode_ == ViewMode::Playlist && playlistId_ == playlistId) reloadTracks();
}

void MainWindow::dropOnPlaylist(qint64 playlistId, const QString &name, const QMimeData *mime)
{
    auto ids = idsFromMime(mime);
    if (ids.isEmpty()) return;
    const auto paths = mime->data(QStringLiteral("application/x-lmp-track-paths")).split(char(0));
    QMessageBox choice(QMessageBox::Question, QStringLiteral("Add to playlist"),
        QStringLiteral("Add %1 selected song(s) to %2?").arg(ids.size()).arg(name),
        QMessageBox::Cancel, this);
    auto *top = choice.addButton(QStringLiteral("Add to top"), QMessageBox::AcceptRole);
    auto *bottom = choice.addButton(QStringLiteral("Add to bottom"), QMessageBox::AcceptRole);
    choice.setDefaultButton(bottom);
    choice.exec();
    if (choice.clickedButton() != top && choice.clickedButton() != bottom) return;
    if (paths.size() == ids.size()) {
        for (int i = 0; i < ids.size(); ++i)
            if (ids.at(i) <= 0) ids[i] = devicePlaylistTrackId(QString::fromUtf8(paths.at(i)));
    }
    ids.removeIf([](qint64 id) { return id <= 0; });
    addPlaylistTracks(playlistId, ids, choice.clickedButton() == top);
}

void MainWindow::onNavChanged()
{
    QTreeWidgetItem *item = nav_->currentItem();
    if (!item) {
        return;
    }
    const QString role = item->data(0, Qt::UserRole).toString();
    navRole_ = role;
    artistAlbum_.clear();
    if (search_ && searchScope_ && searchScope_->currentIndex() == 0 && !search_->text().isEmpty()) {
        search_->blockSignals(true);
        search_->clear();
        search_->blockSignals(false);
    }
    if (role == QLatin1String("artist")) {
        mode_ = ViewMode::Artist;
        filter_ = item->data(0, Qt::UserRole + 1).toString();
    } else if (role == QLatin1String("artists")) {
        mode_ = ViewMode::All;
        filter_.clear();
    } else if (role == QLatin1String("album")) {
        mode_ = ViewMode::Album;
        filter_ = item->data(0, Qt::UserRole + 1).toString();
    } else if (role == QLatin1String("genre")) {
        mode_ = ViewMode::Genre;
        filter_ = item->data(0, Qt::UserRole + 1).toString();
    } else if (role == QLatin1String("folder")) {
        mode_ = ViewMode::All;
        filter_ = item->data(0, Qt::UserRole + 1).toString();
    } else if (role == QLatin1String("playlist")) {
        mode_ = ViewMode::Playlist;
        playlistId_ = item->data(0, Qt::UserRole + 1).toLongLong();
    } else if (role == QLatin1String("recent")) {
        mode_ = ViewMode::Recent;
    } else if (role == QLatin1String("added")) {
        mode_ = ViewMode::Added;
    } else if (role == QLatin1String("pictures")) {
        mode_ = ViewMode::Pictures;
        scanMediaLibraries(true, false);
    } else if (role == QLatin1String("videos")) {
        mode_ = ViewMode::Videos;
        scanMediaLibraries(false, true);
    } else if (role == QLatin1String("device")) {
        mode_ = ViewMode::Device;
        const QString key = item->data(0, Qt::UserRole + 1).toString();
        const int index = deviceCombo_->findData(key);
        if (index >= 0 && index != deviceCombo_->currentIndex()) deviceCombo_->setCurrentIndex(index);
        else loadDeviceTracks();
    } else {
        mode_ = ViewMode::All;
    }
    updateSearchChrome();
    showLibrary();
}

void MainWindow::onSearchChanged(const QString &)
{
    if (filterChip_ && search_) {
        const QString text = search_->text().trimmed();
        filterChip_->setVisible(!text.isEmpty() && searchScope_ && searchScope_->currentIndex() == 0);
        filterChip_->setText(QStringLiteral("Filter: %1  ×").arg(text));
    }
    reloadTracks();
    updateSearchChrome();
}

QList<qint64> MainWindow::selectedTrackIds() const
{
    QList<qint64> ids;
    const QModelIndexList rows = tracks_->selectionModel()->selectedRows();
    for (const QModelIndex &index : rows) {
        QTableWidgetItem *item = tracks_->item(index.row(), 0);
        if (item && item->data(Qt::UserRole).toLongLong() > 0) {
            ids.append(item->data(Qt::UserRole).toLongLong());
        }
    }
    return ids;
}

void MainWindow::rebuildOrder(int startRow)
{
    order_.clear();
    for (int i = 0; i < queue_.size(); ++i) {
        order_.append(i);
    }
    if (shuffle_ && order_.size() > 1) {
        QRandomGenerator rng = QRandomGenerator::securelySeeded();
        for (int i = order_.size() - 1; i > 0; --i) {
            const int j = static_cast<int>(rng.bounded(static_cast<quint32>(i + 1)));
            std::swap(order_[i], order_[j]);
        }
    }
    const int position = order_.indexOf(startRow);
    if (position > 0) {
        const int value = order_.takeAt(position);
        order_.prepend(value);
    }
    queuePos_ = order_.isEmpty() ? -1 : 0;
}

void MainWindow::playRow(int row)
{
    queue_.clear();
    for (int i = 0; i < tracks_->rowCount(); ++i) {
        QTableWidgetItem *item = tracks_->item(i, 0);
        if (!item) {
            continue;
        }
        QueueItem entry;
        entry.trackId = item->data(Qt::UserRole).toLongLong();
        entry.path = item->data(Qt::UserRole + 2).toString();
        entry.title = tracks_->item(i, 1) ? tracks_->item(i, 1)->text() : QString();
        entry.artist = tracks_->item(i, 2) ? tracks_->item(i, 2)->text() : QString();
        queue_.append(entry);
    }
    rebuildOrder(row);
    playCurrent();
}

void MainWindow::playCurrent()
{
    if (queuePos_ < 0 || queuePos_ >= order_.size()) {
        return;
    }
    const QueueItem &item = queue_.at(order_.at(queuePos_));
    if (item.path.isEmpty() || !QFileInfo::exists(item.path)) {
        setStatus(QStringLiteral("File is missing"));
        if (exitAfterPlayback_) {
            emit playOnceFinished();
        }
        return;
    }
    if (nowPlaying_) {
        nowPlaying_->setVideoFrame(QImage());
        nowPlaying_->setVideoMode(false);
    }
    playingVideo_ = false;
    centerVideo_ = false;
    audioFallback_.clear();
    QString video;
    if (preferences_.showVideoWhenAvailable) {
        if (isVideoPath(item.path) || fileHasVideoStream(item.path)) {
            video = item.path;
        } else {
            QString companion = companionVideoForAudio(item.path);
            if (companion.isEmpty()) {
                companion = videoMatchingTitle(videoFiles_, item.artist, item.title);
            }
            if (!companion.isEmpty()) {
                video = companion;
                audioFallback_ = item.path;
            }
        }
    }
    if (!video.isEmpty()) {
        centerVideo_ = true;
        sideVideo_ = QImage();
        if (nowPlaying_) {
            nowPlaying_->setVideoMode(true);
        }
        player_->playVideo(video);
    } else {
        player_->playFile(item.path);
    }
    if (preferences_.recordPlayHistory && item.trackId > 0) {
        db_.recordPlay(item.trackId);
    }
    nowPlayingTitle_ = item.artist.isEmpty() ? item.title : item.artist + QStringLiteral(" — ") + item.title;
    const QString notifyArt = item.trackId > 0 ? artForTrack(db_.track(item.trackId)) : QString();
    desktopNotification(QStringLiteral("Now playing"), nowPlayingTitle_, notifyArt);
    if (!libraryFillsCenter_) {
        header_->setText(nowPlayingTitle_);
    }
    if (nowPlaying_) {
        nowPlaying_->setTrack(item.title, item.artist);
        QPixmap cover;
        const QString art = item.trackId > 0 ? artForTrack(db_.track(item.trackId)) : QString();
        if (!art.isEmpty()) {
            cover.load(art);
        }
        nowPlaying_->setAlbumArt(cover);
    }
    sideArtPath_ = item.trackId > 0 ? artForTrack(db_.track(item.trackId)) : QString();
    if (video.isEmpty()) {
        sideVideo_ = QImage();
    }
    fitMiniPlayer();
    refreshTrackInfo();
    refreshCover();
    refillPlayList();
    if (nowTitle_) {
        const TrackRecord track = item.trackId > 0 ? db_.track(item.trackId) : TrackRecord{};
        nowTitle_->setText(track.title.isEmpty() ? item.title : track.title);
        nowArtist_->setText(track.artist.isEmpty() ? item.artist : track.artist);
        nowAlbum_->setText(track.album);
        QStringList details;
        if (track.year > 0) {
            details.append(QString::number(track.year));
        }
        if (!track.genre.isEmpty()) {
            details.append(track.genre);
        }
        if (nowDetails_) {
            nowDetails_->setText(details.join(QStringLiteral(" · ")));
        }
    }
    fitMiniPlayer();
    refreshAlbumStrips();
    highlightPlayingRow();
}

void MainWindow::refillPlayList()
{
    playList_->setRowCount(order_.size());
    for (int i = 0; i < order_.size(); ++i) {
        const QueueItem &item = queue_.at(order_.at(i));
        auto *title = new QTableWidgetItem(item.title);
        title->setData(Qt::UserRole, item.trackId);
        if (i == queuePos_) {
            title->setBackground(QColor(QStringLiteral("#1e4f9c")));
        }
        playList_->setItem(i, 0, title);
        playList_->setItem(i, 1, new QTableWidgetItem(item.artist));
    }
    filterSideLists();
    if (libraryFillsCenter_) {
        playList_->setMaximumHeight(QWIDGETSIZE_MAX);
    } else {
        const int rows = qMax(1, playList_->rowCount());
        const int rowHeight = qMax(22, playList_->verticalHeader()->defaultSectionSize());
        playList_->setMaximumHeight(playList_->horizontalHeader()->height() + rowHeight * qMin(rows, 5) + 8);
    }
}

void MainWindow::refreshTrackInfo()
{
    if (!trackInfoText_) {
        return;
    }
    if (queuePos_ < 0 || queuePos_ >= order_.size()) {
        trackInfoText_->setText(QStringLiteral("Nothing is playing."));
        if (artistBio_) {
            artistBio_->clear();
        }
        return;
    }
    const QueueItem &item = queue_.at(order_.at(queuePos_));
    const TrackRecord track = item.trackId > 0 ? db_.track(item.trackId) : TrackRecord{};
    const QString title = track.title.isEmpty() ? item.title : track.title;
    const QString artist = track.artist.isEmpty() ? item.artist : track.artist;
    const QString album = track.album;
    const int plays = item.trackId > 0 ? db_.playCount(item.trackId) : 0;
    const QString format = QFileInfo(item.path).suffix().toUpper();
    const QString details = QStringLiteral("<div style=\"color:#EAF2FF\">"
                                           "<div style=\"font-size:15px;font-weight:700\">%1</div>"
                                           "<div>%2</div><div>%3%4</div><div>%5</div>"
                                           "<div>%6%7</div><div>Played %8 time(s)</div></div>")
                                .arg(title.toHtmlEscaped(),
                                     artist.toHtmlEscaped(),
                                     album.toHtmlEscaped(),
                                     track.year > 0 ? QStringLiteral(" · %1").arg(track.year) : QString(),
                                     track.genre.toHtmlEscaped(),
                                     track.trackNumber > 0 ? QStringLiteral("Track %1 · ").arg(track.trackNumber) : QString(),
                                     (track.durationMs > 0 ? formatClock(track.durationMs) : QStringLiteral("0:00"))
                                         + (track.bitrate > 0 ? QStringLiteral(" · %1 kbps").arg(track.bitrate) : QString())
                                         + (format.isEmpty() ? QString() : QStringLiteral(" ") + format),
                                     QString::number(plays));
    trackInfoText_->setText(details);
    const QString art = artForTrack(track);
    QPixmap pixmap;
    if (!art.isEmpty()) {
        pixmap.load(art);
    }
    if (trackInfoArt_) {
        if (pixmap.isNull()) {
            trackInfoArt_->setPixmap({});
            trackInfoArt_->setText(QStringLiteral("No art"));
        } else {
            trackInfoArt_->setText({});
            trackInfoArt_->setPixmap(pixmap.scaled(trackInfoArt_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }
    if (covers_ && !artist.isEmpty()) {
        covers_->requestArtist(artist, false);
    }
}

void MainWindow::addTracksToQueue(const QList<qint64> &ids, bool startIfIdle)
{
    const bool wasEmpty = queue_.isEmpty();
    for (qint64 id : ids) {
        const TrackRecord track = db_.track(id);
        if (track.id <= 0) {
            continue;
        }
        QueueItem item;
        item.trackId = track.id;
        item.path = track.path;
        item.title = track.title;
        item.artist = track.artist;
        queue_.append(item);
        order_.append(queue_.size() - 1);
    }
    refillPlayList();
    if (startIfIdle && wasEmpty && !queue_.isEmpty()) {
        queuePos_ = 0;
        playCurrent();
    }
}

void MainWindow::addTracksToBurn(const QList<qint64> &ids)
{
    for (qint64 id : ids) {
        const TrackRecord track = db_.track(id);
        if (track.id <= 0) {
            continue;
        }
        const int row = burnList_->rowCount();
        burnList_->insertRow(row);
        auto *title = new QTableWidgetItem(track.title);
        title->setData(Qt::UserRole, track.id);
        title->setData(Qt::UserRole + 1, track.path);
        burnList_->setItem(row, 0, title);
        burnList_->setItem(row, 1, new QTableWidgetItem(track.artist));
    }
    filterSideLists();
}

void MainWindow::addTracksToSync(const QList<qint64> &ids, const QString &playlistName)
{
    for (qint64 id : ids) {
        const TrackRecord track = db_.track(id);
        if (track.id <= 0) {
            continue;
        }
        const int row = syncList_->rowCount();
        syncList_->insertRow(row);
        auto *title = new QTableWidgetItem(track.title);
        title->setData(Qt::UserRole, track.id);
        title->setData(Qt::UserRole + 1, playlistName);
        title->setData(Qt::UserRole + 2, track.path);
        syncList_->setItem(row, 0, title);
        syncList_->setItem(row, 1, new QTableWidgetItem(playlistName.isEmpty() ? QStringLiteral("Files you added") : playlistName));
        syncList_->setItem(row, 2, new QTableWidgetItem(QStringLiteral("Pending")));
    }
    filterSideLists();
}

void MainWindow::loadPlaylistsIntoSyncList()
{
    syncList_->setRowCount(0);
    const VolumeInfo volume = currentVolume();
    if (volume.volumeKey.isEmpty()) {
        return;
    }
    const QList<DevicePlaylistRecord> playlists = db_.devicePlaylists(volume.volumeKey);
    syncList_->setUpdatesEnabled(false);
    const bool sorting = syncList_->isSortingEnabled();
    syncList_->setSortingEnabled(false);
    for (const DevicePlaylistRecord &playlist : playlists) {
        const auto items = db_.playlistItems(playlist.playlistId);
        const int first = syncList_->rowCount();
        syncList_->setRowCount(first + items.size());
        int row = first;
        for (const PlaylistItemRecord &item : items) {
            auto *title = new QTableWidgetItem(item.track.title);
            title->setData(Qt::UserRole, item.track.id);
            title->setData(Qt::UserRole + 1, playlist.name);
            title->setData(Qt::UserRole + 2, item.track.path);
            syncList_->setItem(row, 0, title);
            syncList_->setItem(row, 1, new QTableWidgetItem(playlist.name));
            syncList_->setItem(row, 2, new QTableWidgetItem(QStringLiteral("Pending")));
            ++row;
        }
    }
    syncList_->setSortingEnabled(sorting);
    syncList_->setUpdatesEnabled(true);
    filterSideLists();
}

void MainWindow::playPause()
{
    if (player_->isPlaying()) {
        player_->pause();
    } else if (player_->isPaused()) {
        player_->resume();
    } else if (mode_ == ViewMode::Videos && mediaGrid_ && mediaGrid_->currentItem()) {
        playVideoPath(mediaGrid_->currentItem()->data(Qt::UserRole).toString());
    } else if (!queue_.isEmpty()) {
        if (queuePos_ < 0) {
            queuePos_ = 0;
        }
        playCurrent();
    } else if (tracks_->rowCount() > 0) {
        playRow(0);
    }
}

void MainWindow::stop()
{
    if (videoFullscreen_) {
        toggleVideoFullScreen();
    }
    playingVideo_ = false;
    centerVideo_ = false;
    player_->stop();
    if (nowPlaying_) {
        nowPlaying_->setVideoMode(false);
        nowPlaying_->setMagnitudes({});
    }
    if (mpris_) {
        mpris_->setPlaybackStatus(QStringLiteral("Stopped"));
    }
}

void MainWindow::skipBy(qint64 deltaMs)
{
    player_->seekFast(positionMs_ + deltaMs);
}

void MainWindow::playAdjacentVideo(int delta)
{
    const int index = videoFiles_.indexOf(videoPath_);
    const int next = index + delta;
    if (index < 0 || next < 0 || next >= videoFiles_.size()) {
        stop();
        return;
    }
    playVideoPath(videoFiles_.at(next));
}

void MainWindow::next()
{
    if (playingVideo_) {
        playAdjacentVideo(1);
        return;
    }
    if (order_.isEmpty()) {
        return;
    }
    if (queuePos_ + 1 < order_.size()) {
        ++queuePos_;
        playCurrent();
    } else if (repeatMode_ == 1) {
        queuePos_ = 0;
        playCurrent();
    } else {
        player_->stop();
    }
}

void MainWindow::previous()
{
    if (playingVideo_ && positionMs_ <= 3000) {
        playAdjacentVideo(-1);
        return;
    }
    if (positionMs_ > 3000) {
        player_->seek(0);
        return;
    }
    if (queuePos_ > 0) {
        --queuePos_;
        playCurrent();
    } else {
        player_->seek(0);
    }
}

void MainWindow::onPlaybackEnded()
{
    if (exitAfterPlayback_) {
        emit playOnceFinished();
        return;
    }
    if (playingVideo_) {
        if (repeatMode_ == 2) {
            playVideoPath(videoPath_);
        } else {
            playAdjacentVideo(1);
        }
        return;
    }
    if (repeatMode_ == 2) {
        playCurrent();
        return;
    }
    next();
}

void MainWindow::onPlayerError(const QString &message)
{
    qWarning("%s", qPrintable(message));
    setStatus(message);
    if (player_ && player_->hasVideo()) {
        centerVideo_ = true;
        if (nowPlaying_) {
            nowPlaying_->setVideoMode(true);
        }
        return;
    }
    if (nowPlaying_) {
        nowPlaying_->setVideoMode(false);
    }
    playingVideo_ = false;
    centerVideo_ = false;
    const QString audio = audioFallback_;
    audioFallback_.clear();
    if (!audio.isEmpty() && QFileInfo::exists(audio)) {
        qWarning("Video failed. Continuing with the audio file.");
        player_->playFile(audio);
        return;
    }
    if (exitAfterPlayback_ && player_ && !player_->isPlaying()) {
        emit playOnceFinished();
    }
}

void MainWindow::playLocalFile(const QString &path)
{
    queue_.clear();
    QueueItem entry;
    entry.path = path;
    entry.title = QFileInfo(path).completeBaseName();
    queue_.append(entry);
    order_.clear();
    order_.append(0);
    queuePos_ = 0;
    playCurrent();
}

void MainWindow::playOneFileThenExit(const QString &path)
{
    exitAfterPlayback_ = true;
    playLocalFile(path);
}

void MainWindow::onPosition(qint64 position, qint64 duration)
{
    positionMs_ = position;
    transport_->setPosition(position, duration);
}

void MainWindow::onState(int state)
{
    transport_->setPlaying(state == 1);
    if (mpris_) {
        mpris_->setPlaybackStatus(state == 1 ? QStringLiteral("Playing")
                                             : state == 2 ? QStringLiteral("Paused")
                                                          : QStringLiteral("Stopped"));
    }
}

void MainWindow::seekTo(qint64 position)
{
    player_->seek(position);
}

void MainWindow::setVolume(int volume)
{
    const int capped = qBound(0, volume, preferences_.maxVolume > 0 ? preferences_.maxVolume : 200);
    player_->setVolume(capped);
    if (transport_) {
        transport_->setVolume(capped);
    }
    if (mpris_) {
        mpris_->setVolumePercent(capped);
    }
}

void MainWindow::toggleShuffle(bool on)
{
    shuffle_ = on;
    transport_->setShuffle(on);
    if (shuffleAction_ && shuffleAction_->isChecked() != on) {
        shuffleAction_->blockSignals(true);
        shuffleAction_->setChecked(on);
        shuffleAction_->blockSignals(false);
    }
}

void MainWindow::cycleRepeat()
{
    repeatMode_ = (repeatMode_ + 1) % 3;
    transport_->setRepeatMode(repeatMode_);
    QAction *action = repeatMode_ == 1 ? repeatAllAction_ : repeatMode_ == 2 ? repeatOneAction_ : repeatOffAction_;
    if (action) {
        action->setChecked(true);
    }
}

void MainWindow::addFolder()
{
    const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Add folder to library"));
    if (path.isEmpty()) {
        return;
    }
    if (db_.addFolder(path) > 0) {
        rescan();
    }
}

void MainWindow::addFiles()
{
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, QStringLiteral("Add files"), QString(),
        QStringLiteral("Audio (*.mp3 *.flac *.ogg *.oga *.opus *.m4a *.aac *.mp4 *.wma *.wav)"));
    for (const QString &path : paths) {
        if (!isAudioPath(path)) {
            continue;
        }
        const Tags tags = readTags(path);
        const QFileInfo info(path);
        TrackRecord record;
        record.path = info.absoluteFilePath();
        record.title = tags.title.isEmpty() ? info.completeBaseName() : tags.title;
        record.artist = tags.artist;
        record.albumArtist = tags.albumArtist;
        record.album = tags.album;
        record.genre = tags.genre;
        record.year = tags.year;
        record.trackNumber = tags.trackNumber;
        record.discNumber = tags.discNumber;
        record.durationMs = tags.durationMs;
        record.bitrate = tags.bitrate;
        record.sizeBytes = info.size();
        record.mtimeSecs = info.lastModified().toSecsSinceEpoch();
        record.artworkPath = artworkFile(tags.picture);
        db_.upsertTrack(record);
    }
    rebuildLibraryTree();
}

void MainWindow::ensurePlaylistFolder()
{
    if (!db_.isOpen()) {
        return;
    }
    const QString directory = playlistSaveDirectory();
    QDir().mkpath(directory);
    for (const Database::Folder &folder : db_.folders()) {
        const QString root = QDir::cleanPath(folder.path);
        if (directory == root || directory.startsWith(root + QLatin1Char('/'))) {
            return;
        }
    }
    db_.addFolder(directory);
}

void MainWindow::savePlaylistFile(qint64 playlistId)
{
    if (playlistId <= 0) {
        return;
    }
    QString name;
    for (const PlaylistRecord &playlist : db_.playlists()) {
        if (playlist.id == playlistId) {
            name = playlist.name;
            break;
        }
    }
    if (name.isEmpty()) {
        return;
    }
    QString path = db_.playlistSource(playlistId);
    if (path.isEmpty()) {
        QString stem = name;
        for (QChar &character : stem) {
            if (QStringLiteral("\\/:*?\"<>|").contains(character)) {
                character = QLatin1Char('_');
            }
        }
        const QString directory = playlistSaveDirectory();
        QDir().mkpath(directory);
        path = directory + QLatin1Char('/') + stem + QStringLiteral(".wpl");
        int suffix = 2;
        while (QFileInfo::exists(path) && db_.playlistIdForSource(path) != playlistId) {
            path = directory + QLatin1Char('/') + stem + QStringLiteral(" (%1).wpl").arg(suffix++);
        }
        db_.setPlaylistSource(playlistId, path);
    }
    QList<QPair<int, QString>> ordered;
    for (const PlaylistItemRecord &item : db_.playlistItems(playlistId)) {
        ordered.append({item.position, item.track.path});
    }
    for (const Database::PlaylistGap &gap : db_.playlistGaps(playlistId)) {
        ordered.append({gap.position, gap.sourcePath});
    }
    std::sort(ordered.begin(), ordered.end(), [](const QPair<int, QString> &a, const QPair<int, QString> &b) {
        return a.first < b.first;
    });
    QStringList sources;
    QList<PlaylistEntry> entries;
    for (const auto &row : ordered) {
        sources.append(row.second);
        PlaylistEntry entry;
        entry.path = row.second;
        entries.append(entry);
    }
    QString error;
    const bool ok = path.endsWith(QLatin1String(".m3u"), Qt::CaseInsensitive)
            || path.endsWith(QLatin1String(".m3u8"), Qt::CaseInsensitive)
        ? writeM3uFile(path, entries, &error)
        : writeWplFile(path, name, sources, &error);
    if (!ok) {
        setStatus(QStringLiteral("Could not save the playlist file"));
    }
}

void MainWindow::renamePlaylistById(qint64 playlistId)
{
    QString current;
    for (const PlaylistRecord &playlist : db_.playlists()) {
        if (playlist.id == playlistId) {
            current = playlist.name;
            break;
        }
    }
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Rename playlist"), QStringLiteral("Name"),
                                               QLineEdit::Normal, current, &ok).trimmed();
    if (!ok || name.isEmpty() || name == current) {
        return;
    }
    QString error;
    if (!db_.renamePlaylist(playlistId, name, &error)) {
        QMessageBox::warning(this, QStringLiteral("Playlist"), error.isEmpty() ? QStringLiteral("That name is already used.") : error);
        return;
    }
    const QString oldPath = db_.playlistSource(playlistId);
    if (!oldPath.isEmpty()) {
        const QString updated = QFileInfo(oldPath).absolutePath() + QLatin1Char('/') + name + QStringLiteral(".")
            + QFileInfo(oldPath).suffix();
        if (updated != oldPath && QFile::rename(oldPath, updated)) {
            db_.setPlaylistSource(playlistId, updated);
        }
    }
    savePlaylistFile(playlistId);
    rebuildLibraryTree();
}

void MainWindow::deletePlaylistById(qint64 playlistId)
{
    QString name;
    for (const PlaylistRecord &playlist : db_.playlists()) {
        if (playlist.id == playlistId) {
            name = playlist.name;
            break;
        }
    }
    const auto answer = QMessageBox::question(
        this, QStringLiteral("Delete playlist"),
        QStringLiteral("Move “%1” to the Trash? The songs in it stay on disk.").arg(name));
    if (answer != QMessageBox::Yes) {
        return;
    }
    const QString path = db_.playlistSource(playlistId);
    if (!path.isEmpty() && QFileInfo::exists(path)) {
        if (!QFile::moveToTrash(path)) {
            QMessageBox::warning(this, QStringLiteral("Delete playlist"),
                                 QStringLiteral("The playlist file could not be moved to the Trash. Nothing was removed."));
            return;
        }
    }
    db_.deletePlaylist(playlistId);
    if (playlistId_ == playlistId) {
        playlistId_ = 0;
        mode_ = ViewMode::All;
    }
    rebuildLibraryTree();
    setStatus(QStringLiteral("Playlist moved to the Trash. Music files were not deleted."));
}

void MainWindow::removeDuplicateEntries(qint64 playlistId)
{
    QSet<qint64> seenTracks;
    QList<qint64> drop;
    for (const PlaylistItemRecord &item : db_.playlistItems(playlistId)) {
        if (seenTracks.contains(item.track.id)) {
            drop.append(item.itemId);
        } else {
            seenTracks.insert(item.track.id);
        }
    }
    for (qint64 id : drop) {
        db_.removePlaylistItem(id);
    }
    savePlaylistFile(playlistId);
    if (mode_ == ViewMode::Playlist && playlistId_ == playlistId) {
        reloadTracks();
    }
    setStatus(drop.isEmpty() ? QStringLiteral("No repeated tracks") : QStringLiteral("Removed %1 repeated tracks").arg(drop.size()));
}

void MainWindow::findDuplicatePlaylists()
{
    QList<PlaylistSnapshot> snapshots;
    for (const PlaylistRecord &playlist : db_.playlists()) {
        PlaylistSnapshot snapshot;
        snapshot.id = playlist.id;
        snapshot.name = playlist.name;
        snapshot.filePath = db_.playlistSource(playlist.id);
        for (const PlaylistItemRecord &item : db_.playlistItems(playlist.id)) {
            snapshot.trackPaths.append(item.track.path);
        }
        snapshots.append(snapshot);
    }
    const QList<DuplicatePlaylistGroup> groups = duplicatePlaylistGroups(snapshots);
    if (groups.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Duplicate playlists"), QStringLiteral("No duplicate playlists were found."));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Duplicate playlists"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("Choose playlists to move to the Trash. Songs are not deleted."), &dialog));
    auto *list = new QListWidget(&dialog);
    QList<qint64> ids;
    for (const DuplicatePlaylistGroup &group : groups) {
        auto *header = new QListWidgetItem(group.reason, list);
        header->setFlags(Qt::NoItemFlags);
        for (int index : group.indexes) {
            const PlaylistSnapshot &snapshot = snapshots.at(index);
            auto *item = new QListWidgetItem(snapshot.name + QStringLiteral("  ") + snapshot.filePath, list);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Unchecked);
            ids.append(snapshot.id);
        }
    }
    layout->addWidget(list, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    int removed = 0;
    int row = 0;
    for (int i = 0; i < list->count(); ++i) {
        QListWidgetItem *item = list->item(i);
        if (!(item->flags() & Qt::ItemIsUserCheckable) || item->checkState() != Qt::Checked) {
            if (item->flags() & Qt::ItemIsUserCheckable) {
                ++row;
            }
            continue;
        }
        const qint64 id = ids.at(row++);
        const QString path = db_.playlistSource(id);
        if (!path.isEmpty() && QFileInfo::exists(path) && !QFile::moveToTrash(path)) {
            continue;
        }
        db_.deletePlaylist(id);
        ++removed;
    }
    rebuildLibraryTree();
    setStatus(QStringLiteral("Moved %1 playlist(s) to the Trash. Music files were not deleted.").arg(removed));
}

void MainWindow::createPlaylist()
{
    createPlaylistFromTracks(playlistSelection());
}

void MainWindow::createPlaylistFromTracks(const QList<qint64> &tracks)
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("New playlist"), QStringLiteral("Name"),
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    QString error;
    const qint64 id = db_.createPlaylist(name, &error);
    if (id < 0) {
        QMessageBox::warning(this, QStringLiteral("Playlist"), QStringLiteral("A playlist with that name already exists."));
        return;
    }
    if (!tracks.isEmpty()) db_.insertPlaylistTracks(id, tracks, false);
    savePlaylistFile(id);
    // Only insert the new playlist; rebuilding the navigation tree resets the view.
    QTreeWidgetItemIterator it(nav_);
    while (*it) {
        auto *parent = *it;
        if (parent->data(0, Qt::UserRole).toString() == QLatin1String("playlists")) {
            auto *item = new QTreeWidgetItem(parent, {name});
            item->setData(0, Qt::UserRole, QStringLiteral("playlist"));
            item->setData(0, Qt::UserRole + 1, id);
            parent->sortChildren(0, Qt::AscendingOrder);
            return;
        }
        ++it;
    }
    rebuildLibraryTree();
}

void MainWindow::importPlaylist()
{
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, QStringLiteral("Import playlist"), QString(),
        QStringLiteral("Playlists (*.wpl *.m3u *.m3u8 *.pls *.zpl)"));
    if (paths.isEmpty()) {
        return;
    }
    importPlaylistFiles(paths, true);
}

void MainWindow::exportPlaylist()
{
    qint64 id = mode_ == ViewMode::Playlist ? playlistId_ : 0;
    if (id <= 0) {
        QStringList names;
        for (const PlaylistRecord &playlist : db_.playlists()) {
            names.append(playlist.name);
        }
        if (names.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Export"), QStringLiteral("Create a playlist first."));
            return;
        }
        bool ok = false;
        const QString name = QInputDialog::getItem(this, QStringLiteral("Export playlist"), QStringLiteral("Playlist"),
                                                   names, 0, false, &ok);
        if (!ok) {
            return;
        }
        id = db_.playlistByName(name).id;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export playlist"), QString(), QStringLiteral("Playlists (*.wpl *.m3u *.m3u8)"));
    if (path.isEmpty()) {
        return;
    }
    const QString playlistName = db_.playlistByName(QString()).id == id ? QFileInfo(path).completeBaseName()
                                                                        : [&] {
        for (const PlaylistRecord &playlist : db_.playlists()) {
            if (playlist.id == id) {
                return playlist.name;
            }
        }
        return QFileInfo(path).completeBaseName();
    }();
    QStringList sources;
    QList<PlaylistEntry> entries;
    for (const PlaylistItemRecord &item : db_.playlistItems(id)) {
        sources.append(item.track.path);
        PlaylistEntry entry;
        entry.path = item.track.path;
        entry.title = item.track.artist.isEmpty() ? item.track.title
                                                  : item.track.artist + QStringLiteral(" - ") + item.track.title;
        entry.durationSeconds = item.track.durationMs > 0 ? static_cast<int>(item.track.durationMs / 1000) : -1;
        entries.append(entry);
    }
    QString error;
    const bool ok = path.endsWith(QLatin1String(".wpl"), Qt::CaseInsensitive)
        ? writeWplFile(path, playlistName, sources, &error)
        : writeM3uFile(path, entries, &error);
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Export"), error);
    }
}

void MainWindow::scanMediaLibraries(bool pictures, bool videos)
{
    if (!pictures && !videos) {
        return;
    }
    if (pictures) {
        picturesScanStarted_ = true;
    }
    if (videos) {
        videosScanStarted_ = true;
    }
    const int pictureGeneration = pictures ? ++pictureScanGeneration_ : 0;
    const int videoGeneration = videos ? ++videoScanGeneration_ : 0;
    const QString picturesRoot = resolveMediaFolder(preferences_.picturesFolder, true);
    const QString videosRoot = resolveMediaFolder(preferences_.videosFolder, false);
    const bool videoSubfolders = preferences_.videoIncludeSubfolders;
    const QString cacheRoot = cacheDirectory();
    auto *watcher = new QFutureWatcher<QPair<QStringList, QStringList>>(this);
    connect(watcher, &QFutureWatcher<QPair<QStringList, QStringList>>::finished, this, [=] {
        const auto files = watcher->result();
        watcher->deleteLater();
        const bool applyPictures = pictures && pictureGeneration == pictureScanGeneration_;
        const bool applyVideos = videos && videoGeneration == videoScanGeneration_;
        if (applyPictures) pictureFiles_ = files.first;
        if (applyVideos) videoFiles_ = files.second;
        if ((applyPictures && mode_ == ViewMode::Pictures) || (applyVideos && mode_ == ViewMode::Videos))
            showMediaLibrary(mode_ == ViewMode::Pictures);
        if (applyPictures || applyVideos) setStatus(QStringLiteral("Media folders are up to date."));
    });
    if (stream_) stream_->setMediaFolders(picturesRoot, videosRoot, videoSubfolders);
    watcher->setFuture(QtConcurrent::run([=] {
        QPair<QStringList, QStringList> files;
        if (pictures) files.first = indexMediaFiles(cacheRoot, picturesRoot, pictureExtensions(), true);
        if (videos) files.second = indexMediaFiles(cacheRoot, videosRoot, videoExtensions(), videoSubfolders);
        return files;
    }));
}

void MainWindow::rescan()
{
    if (scanning_ || !db_.isOpen()) {
        return;
    }
    const QList<Database::Folder> folders = db_.folders();
    if (folders.isEmpty()) {
        rebuildLibraryTree();
        return;
    }
    scanning_ = true;
    cancelScan_.store(false);
    albumKeysBeforeScan_.clear();
    for (const Database::AlbumGroup &group : db_.albumGroups()) {
        albumKeysBeforeScan_.append(group.albumArtist + QLatin1Char('\n') + group.album);
    }
    setStatus(QStringLiteral("Scanning library…"));
    std::atomic<bool> *cancel = &cancelScan_;
    QPointer<MainWindow> self(this);
    const int folderCount = folders.size();
    const QString databasePath = libraryDatabasePath();
    scanWatcher_.setFuture(QtConcurrent::run([folders, cancel, self, folderCount, databasePath] {
        Database indexDb;
        QString indexError;
        const bool indexed = indexDb.open(databasePath, &indexError);
        QList<ScanResult> results;
        for (int index = 0; index < folders.size(); ++index) {
            if (cancel && cancel->load()) {
                break;
            }
            const QString folderPath = folders.at(index).path;
            auto report = [self, index, folderCount, folderPath](int seen) {
                if (!self) {
                    return;
                }
                const QString text = QStringLiteral("Scanning library… folder %1 of %2, %3 files (%4)")
                                         .arg(index + 1)
                                         .arg(folderCount)
                                         .arg(seen)
                                         .arg(folderPath);
                QMetaObject::invokeMethod(self.data(), [self, text] {
                    if (self) {
                        self->setStatus(text);
                    }
                }, Qt::QueuedConnection);
            };
            report(0);
            QHash<QString, QPair<qint64, qint64>> cached;
            if (indexed) {
                for (const auto &track : indexDb.tracksForFolder(folders.at(index).id)) {
                    cached.insert(track.path, qMakePair(track.mtimeSecs, track.sizeBytes));
                }
            }
            results.append(scanTree(folderPath, cancel, [report](int seen) {
                if (seen % 20 == 0) {
                    report(seen);
                }
            }, cached));
        }
        return results;
    }));
}

void MainWindow::options()
{
    QStringList folders;
    for (const Database::Folder &folder : db_.folders()) {
        folders.append(folder.path);
    }
    OptionsDialog dialog(preferences_, folders, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    preferences_ = dialog.settings();
    if (dialog.clearHistoryRequested()) {
        db_.clearPlayHistory();
    }
    saveSettings();
    loadSettings();
    scanMediaLibraries(true, true);
    if (stream_) {
        applyStreamSettings();
    }
    const QStringList chosen = dialog.folders();
    for (const Database::Folder &folder : db_.folders()) {
        if (!chosen.contains(folder.path)) {
            db_.removeFolder(folder.id);
        }
    }
    for (const QString &path : chosen) {
        db_.addFolder(path);
    }
    if (preferences_.rescanOnStartup) {
        rescan();
    }
}

void MainWindow::setupSync()
{
    VolumeInfo volume = currentVolume();
    if (volume.volumeKey.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Set Up Sync"),
                                 QStringLiteral("Connect a USB drive or choose Tools → Sync to folder first."));
        return;
    }
    DeviceRecord device = db_.device(volume.volumeKey);
    if (device.volumeKey.isEmpty()) {
        device.volumeKey = volume.volumeKey;
        device.displayName = volume.label;
        device.mountHint = volume.mountPoint;
    }
    QList<qint64> selected;
    for (const DevicePlaylistRecord &playlist : db_.devicePlaylists(volume.volumeKey)) {
        selected.append(playlist.playlistId);
    }
    DeviceSetupDialog dialog(device, db_.playlists(), selected, volume.capacityBytes, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const DeviceSetupResult setup = dialog.result();
    device.displayName = setup.displayName.isEmpty() ? volume.label : setup.displayName;
    device.shuffleWhatSyncs = setup.shuffleWhatSyncs;
    device.autoSync = setup.autoSync;
    device.syncEntireLibrary = setup.syncEntireLibrary;
    device.compressionKbps = setup.compressionKbps;
    storeVehicleProfile(device, setup.vehicle);
    device.mountHint = volume.mountPoint;
    db_.saveDevice(device);
    QList<QPair<qint64, int>> ordered;
    for (int i = 0; i < setup.playlistIds.size(); ++i) {
        ordered.append({setup.playlistIds.at(i), i});
    }
    db_.setDevicePlaylists(volume.volumeKey, ordered);
    updateSpaceLabel();
    loadPlaylistsIntoSyncList();
}

void MainWindow::syncToFolder()
{
    const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Sync to folder"));
    if (path.isEmpty()) {
        return;
    }
    VolumeInfo volume;
    volume.volumeKey = QStringLiteral("folder:") + QFileInfo(path).absoluteFilePath();
    volume.label = QFileInfo(path).fileName().isEmpty() ? QStringLiteral("Folder") : QFileInfo(path).fileName();
    volume.mountPoint = QFileInfo(path).absoluteFilePath();
    volume.removable = true;
    readDeviceSpace(volume.mountPoint, &volume.capacityBytes, &volume.usedBytes);
    for (int i = 0; i < manualVolumes_.size(); ++i) {
        if (manualVolumes_.at(i).volumeKey == volume.volumeKey) {
            manualVolumes_[i] = volume;
            rebuildDeviceList();
            deviceCombo_->setCurrentIndex(deviceCombo_->findData(volume.volumeKey));
            return;
        }
    }
    manualVolumes_.append(volume);
    rebuildDeviceList();
    deviceCombo_->setCurrentIndex(deviceCombo_->findData(volume.volumeKey));
}

static QList<TrackMeta> collectSavedSyncTracks(Database &db_, const QString &volumeKey,
                                              QHash<QString, QByteArray> *artwork, std::atomic<bool> *cancel)
{
    QList<TrackMeta> tracks;
    QSet<QString> seen;
    int priority = 0;
    const DeviceRecord device = db_.device(volumeKey);
    auto append = [&](const TrackRecord &record, const QString &playlist, int playlistPriority, int order) {
        if (cancel->load() || record.id <= 0 || !QFileInfo(record.path).isFile()
            || (playlist.isEmpty() && seen.contains(record.path))) {
            return;
        }
        seen.insert(record.path);
        TrackMeta meta = toMeta(record, artwork);
        meta.playlistName = playlist;
        meta.playlistPriority = playlistPriority;
        meta.orderInPlaylist = order;
        tracks.append(meta);
    };
    for (const DevicePlaylistRecord &playlist : db_.devicePlaylists(volumeKey)) {
        int index = 0;
        for (const PlaylistItemRecord &item : db_.playlistItems(playlist.playlistId)) {
            append(item.track, playlist.name, priority, index++);
        }
        ++priority;
    }
    if (device.syncEntireLibrary) {
        int index = 0;
        for (const TrackRecord &track : db_.allTracks()) {
            append(track, QString(), priority, index++);
        }
        return tracks;
    }
    int index = 0;
    for (qint64 folderId : db_.deviceSyncFolders(volumeKey)) {
        QString name = QStringLiteral("Folder");
        for (const Database::Folder &folder : db_.folders()) {
            if (folder.id == folderId) {
                name = QFileInfo(folder.path).fileName();
                if (name.isEmpty()) {
                    name = folder.path;
                }
                break;
            }
        }
        for (const TrackRecord &track : db_.tracksForFolder(folderId)) {
            append(track, name, priority, index++);
        }
    }
    return tracks;
}

void MainWindow::rememberDevice(const VolumeInfo &volume)
{
    DeviceRecord device = db_.device(volume.volumeKey);
    if (device.volumeKey.isEmpty()) {
        device.volumeKey = volume.volumeKey;
        device.displayName = volume.label;
    }
    device.mountHint = volume.mountPoint;
    if (device.displayName.isEmpty()) {
        device.displayName = volume.label;
    }
    db_.saveDevice(device);
}

void MainWindow::syncEntireLibrary()
{
    const VolumeInfo volume = currentVolume();
    if (volume.volumeKey.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Sync"), QStringLiteral("Choose a device or folder to sync to."));
        return;
    }
    rememberDevice(volume);
    DeviceRecord device = db_.device(volume.volumeKey);
    device.syncEntireLibrary = true;
    db_.saveDevice(device);
    startSync({}, true, true);
}

void MainWindow::syncFolder(qint64 folderId, bool enabled)
{
    const VolumeInfo volume = currentVolume();
    if (volume.volumeKey.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Sync"), QStringLiteral("Choose a device or folder to sync to."));
        return;
    }
    rememberDevice(volume);
    QList<qint64> folders = db_.deviceSyncFolders(volume.volumeKey);
    folders.removeAll(folderId);
    if (enabled) {
        folders.append(folderId);
    }
    db_.setDeviceSyncFolders(volume.volumeKey, folders);
    startSync({}, true, true);
}

void MainWindow::startSync()
{
    startSync({}, false, true);
}

void MainWindow::startSync(const QList<TrackMeta> &tracks, bool allowEmpty, bool collectSaved, bool includeQueue)
{
    if (closing_ || ejecting_ || reformatting_) return;
    const VolumeInfo volume = currentVolume();
    if (syncJobs_.contains(volume.volumeKey) || syncJobs_.size() >= 2) return;
    if (volume.mountPoint.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Sync"), QStringLiteral("Choose a device or folder to sync to."));
        return;
    }
    if (tracks.isEmpty() && !allowEmpty && !collectSaved) {
        QMessageBox::information(this, QStringLiteral("Sync"),
                                 QStringLiteral("Add songs or playlists to the sync list, or enable all music in Set Up Sync."));
        return;
    }
    QList<QPair<qint64, QString>> requestedRows;
    if (collectSaved && includeQueue) {
        for (int row = 0; row < syncList_->rowCount(); ++row) {
            const auto *item = syncList_->item(row, 0);
            if (item) requestedRows.append({item->data(Qt::UserRole).toLongLong(), item->data(Qt::UserRole + 1).toString()});
        }
    }
    auto job = std::make_shared<DeviceSyncJob>();
    job->root = QDir(volume.mountPoint).canonicalPath();
    job->phase = QStringLiteral("Reading device manifest");
    job->parentDevice = volume.parentDevice;
    for (const auto &other : syncJobs_) {
        if (syncTargetsOverlap(other->root, job->root)) return;
    }
    syncJobs_.insert(volume.volumeKey, job);
    manifestRebuildReports_.remove(volume.volumeKey);
    if (includeQueue) refreshSyncActivity();
    auto *watcher = new QFutureWatcher<ManifestLoad>(this);
    connect(watcher, &QFutureWatcher<ManifestLoad>::finished, this, [=] {
        const auto loaded = watcher->result();
        watcher->deleteLater();
        syncJobs_.remove(volume.volumeKey);
        if (closing_) return;
        if (job->cancel.load()) {
            SyncReport report;
            report.cancelled = true;
            applySyncResult(volume.volumeKey, report);
            return;
        }
        beginSync(volume, tracks, allowEmpty, collectSaved, requestedRows, loaded);
    });
    watcher->setFuture(QtConcurrent::run([root = volume.mountPoint] { return readManifest(root); }));
}

void MainWindow::beginSync(const VolumeInfo &volume, const QList<TrackMeta> &tracks, bool allowEmpty,
                           bool collectSaved, const QList<QPair<qint64, QString>> &requestedRows,
                           const ManifestLoad &loaded)
{
    if (closing_ || ejecting_) return;
    if (!loaded.error.isEmpty()) {
        SyncReport report;
        report.fatalError = loaded.error;
        qWarning() << "SYNC failed" << volume.mountPoint << report.fatalError;
        syncReports_.insert(volume.volumeKey, report);
        if (currentVolume().volumeKey != volume.volumeKey) return;
        showSyncReport(report, false);
        QMessageBox dialog(QMessageBox::Warning, QStringLiteral("Sync needs manifest recovery"),
                           loaded.error, QMessageBox::Cancel, this);
        auto *retry = dialog.addButton(QStringLiteral("Rebuild and Retry"), QMessageBox::AcceptRole);
        auto *force = dialog.addButton(QStringLiteral("Force Rebuild and Retry…"), QMessageBox::ActionRole);
        const auto eligibility = usbReformatEligibility(volume, protectedLibraryPaths());
        QPushButton *reformat = nullptr;
        if (eligibility.allowed) {
            reformat = dialog.addButton(QStringLiteral("Reformat and Resync…"), QMessageBox::DestructiveRole);
        }
        dialog.exec();
        if (reformat && dialog.clickedButton() == reformat) {
            reformatAndResync(volume);
            return;
        }
        const bool forced = dialog.clickedButton() == force;
        if (forced && QMessageBox::question(this, QStringLiteral("Replace sync manifest"),
            QStringLiteral("Reconstruct a fresh sync manifest from this device's files and replace its old manifest? "
                           "This rebuild only writes the manifest. Sync then resumes with your original selection."),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        if (forced || dialog.clickedButton() == retry) {
            startManifestRebuild(volume, [=](const ManifestLoad &recovered) {
                beginSync(volume, tracks, allowEmpty, collectSaved, requestedRows, recovered);
            }, forced);
        }
        return;
    }
    DeviceRecord device = db_.device(volume.volumeKey);
    if (device.volumeKey.isEmpty()) {
        device.volumeKey = volume.volumeKey;
        device.displayName = volume.label;
        device.mountHint = volume.mountPoint;
    }
    auto job = std::make_shared<DeviceSyncJob>();
    job->root = QDir(volume.mountPoint).canonicalPath();
    job->parentDevice = volume.parentDevice;
    syncJobs_.insert(volume.volumeKey, job);
    manifestRebuildReports_.remove(volume.volumeKey);
    if (currentVolume().volumeKey == volume.volumeKey) refreshSyncActivity();
    bool takeOver = false;
    if (!loaded.manifest.partnershipId.isEmpty() && loaded.manifest.partnershipId != device.partnershipId) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Sync relationship"),
            QStringLiteral("This device already has an LMP sync relationship. Adopting it lets this library continue "
                           "that relationship. Files previously synced and not in the new sync set will be removed."));
        if (answer != QMessageBox::Yes || job->cancel.load()) {
            syncJobs_.remove(volume.volumeKey);
            SyncReport report;
            report.cancelled = true;
            applySyncResult(volume.volumeKey, report);
            return;
        }
        takeOver = true;
        device.partnershipId = loaded.manifest.partnershipId;
    }
    if (device.partnershipId.isEmpty()) {
        device.partnershipId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    device.mountHint = volume.mountPoint;
    if (device.displayName.isEmpty()) {
        device.displayName = volume.label;
    }
    db_.saveDevice(device);
    SyncOptions options;
    options.capacityBytes = volume.capacityBytes;
    options.shuffleWhatSyncs = device.shuffleWhatSyncs;
    options.shuffleSeed = QRandomGenerator::global()->generate();
    if (options.shuffleSeed == 0) {
        options.shuffleSeed = 1;
    }
    options.partnershipId = device.partnershipId;
    options.deviceName = device.displayName;
    options.takeOver = takeOver;
    options.vehicle = vehicleProfileFromDevice(device);
    options.compressionKbps = device.compressionKbps;
    job->watcher = new QFutureWatcher<SyncReport>(this);
    const QString jobKey = volume.volumeKey;
    connect(job->watcher, &QFutureWatcher<SyncReport>::finished, this, [this, job, jobKey] {
        SyncReport report;
        try {
            report = job->watcher->result();
        } catch (const std::exception &ex) {
            report.fatalError = QStringLiteral("Sync failed: %1").arg(QString::fromUtf8(ex.what()));
            qWarning() << "SYNC failed" << job->root << report.fatalError;
        } catch (...) {
            report.fatalError = QStringLiteral("Sync failed unexpectedly.");
            qWarning() << "SYNC failed" << job->root << report.fatalError;
        }
        syncJobs_.remove(jobKey);
        job->watcher->deleteLater();
        if (!closing_) applySyncResult(jobKey, report);
    });
    QPointer<MainWindow> self(this);
    const QString root = volume.mountPoint;
    const Manifest manifest = loaded.manifest;
    std::atomic<bool> *cancel = &job->cancel;
    const QString databasePath = libraryDatabasePath();
    const QString volumeKey = volume.volumeKey;
    job->phase = QStringLiteral("Scanning source library");
    const bool verifyAllMusic = collectSaved && device.syncEntireLibrary;
    job->watcher->setFuture(QtConcurrent::run([root, tracks, manifest, options, volume, job, cancel, self, databasePath, volumeKey, collectSaved, allowEmpty, requestedRows, verifyAllMusic] {
      try {
        QElapsedTimer jobClock;
        jobClock.start();
        QElapsedTimer preparationTimer;
        preparationTimer.start();
        qInfo() << "SYNC preparation started" << root;
        QSet<QString> expectedLibraryKeys;
        QSet<QString> excludedContainers;
        QList<TrackMeta> prepared = tracks;
        if (collectSaved) {
            Database workerDb;
            QString error;
            if (!workerDb.open(databasePath, &error)) {
                SyncReport report;
                report.fatalError = error;
                return report;
            }
            if (verifyAllMusic) {
                for (const auto &record : workerDb.allTracks()) {
                    if (cancel->load()) { SyncReport report; report.cancelled = true; return report; }
                    if (isAudioPath(record.path)) expectedLibraryKeys.insert(record.path);
                }
            }
            QHash<QString, QByteArray> artworkCache;
            auto *artwork = options.vehicle.enabled && options.vehicle.skipArtwork ? nullptr : &artworkCache;
            QSet<QPair<QString, QString>> seen;
            for (const auto &row : requestedRows) {
                if (cancel->load()) { SyncReport report; report.cancelled = true; return report; }
                const auto record = workerDb.track(row.first);
                if (record.id <= 0 || seen.contains({record.path, row.second}) || !QFileInfo(record.path).isFile()) continue;
                auto meta = toMeta(record, artwork);
                meta.playlistName = row.second;
                meta.orderInPlaylist = prepared.size();
                prepared.append(meta);
                seen.insert({record.path, row.second});
            }
            for (const auto &meta : collectSavedSyncTracks(workerDb, volumeKey, artwork, cancel)) {
                if (!seen.contains({meta.libraryKey, meta.playlistName})) {
                    prepared.append(meta);
                    seen.insert({meta.libraryKey, meta.playlistName});
                }
            }
        }
        if (cancel->load()) { SyncReport report; report.cancelled = true; return report; }
        qInfo() << "SYNC library collection ms" << preparationTimer.restart() << "tracks" << prepared.size();
        QHash<QString, ManifestTrack> previousSources;
        for (const auto &entry : manifest.tracks) previousSources.insert(entry.libraryKey, entry);
        QHash<QString, bool> checkedSources;
        int reusedSources = 0;
        prepared.removeIf([&](const TrackMeta &track) {
            if (cancel->load()) return true;
            if (pathContained(root, QDir(root).relativeFilePath(track.sourcePath))) return true;
            if (!checkedSources.contains(track.sourcePath)) {
                const auto prior = previousSources.constFind(track.libraryKey);
                // A previously synchronized audio source with unchanged size
                // and mtime does not require another expensive media probe.
                const bool known = prior != previousSources.cend()
                    && prior->sizeBytes == track.sizeBytes && prior->sourceMtime == track.sourceMtime
                    && isAudioPath(prior->relativePath) && isAudioPath(track.sourcePath)
                    && QFileInfo(track.sourcePath).isFile();
                if (known) ++reusedSources;
                checkedSources.insert(track.sourcePath, known || syncSourceIsMusic(track.sourcePath));
            }
            const bool accepted = checkedSources.value(track.sourcePath);
            if (!accepted) excludedContainers.insert(track.libraryKey);
            return !accepted;
        });
        qInfo() << "SYNC source validation ms" << preparationTimer.restart()
                << "unique sources" << checkedSources.size() << "reused" << reusedSources;
        if (cancel->load()) { SyncReport report; report.cancelled = true; return report; }
        if (prepared.isEmpty() && !allowEmpty) {
            SyncReport report;
            report.fatalError = QStringLiteral("No music selected for synchronization.");
            return report;
        }
        QElapsedTimer throttle;
        throttle.start();
        QElapsedTimer phaseClock;
        QString lastPhase;
        const auto progressCallback = [self, &throttle, &jobClock, &phaseClock, &lastPhase, volumeKey, job](const SyncProgress &progress) {
            if (lastPhase == progress.phase && progress.percent < 100 && throttle.elapsed() < 250) {
                return;
            }
            throttle.restart();
            if (!self) {
                return;
            }
            if (lastPhase != progress.phase) phaseClock.start();
            lastPhase = progress.phase;
            QMetaObject::invokeMethod(self.data(), [self, progress, volumeKey, job, seconds = jobClock.elapsed()/1000, phaseSeconds = phaseClock.elapsed()/1000] {
                if (!self || self->syncJobs_.value(volumeKey) != job || job->cancel.load()) return;
                job->percent = qBound(0, progress.percent, 99);
                job->phase = QStringLiteral("%1 %2/%3 · %4s").arg(progress.phase).arg(progress.completed).arg(progress.total).arg(seconds);
                if (progress.phase.startsWith(QStringLiteral("Validating")) && phaseSeconds >= 2 && progress.completed > 100)
                    job->phase += QStringLiteral(" · ~%1s left").arg(phaseSeconds * (progress.total - progress.completed) / progress.completed);
                job->currentItem = progress.currentItem;
                if (self->currentVolume().volumeKey == volumeKey) self->refreshSyncActivity();
            }, Qt::QueuedConnection);
        };
        auto report = runSyncJob(root, prepared, manifest, options, volume, progressCallback, cancel);
        if (!verifyAllMusic || report.cancelled || !report.fatalError.isEmpty()) return report;

        QSet<QString> expectedPaths;
        QSet<QString> verifiedKeys;
        QSet<QString> diskPaths;
        int repairedCopies = 0;
        for (int attempt = 0; attempt <= 3; ++attempt) {
            if (cancel->load()) { report.cancelled = true; return report; }
            const auto finalManifest = readManifest(root);
            expectedPaths.clear();
            verifiedKeys.clear();
            if (!finalManifest.error.isEmpty() || !finalManifest.exists) {
                ++report.errors;
                report.notices.append(QStringLiteral("Full sync verification: valid manifest required. %1").arg(finalManifest.error));
                return report;
            }
            if (!deviceCurrent(volume)) { report.fatalError = QStringLiteral("Device changed."); return report; }
            progressCallback({QStringLiteral("Scanning device music"), QString(), 0, 1, 0, 0, 99});
            diskPaths.clear();
            QSet<QString> byPath;
            const QDir base(root);
            QDirIterator files(root, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (files.hasNext() && !cancel->load()) {
                const auto path = files.next();
                if (!isAudioPath(path)) continue;
                const auto relative = QDir::cleanPath(base.relativeFilePath(path));
                diskPaths.insert(relative);
                byPath.insert(relative.toCaseFolded());
            }
            int verified = 0;
            for (const auto &entry : finalManifest.manifest.tracks) {
                if (cancel->load()) { report.cancelled = true; return report; }
                if (++verified % 64 == 1)
                    progressCallback({QStringLiteral("Verifying music"), entry.relativePath, verified,
                                      int(finalManifest.manifest.tracks.size()), 0, 0, 99});
                if (!expectedLibraryKeys.contains(entry.libraryKey)) continue;
                const auto key = QDir::cleanPath(entry.relativePath).toCaseFolded();
                if (byPath.contains(key) && !expectedPaths.contains(key)) {
                    expectedPaths.insert(key);
                    verifiedKeys.insert(entry.libraryKey);
                }
            }
            const auto missing = expectedLibraryKeys - verifiedKeys;
            if (missing.isEmpty() || attempt == 3) break;
            bool repairable = false;
            for (const auto &track : prepared) {
                if (missing.contains(track.libraryKey)) { repairable = true; break; }
            }
            if (!repairable || report.skipped > 0) break;
            // Replan the entire selection, not just missing tracks: a partial
            // selection would mark healthy managed files for removal.
            auto repairOptions = options;
            repairOptions.takeOver = false;
            auto retry = runSyncJob(root, prepared, finalManifest.manifest, repairOptions, volume, progressCallback, cancel);
            repairedCopies += retry.copied;
            report = std::move(retry);
            if (report.cancelled || !report.fatalError.isEmpty()) return report;
        }
        report.notices.append(QStringLiteral("Automatic full sync repair: %1 files copied during retries.").arg(repairedCopies));
        if (cancel->load()) { report.cancelled = true; return report; }
        const auto missing = expectedLibraryKeys - verifiedKeys;
        QSet<QString> unexpected;
        for (const auto &path : diskPaths)
            if (!expectedPaths.contains(path.toCaseFolded())) unexpected.insert(path);
        report.notices.append(QStringLiteral("Source classification rejected %1 tracks (video or unrecognized audio); these remain visible in missing-file verification.").arg(excludedContainers.size()));
        report.notices.append(QStringLiteral("Full sync verification: library=%1 disk=%2 matched=%3 missing=%4 unexpected=%5")
            .arg(expectedLibraryKeys.size()).arg(diskPaths.size()).arg(verifiedKeys.size())
            .arg(missing.size()).arg(unexpected.size()));
        for (const auto &key : missing)
            report.notices.append(excludedContainers.contains(key)
                ? QStringLiteral("Missing library file (source classification rejected): %1").arg(key)
                : QStringLiteral("Missing library file: %1").arg(key));
        for (const auto &path : unexpected)
            report.notices.append(QStringLiteral("Unexpected device audio file: %1").arg(path));
        if (!missing.isEmpty() || !unexpected.isEmpty() || diskPaths.size() != expectedLibraryKeys.size())
            ++report.errors;
        return report;
      } catch (const std::exception &ex) {
        SyncReport report;
        report.fatalError = QStringLiteral("Sync failed: %1").arg(QString::fromUtf8(ex.what()));
        qWarning() << "SYNC failed" << root << report.fatalError;
        return report;
      } catch (...) {
        SyncReport report;
        report.fatalError = QStringLiteral("Sync failed unexpectedly.");
        qWarning() << "SYNC failed" << root << report.fatalError;
        return report;
      }
    }));
}

void MainWindow::applySyncResult(const QString &deviceKey, const SyncReport &report)
{
    if (!deviceKey.isEmpty() && !report.partnershipId.isEmpty()) {
        DeviceRecord device = db_.device(deviceKey);
        device.partnershipId = report.partnershipId;
        if (!device.volumeKey.isEmpty()) {
            db_.saveDevice(device);
        }
    }
    syncReports_.insert(deviceKey, report);
    if (!report.fatalError.isEmpty())
        qWarning() << "SYNC failed" << deviceKey << report.fatalError;
    if (currentVolume().volumeKey != deviceKey) return;
    refreshSyncActivity();
    showSyncReport(report, true);
}

void MainWindow::showSyncReport(const SyncReport &report, bool notify)
{
    QHash<QString, QString> statusByKey;
    for (const SyncItemResult &item : report.items) {
        if (!item.libraryKey.isEmpty()) {
            statusByKey.insert(item.libraryKey, item.message);
        }
    }
    for (int row = 0; row < syncList_->rowCount(); ++row) {
        QTableWidgetItem *title = syncList_->item(row, 0);
        if (!title) {
            continue;
        }
        const QString path = title->data(Qt::UserRole + 2).toString();
        const QString message = statusByKey.value(path.isEmpty() ? db_.track(title->data(Qt::UserRole).toLongLong()).path : path);
        if (syncList_->item(row, 2)) {
            syncList_->item(row, 2)->setText(message.isEmpty() ? QStringLiteral("Pending") : message);
        }
    }
    syncActivity_->setText(report.fatalError.isEmpty() ? QString()
        : QStringLiteral("Sync stopped. %1").arg(report.fatalError));
    syncActivity_->setVisible(!syncActivity_->text().isEmpty());
    const bool failed = !report.fatalError.isEmpty() || report.errors > 0;
    const QString color = failed ? QStringLiteral("#a52d35")
        : (report.cancelled || report.skipped > 0) ? QStringLiteral("#986600") : QStringLiteral("#187b43");
    syncProgress_->setRange(0, 100);
    syncProgress_->setValue(0);
    syncProgress_->setStyleSheet(QStringLiteral(
        "QProgressBar { background: %1; color: white; border: 1px solid %1; text-align: center; }"
        "QProgressBar::chunk { background: %1; }").arg(color));
    syncProgress_->setFormat(report.cancelled ? QStringLiteral("Sync cancelled")
        : failed ? QStringLiteral("Sync finished with errors")
        : report.skipped > 0 ? QStringLiteral("Synced — some tracks skipped")
        : QStringLiteral("Synced — Complete"));
    if (!report.cancelled && report.fatalError.isEmpty()) {
        syncProgress_->setValue(100);
    }
    if (notify && !report.fatalError.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Sync"), report.fatalError);
    }
    QString summary = QStringLiteral("Sync finished. %1 copied, %2 already on device, %3 removed, %4 will not fit, %5 errors.")
                          .arg(report.copied)
                          .arg(report.unchanged)
                          .arg(report.removed)
                          .arg(report.skipped)
                          .arg(report.errors);
    if (report.errors > 0) {
        summary += QStringLiteral(" Open Sync Log to see which tracks failed.");
        syncActivity_->setText(QStringLiteral("%1 tracks failed. Open Sync Log for the track names and reasons.").arg(report.errors));
        syncActivity_->setVisible(true);
    }
    setStatus(summary);
    invalidateDevices();
    QStringList warnings;
    for (const QString &notice : report.notices) {
        if (notice.startsWith(QLatin1String("Warning:"))) {
            warnings.append(notice);
        }
    }
    if (notify && !warnings.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Car stereo limit"), warnings.join(QStringLiteral("\n\n")));
    }
    updateSpaceLabel();
    if (notify && mode_ == ViewMode::Device) loadDeviceTracks();
}

QStringList MainWindow::protectedLibraryPaths() const
{
    QStringList paths;
    paths.append(libraryDatabasePath());
    paths.append(dataDirectory());
    for (const Database::Folder &folder : db_.folders()) {
        paths.append(folder.path);
    }
    return paths;
}

bool MainWindow::confirmUsbReformat(const VolumeInfo &volume)
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Reformat and Resync"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *warning = new QLabel(usbReformatWarningText(volume), &dialog);
    warning->setWordWrap(true);
    layout->addWidget(warning);
    auto *typed = new QLineEdit(&dialog);
    typed->setPlaceholderText(usbReformatConfirmToken(volume));
    layout->addWidget(typed);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto *erase = buttons->addButton(QStringLiteral("Erase and Resync"), QDialogButtonBox::DestructiveRole);
    erase->setEnabled(false);
    layout->addWidget(buttons);
    connect(typed, &QLineEdit::textChanged, &dialog, [erase, volume](const QString &text) {
        erase->setEnabled(usbReformatConfirmationMatches(text, volume));
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(erase, &QPushButton::clicked, &dialog, &QDialog::accept);
    return dialog.exec() == QDialog::Accepted && usbReformatConfirmationMatches(typed->text(), volume);
}

void MainWindow::reformatAndResync(const VolumeInfo &volume)
{
    if (closing_ || ejecting_ || reformatting_ || syncJobs_.contains(volume.volumeKey)) {
        return;
    }
    const auto eligibility = usbReformatEligibility(volume, protectedLibraryPaths());
    if (!eligibility.allowed) {
        QMessageBox::warning(this, QStringLiteral("Reformat and Resync"), eligibility.reason);
        qWarning() << "SYNC reformat refused" << volume.devicePath << eligibility.reason;
        return;
    }
    if (!confirmUsbReformat(volume)) {
        qInfo() << "SYNC reformat cancelled" << volume.devicePath;
        return;
    }
    if (!usbReformatEligibility(volume, protectedLibraryPaths()).allowed) {
        QMessageBox::warning(this, QStringLiteral("Reformat and Resync"),
                             QStringLiteral("The drive is no longer eligible to reformat."));
        return;
    }

    const QString oldKey = volume.volumeKey;
    reformatting_ = true;
    setStatus(QStringLiteral("Reformatting %1…").arg(volume.label));
    qInfo() << "SYNC reformat confirmed" << volume.devicePath << volume.fsType << volume.label;
    auto *watcher = new QFutureWatcher<UDisksReformatResult>(this);
    connect(watcher, &QFutureWatcher<UDisksReformatResult>::finished, this, [this, watcher, volume, oldKey] {
        const UDisksReformatResult formatted = watcher->result();
        watcher->deleteLater();
        reformatting_ = false;
        if (closing_) {
            return;
        }
        if (!formatted.ok) {
            qWarning() << "SYNC reformat failed" << volume.devicePath << formatted.error;
            QMessageBox::warning(this, QStringLiteral("Reformat and Resync"), formatted.error);
            invalidateDevices();
            devicesChanged();
            return;
        }
        const QString newKey = formatted.volumeKey.isEmpty() ? oldKey : formatted.volumeKey;
        if (db_.hasDevice(oldKey) && oldKey != newKey) {
            if (!db_.rekeyDevice(oldKey, newKey)) {
                const QString error = QStringLiteral("The drive was reformatted, but LMP could not keep its sync settings.");
                qWarning() << "SYNC reformat failed" << error;
                QMessageBox::warning(this, QStringLiteral("Reformat and Resync"), error);
            } else {
                qInfo() << "SYNC reformat settings reassociated" << oldKey << newKey;
            }
        }
        autoSynced_.remove(oldKey);
        syncReports_.remove(oldKey);
        invalidateDevices();
        refreshDevices();
        setStatus(QStringLiteral("Drive reformatted. Starting full resync…"));
        QTimer::singleShot(800, this, [this, formatted, newKey] {
            if (closing_) {
                return;
            }
            VolumeInfo mounted;
            for (const VolumeInfo &candidate : probedVolumes_ + manualVolumes_) {
                if (candidate.volumeKey == newKey || candidate.devicePath == formatted.devicePath
                    || (!formatted.mountPoint.isEmpty() && candidate.mountPoint == formatted.mountPoint)) {
                    mounted = candidate;
                    break;
                }
            }
            if (mounted.volumeKey.isEmpty()) {
                invalidateDevices();
                for (const VolumeInfo &candidate : probeVolumes()) {
                    if (candidate.devicePath == formatted.devicePath
                        || (!formatted.mountPoint.isEmpty() && candidate.mountPoint == formatted.mountPoint)) {
                        mounted = candidate;
                        break;
                    }
                }
            }
            if (mounted.volumeKey.isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("Reformat and Resync"),
                                     QStringLiteral("The drive was reformatted, but LMP could not find it to start the resync. Reconnect the drive and start sync."));
                devicesChanged();
                return;
            }
            if (mounted.volumeKey != newKey && db_.hasDevice(newKey)) {
                db_.rekeyDevice(newKey, mounted.volumeKey);
            } else if (mounted.volumeKey != newKey && db_.hasDevice(formatted.volumeKey)) {
                db_.rekeyDevice(formatted.volumeKey, mounted.volumeKey);
            }
            const int index = deviceCombo_->findData(mounted.volumeKey);
            if (index >= 0) {
                deviceCombo_->setCurrentIndex(index);
            }
            rememberDevice(mounted);
            DeviceRecord device = db_.device(mounted.volumeKey);
            if (!device.syncEntireLibrary && db_.devicePlaylists(mounted.volumeKey).isEmpty()
                && db_.deviceSyncFolders(mounted.volumeKey).isEmpty()) {
                device.syncEntireLibrary = true;
                db_.saveDevice(device);
            }
            qInfo() << "SYNC reformat starting full resync" << mounted.mountPoint << mounted.volumeKey;
            startSync({}, true, true);
        });
    });
    watcher->setFuture(QtConcurrent::run([volume] { return reformatUsbVolume(volume); }));
}

void MainWindow::rebuildSyncManifest(bool force)
{
    const auto volume = currentVolume();
    const QString key = volume.volumeKey;
    const QString root = volume.mountPoint;
    if (root.isEmpty() || syncJobs_.contains(key)) return;
    if (QMessageBox::question(this, QStringLiteral("Rebuild Sync Manifest"),
        force ? QStringLiteral("Reconstruct a fresh sync manifest from this device's files and replace its old manifest? "
                               "This rebuild only writes the manifest.")
              : QStringLiteral("Rebuild the relationship from the backup and music that matches this library? "
                               "The next sync can manage the recovered tracks."),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    startManifestRebuild(volume, {}, force);
}

void MainWindow::recalculateDeviceAudioMetadata()
{
    if (closing_ || ejecting_) return;
    const auto volume = currentVolume();
    const QString key = volume.volumeKey;
    const QString root = QDir(volume.mountPoint).canonicalPath();
    if (volume.mountPoint.isEmpty() || root.isEmpty() || key.isEmpty() ||
        syncJobs_.contains(key) || syncJobs_.size() >= 2) return;
    if (QMessageBox::question(this, QStringLiteral("Recalculate Audio Metadata"),
        QStringLiteral("Update peak and RMS tags on managed MP3 files on this device? Audio will not be re-encoded."),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    if (syncJobs_.contains(key) || syncJobs_.size() >= 2) return;
    auto job = std::make_shared<DeviceSyncJob>();
    job->root = root;
    job->parentDevice = volume.parentDevice;
    for (const auto &other : syncJobs_)
        if (syncTargetsOverlap(other->root, root)) return;
    job->phase = QStringLiteral("Reading audio metadata manifest…");
    job->percent = -1;
    job->watcher = new QFutureWatcher<SyncReport>(this);
    syncJobs_.insert(key, job);
    syncReports_.remove(key);
    manifestRebuildReports_.remove(key);
    refreshSyncActivity();
    connect(job->watcher, &QFutureWatcher<SyncReport>::finished, this, [this, job, key] {
        const auto report = job->watcher->result();
        job->watcher->deleteLater();
        syncJobs_.remove(key);
        if (closing_) return;
        if (currentVolume().volumeKey == key) refreshSyncActivity();
        const QString summary = QStringLiteral("Updated: %1; errors: %2; skipped: %3%4")
            .arg(report.copied).arg(report.errors).arg(report.skipped)
            .arg(report.cancelled ? QStringLiteral(" — cancelled") : QString());
        QMessageBox::information(this, QStringLiteral("Audio metadata"), report.fatalError.isEmpty()
            ? summary : report.fatalError);
    });
    const QPointer<MainWindow> self(this);
    job->watcher->setFuture(QtConcurrent::run([job, root, key, self, volume] {
        SyncReport report;
        auto loaded = readManifest(root);
        if (!loaded.error.isEmpty() || !loaded.exists) {
            report.fatalError = loaded.error.isEmpty() ? QStringLiteral("A valid sync manifest is required.") : loaded.error;
            return report;
        }
        QSet<QString> seen;
        int done = 0;
        const int total = int(loaded.manifest.tracks.size());
        QElapsedTimer elapsed;
        elapsed.start();
        auto progress = [&](const QString &item) {
            const auto phase = QStringLiteral("Audio metadata: %1/%2 — updated %3, errors %4, skipped %5 — %6 tracks/min")
                .arg(done).arg(total).arg(report.copied).arg(report.errors).arg(report.skipped)
                .arg(elapsed.elapsed() > 0 ? 60000LL * done / elapsed.elapsed() : 0);
            if (self) QMetaObject::invokeMethod(self.data(), [self, job, key, done, total, phase, item] {
                if (!self || self->syncJobs_.value(key) != job) return;
                job->percent = total ? int(100LL * done / total) : 100;
                job->phase = phase;
                job->currentItem = item;
                if (self->currentVolume().volumeKey == key) self->refreshSyncActivity();
            }, Qt::QueuedConnection);
        };
        for (auto &track : loaded.manifest.tracks) {
            if (job->cancel.load()) { report.cancelled = true; break; }
            progress(QFileInfo(track.relativePath).fileName());
            QString error;
            const QString path = resolvedDevicePath(root, track.relativePath, &error);
            if (path.isEmpty()) {
                ++report.errors;
            } else if (QFileInfo(path).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) != 0 || seen.contains(path)) {
                ++report.skipped;
            } else {
                seen.insert(path);
                if (!deviceCurrent(volume)) { report.fatalError = QStringLiteral("Device changed."); return report; }
                if (recalculateAudioMetadata(path, &job->cancel, &error)) {
                    track.destinationBytes = QFileInfo(path).size();
                    ++report.copied;
                }
                else if (!job->cancel.load()) ++report.errors;
            }
            if (!error.isEmpty() && !job->cancel.load())
                qWarning() << "Audio metadata:" << track.relativePath << error;
            if (job->cancel.load()) break;
            ++done;
            progress(QFileInfo(track.relativePath).fileName());
        }
        if (report.copied && deviceCurrent(volume)) {
            const auto name = QFile::exists(QDir(root).filePath(QStringLiteral(".LMPSync.xml")))
                ? QStringLiteral(".LMPSync.xml") : QStringLiteral("WMPInfo.xml");
            if (!writeManifest(root, loaded.manifest, &report.fatalError, name)) ++report.errors;
        }
        report.cancelled = job->cancel.load();
        return report;
    }));
}

void MainWindow::startManifestRebuild(const VolumeInfo &volume,
                                      std::function<void(const ManifestLoad &)> retry, bool force)
{
    if (closing_ || ejecting_) return;
    const QString key = volume.volumeKey;
    const QString root = volume.mountPoint;
    if (root.isEmpty() || syncJobs_.contains(key)) return;
    auto job = std::make_shared<DeviceSyncJob>();
    job->root = QDir(root).canonicalPath();
    job->parentDevice = volume.parentDevice;
    for (const auto &other : syncJobs_) if (syncTargetsOverlap(other->root, job->root)) return;
    job->watcher = new QFutureWatcher<SyncReport>(this);
    job->rebuilding = true;
    job->phase = force ? QStringLiteral("Rebuilding sync manifest from device files…")
                       : QStringLiteral("Rebuilding sync manifest — reading backup");
    job->percent = 0;
    syncJobs_.insert(key, job);
    syncReports_.remove(key);
    manifestRebuildReports_.remove(key);
    if (currentVolume().volumeKey == key) refreshSyncActivity();
    auto recovered = std::make_shared<ManifestLoad>();
    DeviceRecord device = db_.device(key);
    device.volumeKey = key;
    device.mountHint = root;
    if (device.displayName.isEmpty()) device.displayName = volume.label;
    if (device.partnershipId.isEmpty()) device.partnershipId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    connect(job->watcher, &QFutureWatcher<SyncReport>::finished, this, [this, job, key, retry, recovered] {
        const auto result = job->watcher->result();
        job->watcher->deleteLater();
        syncJobs_.remove(key);
        if (closing_) return;
        if (result.fatalError.isEmpty() && !result.cancelled) {
            auto updated = db_.device(key);
            updated.volumeKey = key;
            updated.mountHint = job->root;
            if (updated.displayName.isEmpty()) updated.displayName = recovered->manifest.deviceName;
            updated.partnershipId = result.partnershipId;
            db_.saveDevice(updated);
            if (retry) {
                retry(*recovered);
                return;
            }
        }
        manifestRebuildReports_.insert(key, result);
        if (currentVolume().volumeKey == key) {
            refreshSyncActivity();
            showManifestRebuildResult(result);
            updateSpaceLabel();
            if (!result.cancelled && result.fatalError.isEmpty() && mode_ == ViewMode::Device) loadDeviceTracks();
        }
    });
    const QString databasePath = libraryDatabasePath();
    const QPointer<MainWindow> self(this);
    job->watcher->setFuture(QtConcurrent::run([self, job, key, root, device, databasePath, recovered, force, volume] {
        int lastPercent = 0;
        QElapsedTimer progressThrottle;
        progressThrottle.start();
        auto progress = [&](int percent, const QString &phase, bool immediate = false) {
            if (!self || job->cancel.load() || percent < lastPercent) return;
            if (!immediate && percent == lastPercent && progressThrottle.elapsed() < 300) return;
            lastPercent = percent;
            progressThrottle.restart();
            QMetaObject::invokeMethod(self.data(), [self, job, key, percent, phase] {
                if (!self || self->syncJobs_.value(key) != job || job->cancel.load()) return;
                job->percent = percent;
                job->phase = QStringLiteral("Rebuilding sync manifest — %1").arg(phase);
                if (self->currentVolume().volumeKey == key) self->refreshSyncActivity();
            }, Qt::QueuedConnection);
        };
        SyncReport report;
        Database workerDb;
        if (!workerDb.open(databasePath, &report.fatalError)) return report;
        const QStorageInfo mounted(root);
        if (mounted.isReadOnly()) {
            report.fatalError = QStringLiteral("The device is mounted read-only at %1. LMP needs write access to save the rebuilt manifest.").arg(root);
            return report;
        }
        if (mounted.bytesAvailable() == 0) {
            report.fatalError = QStringLiteral("The device is full. Free some space on %1 before rebuilding the manifest.").arg(root);
            return report;
        }
        const QString stamp = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString hidden = QStringLiteral(".LMPSync.xml");
        const QString visible = QStringLiteral("WMPInfo.xml");
        const QDir localBackups(QDir(dataDirectory()).filePath(QStringLiteral("manifest-backups/") + stamp));
        QStringList localCopies;
        if (!force) {
            progress(2, QStringLiteral("Backing up the old manifest"));
            for (const auto &name : {hidden, visible}) {
                if (job->cancel.load()) { report.cancelled = true; return report; }
                const QFileInfo source(QDir(root).filePath(name));
                if (!source.exists() && !source.isSymLink()) continue;
                const QString path = resolvedDevicePath(root, name, &report.fatalError);
                if (path.isEmpty()) return report;
                const QString localPath = localBackups.filePath(name);
                if (!deviceCurrent(volume)) { report.fatalError = QStringLiteral("Device changed."); return report; }
                const QString backupPath = backupManifestFile(path, path + QStringLiteral(".rebuild-") + stamp,
                                                              localPath, &report.fatalError);
                if (backupPath.isEmpty()) return report;
                if (backupPath == localPath) localCopies.append(localPath);
            }
        }
        const auto loaded = force ? ManifestLoad{} : readManifest(root);
        SyncOptions options;
        options.compressionKbps = device.compressionKbps;
        options.vehicle = vehicleProfileFromDevice(device);
        QHash<QString, QByteArray> artworkCache;
        auto *artwork = options.vehicle.enabled && options.vehicle.skipArtwork ? nullptr : &artworkCache;
        progress(5, QStringLiteral("Reading selected music"));
        auto library = collectSavedSyncTracks(workerDb, device.volumeKey, artwork, &job->cancel);
        QSet<QString> known;
        for (const auto &track : library) known.insert(track.libraryKey);
        const auto tracks = workerDb.allTracks();
        for (qsizetype i = 0; i < tracks.size(); ++i) {
            if (job->cancel.load()) break;
            progress(6 + int(14 * i / tracks.size()), QStringLiteral("Checking library music"));
            const auto &track = tracks.at(i);
            if (!known.contains(track.path) && syncSourceIsMusic(track.path)) library.append(toMeta(track, artwork));
        }
        Manifest manifest = reconstructManifest(root, library, loaded.manifest, &job->cancel, options,
            [&](int percent, const QString &phase) { progress(percent, phase); });
        if (job->cancel.load()) { report.cancelled = true; return report; }
        if (manifest.partnershipId.isEmpty()) manifest.partnershipId = device.partnershipId;
        manifest.deviceName = device.displayName;
        const QDir deviceDirectory(root);
        const bool useHidden = QFile::exists(deviceDirectory.filePath(hidden))
            || (!(force && QFile::exists(deviceDirectory.filePath(visible))) && device.vehicleEnabled && device.vehicleHideRelationship);
        const QString name = useHidden ? hidden : visible;
        if (job->cancel.load()) { report.cancelled = true; return report; }
        progress(99, QStringLiteral("Saving the rebuilt manifest"));
        while (true) {
            if (job->cancel.load()) { report.cancelled = true; return report; }
            const QStorageInfo current(root);
            if (!deviceCurrent(volume) || !QFileInfo(root).isDir() || current.device() != mounted.device() || current.rootPath() != mounted.rootPath()) {
                report.fatalError = QStringLiteral("The sync device was disconnected. Reconnect it and rebuild again.");
                return report;
            }
            if (writeManifest(root, manifest, &report.fatalError, name, !force)) break;
            const QString manifestPath = QDir(root).filePath(name);
            const QFileInfo target(manifestPath);
            const QFileInfo marker(QDir(root).filePath(QStringLiteral(".LMPSync.pending")));
            if (!force || current.isReadOnly() || current.bytesAvailable() == 0
                || !QFileInfo(root).isWritable() || target.isDir() || target.isSymLink()
                || marker.isDir()) {
                report.fatalError = QStringLiteral("Could not save the rebuilt manifest on %1. %2").arg(root, report.fatalError);
                if (!localCopies.isEmpty()) {
                    report.fatalError += QStringLiteral("\nOriginal manifest backed up locally to %1.").arg(localBackups.path());
                }
                return report;
            }
            progress(99, QStringLiteral("Retrying manifest save — %1").arg(report.fatalError), true);
            for (int step = 0; step < 20 && !job->cancel.load(); ++step) QThread::msleep(250);
        }
        report.fatalError.clear();
        if (!localCopies.isEmpty())
            report.notices.append(QStringLiteral("Original manifest backed up locally to %1.").arg(localBackups.path()));
        recovered->manifest = manifest;
        recovered->exists = true;
        report.partnershipId = manifest.partnershipId;
        for (const auto &track : manifest.tracks)
            if (!track.libraryKey.startsWith(QLatin1String("lmp:art:"))) ++report.unchanged;
        return report;
    }));
}

void MainWindow::cancelSync()
{
    qInfo() << "SYNC cancel requested" << currentVolume().mountPoint;
    const auto job = syncJobs_.value(currentVolume().volumeKey);
    if (job) {
        job->cancel.store(true);
        refreshSyncActivity();
    }
}

void MainWindow::ejectDevice()
{
    const VolumeInfo volume = currentVolume();
    const QString root = QDir(volume.mountPoint).canonicalPath();
    for (const auto &job : syncJobs_) {
        if (!syncTargetsOverlap(job->root, root) && (volume.parentDevice.isEmpty() || volume.parentDevice != job->parentDevice)) continue;
        QMessageBox::information(this, QStringLiteral("Eject"), QStringLiteral("Wait for synchronization or manifest recovery to finish on this drive."));
        return;
    }
    if (closing_ || ejecting_ || volume.devicePath.isEmpty() || !deviceCurrent(volume)) {
        devicesChanged();
        return;
    }
    ejecting_ = true;
    if (browseCancel_) browseCancel_->store(true);
    if (queuePos_ >= 0 && queuePos_ < order_.size()
        && syncTargetsOverlap(root, QFileInfo(queue_.at(order_.at(queuePos_)).path).canonicalFilePath()))
        player_->stop();
    setStatus(QStringLiteral("Releasing device resources…"));
    attemptEject(volume, false);
}

void MainWindow::attemptEject(VolumeInfo volume, bool force)
{
    if (closing_) { ejecting_ = false; return; }
    if (activeBrowsers_) {
        QTimer::singleShot(50, this, [this, volume, force] { attemptEject(volume, force); });
        return;
    }
    const auto partitions = probedVolumes_;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, volume, force] {
        const auto error = watcher->result();
        watcher->deleteLater();
        if (!closing_ && canOfferForceUnmount(error, force, !syncJobs_.isEmpty())
            && QMessageBox::question(this, QStringLiteral("Device busy"),
                QStringLiteral("%1\nClose programs using the drive. Force unmount can lose unsaved data. Continue?").arg(error),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
            attemptEject(volume, true);
            return;
        }
        ejecting_ = false;
        devicesChanged();
        if (closing_) return;
        if (error.isEmpty()) setStatus(QStringLiteral("Device unmounted successfully"));
        else QMessageBox::warning(this, QStringLiteral("Eject"), error);
    });
    watcher->setFuture(QtConcurrent::run([volume, partitions, force]() -> QString {
        const auto changed = QStringLiteral("Drive removed or replaced. Refresh device status.");
        if (!deviceCurrent(volume)) return changed;
        for (const auto &part : partitions) {
            if (part.volumeKey != volume.volumeKey &&
                (volume.parentDevice.isEmpty() || part.parentDevice != volume.parentDevice)) continue;
            if (!deviceCurrent(part)) return changed;
            if (!readManifest(part.mountPoint).error.isEmpty())
                return QStringLiteral("Rebuild the sync manifest for %1 before ejecting.").arg(part.label);
        }
        const auto parent = QFile::encodeName(volume.parentDevice);
        struct stat original {};
        if (!parent.isEmpty() && ::stat(parent.constData(), &original)) return changed;
        auto run = [](const QStringList &args) -> QString {
            QProcess process;
            process.start(QStringLiteral("udisksctl"), args);
            if (!process.waitForStarted(3000) || !process.waitForFinished(30000)) {
                process.kill();
                process.waitForFinished(1000);
                return QStringLiteral("UDisks2 did not respond. Check the mount before unplugging.");
            }
            if (process.exitStatus() == QProcess::NormalExit && !process.exitCode()) return {};
            return QStringLiteral("UDisks2 failed. %1").arg(QString::fromUtf8(process.readAllStandardError()));
        };
        QStringList args{QStringLiteral("unmount"), QStringLiteral("-b"), volume.devicePath};
        if (force) args.append(QStringLiteral("--force"));
        if (!deviceCurrent(volume) || !flushDevice(volume.mountPoint, volume.mountId) || !deviceCurrent(volume))
            return QStringLiteral("Device changed or pending writes could not be flushed.");
        const auto error = run(args);
        if (!error.isEmpty()) return error;
        for (const auto &storage : QStorageInfo::mountedVolumes()) {
            const auto device = QString::fromLocal8Bit(storage.device());
            if (device == volume.devicePath || device == volume.parentDevice)
                return QStringLiteral("Drive still mounted. Do not unplug.");
            for (const auto &part : partitions)
                if (!parent.isEmpty() && part.parentDevice == volume.parentDevice && device == part.devicePath)
                    return QStringLiteral("Another partition is mounted. Do not unplug.");
        }
        if (parent.isEmpty()) return {};
        struct stat now {};
        if (::stat(parent.constData(), &now) || now.st_ino != original.st_ino || now.st_rdev != original.st_rdev)
            return changed;
        const auto power = run({QStringLiteral("power-off"), QStringLiteral("-b"), volume.parentDevice});
        return power.isEmpty() ? QString() : QStringLiteral("Unmounted, but power off failed. %1").arg(power);
    }));
}

void MainWindow::refreshSyncActivity()
{
    const auto key = currentVolume().volumeKey;
    const auto job = syncJobs_.value(key);
    syncStart_->setEnabled(!key.isEmpty() && !job && syncJobs_.size() < 2);
    syncCancelButton_->setEnabled(job && !job->cancel.load());
    if (!job && (syncReports_.contains(key) || manifestRebuildReports_.contains(key))) return;
    syncProgress_->setStyleSheet(QString());
    const bool busy = job && job->percent < 0;
    syncProgress_->setRange(0, busy ? 0 : 100);
    syncProgress_->setValue(job ? qMax(0, job->percent) : 0);
    syncProgress_->setFormat(job ? QStringLiteral("%p%") : QStringLiteral("Ready"));
    QString activity;
    if (job) {
        activity = job->cancel.load()
            ? (job->rebuilding ? QStringLiteral("Cancelling manifest rebuild…") : QStringLiteral("Cancelling sync…"))
            : job->phase;
        if (!job->cancel.load() && !job->currentItem.isEmpty())
            activity += QStringLiteral(" — %1").arg(job->currentItem);
    }
    syncActivity_->setText(activity);
    syncActivity_->setVisible(!activity.isEmpty());
}

void MainWindow::showManifestRebuildResult(const SyncReport &report)
{
    syncProgress_->setStyleSheet(QString());
    syncProgress_->setRange(0, 100);
    syncProgress_->setValue(!report.cancelled && report.fatalError.isEmpty() ? 100 : 0);
    syncProgress_->setFormat(report.cancelled ? QStringLiteral("Manifest rebuild cancelled")
        : report.fatalError.isEmpty() ? QStringLiteral("Manifest rebuilt — %p%") : QStringLiteral("Manifest rebuild failed"));
    syncActivity_->setText(report.fatalError.isEmpty()
        ? (report.cancelled ? QString() : QStringLiteral("Matched %1 music files. Ready to sync.").arg(report.unchanged))
        : report.fatalError);
    if (!report.notices.isEmpty())
        syncActivity_->setText(syncActivity_->text() + QLatin1Char('\n') + report.notices.join(QLatin1Char('\n')));
    syncActivity_->setVisible(!syncActivity_->text().isEmpty());
}

void MainWindow::onDeviceCombo(int)
{
    loadPlaylistsIntoSyncList();
    refreshSyncActivity();
    const auto key = currentVolume().volumeKey;
    if (!syncJobs_.contains(key) && syncReports_.contains(key)) showSyncReport(syncReports_.value(key), false);
    if (!syncJobs_.contains(key) && manifestRebuildReports_.contains(key))
        showManifestRebuildResult(manifestRebuildReports_.value(key));
    updateSpaceLabel();
    if (mode_ == ViewMode::Device) {
        loadDeviceTracks();
        reloadTracks();
    }
}

void MainWindow::movePlaylistItemUp()
{
    movePlaylistBy(-1);
}

void MainWindow::movePlaylistItemDown()
{
    movePlaylistBy(1);
}

void MainWindow::removeSelectedPlaylistItems()
{
    if (mode_ != ViewMode::Playlist) {
        return;
    }
    const QModelIndexList rows = tracks_->selectionModel()->selectedRows();
    QList<qint64> itemIds;
    for (const QModelIndex &index : rows) {
        QTableWidgetItem *item = tracks_->item(index.row(), 0);
        if (item) {
            itemIds.append(item->data(Qt::UserRole + 1).toLongLong());
        }
    }
    for (qint64 id : itemIds) {
        if (id > 0) {
            db_.removePlaylistItem(id);
        }
    }
    savePlaylistFile(playlistId_);
    reloadTracks();
}

void MainWindow::removeFromLibrary()
{
    const QList<qint64> ids = selectedTrackIds();
    if (ids.isEmpty()) {
        return;
    }
    for (qint64 id : ids) {
        db_.removeTrack(id);
    }
    rebuildLibraryTree();
    setStatus(QStringLiteral("Removed from the library. Files on this computer were not changed."));
}

void MainWindow::showInFolder()
{
    const QList<qint64> ids = selectedTrackIds();
    if (ids.isEmpty()) {
        return;
    }
    const TrackRecord track = db_.track(ids.first());
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(track.path).absolutePath()));
}

void MainWindow::applyStreamSettings()
{
    if (!stream_ || !streamToggle_) {
        return;
    }
    stream_->setFriendlyName(preferences_.streamName);
    if (preferences_.streamUuid.isEmpty()) {
        preferences_.streamUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    stream_->setUuid(preferences_.streamUuid);
    StreamPolicy policy;
    policy.allowAllLocal = preferences_.streamAllowAllLocal;
    policy.allowed = preferences_.streamAllowed;
    policy.denied = preferences_.streamDenied;
    stream_->setPolicy(policy);
    stream_->setMediaFolders(resolveMediaFolder(preferences_.picturesFolder, true),
                             resolveMediaFolder(preferences_.videosFolder, false),
                             preferences_.videoIncludeSubfolders);
    streamToggle_->blockSignals(true);
    streamToggle_->setChecked(preferences_.streamEnabled);
    streamToggle_->blockSignals(false);
    if (preferences_.streamEnabled) {
        stream_->start(static_cast<quint16>(preferences_.streamPort));
    } else if (stream_->isRunning()) {
        stream_->stop();
    }
}

void MainWindow::toggleStreaming(bool on)
{
    if (!stream_) {
        return;
    }
    preferences_.streamEnabled = on;
    if (on) {
        if (!stream_->start(static_cast<quint16>(preferences_.streamPort))) {
            streamToggle_->blockSignals(true);
            streamToggle_->setChecked(false);
            streamToggle_->blockSignals(false);
            preferences_.streamEnabled = false;
        }
    } else {
        stream_->stop();
        setStatus(QStringLiteral("Media streaming is off."));
    }
}

void MainWindow::configureStreamName()
{
    if (!stream_) {
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Server name"),
                                               QStringLiteral("Name shown to TVs on the network"),
                                               QLineEdit::Normal, stream_->friendlyName(), &ok);
    if (!ok) {
        return;
    }
    stream_->setFriendlyName(name);
    preferences_.streamName = stream_->friendlyName();
    saveSettings();
    if (stream_->isRunning()) {
        stream_->start(static_cast<quint16>(preferences_.streamPort));
    }
}

void MainWindow::configureStreamAccess()
{
    if (!stream_) {
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Allowed devices"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *allowAll = new QCheckBox(QStringLiteral("Allow all devices on the local network"), &dialog);
    allowAll->setChecked(stream_->policy().allowAllLocal);
    layout->addWidget(allowAll);
    layout->addWidget(new QLabel(QStringLiteral("Extra allowed addresses, one per line"), &dialog));
    auto *allowed = new QPlainTextEdit(stream_->policy().allowed.join(QLatin1Char('\n')), &dialog);
    layout->addWidget(allowed);
    layout->addWidget(new QLabel(QStringLiteral("Blocked addresses, one per line"), &dialog));
    auto *denied = new QPlainTextEdit(stream_->policy().denied.join(QLatin1Char('\n')), &dialog);
    layout->addWidget(denied);
    auto *buttons = new QHBoxLayout;
    auto *ok = new QPushButton(QStringLiteral("OK"), &dialog);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), &dialog);
    buttons->addStretch(1);
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    StreamPolicy policy;
    policy.allowAllLocal = allowAll->isChecked();
    policy.allowed = allowed->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    policy.denied = denied->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &entry : policy.allowed) {
        entry = entry.trimmed();
    }
    for (QString &entry : policy.denied) {
        entry = entry.trimmed();
    }
    policy.allowed.removeAll(QString());
    policy.denied.removeAll(QString());
    stream_->setPolicy(policy);
    preferences_.streamAllowAllLocal = policy.allowAllLocal;
    preferences_.streamAllowed = policy.allowed;
    preferences_.streamDenied = policy.denied;
    saveSettings();
}

void MainWindow::lookupCd()
{
    if (!ripDevice_ || ripDevice_->currentText().startsWith(QLatin1String("No CD"))) {
        setStatus(QStringLiteral("No audio CD drive was found. Install cdparanoia and insert a disc."));
        return;
    }
    const QString device = ripDevice_->currentText();
    setStatus(QStringLiteral("Reading the CD in %1...").arg(device));
    QString error;
    const CdToc toc = readCdToc(device, &error);
    if (!toc.valid()) {
        setStatus(error.isEmpty() ? QStringLiteral("Could not read the CD.") : error);
        return;
    }
    QList<CdTrack> tracks = toc.tracks;
    if (preferences_.onlineArtLookup) {
        QString lookupError;
        const QList<CdTrack> meta = lookupDiscOnline(toc, &lookupError);
        for (int i = 0; i < tracks.size() && i < meta.size(); ++i) {
            tracks[i].title = meta.at(i).title;
            tracks[i].artist = meta.at(i).artist;
            tracks[i].album = meta.at(i).album;
            tracks[i].albumArtist = meta.at(i).albumArtist;
            tracks[i].year = meta.at(i).year;
        }
        if (meta.isEmpty() && !lookupError.isEmpty()) {
            setStatus(lookupError);
        }
    }
    ripTable_->setRowCount(tracks.size());
    for (int row = 0; row < tracks.size(); ++row) {
        const CdTrack &track = tracks.at(row);
        auto *number = new QTableWidgetItem(QString::number(track.number));
        number->setData(Qt::UserRole, track.number);
        number->setFlags(number->flags() & ~Qt::ItemIsEditable);
        ripTable_->setItem(row, 0, number);
        ripTable_->setItem(row, 1, new QTableWidgetItem(track.title.isEmpty() ? QStringLiteral("Track %1").arg(track.number) : track.title));
        ripTable_->setItem(row, 2, new QTableWidgetItem(track.artist));
        ripTable_->setItem(row, 3, new QTableWidgetItem(track.album));
        ripTable_->item(row, 3)->setData(Qt::UserRole, track.albumArtist);
        ripTable_->item(row, 3)->setData(Qt::UserRole + 1, track.year);
    }
    filterSideLists();
    setStatus(QStringLiteral("CD has %1 tracks. Edit the names, then Rip CD.").arg(tracks.size()));
}

void MainWindow::startRip()
{
    if (!ripTable_ || ripTable_->rowCount() == 0 || !ripDevice_) {
        setStatus(QStringLiteral("Read a CD before ripping."));
        return;
    }
    QString folder = preferences_.ripFolder;
    if (folder.isEmpty()) {
        folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Rip folder"));
        if (folder.isEmpty()) {
            return;
        }
        preferences_.ripFolder = folder;
    }
    QList<CdTrack> tracks;
    for (int row = 0; row < ripTable_->rowCount(); ++row) {
        CdTrack track;
        track.number = ripTable_->item(row, 0)->data(Qt::UserRole).toInt();
        track.title = ripTable_->item(row, 1)->text();
        track.artist = ripTable_->item(row, 2)->text();
        track.album = ripTable_->item(row, 3)->text();
        track.albumArtist = ripTable_->item(row, 3)->data(Qt::UserRole).toString();
        track.year = ripTable_->item(row, 3)->data(Qt::UserRole + 1).toInt();
        if (track.albumArtist.isEmpty()) {
            track.albumArtist = track.artist;
        }
        tracks.append(track);
    }
    const QString device = ripDevice_->currentText();
    const Settings settings = preferences_;
    setStatus(QStringLiteral("Ripping %1 tracks...").arg(tracks.size()));
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher, settings] {
        const QStringList messages = watcher->result();
        watcher->deleteLater();
        int added = 0;
        if (settings.ripAddToLibrary && !settings.ripFolder.isEmpty()) {
            const qint64 folderId = db_.addFolder(settings.ripFolder);
            for (const QString &message : messages) {
                if (!message.startsWith(QLatin1Char('/'))) {
                    continue;
                }
                TrackRecord record;
                record.folderId = folderId;
                record.path = message;
                record.title = QFileInfo(message).completeBaseName();
                db_.upsertTrack(record);
                ++added;
            }
            if (settings.ripFetchArt && preferences_.onlineArtLookup && covers_) {
                covers_->updateMissing();
            }
            rebuildLibraryTree();
        }
        setStatus(messages.isEmpty() ? QStringLiteral("Rip finished.") : messages.last());
        Q_UNUSED(added);
    });
    watcher->setFuture(QtConcurrent::run([device, tracks, settings] {
        QStringList messages;
        for (const CdTrack &track : tracks) {
            const RipResult result = ripCdTrack(device, track, settings.ripFolder, settings.ripPattern, settings.ripFormat,
                                                settings.ripQuality);
            messages.append(result.ok ? result.outputPath : result.message);
        }
        if (settings.ripEject) {
            QProcess::startDetached(QStringLiteral("eject"), {device});
        }
        return messages;
    }));
}

void MainWindow::refreshPlayTo()
{
    if (!playToMenu_ || !stream_) {
        return;
    }
    playToMenu_->clear();
    qint64 trackId = 0;
    if (queuePos_ >= 0 && queuePos_ < order_.size()) {
        trackId = queue_.at(order_.at(queuePos_)).trackId;
    }
    if (trackId <= 0 && !selectedTrackIds().isEmpty()) {
        trackId = selectedTrackIds().first();
    }
    const QVector<DlnaRenderer> renderers = stream_->renderers();
    if (!stream_->isRunning()) {
        playToMenu_->addAction(QStringLiteral("Turn on media streaming first"))->setEnabled(false);
        return;
    }
    if (renderers.isEmpty()) {
        playToMenu_->addAction(QStringLiteral("Searching for TVs…"))->setEnabled(false);
        return;
    }
    const QString video = playingVideo_ ? videoPath_ : QString();
    for (const DlnaRenderer &renderer : renderers) {
        if (video.isEmpty() ? !renderer.audio : !renderer.video) continue;
        playToMenu_->addAction(renderer.name, this, [this, renderer, trackId, video] {
            if (video.isEmpty()) stream_->playTo(renderer, trackId);
            else stream_->playVideoTo(renderer, video);
        });
    }
}

QPixmap MainWindow::documentationShot(const QString &view)
{
    const QByteArray sampleDir = qgetenv("LMP_SAMPLE_DIR");
    if (!sampleDir.isEmpty()) {
        const QString root = QFileInfo(QString::fromLocal8Bit(sampleDir)).absoluteFilePath();
        const qint64 folderId = db_.addFolder(root);
        const ScanResult scanned = scanTree(root, nullptr, {});
        QList<TrackRecord> records;
        for (const ScannedTrack &item : scanned.tracks) {
            TrackRecord record;
            record.folderId = folderId;
            record.path = item.path;
            record.title = item.tags.title;
            record.artist = item.tags.artist;
            record.albumArtist = item.tags.albumArtist;
            record.album = item.tags.album;
            record.genre = item.tags.genre;
            record.year = item.tags.year;
            record.trackNumber = item.tags.trackNumber;
            record.discNumber = item.tags.discNumber;
            record.durationMs = item.tags.durationMs;
            record.bitrate = item.tags.bitrate;
            record.sizeBytes = item.sizeBytes;
            record.mtimeSecs = item.mtimeSecs;
            records.append(record);
        }
        if (folderId > 0) {
            db_.syncFolder(folderId, records);
        }
        rebuildLibraryTree();
    }
    if (view == QLatin1String("now-playing")) {
        showNowPlaying();
        if (nowPlaying_) {
            nowPlaying_->setVideoMode(false);
            nowPlaying_->setStyle(NowPlayingView::Style::BarsAndWaves);
            nowPlaying_->setTrack(QStringLiteral("So What"), QStringLiteral("Miles Davis"));
            QVector<float> bands;
            for (int i = 0; i < 64; ++i) {
                bands.append(-12.f - static_cast<float>(i % 9) * 5.f);
            }
            nowPlaying_->setMagnitudes(bands);
        }
        header_->setText(QStringLiteral("Miles Davis — So What"));
        for (int i = 0; i < 6; ++i) {
            QApplication::processEvents();
            QThread::msleep(40);
        }
        return grab();
    }
    if (view == QLatin1String("sync")) {
        if (auto *tabs = findChild<QTabWidget *>(QStringLiteral("sideTabs"))) {
            tabs->setCurrentIndex(2);
        }
        header_->setText(QStringLiteral("Sync"));
        showLibrary();
        QApplication::processEvents();
        return grab();
    }
    if (view == QLatin1String("options")) {
        QStringList folders;
        for (const Database::Folder &folder : db_.folders()) {
            folders.append(folder.path);
        }
        OptionsDialog dialog(preferences_, folders, this);
        dialog.show();
        QApplication::processEvents();
        const QPixmap shot = dialog.grab();
        dialog.close();
        return shot;
    }
    showLibrary();
    QApplication::processEvents();
    return grab();
}

void MainWindow::about()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("About Linux Media Player"));
    const qreal dpr = qMax(1.0, dialog.devicePixelRatioF());
    constexpr int logical = 112;
    const QPixmap source(QStringLiteral(":/brand/lmp-icon.png"));
    QPixmap mark = source.scaled(qRound(logical * dpr), qRound(logical * dpr), Qt::KeepAspectRatio,
                                 Qt::SmoothTransformation);
    mark.setDevicePixelRatio(dpr);
    auto *icon = new QLabel(&dialog);
    icon->setFixedSize(logical, logical);
    icon->setAlignment(Qt::AlignCenter);
    icon->setPixmap(mark);
    QString version = QCoreApplication::applicationVersion();
    if (version.isEmpty()) {
        version = QStringLiteral(LMP_VERSION);
    }
    auto *text = new QLabel(QStringLiteral("Linux Media Player %1\n\nA Windows Media Player style music player from Zwiegnet "
                                           "for AlmaLinux / Enterprise Linux 10.\n\nQt 6, GStreamer, TagLib, and SQLite.\n\n"
                                           "https://zwiegnet.com")
                                .arg(version),
                            &dialog);
    text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    text->setWordWrap(true);
    auto *row = new QHBoxLayout;
    row->addWidget(icon, 0, Qt::AlignTop);
    row->addWidget(text, 1);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addLayout(row);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    dialog.setWindowIcon(QIcon(mark));
    // Give the wrapped description enough width before calculating its height.
    dialog.setMinimumWidth(460);
    text->setMinimumWidth(300);
    layout->activate();
    dialog.resize(480, qMax(layout->totalHeightForWidth(480), layout->minimumSize().height()));
    dialog.exec();
}

void MainWindow::help()
{
    QMessageBox::information(
        this, QStringLiteral("Linux Media Player"),
        QStringLiteral("Add a music folder from the File menu. Double-click a song to play it.\n\n"
                       "Right-click an album for Find album info or Update album art. "
                       "Tools can refresh every album that has no cover. "
                       "The Play, Burn, and Sync tabs are on the right. Drag songs onto Sync, or set up playlists "
                       "with Set Up Sync, then click Start Sync. Open Sync Log to review sync errors. Right-click a library folder, or choose "
                       "Tools → Sync entire library, to keep that music on the device.\n\n"
                       "Remove from library only drops the database entry. LMP does not delete your files.\n\n"
                       "Library data is stored in the XDG data directory under lmp/library.db.\n"
                       "See the lmp(1) manual page for sync behavior."));
}

void MainWindow::setStatus(const QString &text)
{
    statusBar()->showMessage(text);
}

namespace {

QString notificationLogoFile()
{
    ensureDirectory(cacheDirectory());
    const QString logo = cacheDirectory() + QStringLiteral("/lmp-notify-icon.png");
    QPixmap(QStringLiteral(":/brand/lmp-icon.png")).save(logo, "PNG");
    return logo;
}

QString notificationImageFile(const QString &artPath)
{
    if (!artPath.isEmpty() && QFileInfo::exists(artPath)) {
        return artPath;
    }
    return notificationLogoFile();
}

void desktopNotification(const QString &summary, const QString &body, const QString &artPath)
{
    if (!QDBusConnection::sessionBus().isConnected()) {
        return;
    }
    QDBusInterface notifications(QStringLiteral("org.freedesktop.Notifications"),
                                 QStringLiteral("/org/freedesktop/Notifications"),
                                 QStringLiteral("org.freedesktop.Notifications"),
                                 QDBusConnection::sessionBus());
    if (!notifications.isValid()) {
        return;
    }
    const QString imageFile = notificationImageFile(artPath);
    QVariantMap hints;
    hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("lmp"));
    hints.insert(QStringLiteral("image-path"), imageFile);
    notifications.call(QStringLiteral("Notify"), QStringLiteral("Linux Media Player"), static_cast<uint>(0),
                       QUrl::fromLocalFile(imageFile).toString(), summary, body, QStringList(), hints, 4000);
}

} // namespace

void MainWindow::setupTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return;
    }
    tray_ = new QSystemTrayIcon(windowIcon(), this);
    auto *menu = new QMenu(this);
    menu->addAction(QStringLiteral("Show"), this, [this] {
        show();
        raise();
        activateWindow();
    });
    menu->addAction(QStringLiteral("Play/Pause"), this, &MainWindow::playPause);
    menu->addAction(QStringLiteral("Stop"), this, &MainWindow::stop);
    menu->addSeparator();
    menu->addAction(QStringLiteral("Quit"), qApp, &QCoreApplication::quit);
    tray_->setContextMenu(menu);
    tray_->setToolTip(QStringLiteral("Linux Media Player"));
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            show();
            raise();
            activateWindow();
        }
    });
    tray_->show();
}

bool MainWindow::onlineArtEnabled() const
{
    return preferences_.onlineArtLookup;
}

QList<Database::AlbumGroup> MainWindow::groupsNamed(const QString &album) const
{
    QList<Database::AlbumGroup> groups;
    for (const Database::AlbumGroup &group : db_.albumGroups()) {
        if (group.album == album) {
            groups.append(group);
        }
    }
    return groups;
}

QString MainWindow::coverForAlbum(const QString &album) const
{
    for (const Database::AlbumGroup &group : groupsNamed(album)) {
        const QString path = db_.albumArtworkPath(group.albumArtist, group.album);
        if (!path.isEmpty()) {
            return path;
        }
    }
    return {};
}

void MainWindow::applyVisualization(int index)
{
    if (!nowPlaying_ || playingVideo_ || centerVideo_) {
        return;
    }
    const int bounded = qBound(0, index, NowPlayingView::kStyleCount - 1);
    nowPlaying_->setStyle(static_cast<NowPlayingView::Style>(bounded));
    preferences_.visualization = bounded;
}

void MainWindow::stepVisualization(int delta)
{
    if (!nowPlaying_ || playingVideo_ || centerVideo_) {
        return;
    }
    const int count = NowPlayingView::kStyleCount;
    int index = static_cast<int>(nowPlaying_->style()) + delta;
    index = (index % count + count) % count;
    applyVisualization(index);
}

void MainWindow::toggleFullScreen()
{
    if (playingVideo_ || centerVideo_) {
        toggleVideoFullScreen();
        return;
    }
    if (isFullScreen()) {
        showNormal();
    } else {
        showNowPlaying();
        showFullScreen();
    }
}

void MainWindow::positionVideoOverlay()
{
    if (!videoOverlay_ || !nowPlayingPage_) {
        return;
    }
    videoOverlay_->setGeometry(0, qMax(0, nowPlayingPage_->height() - 64), nowPlayingPage_->width(), 64);
    videoOverlay_->raise();
}

void MainWindow::toggleVideoFullScreen()
{
    if (!mainSplitter_) {
        return;
    }
    if (videoFullscreen_) {
        showNormal();
        if (QWidget *left = mainSplitter_->widget(0)) {
            left->show();
        }
        if (QWidget *right = mainSplitter_->widget(2)) {
            right->show();
        }
        if (!splitterBeforeFull_.isEmpty()) {
            mainSplitter_->restoreState(splitterBeforeFull_);
        }
        videoFullscreen_ = false;
        if (videoOverlay_) {
            videoOverlay_->hide();
        }
        return;
    }
    splitterBeforeFull_ = mainSplitter_->saveState();
    showNowPlaying();
    if (QWidget *left = mainSplitter_->widget(0)) {
        left->hide();
    }
    if (QWidget *right = mainSplitter_->widget(2)) {
        right->hide();
    }
    showFullScreen();
    videoFullscreen_ = true;
    positionVideoOverlay();
    if (videoOverlay_) {
        videoOverlay_->show();
    }
    if (overlayTimer_) {
        overlayTimer_->start();
    }
}

void MainWindow::showVisualizationMenu(const QPoint &globalPosition)
{
    if (!nowPlaying_) {
        return;
    }
    if (playingVideo_ || centerVideo_) {
        QMenu menu(this);
        QAction *note = menu.addAction(QStringLiteral("Visualization is off while a video is playing"));
        note->setEnabled(false);
        menu.addAction(isFullScreen() || videoFullscreen_ ? QStringLiteral("Exit full screen") : QStringLiteral("Full screen"),
                       this, &MainWindow::toggleFullScreen);
        menu.exec(globalPosition);
        return;
    }
    const QStringList names = {QStringLiteral("Album art"), QStringLiteral("Bars and Waves"), QStringLiteral("Ambience"),
                               QStringLiteral("Bars"), QStringLiteral("Scope"), QStringLiteral("Spectrum peaks"),
                               QStringLiteral("Battery")};
    QMenu menu(this);
    const int current = static_cast<int>(nowPlaying_->style());
    for (int i = 0; i < names.size(); ++i) {
        QAction *action = menu.addAction(names.at(i));
        action->setCheckable(true);
        action->setChecked(i == current);
        connect(action, &QAction::triggered, this, [this, i] { applyVisualization(i); });
    }
    menu.addSeparator();
    QAction *video = menu.addAction(QStringLiteral("Show video when available"));
    video->setCheckable(true);
    video->setChecked(preferences_.showVideoWhenAvailable);
    connect(video, &QAction::toggled, this, [this](bool on) {
        preferences_.showVideoWhenAvailable = on;
        saveSettings();
    });
    menu.addAction(QStringLiteral("Previous visualization"), this, [this] { stepVisualization(-1); });
    menu.addAction(QStringLiteral("Next visualization"), this, [this] { stepVisualization(1); });
    menu.addAction(isFullScreen() ? QStringLiteral("Exit full screen") : QStringLiteral("Full screen"), this,
                   &MainWindow::toggleFullScreen);
    menu.exec(globalPosition);
}

void MainWindow::refreshCover()
{
    if (!libraryCover_) {
        return;
    }
    auto paintLabel = [](QLabel *label, const QPixmap &pixmap) {
        if (!label) {
            return;
        }
        if (pixmap.isNull()) {
            label->setPixmap({});
            label->setText(QStringLiteral("No art"));
        } else {
            label->setText({});
            label->setPixmap(pixmap.scaled(label->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    };
    QString path;
    QPixmap mosaic;
    if (mode_ == ViewMode::Album) {
        path = coverForAlbum(filter_);
    } else if (mode_ == ViewMode::Artist) {
        const QModelIndexList selected = tracks_->selectionModel() ? tracks_->selectionModel()->selectedRows() : QModelIndexList();
        if (!selected.isEmpty()) {
            QTableWidgetItem *item = tracks_->item(selected.first().row(), 0);
            if (item) {
                path = artForTrack(db_.track(item->data(Qt::UserRole).toLongLong()));
            }
        }
        if (path.isEmpty()) {
            QStringList covers;
            QSet<QString> albums;
            for (const TrackRecord &track : db_.tracksForArtist(filter_)) {
                const QString album = track.album;
                if (album.isEmpty() || albums.contains(album)) {
                    continue;
                }
                albums.insert(album);
                const QString art = artForTrack(track);
                if (!art.isEmpty()) {
                    covers.append(art);
                }
                if (covers.size() == 4) {
                    break;
                }
            }
            if (!covers.isEmpty()) {
                mosaic = mosaicOf(covers, libraryCover_->size());
            }
        }
    }
    if (path.isEmpty() && mosaic.isNull() && queuePos_ >= 0 && queuePos_ < order_.size()) {
        path = artForTrack(db_.track(queue_.at(order_.at(queuePos_)).trackId));
    }
    QPixmap pixmap = mosaic;
    if (!path.isEmpty()) {
        pixmap.load(path);
    }
    paintLabel(libraryCover_, pixmap);
    if (!playingVideo_ && queuePos_ >= 0 && queuePos_ < order_.size()) {
        const QString playing = artForTrack(db_.track(queue_.at(order_.at(queuePos_)).trackId));
        QPixmap side;
        if (!playing.isEmpty()) {
            side.load(playing);
        }
        paintLabel(nowPlayingCover_, side);
    }
}

void MainWindow::updateMissingArt()
{
    if (!covers_) {
        return;
    }
    covers_->setEnabled(onlineArtEnabled());
    covers_->updateMissing();
}

void MainWindow::updateAlbumArt(const QString &albumArtist, const QString &album, bool writeBesideFiles)
{
    if (!covers_) {
        return;
    }
    covers_->setEnabled(onlineArtEnabled());
    covers_->updateAlbum(albumArtist, album, writeBesideFiles);
}

void MainWindow::findAlbumInfo(const QString &albumArtist, const QString &album)
{
    if (!covers_) {
        return;
    }
    covers_->setEnabled(onlineArtEnabled());
    covers_->findAlbumInfo(albumArtist, album, this);
}

void MainWindow::updateAllAlbumInfo()
{
    if (!metadata_) {
        return;
    }
    metadata_->setWriteTags(preferences_.writeTagsToFiles);
    metadata_->setAcoustidClient(preferences_.acoustidClient);
    metadata_->updateAll();
}

void MainWindow::reviewAlbumInfo()
{
    const QList<Database::ReviewRow> pending = db_.metadataReviews(QStringLiteral("pending"));
    const QList<Database::ReviewRow> applied = db_.metadataReviews(QStringLiteral("applied"));
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Review album info"));
    dialog.resize(720, 460);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("High-confidence fixes are already in the library. "
                                                "Apply or dismiss the weaker matches. Revert restores the original library values."),
                                 &dialog));
    auto *list = new QListWidget(&dialog);
    const auto fill = [&](const QList<Database::ReviewRow> &rows) {
        for (const Database::ReviewRow &row : rows) {
            const TrackRecord current = db_.track(row.trackId);
            const QString line = QStringLiteral("%1%  %2  ·  %3 → %4")
                                     .arg(row.confidence)
                                     .arg(row.status, current.title.isEmpty() ? current.path : current.title, row.title);
            auto *item = new QListWidgetItem(line, list);
            item->setData(Qt::UserRole, row.trackId);
            item->setData(Qt::UserRole + 1, row.status);
            item->setData(Qt::UserRole + 2, row.confidence);
            item->setData(Qt::UserRole + 3, row.title);
            item->setData(Qt::UserRole + 4, row.artist);
            item->setData(Qt::UserRole + 5, row.albumArtist);
            item->setData(Qt::UserRole + 6, row.album);
            item->setData(Qt::UserRole + 7, row.genre);
            item->setData(Qt::UserRole + 8, row.year);
            item->setData(Qt::UserRole + 9, row.trackNumber);
            item->setData(Qt::UserRole + 10, row.discNumber);
        }
    };
    fill(pending);
    fill(applied);
    if (list->count() == 0) {
        list->addItem(QStringLiteral("Nothing is waiting for review."));
    }
    layout->addWidget(list, 1);
    auto *buttons = new QHBoxLayout;
    auto *apply = new QPushButton(QStringLiteral("Apply"), &dialog);
    auto *dismiss = new QPushButton(QStringLiteral("Dismiss"), &dialog);
    auto *revert = new QPushButton(QStringLiteral("Revert"), &dialog);
    auto *close = new QPushButton(QStringLiteral("Close"), &dialog);
    buttons->addWidget(apply);
    buttons->addWidget(dismiss);
    buttons->addWidget(revert);
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(apply, &QPushButton::clicked, this, [this, list] {
        QListWidgetItem *item = list->currentItem();
        if (!item || item->data(Qt::UserRole).toLongLong() <= 0) {
            return;
        }
        if (item->data(Qt::UserRole + 1).toString() != QLatin1String("pending")) {
            return;
        }
        InfoProposal proposal;
        proposal.trackId = item->data(Qt::UserRole).toLongLong();
        proposal.confidence = item->data(Qt::UserRole + 2).toInt();
        proposal.fields.title = item->data(Qt::UserRole + 3).toString();
        proposal.fields.artist = item->data(Qt::UserRole + 4).toString();
        proposal.fields.albumArtist = item->data(Qt::UserRole + 5).toString();
        proposal.fields.album = item->data(Qt::UserRole + 6).toString();
        proposal.fields.genre = item->data(Qt::UserRole + 7).toString();
        proposal.fields.year = item->data(Qt::UserRole + 8).toInt();
        proposal.fields.trackNumber = item->data(Qt::UserRole + 9).toInt();
        proposal.fields.discNumber = item->data(Qt::UserRole + 10).toInt();
        QString error;
        if (!applyInfoProposal(&db_, proposal, preferences_.writeTagsToFiles, &error)) {
            setStatus(error.isEmpty() ? QStringLiteral("Could not apply album info.") : error);
            return;
        }
        item->setData(Qt::UserRole + 1, QStringLiteral("applied"));
        setStatus(QStringLiteral("Applied album info for %1.").arg(proposal.fields.title));
    });
    connect(dismiss, &QPushButton::clicked, this, [this, list] {
        QListWidgetItem *item = list->currentItem();
        if (!item || item->data(Qt::UserRole).toLongLong() <= 0) {
            return;
        }
        db_.dismissMetadataReviews(item->data(Qt::UserRole).toLongLong());
        delete item;
    });
    connect(revert, &QPushButton::clicked, this, [this, list] {
        QListWidgetItem *item = list->currentItem();
        if (!item || item->data(Qt::UserRole).toLongLong() <= 0) {
            return;
        }
        QString error;
        if (!revertTrackInfo(&db_, item->data(Qt::UserRole).toLongLong(), preferences_.writeTagsToFiles, &error)) {
            setStatus(error.isEmpty() ? QStringLiteral("Nothing to revert.") : error);
            return;
        }
        delete item;
        rebuildLibraryTree();
        setStatus(QStringLiteral("Restored the original library tags."));
    });
    dialog.exec();
    rebuildLibraryTree();
}

void MainWindow::movePlaylistBy(int delta)
{
    if (mode_ != ViewMode::Playlist) {
        return;
    }
    const int row = tracks_->currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= tracks_->rowCount()) {
        return;
    }
    db_.movePlaylistItem(playlistId_, row, target);
    savePlaylistFile(playlistId_);
    reloadTracks();
    tracks_->selectRow(target);
}

} // namespace lmp

#include "MainWindow.moc"
