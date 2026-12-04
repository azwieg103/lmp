// SPDX-License-Identifier: GPL-3.0-or-later

#include "OptionsDialog.h"

#include "CdRip.h"
#include "GoogleCredentials.h"

#include <QCheckBox>
#include <QFile>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QFont>
#include <QPushButton>
#include <QSizePolicy>
#include <QSpinBox>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace lmp {
namespace {

QWidget *page(QTabWidget *tabs, const QString &title)
{
    auto *widget = new QWidget(tabs);
    tabs->addTab(widget, title);
    return widget;
}

QStringList textLines(QPlainTextEdit *edit)
{
    QStringList list = edit->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &line : list) {
        line = line.trimmed();
    }
    list.removeAll(QString());
    return list;
}

} // namespace

OptionsDialog::OptionsDialog(const Settings &settings, const QStringList &folders, QWidget *parent)
    : QDialog(parent)
    , original_(settings)
{
    setWindowTitle(QStringLiteral("Options"));
    resize(720, 560);
    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);
    layout->addWidget(tabs, 1);
    addPlayer(tabs);
    addLibrary(tabs);
    addAlbum(tabs);
    addRip(tabs);
    addDevices(tabs);
    addStreaming(tabs);
    addAppearance(tabs);
    addPrivacy(tabs);
    addPerformance(tabs);
    addAdvanced(tabs);
    addGoogle(tabs);
    folders_->addItems(folders);
    load(settings);
    auto *buttons = new QHBoxLayout;
    auto *ok = new QPushButton(QStringLiteral("OK"), this);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    buttons->addStretch(1);
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);
    connect(ok, &QPushButton::clicked, this, [this] {
        const Settings chosen = collect();
        const QStringList errors = chosen.validate();
        if (!errors.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Options"), errors.join(QLatin1Char('\n')));
            return;
        }
        accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

void OptionsDialog::load(const Settings &settings)
{
    startup_->setCurrentIndex(settings.startupView);
    visualization_->setCurrentIndex(settings.visualization);
    const int maxIndex = settings.maxVolume == 100 ? 0 : settings.maxVolume == 125 ? 1 : settings.maxVolume == 150 ? 2 : 3;
    maxVolume_->setCurrentIndex(maxIndex);
    volume_->setMaximum(settings.maxVolume);
    volume_->setValue(settings.volume);
    repeat_->setCurrentIndex(settings.repeatMode);
    shuffle_->setChecked(settings.shuffle);
    crossfade_->setChecked(settings.crossfade);
    crossfadeMs_->setValue(settings.crossfadeMs);
    leveling_->setChecked(settings.volumeLeveling);
    gapless_->setChecked(settings.gapless);
    showVideo_->setChecked(settings.showVideoWhenAvailable);
    if (recordHistory_) {
        recordHistory_->setChecked(settings.recordPlayHistory);
    }
    output_->setText(settings.outputDevice);
    rescan_->setChecked(settings.rescanOnStartup);
    if (scanPictures_) {
        scanPictures_->setChecked(settings.scanPicturesOnStartup);
    }
    if (scanVideos_) {
        scanVideos_->setChecked(settings.scanVideosOnStartup);
    }
    embeddedArt_->setChecked(settings.readEmbeddedArt);
    picturesFolder_->setText(settings.picturesFolder);
    videosFolder_->setText(settings.videosFolder);
    videoSubfolders_->setChecked(settings.videoIncludeSubfolders);
    online_->setChecked(settings.onlineArtLookup);
    albumAfterScan_->setChecked(settings.updateAlbumInfoAfterScan);
    artSize_->setValue(settings.artMaxEdge);
    folderJpg_->setChecked(settings.writeFolderJpgOnExplicitUpdate);
    writeTags_->setChecked(settings.writeTagsToFiles);
    acoustid_->setText(settings.acoustidClient);
    ripFolder_->setText(settings.ripFolder);
    ripPattern_->setText(settings.ripPattern);
    const int format = ripFormat_->findData(settings.ripFormat);
    ripFormat_->setCurrentIndex(format < 0 ? 0 : format);
    ripQuality_->setValue(settings.ripQuality);
    ripLibrary_->setChecked(settings.ripAddToLibrary);
    ripArt_->setChecked(settings.ripFetchArt);
    ripEject_->setChecked(settings.ripEject);
    reserved_->setValue(settings.defaultReservedPercent);
    shuffleFill_->setChecked(settings.defaultShuffleFill);
    autoSync_->setChecked(settings.defaultAutoSync);
    vehicleDefault_->setChecked(settings.defaultVehicleProfile);
    streamOn_->setChecked(settings.streamEnabled);
    streamName_->setText(settings.streamName);
    allowLocal_->setChecked(settings.streamAllowAllLocal);
    allowed_->setPlainText(settings.streamAllowed.join(QLatin1Char('\n')));
    denied_->setPlainText(settings.streamDenied.join(QLatin1Char('\n')));
    port_->setValue(settings.streamPort);
    logLevel_->setCurrentIndex(settings.logLevel);
    cachePath_->setText(settings.cachePath);
    googleClientId_->setText(settings.googleClientId);
    googleYouTube_->setChecked(settings.googleYouTube);
    googlePhotos_->setChecked(settings.googlePhotos);
    googleAuto_->setChecked(settings.googleYouTubeAuto);
    googleMinutes_->setValue(settings.googleYouTubeMinutes);
    googleLiked_->setChecked(settings.googleIncludeLiked);
    googleAccount_->setText(settings.googleAccountLabel.isEmpty() ? QStringLiteral("Not signed in")
                                                                  : settings.googleAccountLabel);
    raw_->setPlainText(settings.toIni());
}

Settings OptionsDialog::collect() const
{
    Settings settings = original_;
    settings.startupView = startup_->currentIndex();
    settings.visualization = visualization_->currentIndex();
    const int ceilings[] = {100, 125, 150, 200};
    settings.maxVolume = ceilings[qBound(0, maxVolume_->currentIndex(), 3)];
    settings.volume = qMin(volume_->value(), settings.maxVolume);
    settings.repeatMode = repeat_->currentIndex();
    settings.shuffle = shuffle_->isChecked();
    settings.crossfade = crossfade_->isChecked();
    settings.crossfadeMs = crossfadeMs_->value();
    settings.volumeLeveling = leveling_->isChecked();
    settings.gapless = gapless_->isChecked();
    settings.showVideoWhenAvailable = showVideo_->isChecked();
    if (recordHistory_) {
        settings.recordPlayHistory = recordHistory_->isChecked();
    }
    settings.outputDevice = output_->text().trimmed();
    settings.rescanOnStartup = rescan_->isChecked();
    if (scanPictures_) {
        settings.scanPicturesOnStartup = scanPictures_->isChecked();
    }
    if (scanVideos_) {
        settings.scanVideosOnStartup = scanVideos_->isChecked();
    }
    settings.readEmbeddedArt = embeddedArt_->isChecked();
    settings.picturesFolder = picturesFolder_->text().trimmed();
    settings.videosFolder = videosFolder_->text().trimmed();
    settings.videoIncludeSubfolders = videoSubfolders_->isChecked();
    settings.onlineArtLookup = online_->isChecked();
    settings.updateAlbumInfoAfterScan = albumAfterScan_->isChecked();
    settings.privacyOnlineLookups = settings.onlineArtLookup;
    settings.artMaxEdge = artSize_->value();
    settings.writeFolderJpgOnExplicitUpdate = folderJpg_->isChecked();
    settings.writeTagsToFiles = writeTags_->isChecked();
    settings.acoustidClient = acoustid_->text().trimmed();
    settings.ripFolder = ripFolder_->text().trimmed();
    settings.ripPattern = ripPattern_->text().trimmed();
    settings.ripFormat = ripFormat_->currentData().toString();
    settings.ripQuality = ripQuality_->value();
    settings.ripAddToLibrary = ripLibrary_->isChecked();
    settings.ripFetchArt = ripArt_->isChecked();
    settings.ripEject = ripEject_->isChecked();
    settings.defaultReservedPercent = reserved_->value();
    settings.defaultShuffleFill = shuffleFill_->isChecked();
    settings.defaultAutoSync = autoSync_->isChecked();
    settings.defaultVehicleProfile = vehicleDefault_->isChecked();
    settings.streamEnabled = streamOn_->isChecked();
    settings.streamName = streamName_->text().trimmed();
    settings.streamAllowAllLocal = allowLocal_->isChecked();
    settings.streamAllowed = textLines(allowed_);
    settings.streamDenied = textLines(denied_);
    settings.streamPort = port_->value();
    settings.logLevel = logLevel_->currentIndex();
    settings.cachePath = cachePath_->text().trimmed();
    settings.theme = QStringLiteral("zwiegnet-blue");
    settings.googleClientId = googleClientId_->text().trimmed();
    settings.googleYouTube = googleYouTube_->isChecked();
    settings.googlePhotos = googlePhotos_->isChecked();
    settings.googleYouTubeAuto = googleAuto_->isChecked();
    settings.googleYouTubeMinutes = googleMinutes_->value();
    settings.googleIncludeLiked = googleLiked_->isChecked();
    settings.googleAccountLabel = original_.googleAccountLabel;
    return settings;
}

Settings OptionsDialog::settings() const
{
    return collect();
}

QStringList OptionsDialog::folders() const
{
    QStringList paths;
    for (int i = 0; i < folders_->count(); ++i) {
        paths.append(folders_->item(i)->text());
    }
    return paths;
}

void OptionsDialog::addPlayer(QTabWidget *tabs)
{
    auto *form = new QFormLayout(page(tabs, QStringLiteral("Player")));
    startup_ = new QComboBox(this);
    startup_->addItems({QStringLiteral("Library"), QStringLiteral("Now Playing")});
    visualization_ = new QComboBox(this);
    visualization_->addItems({QStringLiteral("Album art"), QStringLiteral("Bars and Waves"), QStringLiteral("Ambience"),
                              QStringLiteral("Bars"), QStringLiteral("Scope"), QStringLiteral("Spectrum peaks"),
                              QStringLiteral("Battery")});
    volume_ = new QSpinBox(this);
    volume_->setRange(0, 200);
    volume_->setSuffix(QStringLiteral("%"));
    maxVolume_ = new QComboBox(this);
    maxVolume_->addItems({QStringLiteral("100%"), QStringLiteral("125%"), QStringLiteral("150%"), QStringLiteral("200%")});
    connect(maxVolume_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        const int ceilings[] = {100, 125, 150, 200};
        volume_->setMaximum(ceilings[qBound(0, index, 3)]);
    });
    repeat_ = new QComboBox(this);
    repeat_->addItems({QStringLiteral("Off"), QStringLiteral("All"), QStringLiteral("One")});
    shuffle_ = new QCheckBox(QStringLiteral("Shuffle"), this);
    crossfade_ = new QCheckBox(QStringLiteral("Fade in the next track"), this);
    crossfadeMs_ = new QSpinBox(this);
    crossfadeMs_->setRange(0, 15000);
    crossfadeMs_->setSuffix(QStringLiteral(" ms"));
    leveling_ = new QCheckBox(QStringLiteral("ReplayGain volume leveling when rgvolume is installed"), this);
    gapless_ = new QCheckBox(QStringLiteral("Gapless playback"), this);
    showVideo_ = new QCheckBox(QStringLiteral("Show video when available"), this);
    output_ = new QLineEdit(this);
    output_->setPlaceholderText(QStringLiteral("Default GStreamer sink, or e.g. pulsesink"));
    form->addRow(QStringLiteral("Startup view"), startup_);
    form->addRow(QStringLiteral("Now Playing"), visualization_);
    form->addRow(QStringLiteral("Volume"), volume_);
    form->addRow(QStringLiteral("Max volume"), maxVolume_);
    form->addRow(QStringLiteral("Repeat"), repeat_);
    form->addRow(QString(), shuffle_);
    form->addRow(QString(), crossfade_);
    form->addRow(QStringLiteral("Fade length"), crossfadeMs_);
    form->addRow(QString(), leveling_);
    form->addRow(QString(), gapless_);
    form->addRow(QString(), showVideo_);
    form->addRow(QStringLiteral("Output device"), output_);
}

void OptionsDialog::addLibrary(QTabWidget *tabs)
{
    auto *layout = new QVBoxLayout(page(tabs, QStringLiteral("Library")));
    layout->addWidget(new QLabel(QStringLiteral("Monitored folders"), this));
    folders_ = new QListWidget(this);
    layout->addWidget(folders_, 1);
    auto *row = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("Add folder..."), this);
    auto *remove = new QPushButton(QStringLiteral("Remove"), this);
    row->addWidget(add);
    row->addWidget(remove);
    row->addStretch(1);
    layout->addLayout(row);
    rescan_ = new QCheckBox(QStringLiteral("Rescan monitored folders when LMP starts"), this);
    scanPictures_ = new QCheckBox(QStringLiteral("Scan Pictures when LMP starts"), this);
    scanVideos_ = new QCheckBox(QStringLiteral("Scan the top level of Videos when LMP starts"), this);
    embeddedArt_ = new QCheckBox(QStringLiteral("Read embedded album art while scanning"), this);
    neverDelete_ = new QCheckBox(QStringLiteral("Never delete or modify music files on this computer"), this);
    neverDelete_->setChecked(true);
    neverDelete_->setEnabled(false);
    picturesFolder_ = new QLineEdit(this);
    picturesFolder_->setPlaceholderText(QStringLiteral("Default: Pictures folder"));
    videosFolder_ = new QLineEdit(this);
    videosFolder_->setPlaceholderText(QStringLiteral("Default: Videos folder"));
    auto *pictureBrowse = new QPushButton(QStringLiteral("Pictures..."), this);
    auto *videoBrowse = new QPushButton(QStringLiteral("Videos..."), this);
    auto *pictureRow = new QHBoxLayout;
    pictureRow->addWidget(picturesFolder_, 1);
    pictureRow->addWidget(pictureBrowse);
    auto *videoRow = new QHBoxLayout;
    videoRow->addWidget(videosFolder_, 1);
    videoRow->addWidget(videoBrowse);
    videoSubfolders_ = new QCheckBox(QStringLiteral("Include video subfolders"), this);
    layout->addWidget(rescan_);
    layout->addWidget(scanPictures_);
    layout->addWidget(scanVideos_);
    layout->addWidget(embeddedArt_);
    layout->addWidget(neverDelete_);
    layout->addWidget(new QLabel(QStringLiteral("Pictures folder"), this));
    layout->addLayout(pictureRow);
    layout->addWidget(new QLabel(QStringLiteral("Videos folder (top level only unless subfolders are included)"), this));
    layout->addLayout(videoRow);
    layout->addWidget(videoSubfolders_);
    connect(pictureBrowse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Pictures folder"));
        if (!path.isEmpty()) {
            picturesFolder_->setText(path);
        }
    });
    connect(videoBrowse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Videos folder"));
        if (!path.isEmpty()) {
            videosFolder_->setText(path);
        }
    });
    layout->addWidget(new QLabel(QStringLiteral("Audio types: MP3, FLAC, Ogg, Opus, M4A, AAC, MP4, WMA, WAV."), this));
    connect(add, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Add folder to library"));
        if (!path.isEmpty()) {
            folders_->addItem(path);
        }
    });
    connect(remove, &QPushButton::clicked, this, [this] { qDeleteAll(folders_->selectedItems()); });
}

