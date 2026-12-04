// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

class QSettings;

namespace lmp {

// Every preference LMP stores in lmp.conf. The player, the options window,
// and tests all go through this struct so a value has one default and one
// validation rule.
struct Settings {
    int startupView = 1;
    int visualization = 1;
    int volume = 80;
    int maxVolume = 200;
    bool shuffle = false;
    int repeatMode = 0;
    bool crossfade = false;
    int crossfadeMs = 3000;
    bool volumeLeveling = false;
    bool gapless = true;
    bool showVideoWhenAvailable = true;
    QString outputDevice;

    bool rescanOnStartup = true;
    bool scanPicturesOnStartup = true;
    bool scanVideosOnStartup = true;
    bool readEmbeddedArt = true;

    bool onlineArtLookup = true;
    bool updateAlbumInfoAfterScan = true;
    int artMaxEdge = 500;
    bool writeFolderJpgOnExplicitUpdate = true;
    bool writeTagsToFiles = false;
    QString acoustidClient;
    QString picturesFolder;
    QString videosFolder;
    bool videoIncludeSubfolders = false;

    QString ripFolder;
    QString ripPattern = QStringLiteral("%albumartist%/%album%/%track% %title%");
    QString ripFormat = QStringLiteral("flac");
    int ripQuality = 5;
    bool ripAddToLibrary = true;
    bool ripFetchArt = true;
    bool ripEject = false;

    int defaultReservedPercent = 0;
    bool defaultShuffleFill = false;
    bool defaultAutoSync = false;
    bool defaultVehicleProfile = false;

    bool streamEnabled = false;
    QString streamName = QStringLiteral("Linux Media Player");
    bool streamAllowAllLocal = true;
    QStringList streamAllowed;
    QStringList streamDenied;
    int streamPort = 50555;
    QString streamUuid;

    QString theme = QStringLiteral("zwiegnet-blue");
    bool privacyOnlineLookups = true;
    bool recordPlayHistory = true;
    int logLevel = 1;
    QString cachePath;
    QStringList pathMapOld;
    QStringList pathMapNew;

    QString googleClientId;
    bool googleYouTube = false;
    bool googleYouTubeAuto = false;
    int googleYouTubeMinutes = 0;
    bool googleIncludeLiked = false;
    QString googleAccountLabel;
    QString googleAuthScopes;
    QStringList googleYoutubePlaylistIds;

    static Settings defaults();
    static Settings load(QSettings &store);
    void save(QSettings &store) const;
    QStringList validate() const;
    QString toIni() const;
    static Settings fromIni(const QString &ini, QStringList *errors);

    bool neverDeletesSourceFiles() const { return true; }
};

QString settingsKeyStartupView();

} // namespace lmp
