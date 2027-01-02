// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AlbumStrip.h"
#include "Database.h"
#include "Mpris.h"
#include "PlaylistFixDialog.h"
#include "Settings.h"
#include "DeviceProbe.h"
#include "Scanner.h"
#include "SyncExecute.h"

#include <QByteArray>
#include <QFutureWatcher>
#include <QMainWindow>
#include <QPixmap>
#include <QList>
#include <QSet>

#include <atomic>
#include <memory>
#include <functional>
#include <QHash>
#include <QVariantMap>
#include <QStringList>

class QAction;
class QComboBox;
class QMimeData;
class QFileSystemWatcher;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QProgressBar;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QSlider;
class QSplitter;
class QStackedWidget;
class QVBoxLayout;
class QSystemTrayIcon;
class QTabWidget;
class QTableWidget;
class QThreadPool;
class QTimer;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace lmp {

class CoverArtService;
class MetadataService;
class NowPlayingView;
class PlaybackEngine;
class StreamServer;
class TransportBar;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    QPixmap documentationShot(const QString &view);
    void playLocalFile(const QString &path);
    void playOneFileThenExit(const QString &path);

signals:
    void playOnceFinished();

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class ViewMode { All, Artist, Album, Genre, Playlist, Device, Pictures, Videos, Recent, Added };

    void buildUi();
    void buildMenus();
    void loadSettings();
    void saveSettings();
    void openLibrary();
    void rebuildLibraryTree();
    Q_SLOT void devicesChanged();
    Q_SLOT void udisksPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void refreshDevices();
    bool refreshPending_ = false;
    bool ejecting_ = false;
    bool reformatting_ = false;
    void rebuildDeviceList();
    void reloadTracks();
    void refreshMediaFiles();
    void scanMediaLibraries(bool pictures, bool videos);
    void showMediaLibrary(bool pictures);
    void loadVisibleMediaPreviews();
    void showCategoryThumbnails();
    void loadDeviceTracks();
    void updateDeviceGroups();
    QString deviceGroupValue(const TrackRecord &track, int group) const;
    QList<qint64> playlistSelection();
    qint64 devicePlaylistTrackId(const QString &path);
    void populatePlaylistMenu(QMenu &menu, const std::function<QList<qint64>()> &selection);
    void addPlaylistTracks(qint64 playlistId, const QList<qint64> &tracks, bool prepend);
    void dropOnPlaylist(qint64 playlistId, const QString &name, const QMimeData *mime);
    void createPlaylistFromTracks(const QList<qint64> &tracks);
    void showPictureViewer(int index);
    void playVideoPath(const QString &path);
    void playRow(int row);
    void playCurrent();
    void rebuildOrder(int startRow);
    void refillPlayList();
    void addTracksToQueue(const QList<qint64> &ids, bool startIfIdle);
    void addTracksToBurn(const QList<qint64> &ids);
    void addTracksToSync(const QList<qint64> &ids, const QString &playlistName);
    void loadPlaylistsIntoSyncList();
    QList<qint64> selectedTrackIds() const;
    void startSync(const QList<TrackMeta> &tracks, bool allowEmpty = false, bool collectSaved = false, bool includeQueue = true);
    void rememberDevice(const VolumeInfo &volume);
    void syncEntireLibrary();
    void syncFolder(qint64 folderId, bool enabled);
    void beginSync(const VolumeInfo &volume, const QList<TrackMeta> &tracks, bool allowEmpty,
                   bool collectSaved, const QList<QPair<qint64, QString>> &requestedRows,
                   const ManifestLoad &loaded);
    void showSyncReport(const SyncReport &report, bool notify);
    void applySyncResult(const QString &deviceKey, const SyncReport &report);
    void updateSpaceLabel();
    VolumeInfo currentVolume() const;
    void setStatus(const QString &text);
    void setupTray();
    QString artworkFile(const QByteArray &bytes) const;
    void onNavChanged();
    void showNowPlaying();
    void showLibrary();
    void placeBrowsing(bool inCenter);
    void placePlayer(bool inCenter);
    void refreshAlbumStrips();
    void highlightPlayingRow();
    void noteUserScrolled();
    bool followPlayback() const;
    void ensureDefaultFolders();
    void ensurePlaylistFolder();
    void savePlaylistFile(qint64 playlistId);
    void renamePlaylistById(qint64 playlistId);
    void deletePlaylistById(qint64 playlistId);
    void removeDuplicateEntries(qint64 playlistId);
    void findDuplicatePlaylists();
    void fitMiniPlayer();
    void syncSideControls();
    void importPlaylistFiles(const QStringList &paths, bool interactive);
    void importDiscoveredPlaylists();
    void fixPlaylists(qint64 onlyPlaylistId);
    void rememberPathMaps(const QStringList &oldPrefixes, const QStringList &newPrefixes);
    void applyVisualization(int index);
    void stepVisualization(int delta);
    void showVisualizationMenu(const QPoint &globalPosition);
    void toggleFullScreen();
    void toggleVideoFullScreen();
    void skipBy(qint64 deltaMs);
    void playAdjacentVideo(int delta);
    void positionVideoOverlay();
    void onSearchChanged(const QString &text);
    void updateSearchChrome();
    void filterSideLists();
    bool librarySearchActive() const;
    void playPause();
    void stop();
    void next();
    void previous();
    void onPlaybackEnded();
    void onPlayerError(const QString &message);
    void onPosition(qint64 position, qint64 duration);
    void onState(int state);
    void seekTo(qint64 position);
    void setVolume(int volume);
    void toggleShuffle(bool on);
    void cycleRepeat();
    void addFolder();
    void addFiles();
    void createPlaylist();
    void importPlaylist();
    void exportPlaylist();
    void rescan();
    void options();
    void setupSync();
    void syncToFolder();
    void startSync();
    void cancelSync();
    void ejectDevice();
    void attemptEject(VolumeInfo volume, bool force);
    std::shared_ptr<std::atomic<bool>> browseCancel_;
    int activeBrowsers_ = 0;
    void recalculateDeviceAudioMetadata();
    void rebuildSyncManifest(bool force = false);
    void startManifestRebuild(const VolumeInfo &volume,
                              std::function<void(const ManifestLoad &)> retry = {}, bool force = false);
    QStringList protectedLibraryPaths() const;
    bool confirmUsbReformat(const VolumeInfo &volume);
    void reformatAndResync(const VolumeInfo &volume);
    void refreshSyncActivity();
    void showManifestRebuildResult(const SyncReport &report);
    void onDeviceCombo(int index);
    void movePlaylistBy(int delta);
    void movePlaylistItemUp();
    void movePlaylistItemDown();
    void removeSelectedPlaylistItems();
    void removeFromLibrary();
    void showInFolder();
    void about();
    void help();
    void applyStreamSettings();
    void toggleStreaming(bool on);
    void configureStreamName();
    void configureStreamAccess();
    void refreshPlayTo();
    void lookupCd();
    void startRip();
    void updateMissingArt();
    void updateAllAlbumInfo();
    void reviewAlbumInfo();
    void updateAlbumArt(const QString &albumArtist, const QString &album, bool writeBesideFiles);
    void findAlbumInfo(const QString &albumArtist, const QString &album);
    void refreshCover();
    void refreshTrackInfo();
    QString coverForAlbum(const QString &album) const;
    QList<Database::AlbumGroup> groupsNamed(const QString &album) const;
    bool onlineArtEnabled() const;