void OptionsDialog::addAlbum(QTabWidget *tabs)
{
    auto *form = new QFormLayout(page(tabs, QStringLiteral("Album Info")));
    online_ = new QCheckBox(QStringLiteral("Look up album info online"), this);
    albumAfterScan_ = new QCheckBox(QStringLiteral("Update new or incomplete albums after a scan"), this);
    artSize_ = new QSpinBox(this);
    artSize_->setRange(100, 2000);
    artSize_->setSuffix(QStringLiteral(" px"));
    folderJpg_ = new QCheckBox(QStringLiteral("Explicit Update album art may write Folder.jpg beside the files"), this);
    writeTags_ = new QCheckBox(QStringLiteral("Write corrected tags back to the music file"), this);
    acoustid_ = new QLineEdit(this);
    acoustid_->setPlaceholderText(QStringLiteral("Optional AcoustID client key"));
    form->addRow(online_);
    form->addRow(albumAfterScan_);
    form->addRow(QStringLiteral("Cover size"), artSize_);
    form->addRow(folderJpg_);
    form->addRow(writeTags_);
    form->addRow(QStringLiteral("AcoustID key"), acoustid_);
    form->addRow(new QLabel(QStringLiteral("MusicBrainz matches album, artist, track count, and duration. "
                                           "fpcalc (chromaprint) adds an AcoustID fingerprint when a client key is set. "
                                           "High-confidence fixes update the library. Weaker matches wait in Review album info. "
                                           "Tag writing is off unless you check the box above. Music files are never deleted."),
                            this));
}

