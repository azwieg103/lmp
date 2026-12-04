// SPDX-License-Identifier: GPL-3.0-or-later

#include "Settings.h"

#include "Volume.h"

#include <QFile>
#include <QSettings>
#include <QTemporaryFile>

namespace lmp {
namespace {

int bounded(const QVariant &value, int fallback, int min, int max)
{
    bool ok = false;
    const int number = value.toInt(&ok);
    if (!ok) {
        return fallback;
    }
    return qBound(min, number, max);
}

QStringList lines(const QVariant &value)
{
    QStringList list = value.toStringList();
    if (list.size() == 1 && list.first().contains(QLatin1Char(','))) {
        list = list.first().split(QLatin1Char(','), Qt::SkipEmptyParts);
    }
    for (QString &entry : list) {
        entry = entry.trimmed();
    }
    list.removeAll(QString());
    return list;
}

} // namespace

Settings Settings::defaults()
{
    return Settings();
}

Settings Settings::load(QSettings &store)
{
    Settings settings;
    settings.startupView = bounded(store.value(QStringLiteral("startupView"), 1), 1, 0, 1);
    settings.visualization = bounded(store.value(QStringLiteral("visualization"), 1), 1, 0, 6);
    settings.maxVolume = bounded(store.value(QStringLiteral("maxVolume"), 200), 200, 100, 200);
    if (!volumeCeilingAllowed(settings.maxVolume)) {
        settings.maxVolume = 200;
    }
    settings.volume = bounded(store.value(QStringLiteral("volume"), 80), 80, 0, settings.maxVolume);
    settings.shuffle = store.value(QStringLiteral("shuffle"), false).toBool();
    settings.repeatMode = bounded(store.value(QStringLiteral("repeat"), 0), 0, 0, 2);
    settings.crossfade = store.value(QStringLiteral("crossfade"), false).toBool();
    settings.crossfadeMs = bounded(store.value(QStringLiteral("crossfadeMs"), 3000), 3000, 0, 15000);
    settings.volumeLeveling = store.value(QStringLiteral("volumeLeveling"), false).toBool();
    settings.gapless = store.value(QStringLiteral("gapless"), true).toBool();
    settings.showVideoWhenAvailable = store.value(QStringLiteral("showVideoWhenAvailable"), true).toBool();
    settings.outputDevice = store.value(QStringLiteral("outputDevice")).toString().trimmed();

    settings.rescanOnStartup = store.value(QStringLiteral("rescanOnStartup"), true).toBool();
    settings.scanPicturesOnStartup = store.value(QStringLiteral("scanPicturesOnStartup"), true).toBool();
    settings.scanVideosOnStartup = store.value(QStringLiteral("scanVideosOnStartup"), true).toBool();
    settings.readEmbeddedArt = store.value(QStringLiteral("readEmbeddedArt"), true).toBool();

    settings.onlineArtLookup = store.value(QStringLiteral("onlineArtLookup"), true).toBool();
    settings.updateAlbumInfoAfterScan = store.value(QStringLiteral("updateAlbumInfoAfterScan"), true).toBool();
    settings.artMaxEdge = bounded(store.value(QStringLiteral("artMaxEdge"), 500), 500, 100, 2000);
    settings.writeFolderJpgOnExplicitUpdate = store.value(QStringLiteral("writeFolderJpg"), true).toBool();
    settings.writeTagsToFiles = store.value(QStringLiteral("writeTagsToFiles"), false).toBool();
    settings.acoustidClient = store.value(QStringLiteral("acoustidClient")).toString().trimmed();
    settings.picturesFolder = store.value(QStringLiteral("picturesFolder")).toString().trimmed();
    settings.videosFolder = store.value(QStringLiteral("videosFolder")).toString().trimmed();
    settings.videoIncludeSubfolders = store.value(QStringLiteral("videoIncludeSubfolders"), false).toBool();

    settings.ripFolder = store.value(QStringLiteral("ripFolder")).toString();
    settings.ripPattern = store.value(QStringLiteral("ripPattern"), settings.ripPattern).toString();
    settings.ripFormat = store.value(QStringLiteral("ripFormat"), settings.ripFormat).toString().toLower();
    settings.ripQuality = bounded(store.value(QStringLiteral("ripQuality"), 5), 5, 0, 10);
    settings.ripAddToLibrary = store.value(QStringLiteral("ripAddToLibrary"), true).toBool();
    settings.ripFetchArt = store.value(QStringLiteral("ripFetchArt"), true).toBool();
    settings.ripEject = store.value(QStringLiteral("ripEject"), false).toBool();

    settings.defaultReservedPercent = bounded(store.value(QStringLiteral("defaultReservedPercent"), 0), 0, 0, 100);
    settings.defaultShuffleFill = store.value(QStringLiteral("defaultShuffleFill"), false).toBool();
    settings.defaultAutoSync = store.value(QStringLiteral("defaultAutoSync"), false).toBool();
    settings.defaultVehicleProfile = store.value(QStringLiteral("defaultVehicleProfile"), false).toBool();

    settings.streamEnabled = store.value(QStringLiteral("streamEnabled"), false).toBool();
    settings.streamName = store.value(QStringLiteral("streamName"), settings.streamName).toString().trimmed();
    settings.streamAllowAllLocal = store.value(QStringLiteral("streamAllowAllLocal"), true).toBool();
    settings.streamAllowed = lines(store.value(QStringLiteral("streamAllowed")));
    settings.streamDenied = lines(store.value(QStringLiteral("streamDenied")));
    settings.streamPort = bounded(store.value(QStringLiteral("streamPort"), 50555), 50555, 1024, 65535);
    settings.streamUuid = store.value(QStringLiteral("streamUuid")).toString().trimmed();

    settings.theme = store.value(QStringLiteral("theme"), settings.theme).toString();
    settings.privacyOnlineLookups = settings.onlineArtLookup;
    settings.recordPlayHistory = store.value(QStringLiteral("recordPlayHistory"), true).toBool();
    settings.logLevel = bounded(store.value(QStringLiteral("logLevel"), 1), 1, 0, 2);
    settings.cachePath = store.value(QStringLiteral("cachePath")).toString().trimmed();
    settings.googleClientId = store.value(QStringLiteral("googleClientId")).toString().trimmed();
    settings.googleYouTube = store.value(QStringLiteral("googleYouTube"), false).toBool();
    settings.googleYouTubeAuto = store.value(QStringLiteral("googleYouTubeAuto"), false).toBool();
    settings.googleYouTubeMinutes = bounded(store.value(QStringLiteral("googleYouTubeMinutes"), 0), 0, 0, 1440);
    settings.googleIncludeLiked = store.value(QStringLiteral("googleIncludeLiked"), false).toBool();
    settings.googleAccountLabel = store.value(QStringLiteral("googleAccountLabel")).toString();
    settings.googleAuthScopes = store.value(QStringLiteral("googleAuthScopes")).toString();
    settings.googleYoutubePlaylistIds = store.value(QStringLiteral("googleYoutubePlaylistIds")).toStringList();
    store.remove(QStringLiteral("googlePhotos"));
    store.remove(QStringLiteral("googlePhotosFolder"));
    const int maps = store.beginReadArray(QStringLiteral("pathMaps"));
    for (int i = 0; i < maps; ++i) {
        store.setArrayIndex(i);
        const QString oldPrefix = store.value(QStringLiteral("old")).toString();
        const QString newPrefix = store.value(QStringLiteral("new")).toString();
        if (!oldPrefix.isEmpty() && !newPrefix.isEmpty()) {
            settings.pathMapOld.append(oldPrefix);
            settings.pathMapNew.append(newPrefix);
        }
    }
    store.endArray();
    if (settings.streamName.isEmpty()) {
        settings.streamName = QStringLiteral("Linux Media Player");
    }
    if (settings.theme != QLatin1String("zwiegnet-blue")) {
        settings.theme = QStringLiteral("zwiegnet-blue");
    }
    return settings;
}

void Settings::save(QSettings &store) const
{
    const Settings &settings = *this;
    store.setValue(QStringLiteral("startupView"), settings.startupView);
    store.setValue(QStringLiteral("visualization"), settings.visualization);
    store.setValue(QStringLiteral("volume"), settings.volume);
    store.setValue(QStringLiteral("maxVolume"), settings.maxVolume);
    store.setValue(QStringLiteral("shuffle"), settings.shuffle);
    store.setValue(QStringLiteral("repeat"), settings.repeatMode);
    store.setValue(QStringLiteral("crossfade"), settings.crossfade);
    store.setValue(QStringLiteral("crossfadeMs"), settings.crossfadeMs);
    store.setValue(QStringLiteral("volumeLeveling"), settings.volumeLeveling);
    store.setValue(QStringLiteral("gapless"), settings.gapless);
    store.setValue(QStringLiteral("showVideoWhenAvailable"), settings.showVideoWhenAvailable);
    store.setValue(QStringLiteral("outputDevice"), settings.outputDevice);
    store.setValue(QStringLiteral("rescanOnStartup"), settings.rescanOnStartup);
    store.setValue(QStringLiteral("scanPicturesOnStartup"), settings.scanPicturesOnStartup);
    store.setValue(QStringLiteral("scanVideosOnStartup"), settings.scanVideosOnStartup);
    store.setValue(QStringLiteral("readEmbeddedArt"), settings.readEmbeddedArt);
    store.setValue(QStringLiteral("onlineArtLookup"), settings.onlineArtLookup);
    store.setValue(QStringLiteral("updateAlbumInfoAfterScan"), settings.updateAlbumInfoAfterScan);
    store.setValue(QStringLiteral("artMaxEdge"), settings.artMaxEdge);
    store.setValue(QStringLiteral("writeFolderJpg"), settings.writeFolderJpgOnExplicitUpdate);
    store.setValue(QStringLiteral("writeTagsToFiles"), settings.writeTagsToFiles);
    store.setValue(QStringLiteral("acoustidClient"), settings.acoustidClient);
    store.setValue(QStringLiteral("picturesFolder"), settings.picturesFolder);
    store.setValue(QStringLiteral("videosFolder"), settings.videosFolder);
    store.setValue(QStringLiteral("videoIncludeSubfolders"), settings.videoIncludeSubfolders);
    store.setValue(QStringLiteral("ripFolder"), settings.ripFolder);
    store.setValue(QStringLiteral("ripPattern"), settings.ripPattern);
    store.setValue(QStringLiteral("ripFormat"), settings.ripFormat);
    store.setValue(QStringLiteral("ripQuality"), settings.ripQuality);
    store.setValue(QStringLiteral("ripAddToLibrary"), settings.ripAddToLibrary);
    store.setValue(QStringLiteral("ripFetchArt"), settings.ripFetchArt);
    store.setValue(QStringLiteral("ripEject"), settings.ripEject);
    store.setValue(QStringLiteral("defaultReservedPercent"), settings.defaultReservedPercent);
    store.setValue(QStringLiteral("defaultShuffleFill"), settings.defaultShuffleFill);
    store.setValue(QStringLiteral("defaultAutoSync"), settings.defaultAutoSync);
    store.setValue(QStringLiteral("defaultVehicleProfile"), settings.defaultVehicleProfile);
    store.setValue(QStringLiteral("streamEnabled"), settings.streamEnabled);
    store.setValue(QStringLiteral("streamName"), settings.streamName);
    store.setValue(QStringLiteral("streamAllowAllLocal"), settings.streamAllowAllLocal);
    store.setValue(QStringLiteral("streamAllowed"), settings.streamAllowed);
    store.setValue(QStringLiteral("streamDenied"), settings.streamDenied);
    store.setValue(QStringLiteral("streamPort"), settings.streamPort);
    store.setValue(QStringLiteral("streamUuid"), settings.streamUuid);
    store.setValue(QStringLiteral("recordPlayHistory"), settings.recordPlayHistory);
    store.setValue(QStringLiteral("theme"), QStringLiteral("zwiegnet-blue"));
    store.setValue(QStringLiteral("logLevel"), settings.logLevel);
    store.setValue(QStringLiteral("cachePath"), settings.cachePath);
    store.setValue(QStringLiteral("googleClientId"), settings.googleClientId);
    store.setValue(QStringLiteral("googleYouTube"), settings.googleYouTube);
    store.setValue(QStringLiteral("googleYouTubeAuto"), settings.googleYouTubeAuto);
    store.setValue(QStringLiteral("googleYouTubeMinutes"), settings.googleYouTubeMinutes);
    store.setValue(QStringLiteral("googleIncludeLiked"), settings.googleIncludeLiked);
    store.setValue(QStringLiteral("googleAccountLabel"), settings.googleAccountLabel);
    store.setValue(QStringLiteral("googleAuthScopes"), settings.googleAuthScopes);
    store.setValue(QStringLiteral("googleYoutubePlaylistIds"), settings.googleYoutubePlaylistIds);
    store.remove(QStringLiteral("googlePhotos"));
    store.remove(QStringLiteral("googlePhotosFolder"));
    store.beginWriteArray(QStringLiteral("pathMaps"));
    const int maps = qMin(settings.pathMapOld.size(), settings.pathMapNew.size());
    for (int i = 0; i < maps; ++i) {
        store.setArrayIndex(i);
        store.setValue(QStringLiteral("old"), settings.pathMapOld.at(i));
        store.setValue(QStringLiteral("new"), settings.pathMapNew.at(i));
    }
    store.endArray();
    store.sync();
}

QStringList Settings::validate() const
{
    QStringList errors;
    if (startupView < 0 || startupView > 1) {
        errors.append(QStringLiteral("Startup view must be Library or Now Playing."));
    }
    if (visualization < 0 || visualization > 6) {
        errors.append(QStringLiteral("Visualization must be one of the Now Playing styles."));
    }
    if (!volumeCeilingAllowed(maxVolume)) {
        errors.append(QStringLiteral("Max volume must be 100, 125, 150, or 200 percent."));
    }
    if (volume < 0 || volume > maxVolume) {
        errors.append(QStringLiteral("Volume must be from 0 up to the chosen maximum."));
    }
    if (repeatMode < 0 || repeatMode > 2) {
        errors.append(QStringLiteral("Repeat mode is off, all, or one."));
    }
    if (crossfadeMs < 0 || crossfadeMs > 15000) {
        errors.append(QStringLiteral("Crossfade must be from 0 to 15000 milliseconds."));
    }
    if (artMaxEdge < 100 || artMaxEdge > 2000) {
        errors.append(QStringLiteral("Album art size must be from 100 to 2000 pixels."));
    }
    if (ripFormat != QLatin1String("flac") && ripFormat != QLatin1String("mp3") && ripFormat != QLatin1String("ogg")
        && ripFormat != QLatin1String("wav")) {
        errors.append(QStringLiteral("Rip format must be flac, mp3, ogg, or wav."));
    }
    if (!ripPattern.contains(QLatin1String("%title%")) && !ripPattern.contains(QLatin1String("%track%"))) {
        errors.append(QStringLiteral("The rip file name must include %title% or %track%."));
    }
    if (ripQuality < 0 || ripQuality > 10) {
        errors.append(QStringLiteral("Rip quality must be from 0 to 10."));
    }
    if (defaultReservedPercent < 0 || defaultReservedPercent > 100) {
        errors.append(QStringLiteral("Reserved space must be from 0 to 100 percent."));
    }
    if (streamName.trimmed().isEmpty() || streamName.size() > 64) {
        errors.append(QStringLiteral("The streaming name must be 1 to 64 characters."));
    }
    if (streamPort < 1024 || streamPort > 65535) {
        errors.append(QStringLiteral("The streaming port must be from 1024 to 65535."));
    }
    if (logLevel < 0 || logLevel > 2) {
        errors.append(QStringLiteral("Log level must be error, info, or debug."));
    }
    if (theme != QLatin1String("zwiegnet-blue")) {
        errors.append(QStringLiteral("The only theme is the Zwiegnet blue theme."));
    }
    return errors;
}

QString Settings::toIni() const
{
    QTemporaryFile file;
    if (!file.open()) {
        return {};
    }
    const QString path = file.fileName();
    file.close();
    QSettings store(path, QSettings::IniFormat);
    save(store);
    QFile reader(path);
    if (!reader.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(reader.readAll());
}

Settings Settings::fromIni(const QString &ini, QStringList *errors)
{
    QTemporaryFile file;
    if (!file.open()) {
        if (errors) {
            errors->append(QStringLiteral("Could not read the settings text."));
        }
        return defaults();
    }
    file.write(ini.toUtf8());
    file.flush();
    QSettings store(file.fileName(), QSettings::IniFormat);
    Settings settings = load(store);
    const QStringList problems = settings.validate();
    if (errors) {
        *errors = problems;
    }
    return problems.isEmpty() ? settings : defaults();
}

QString settingsKeyStartupView()
{
    return QStringLiteral("startupView");
}

} // namespace lmp