    Database db_;
    Settings preferences_;
    PlaybackEngine *player_ = nullptr;
    MprisService *mpris_ = nullptr;
    bool playingVideo_ = false;
    bool centerVideo_ = false;
    QString videoPath_;
    QWidget *videoOverlay_ = nullptr;
    QTimer *overlayTimer_ = nullptr;
    bool videoFullscreen_ = false;
    QByteArray splitterBeforeFull_;
    TransportBar *transport_ = nullptr;
    QTreeWidget *nav_ = nullptr;
    QTreeWidgetItem *deviceRoot_ = nullptr;
    QLineEdit *search_ = nullptr;
    QComboBox *searchScope_ = nullptr;
    QTabWidget *sideTabs_ = nullptr;
    QLabel *header_ = nullptr;
    QLabel *emptyLabel_ = nullptr;
    QLabel *libraryCover_ = nullptr;
    QLabel *nowPlayingCover_ = nullptr;
    QImage sideVideo_;
    QString sideArtPath_;
    QToolButton *trackInfoToggle_ = nullptr;
    QWidget *trackInfoBody_ = nullptr;
    QLabel *trackInfoArt_ = nullptr;
    QLabel *trackInfoText_ = nullptr;
    QLabel *artistImage_ = nullptr;
    QLabel *artistBio_ = nullptr;
    QLabel *artistCredit_ = nullptr;
    NowPlayingView *nowPlaying_ = nullptr;
    QStackedWidget *centerStack_ = nullptr;
    QSplitter *mainSplitter_ = nullptr;
    QWidget *libraryPage_ = nullptr;
    QVBoxLayout *libraryLayout_ = nullptr;
    QWidget *nowPlayingPage_ = nullptr;
    QVBoxLayout *nowPlayingLayout_ = nullptr;
    QWidget *libraryButtonBar_ = nullptr;
    QWidget *miniSlot_ = nullptr;
    QVBoxLayout *miniLayout_ = nullptr;
    AlbumStrip *playingStrip_ = nullptr;
    AlbumStrip *browseStrip_ = nullptr;
    QLabel *nowTitle_ = nullptr;
    QLabel *nowArtist_ = nullptr;
    QLabel *nowAlbum_ = nullptr;
    QLabel *nowDetails_ = nullptr;
    QLabel *sideElapsed_ = nullptr;
    QLabel *sideDuration_ = nullptr;
    QSlider *sideSeek_ = nullptr;
    QWidget *sideControls_ = nullptr;
    QPushButton *sideShuffle_ = nullptr;
    QPushButton *sideRepeat_ = nullptr;
    QPushButton *sideMute_ = nullptr;
    QSlider *sideVolume_ = nullptr;
    bool sideSeekHeld_ = false;
    qint64 sideDurationMs_ = 0;
    QPushButton *fullNowPlaying_ = nullptr;
    QToolButton *filterChip_ = nullptr;
    QWidget *infoScroll_ = nullptr;
    bool libraryFillsCenter_ = false;
    bool scrollFollowBusy_ = false;
    qint64 followPausedUntil_ = 0;
    QString artistAlbum_;
    QString navRole_;
    bool discoveredPlaylists_ = false;
    CoverArtService *covers_ = nullptr;
    MetadataService *metadata_ = nullptr;
    StreamServer *stream_ = nullptr;
    QTableWidget *tracks_ = nullptr;
    QListWidget *mediaGrid_ = nullptr;
    QListWidget *categoryGrid_ = nullptr;
    bool categoryThumbnails_ = false;
    QWidget *deviceFilterBar_ = nullptr;
    QComboBox *deviceGroup_ = nullptr;
    QComboBox *deviceValue_ = nullptr;
    QString deviceBrowseKey_;
    QList<TrackRecord> deviceTracks_;
    int deviceBrowseGeneration_ = 0;
    QThreadPool *thumbPool_ = nullptr;
    int mediaGeneration_ = 0;
    int pictureScanGeneration_ = 0;
    int videoScanGeneration_ = 0;
    int previewsInFlight_ = 0;
    bool picturesScanStarted_ = false;
    bool videosScanStarted_ = false;
    QString audioFallback_;
    QStringList pictureFiles_;
    QStringList videoFiles_;
    QTableWidget *playList_ = nullptr;
    QTableWidget *burnList_ = nullptr;
    QTableWidget *syncList_ = nullptr;
    QComboBox *deviceCombo_ = nullptr;
    QComboBox *ripDevice_ = nullptr;
    QTableWidget *ripTable_ = nullptr;
    QLabel *spaceLabel_ = nullptr;
    QProgressBar *syncProgress_ = nullptr;
    QLabel *syncActivity_ = nullptr;
    QPushButton *syncStart_ = nullptr;
    QPushButton *syncCancelButton_ = nullptr;
    QPushButton *playlistUp_ = nullptr;
    QPushButton *playlistDown_ = nullptr;
    QPushButton *playlistRemove_ = nullptr;
    QFileSystemWatcher *watcher_ = nullptr;
    QTimer *deviceTimer_ = nullptr;
    QTimer *rescanTimer_ = nullptr;
    QSystemTrayIcon *tray_ = nullptr;
    QAction *shuffleAction_ = nullptr;
    QAction *repeatOffAction_ = nullptr;
    QAction *repeatAllAction_ = nullptr;
    QAction *repeatOneAction_ = nullptr;
    QAction *vizAlbumAction_ = nullptr;
    QAction *vizBarsAction_ = nullptr;
    QAction *vizAlchemyAction_ = nullptr;
    QAction *streamToggle_ = nullptr;
    QMenu *playToMenu_ = nullptr;
    bool nowPlayingActive_ = false;
    QString nowPlayingTitle_;
    QByteArray pendingGeometry_;
    QStringList albumKeysBeforeScan_;