void OptionsDialog::addRip(QTabWidget *tabs)
{
    auto *form = new QFormLayout(page(tabs, QStringLiteral("Rip Music")));
    ripFolder_ = new QLineEdit(this);
    auto *browse = new QPushButton(QStringLiteral("Browse..."), this);
    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget(ripFolder_, 1);
    folderRow->addWidget(browse);
    ripPattern_ = new QLineEdit(this);
    ripFormat_ = new QComboBox(this);
    for (const QString &format : availableRipFormats()) {
        ripFormat_->addItem(format.toUpper(), format);
    }
    if (ripFormat_->findData(QStringLiteral("flac")) < 0) {
        ripFormat_->addItem(QStringLiteral("FLAC"), QStringLiteral("flac"));
    }
    if (ripFormat_->findData(QStringLiteral("mp3")) < 0) {
        ripFormat_->addItem(QStringLiteral("MP3 (needs lame)"), QStringLiteral("mp3"));
    }
    ripQuality_ = new QSpinBox(this);
    ripQuality_->setRange(0, 10);
    ripLibrary_ = new QCheckBox(QStringLiteral("Add ripped tracks to the library"), this);
    ripArt_ = new QCheckBox(QStringLiteral("Fetch album art after ripping"), this);
    ripEject_ = new QCheckBox(QStringLiteral("Eject the disc when the rip finishes"), this);
    form->addRow(QStringLiteral("Folder"), folderRow);
    form->addRow(QStringLiteral("File name"), ripPattern_);
    form->addRow(QStringLiteral("Format"), ripFormat_);
    form->addRow(QStringLiteral("Quality"), ripQuality_);
    form->addRow(ripLibrary_);
    form->addRow(ripArt_);
    form->addRow(ripEject_);
    form->addRow(new QLabel(QStringLiteral("Pattern tokens: %albumartist% %artist% %album% %title% %track% %year% %genre%.\n"
                                           "cdparanoia reads the disc. FLAC and Ogg need flac and oggenc. MP3 needs lame, "
                                           "which AlmaLinux 10 does not ship in the base repositories."),
                            this));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Rip folder"));
        if (!path.isEmpty()) {
            ripFolder_->setText(path);
        }
    });
}

void OptionsDialog::addDevices(QTabWidget *tabs)
{
    auto *form = new QFormLayout(page(tabs, QStringLiteral("Devices / Sync")));
    reserved_ = new QSpinBox(this);
    reserved_->setRange(0, 100);
    reserved_->setSuffix(QStringLiteral(" %"));
    shuffleFill_ = new QCheckBox(QStringLiteral("Shuffle-fill when the selection does not fit"), this);
    autoSync_ = new QCheckBox(QStringLiteral("Start sync automatically when a new device is set up"), this);
    vehicleDefault_ = new QCheckBox(QStringLiteral("Start new devices in the car-stereo profile"), this);
    form->addRow(QStringLiteral("Default reserved space"), reserved_);
    form->addRow(shuffleFill_);
    form->addRow(autoSync_);
    form->addRow(vehicleDefault_);
    form->addRow(new QLabel(QStringLiteral("Per-device name, playlists, whole-folder sync, artwork on the device, "
                                           "and the car-stereo limits are stored on the device. Edit those in "
                                           "Set Up Sync and with Library → Folders. Files are laid out as "
                                           "Music/Album Artist/Album/NN Title.ext. LMP never deletes the copies "
                                           "on this computer."),
                            this));
}

void OptionsDialog::addStreaming(QTabWidget *tabs)
{
    auto *form = new QFormLayout(page(tabs, QStringLiteral("Streaming / DLNA")));
    streamOn_ = new QCheckBox(QStringLiteral("Turn on media streaming while LMP is open"), this);
    streamName_ = new QLineEdit(this);
    allowLocal_ = new QCheckBox(QStringLiteral("Allow all devices on the local network"), this);
    allowed_ = new QPlainTextEdit(this);
    denied_ = new QPlainTextEdit(this);
    port_ = new QSpinBox(this);
    port_->setRange(1024, 65535);
    form->addRow(streamOn_);
    form->addRow(QStringLiteral("Server name"), streamName_);
    form->addRow(allowLocal_);
    form->addRow(QStringLiteral("Extra allowed"), allowed_);
    form->addRow(QStringLiteral("Blocked"), denied_);
    form->addRow(QStringLiteral("HTTP port"), port_);
    form->addRow(new QLabel(QStringLiteral("Play To is on the Stream menu. The server is read-only."), this));
}