    ViewMode mode_ = ViewMode::All;
    QString filter_;
    qint64 playlistId_ = 0;
    QString deviceKey_;
    struct QueueItem {
        qint64 trackId = 0;
        QString path;
        QString title;
        QString artist;
    };
    QList<QueueItem> queue_;
    QList<int> order_;
    int queuePos_ = -1;
    bool shuffle_ = false;
    int repeatMode_ = 0;
    qint64 positionMs_ = 0;
    QList<VolumeInfo> manualVolumes_;
    QList<VolumeInfo> probedVolumes_;
    bool deviceProbeRunning_ = false;
    QSet<QString> autoSynced_;
    bool scanning_ = false;
    struct DeviceSyncJob {
        QFutureWatcher<SyncReport> *watcher = nullptr;
        std::atomic<bool> cancel{false};
        int percent = -1;
        bool rebuilding = false;
        QString phase = QStringLiteral("Preparing sync…");
        QString currentItem;
        QString root;
        QString parentDevice;
    };
    QHash<QString, std::shared_ptr<DeviceSyncJob>> syncJobs_;
    QHash<QString, SyncReport> syncReports_;
    QHash<QString, SyncReport> manifestRebuildReports_;
    bool closing_ = false;
    std::atomic<bool> cancelScan_{false};
    std::atomic<bool> cancelSync_{false};
    QFutureWatcher<QList<ScanResult>> scanWatcher_;
    bool exitAfterPlayback_ = false;



};

} // namespace lmp