void OptionsDialog::addAppearance(QTabWidget *tabs)
{
    auto *form = new QFormLayout(page(tabs, QStringLiteral("Appearance")));
    auto *theme = new QComboBox(this);
    theme->addItem(QStringLiteral("Zwiegnet blue"));
    theme->setEnabled(false);
    form->addRow(QStringLiteral("Theme"), theme);
    form->addRow(new QLabel(QStringLiteral("The window uses the player blue chrome (#0e3a78–#1e6fd4) and the "
                                           "Zwiegnet green #11E365. Now Playing visualizations use the same colors. "
                                           "Choose the default visualization on the Player tab."),
                            this));
}

void OptionsDialog::addPrivacy(QTabWidget *tabs)
{
    auto *layout = new QVBoxLayout(page(tabs, QStringLiteral("Privacy")));
    layout->addWidget(new QLabel(QStringLiteral("LMP does not send a usage report. Online album info and CD lookup "
                                                "contact MusicBrainz and the Cover Art Archive only when those options "
                                                "are on. The user agent is LinuxMediaPlayer."),
                                 this));
    recordHistory_ = new QCheckBox(QStringLiteral("Remember recently played tracks"), this);
    recordHistory_->setChecked(original_.recordPlayHistory);
    layout->addWidget(recordHistory_);
    auto *clearHistory = new QPushButton(QStringLiteral("Clear history"), this);
    layout->addWidget(clearHistory, 0, Qt::AlignLeft);
    connect(clearHistory, &QPushButton::clicked, this, [this] { clearHistory_ = true; });
    layout->addStretch(1);
}

void OptionsDialog::addPerformance(QTabWidget *tabs)
{
    auto *layout = new QVBoxLayout(page(tabs, QStringLiteral("Performance")));
    layout->addWidget(new QLabel(QStringLiteral("Library scans and album lookups run in the background and do not "
                                                "block the window. Artwork is cached under the XDG cache directory "
                                                "unless a cache path is set on the Advanced tab."),
                                 this));
    layout->addStretch(1);
}

void OptionsDialog::addAdvanced(QTabWidget *tabs)
{
    auto *layout = new QVBoxLayout(page(tabs, QStringLiteral("Advanced")));
    logLevel_ = new QComboBox(this);
    logLevel_->addItems({QStringLiteral("Error"), QStringLiteral("Info"), QStringLiteral("Debug")});
    cachePath_ = new QLineEdit(this);
    cachePath_->setPlaceholderText(QStringLiteral("Empty uses the XDG cache directory"));
    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Logging"), logLevel_);
    form->addRow(QStringLiteral("Cache path"), cachePath_);
    layout->addLayout(form);
    layout->addWidget(new QLabel(QStringLiteral("Raw configuration"), this));
    raw_ = new QPlainTextEdit(this);
    layout->addWidget(raw_, 1);
    auto *row = new QHBoxLayout;
    auto *applyRaw = new QPushButton(QStringLiteral("Apply raw text"), this);
    auto *reset = new QPushButton(QStringLiteral("Reset to defaults"), this);
    auto *exportFile = new QPushButton(QStringLiteral("Export..."), this);
    auto *importFile = new QPushButton(QStringLiteral("Import..."), this);
    row->addWidget(applyRaw);
    row->addWidget(reset);
    row->addWidget(exportFile);
    row->addWidget(importFile);
    layout->addLayout(row);
    connect(applyRaw, &QPushButton::clicked, this, [this] {
        QStringList errors;
        const Settings parsed = Settings::fromIni(raw_->toPlainText(), &errors);
        if (!errors.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Options"), errors.join(QLatin1Char('\n')));
            return;
        }
        original_ = parsed;
        load(parsed);
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        const QString uuid = original_.streamUuid;
        original_ = Settings::defaults();
        original_.streamUuid = uuid;
        load(original_);
    });
    connect(exportFile, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export settings"), QString(),
                                                          QStringLiteral("Settings (*.ini)"));
        if (path.isEmpty()) {
            return;
        }
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(collect().toIni().toUtf8());
        }
    });
    connect(importFile, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Import settings"), QString(),
                                                          QStringLiteral("Settings (*.ini)"));
        if (path.isEmpty()) {
            return;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return;
        }
        QStringList errors;
        const Settings parsed = Settings::fromIni(QString::fromUtf8(file.readAll()), &errors);
        if (!errors.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Options"), errors.join(QLatin1Char('\n')));
            return;
        }
        original_ = parsed;
        load(parsed);
    });
}

void OptionsDialog::addGoogle(QTabWidget *tabs)
{
    QWidget *widget = page(tabs, QStringLiteral("Google Account"));
    auto *layout = new QVBoxLayout(widget);
    const bool builtIn = !QString::fromUtf8(kEmbeddedGoogleClientId).trimmed().isEmpty()
        && !QString::fromUtf8(kEmbeddedGoogleClientSecret).trimmed().isEmpty();
    auto *help = new QLabel(QStringLiteral(
        "Turn on YouTube playlists, Google Photos, or both, then click Sign in with Google. "
        "Your browser opens so you can approve access, and Linux Media Player comes back through a local address. "
        "The refresh token stays in KWallet or GNOME Keyring. "
        "Google Photos is requested only after you turn it on. "
        "Photos and videos you pick are streamed and are not saved on this computer. "
        "YouTube videos stay on YouTube."),
                            widget);
    help->setWordWrap(true);
    layout->addWidget(help);
    if (!builtIn) {
        auto *missing = new QLabel(QStringLiteral(
            "This build has no built-in Google sign-in client. "
            "The published package is built with one. "
            "To sign in from this build, open Advanced and enter your own desktop OAuth client."),
                                   widget);
        missing->setWordWrap(true);
        layout->addWidget(missing);
    }
    auto *form = new QFormLayout;
    googleAccount_ = new QLabel(QStringLiteral("Not signed in"), widget);
    QFont accountFont = googleAccount_->font();
    accountFont.setBold(true);
    if (accountFont.pointSize() > 0) {
        accountFont.setPointSize(accountFont.pointSize() + 1);
    }
    googleAccount_->setFont(accountFont);
    googleAccount_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    googleYouTube_ = new QCheckBox(QStringLiteral("YouTube playlists"), widget);
    googlePhotos_ = new QCheckBox(QStringLiteral("Google Photos"), widget);
    googlePhotos_->setToolTip(QStringLiteral("Stream photos and videos you pick in Google. Nothing is saved on this computer."));
    googleAuto_ = new QCheckBox(QStringLiteral("Sync linked YouTube playlists automatically"), widget);
    googleMinutes_ = new QSpinBox(widget);
    googleMinutes_->setRange(0, 1440);
    googleMinutes_->setSuffix(QStringLiteral(" min"));
    googleMinutes_->setSpecialValueText(QStringLiteral("startup only"));
    googleLiked_ = new QCheckBox(QStringLiteral("Include Liked Music"), widget);
    form->addRow(QStringLiteral("Account"), googleAccount_);
    form->addRow(QString(), googleYouTube_);
    form->addRow(QString(), googlePhotos_);
    form->addRow(QString(), googleAuto_);
    form->addRow(QStringLiteral("Repeat every"), googleMinutes_);
    form->addRow(QString(), googleLiked_);
    layout->addLayout(form);
    auto *signIn = new QPushButton(QStringLiteral("Sign in with Google"), widget);
    signIn->setMinimumHeight(44);
    signIn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *signOut = new QPushButton(QStringLiteral("Sign out"), widget);
    layout->addWidget(signIn);
    layout->addWidget(signOut, 0, Qt::AlignLeft);
    auto *advancedButton = new QToolButton(widget);
    advancedButton->setText(QStringLiteral("Advanced"));
    advancedButton->setCheckable(true);
    advancedButton->setChecked(false);
    advancedButton->setArrowType(Qt::RightArrow);
    advancedButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    advancedButton->setAutoRaise(true);
    auto *advanced = new QWidget(widget);
    auto *advancedLayout = new QVBoxLayout(advanced);
    advancedLayout->setContentsMargins(0, 0, 0, 0);
    auto *advancedHelp = new QLabel(builtIn
            ? QStringLiteral("Leave these blank to use the built-in Google client. "
                             "Fill in both to use a different desktop OAuth client. "
                             "Clear the client ID to return to the built-in client. "
                             "A secret you type is stored in the keyring, not in the settings file.")
            : QStringLiteral("Enter a desktop OAuth client ID and secret. "
                             "The secret is stored in the keyring, not in the settings file."),
        advanced);
    advancedHelp->setWordWrap(true);
    auto *advancedForm = new QFormLayout;
    googleClientId_ = new QLineEdit(advanced);
    googleSecret_ = new QLineEdit(advanced);
    googleSecret_->setEchoMode(QLineEdit::Password);
    googleClientId_->setPlaceholderText(builtIn ? QStringLiteral("Built-in client")
                                                : QStringLiteral("Desktop client ID"));
    googleSecret_->setPlaceholderText(builtIn ? QStringLiteral("Built-in client")
                                              : QStringLiteral("Desktop client secret"));
    advancedForm->addRow(QStringLiteral("Client ID"), googleClientId_);
    advancedForm->addRow(QStringLiteral("Client secret"), googleSecret_);
    advancedLayout->addWidget(advancedHelp);
    advancedLayout->addLayout(advancedForm);
    advanced->hide();
    layout->addWidget(advancedButton, 0, Qt::AlignLeft);
    layout->addWidget(advanced);
    layout->addStretch(1);
    connect(advancedButton, &QToolButton::toggled, widget, [advancedButton, advanced](bool open) {
        advancedButton->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        advanced->setVisible(open);
    });
    connect(googleSecret_, &QLineEdit::textEdited, this, [this] { googleSecretEdited_ = true; });
    connect(signIn, &QPushButton::clicked, this, &OptionsDialog::googleSignInRequested);
    connect(signOut, &QPushButton::clicked, this, &OptionsDialog::googleSignOutRequested);
}

void OptionsDialog::setGoogleAccount(const QString &label)
{
    original_.googleAccountLabel = label;
    if (googleAccount_) {
        googleAccount_->setText(label.isEmpty() ? QStringLiteral("Not signed in") : label);
    }
}

QString OptionsDialog::googleClientSecret() const
{
    return googleSecret_ ? googleSecret_->text() : QString();
}

} // namespace lmp
