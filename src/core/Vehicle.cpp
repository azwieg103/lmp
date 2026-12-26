#include <QDebug>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Vehicle.h"

#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace lmp {
namespace {

QString limitText(int value)
{
    return value > 0 ? QString::number(value) : QStringLiteral("no limit");
}

QStringList stagingEntries(const QString &temp)
{
    return QDir(temp).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
}

void restoreStagedTracks(const QDir &dir, const QString &temp, const QStringList &names)
{
    for (const QString &name : names) {
        const QString staged = QDir(temp).filePath(name);
        if (!QFileInfo::exists(staged)) {
            continue;
        }
        const QString original = dir.filePath(name);
        if (QFileInfo::exists(original)) {
            continue;
        }
        QFile::rename(staged, original);
    }
}

void finishFailedRewrite(const QDir &dir, const QString &temp, const QStringList &names, QString *error,
                         const QString &message)
{
    restoreStagedTracks(dir, temp, names);
    if (stagingEntries(temp).isEmpty()) {
        QDir().rmdir(temp);
    }
    if (!error) {
        return;
    }
    *error = message;
    if (!stagingEntries(temp).isEmpty()) {
        *error += QStringLiteral(" Remaining tracks were left in %1.").arg(temp);
    }
}

QString clipComponent(QString name, int maxLen, bool isFile)
{
    if (maxLen <= 0 || name.size() <= maxLen) {
        return name;
    }
    QString extension;
    QString stem = name;
    if (isFile) {
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && dot < name.size() - 1) {
            extension = name.mid(dot);
            stem = name.left(dot);
        }
    }
    if (extension.size() >= maxLen) {
        name = name.left(maxLen);
    } else {
        stem.truncate(maxLen - extension.size());
        while (!stem.isEmpty() && (stem.endsWith(QLatin1Char(' ')) || stem.endsWith(QLatin1Char('.')))) {
            stem.chop(1);
        }
        if (stem.isEmpty()) {
            stem = QStringLiteral("Track");
        }
        name = stem + extension;
        if (name.size() > maxLen) {
            name.truncate(maxLen);
        }
    }
    if (!name.isEmpty() && name.back().isHighSurrogate()) {
        name.chop(1);
    }
    while (name.size() > 1 && (name.endsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char('.')))) {
        if (isFile && !extension.isEmpty() && name.endsWith(extension)) {
            break;
        }
        name.chop(1);
    }
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")) {
        name = isFile ? QStringLiteral("Track.dat") : QStringLiteral("Folder");
    }
    return name;
}

QStringList flattenParts(QStringList parts, int maxDepth, int maxName)
{
    if (maxDepth <= 0) {
        return parts;
    }
    if (maxDepth < 1) {
        maxDepth = 1;
    }
    while (parts.size() > maxDepth) {
        if (parts.size() <= 1) {
            break;
        }
        if (parts.size() == 2) {
            parts = {parts.last()};
            break;
        }
        const int dir = parts.size() - 3;
        QString merged = parts.at(dir) + QStringLiteral(" - ") + parts.at(dir + 1);
        merged = clipComponent(merged, maxName, false);
        parts[dir] = merged;
        parts.removeAt(dir + 1);
    }
    return parts;
}

QString withCopySuffix(const QString &path, int copy)
{
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    const QString folder = slash < 0 ? QString() : path.left(slash);
    const QString file = slash < 0 ? path : path.mid(slash + 1);
    const int dot = file.lastIndexOf(QLatin1Char('.'));
    const QString stem = dot > 0 ? file.left(dot) : file;
    const QString extension = dot > 0 ? file.mid(dot) : QString();
    const QString renamed = stem + QStringLiteral(" (%1)").arg(copy) + extension;
    return folder.isEmpty() ? renamed : folder + QLatin1Char('/') + renamed;
}

QString parentOf(const QString &path)
{
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

QString fileNameOf(const QString &path)
{
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? path : path.mid(slash + 1);
}

struct Slot {
    QString libraryKey;
    QString sourcePath;
    QString title;
    QString playlistName;
    qint64 sizeBytes = 0;
    qint64 sourceMtime = 0;
    QString oldPath;
    QString newPath;
    bool wasUnchanged = false;
    bool onDevice = false;
    int originalIndex = 0;
    QString sortArtist;
    QString sortAlbum;
    QString sortTitle;
    int sortTrack = 0;
    bool drop = false;
};

void parseSort(Slot &slot, const QString &path)
{
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() >= 4 && parts.first().compare(QLatin1String("Music"), Qt::CaseInsensitive) == 0) {
        slot.sortArtist = parts.at(1);
        slot.sortAlbum = parts.at(2);
    } else if (parts.size() >= 3) {
        slot.sortArtist = parts.at(parts.size() - 3);
        slot.sortAlbum = parts.at(parts.size() - 2);
    } else if (parts.size() == 2) {
        slot.sortAlbum = parts.at(0);
    }
    const QString file = parts.isEmpty() ? path : parts.last();
    slot.sortTitle = QFileInfo(file).completeBaseName();
    static const QRegularExpression number(QStringLiteral("^(\\d+)\\s"));
    const QRegularExpressionMatch match = number.match(slot.sortTitle);
    if (match.hasMatch()) {
        slot.sortTrack = match.captured(1).toInt();
    }
}

bool playbackLess(const Slot &a, const Slot &b)
{
    const int artist = QString::compare(a.sortArtist, b.sortArtist, Qt::CaseInsensitive);
    if (artist != 0) {
        return artist < 0;
    }
    const int album = QString::compare(a.sortAlbum, b.sortAlbum, Qt::CaseInsensitive);
    if (album != 0) {
        return album < 0;
    }
    if (a.sortTrack != b.sortTrack) {
        return a.sortTrack < b.sortTrack;
    }
    const int title = QString::compare(a.sortTitle, b.sortTitle, Qt::CaseInsensitive);
    if (title != 0) {
        return title < 0;
    }
    return a.originalIndex < b.originalIndex;
}

int folderCount(const QList<Slot> &items)
{
    QSet<QString> dirs;
    for (const Slot &slot : items) {
        if (slot.drop) {
            continue;
        }
        QString dir = parentOf(slot.newPath);
        while (!dir.isEmpty()) {
            dirs.insert(dir.toLower());
            dir = parentOf(dir);
        }
    }
    return dirs.size();
}

QString splitFolder(const QString &parent, int chunk, int maxName)
{
    if (parent.isEmpty()) {
        return QStringLiteral("Music (%1)").arg(chunk + 1);
    }
    QStringList parts = parent.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const QString suffix = QStringLiteral(" (%1)").arg(chunk + 1);
    int room = maxName > 0 ? maxName - suffix.size() : parts.last().size();
    if (room < 1) {
        room = 1;
    }
    QString last = parts.last();
    last.truncate(room);
    while (last.endsWith(QLatin1Char(' ')) || last.endsWith(QLatin1Char('.'))) {
        last.chop(1);
    }
    if (last.isEmpty()) {
        last = QStringLiteral("Folder");
    }
    parts.last() = last + suffix;
    return parts.join(QLatin1Char('/'));
}

void addRemoval(SyncPlan &plan, QSet<QString> &removing, const QString &key, const QString &path, const QString &title)
{
    if (path.isEmpty()) {
        return;
    }
    const QString lower = path.toLower();
    if (removing.contains(lower)) {
        return;
    }
    PlannedRemoval removal;
    removal.libraryKey = key;
    removal.relativePath = path;
    removal.title = title;
    plan.removals.append(removal);
    removing.insert(lower);
}

} // namespace

VehicleProfile strictVehicleProfile()
{
    VehicleProfile profile;
    profile.enabled = true;
    profile.maxFilesPerFolder = 255;
    profile.maxFolders = 255;
    profile.maxTracks = 999;
    profile.maxDepth = 3;
    profile.maxNameLength = 32;
    return profile;
}

VehicleProfile typicalVehicleProfile()
{
    VehicleProfile profile;
    profile.enabled = true;
    profile.maxFilesPerFolder = 255;
    profile.maxFolders = 512;
    profile.maxTracks = 2500;
    profile.maxDepth = 8;
    profile.maxNameLength = 64;
    return profile;
}

VehicleProfile largeVehicleProfile()
{
    VehicleProfile profile = typicalVehicleProfile();
    profile.maxFolders = 999;
    profile.maxTracks = 9999;
    return profile;
}

VehicleProfile buickRegal2017Profile()
{
    VehicleProfile profile = typicalVehicleProfile();
    profile.buickModelYear = 2017;
    profile.maxTracks = 14500;
    profile.maxFolders = 0;
    profile.maxDepth = 5;
    profile.skipPlaylists = false;
    profile.skipArtwork = false;
    profile.sortForPlayback = false;
    return profile;
}

VehicleProfile buickRegal2013Profile()
{
    VehicleProfile profile = buickRegal2017Profile();
    profile.buickModelYear = 2013;
    profile.maxTracks = 9500;
    return profile;
}

// Negative legacy model IDs distinguish other makes without a database migration.
// Limits are editable compatibility defaults, not certified radio capacities.
VehicleProfile ram2016Profile()
{
    VehicleProfile profile = typicalVehicleProfile();
    profile.buickModelYear = -2016;
    profile.maxTracks = 2500;
    profile.maxDepth = 5;
    profile.skipArtwork = false;
    return profile;
}

VehicleProfile malibu2013Profile()
{
    VehicleProfile profile = buickRegal2013Profile();
    profile.buickModelYear = -2013;
    profile.maxTracks = 2500;
    profile.maxFolders = 512;
    return profile;
}

VehicleProfile vehicleProfileForPreset(VehiclePreset preset)
{
    switch (preset) {
    case VehiclePreset::Ram2016:
        return ram2016Profile();
    case VehiclePreset::Malibu2013:
        return malibu2013Profile();
    case VehiclePreset::BuickRegal2013:
        return buickRegal2013Profile();
    case VehiclePreset::BuickRegal2017:
        return buickRegal2017Profile();
    case VehiclePreset::Strict:
        return strictVehicleProfile();
    case VehiclePreset::Large:
        return largeVehicleProfile();
    case VehiclePreset::Typical:
        break;
    }
    return typicalVehicleProfile();
}

VehicleProfile vehicleProfileFromDevice(const DeviceRecord &device)
{
    VehicleProfile profile;
    profile.enabled = device.vehicleEnabled;
    profile.buickModelYear = device.buickModelYear;
    if (!profile.buickModelYear && device.vehicleMaxFolders == 0 && device.vehicleMaxDepth == 5
        && device.vehicleMaxFiles == 255) {
        profile.buickModelYear = device.vehicleMaxTracks == 9500 ? 2013 : 2017;
    }
    profile.maxFilesPerFolder = device.vehicleMaxFiles;
    profile.maxFolders = device.vehicleMaxFolders;
    profile.maxTracks = device.vehicleMaxTracks;
    profile.maxDepth = device.vehicleMaxDepth;
    profile.maxNameLength = device.vehicleMaxName;
    profile.skipPlaylists = device.vehicleSkipPlaylists;
    profile.skipArtwork = device.vehicleSkipArtwork;
    profile.hideRelationship = device.vehicleHideRelationship;
    profile.sortForPlayback = device.vehicleSort;
    return profile;
}

void storeVehicleProfile(DeviceRecord &device, const VehicleProfile &profile)
{
    device.vehicleEnabled = profile.enabled;
    device.buickModelYear = profile.buickModelYear;
    device.vehicleMaxFiles = profile.maxFilesPerFolder;
    device.vehicleMaxFolders = profile.maxFolders;
    device.vehicleMaxTracks = profile.maxTracks;
    device.vehicleMaxDepth = profile.maxDepth;
    device.vehicleMaxName = profile.maxNameLength;
    device.vehicleSkipPlaylists = profile.skipPlaylists;
    device.vehicleSkipArtwork = profile.skipArtwork;
    device.vehicleHideRelationship = profile.hideRelationship;
    device.vehicleSort = profile.sortForPlayback;
}

SyncPlan applyVehicleProfile(SyncPlan plan, const VehicleProfile &profile, const std::atomic<bool> *cancel)
{
    if (!profile.enabled) {
        return plan;
    }

    const bool simplifyMp3 = profile.buickModelYear != 0;
    QHash<QString, ManifestTrack> previous;
    for (const auto &track : plan.baseline.tracks) previous.insert(track.libraryKey, track);
    QHash<QString, int> revisions;
    if (simplifyMp3) {
        for (const auto &track : plan.baseline.tracks) revisions.insert(track.libraryKey, track.metadataRevision);
    }
    QSet<QString> removing;
    for (const PlannedRemoval &removal : plan.removals) {
        if (cancel && cancel->load()) return {};
        removing.insert(removal.relativePath.toLower());
    }
    if (profile.skipPlaylists) {
        for (const ManifestPlaylist &playlist : plan.baseline.playlists) {
            addRemoval(plan, removing, QStringLiteral("lmp:playlist:") + playlist.name, playlist.relativePath, playlist.name);
        }
        plan.playlists.clear();
    }
    if (profile.skipArtwork) {
        for (const ManifestTrack &track : plan.baseline.tracks) {
            if (track.libraryKey.startsWith(QLatin1String("lmp:art:"))) {
                addRemoval(plan, removing, track.libraryKey, track.relativePath, track.title);
            }
        }
        plan.artwork.clear();
    }

    QList<Slot> items;
    items.reserve(plan.copies.size() + plan.unchanged.size());
    int index = 0;
    int shortened = 0;
    int flattened = 0;
    for (const PlannedCopy &copy : plan.copies) {
        if (cancel && cancel->load()) return {};
        Slot slot;
        slot.libraryKey = copy.libraryKey;
        slot.sourcePath = copy.sourcePath;
        slot.title = copy.title;
        slot.playlistName = copy.playlistName;
        slot.sizeBytes = copy.sizeBytes;
        slot.sourceMtime = copy.sourceMtime;
        slot.oldPath = copy.relativePath;
        slot.onDevice = copy.hadPrevious;
        slot.originalIndex = index++;
        parseSort(slot, copy.relativePath);
        const int before = copy.relativePath.size();
        QStringList parts = copy.relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (int i = 0; i < parts.size(); ++i) {
            const QString clipped = clipComponent(simplifyMp3 && i + 1 < parts.size() ? parts.at(i).normalized(QString::NormalizationForm_C).simplified() : parts.at(i), profile.maxNameLength, i + 1 == parts.size());
            if (clipped.size() != parts.at(i).size()) {
                ++shortened;
            }
            parts[i] = clipped;
        }
        const int depthBefore = parts.size();
        parts = flattenParts(parts, profile.maxDepth, profile.maxNameLength);
        if (parts.size() < depthBefore) {
            ++flattened;
        }
        slot.newPath = parts.join(QLatin1Char('/'));
        Q_UNUSED(before);
        items.append(slot);
    }
    for (const SyncItemResult &kept : plan.unchanged) {
        if (cancel && cancel->load()) return {};
        Slot slot;
        slot.libraryKey = kept.libraryKey;
        slot.sourcePath = kept.sourcePath;
        slot.title = kept.title;
        slot.playlistName = kept.playlistName;
        slot.sizeBytes = kept.sizeBytes;
        slot.sourceMtime = kept.sourceMtime;
        slot.oldPath = kept.relativePath;
        slot.wasUnchanged = true;
        slot.onDevice = true;
        slot.originalIndex = index++;
        parseSort(slot, kept.relativePath);
        QStringList parts = kept.relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (int i = 0; i < parts.size(); ++i) {
            const QString clipped = clipComponent(simplifyMp3 && i + 1 < parts.size() ? parts.at(i).normalized(QString::NormalizationForm_C).simplified() : parts.at(i), profile.maxNameLength, i + 1 == parts.size());
            if (clipped.size() != parts.at(i).size()) {
                ++shortened;
            }
            parts[i] = clipped;
        }
        const int depthBefore = parts.size();
        parts = flattenParts(parts, profile.maxDepth, profile.maxNameLength);
        if (parts.size() < depthBefore) {
            ++flattened;
        }
        slot.newPath = parts.join(QLatin1Char('/'));
        items.append(slot);
    }

    QHash<QString, int> priority;
    for (int i = 0; i < plan.selectionOrder.size(); ++i) priority.insert(plan.selectionOrder.at(i), i);
    for (auto &slot : items) slot.originalIndex = priority.value(slot.libraryKey, slot.originalIndex);
    // Keep duplicate selection independent of whether a track needs copying.
    std::stable_sort(items.begin(), items.end(), [](const Slot &a, const Slot &b) {
        if (a.originalIndex != b.originalIndex) return a.originalIndex < b.originalIndex;
        return a.libraryKey < b.libraryKey;
    });
    QHash<QString, QString> exclusionReasons;
    int unsupported = 0;
    if (simplifyMp3) {
        const QSet<QString> supported = {QStringLiteral("mp3"), QStringLiteral("wma"), QStringLiteral("aac"), QStringLiteral("m4a"), QStringLiteral("aif"), QStringLiteral("aiff")};
        for (auto &slot : items) {
            if (!supported.contains(QFileInfo(slot.newPath).suffix().toLower())) {
                slot.drop = true;
                exclusionReasons.insert(slot.libraryKey, QStringLiteral("Unsupported audio format"));
                ++unsupported;
            }
        }
        if (unsupported) plan.notices.append(QStringLiteral("Buick compatibility: %1 tracks with unsupported file extensions skipped.").arg(unsupported));
    }
    // Preserve every distinct library key in vehicle profiles as well.
    int foldersSplit = 0;
    if (profile.maxFilesPerFolder > 0) {
        QHash<QString, QList<int>> groups;
        for (int i = 0; i < items.size(); ++i) {
            if (!items.at(i).drop) groups[parentOf(items.at(i).newPath).toLower()].append(i);
        }
        for (QList<int> indices : groups) {
            if (indices.size() <= profile.maxFilesPerFolder) {
                continue;
            }
            std::sort(indices.begin(), indices.end(), [&](int a, int b) { return playbackLess(items.at(a), items.at(b)); });
            const QString parent = parentOf(items.at(indices.first()).newPath);
            if (parent.isEmpty() && profile.maxDepth == 1) {
                continue;
            }
            ++foldersSplit;
            for (int n = 0; n < indices.size(); ++n) {
                const int chunk = n / profile.maxFilesPerFolder;
                if (chunk == 0) {
                    continue;
                }
                const QString folder = splitFolder(parent, chunk, profile.maxNameLength);
                const QString file = fileNameOf(items.at(indices.at(n)).newPath);
                items[indices.at(n)].newPath = folder.isEmpty() ? file : folder + QLatin1Char('/') + file;
            }
        }
    }

    QSet<QString> used;
    for (const auto &path : plan.blockedRelativePaths) used.insert(path.toLower());
    QList<int> order;
    order.reserve(items.size());
    for (int i = 0; i < items.size(); ++i) {
        if (cancel && cancel->load()) return {};
        order.append(i);
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) { return items.at(a).originalIndex < items.at(b).originalIndex; });
    // Reserve compatible existing destinations before assigning new collision suffixes.
    // A stable library key must not change filenames merely because selection order changes.
    QSet<int> retained;
    for (int slotIndex : order) {
        if (cancel && cancel->load()) return {};
        Slot &slot = items[slotIndex];
        if (slot.drop) continue;
        const auto prior = previous.value(slot.libraryKey);
        if (prior.relativePath.isEmpty() || prior.sizeBytes != slot.sizeBytes ||
            prior.sourceMtime != slot.sourceMtime || prior.compressionKbps != plan.compressionKbps) continue;
        if (parentOf(prior.relativePath).compare(parentOf(slot.newPath), Qt::CaseInsensitive) != 0) continue;
        const auto key = prior.relativePath.toLower();
        if (used.contains(key)) continue;
        bool compatible = prior.relativePath.compare(slot.newPath, Qt::CaseInsensitive) == 0;
        for (int suffix = 2; !compatible && suffix <= items.size() + 1; ++suffix) {
            if (withCopySuffix(slot.newPath, suffix).compare(prior.relativePath, Qt::CaseInsensitive) == 0) compatible = true;
            if (suffix >= 32) break;
        }
        if (!compatible) continue;
        slot.newPath = prior.relativePath;
        used.insert(key);
        retained.insert(slotIndex);
    }
    for (int slotIndex : order) {
        if (cancel && cancel->load()) return {};
        if (retained.contains(slotIndex)) continue;
        Slot &slot = items[slotIndex];
        if (slot.drop) continue;
        QString path = slot.newPath;
        QString lower = path.toLower();
        int copy = 2;
        while (used.contains(lower)) {
            path = withCopySuffix(slot.newPath, copy++);
            lower = path.toLower();
        }
        slot.newPath = path;
        used.insert(lower);
    }

    if (profile.maxFilesPerFolder > 0) {
        QHash<QString, QList<int>> groups;
        for (int i = 0; i < items.size(); ++i) {
            if (!items.at(i).drop)
                groups[parentOf(items.at(i).newPath).toLower()].append(i);
        }
        for (auto &indices : groups) {
            if (indices.size() <= profile.maxFilesPerFolder) continue;
            std::sort(indices.begin(), indices.end(), [&](int a, int b) {
                return items.at(a).originalIndex > items.at(b).originalIndex;
            });
            const int excess = indices.size() - profile.maxFilesPerFolder;
            for (int i = 0; i < excess; ++i) items[indices.at(i)].drop = true;
        }
    }
    if (profile.maxFolders > 0) {
        // Keep the longest prefix that fits, equivalent to dropping the
        // last surviving item repeatedly, without rescanning the library.
        QSet<QString> folders;
        for (int index : order) {
            auto &slot = items[index];
            if (slot.drop) continue;
            for (auto dir = parentOf(slot.newPath); !dir.isEmpty(); dir = parentOf(dir))
                folders.insert(dir.toLower());
            if (folders.size() > profile.maxFolders) slot.drop = true;
        }
    }
    if (profile.maxTracks > 0) {
        QList<int> kept;
        for (int i = 0; i < items.size(); ++i) {
            if (!items.at(i).drop) {
                kept.append(i);
            }
        }
        std::sort(kept.begin(), kept.end(), [&](int a, int b) {
            return items.at(a).originalIndex > items.at(b).originalIndex;
        });
        while (kept.size() > profile.maxTracks) {
            items[kept.takeFirst()].drop = true;
        }
    }

    plan.copies.clear();
    plan.unchanged.clear();
    int dropped = 0;
    qint64 bytes = 0;
    QList<int> writeOrder;
    for (int i = 0; i < items.size(); ++i) {
        if (cancel && cancel->load()) return {};
        const Slot &slot = items.at(i);
        if (!slot.drop) {
            writeOrder.append(i);
            continue;
        }
        if (!exclusionReasons.contains(slot.libraryKey)) ++dropped;
        if (slot.onDevice) {
            addRemoval(plan, removing, slot.libraryKey, slot.oldPath, slot.title);
        }
        SyncItemResult item;
        item.libraryKey = slot.libraryKey;
        item.title = slot.title;
        item.relativePath = slot.oldPath;
        item.playlistName = slot.playlistName;
        item.sourcePath = slot.sourcePath;
        item.sizeBytes = slot.sizeBytes;
        item.sourceMtime = slot.sourceMtime;
        item.status = SyncStatus::ExceedsVehicleLimit;
        item.message = exclusionReasons.value(slot.libraryKey, syncStatusText(SyncStatus::ExceedsVehicleLimit));
        plan.skipped.append(item);
    }
    if (profile.sortForPlayback) {
        std::sort(writeOrder.begin(), writeOrder.end(), [&](int a, int b) { return playbackLess(items.at(a), items.at(b)); });
    }
    QHash<QString, QList<PlannedArt>> artworkByFolder;
    for (const auto &art : plan.artwork) artworkByFolder[parentOf(art.relativePath)].append(art);
    plan.artwork.clear();
    QSet<QString> finalArtwork;
    for (int index : writeOrder) {
        if (cancel && cancel->load()) return {};
        const Slot &slot = items.at(index);
        const auto prior = previous.value(slot.libraryKey);
        for (auto art : artworkByFolder.value(parentOf(slot.oldPath))) {
            const QString folder = parentOf(slot.newPath);
            const QString file = fileNameOf(art.relativePath);
            art.relativePath = folder.isEmpty() ? file : folder + QLatin1Char('/') + file;
            const QString lower = art.relativePath.toLower();
            if (used.contains(lower) || finalArtwork.contains(lower)) continue;
            art.libraryKey = QStringLiteral("lmp:art:") + art.relativePath;
            finalArtwork.insert(lower);
            plan.artwork.append(art);
        }
        const bool samePath = prior.relativePath.compare(slot.newPath, Qt::CaseInsensitive) == 0;
        const bool needsOptimization = plan.simplifyMp3Tags && QFileInfo(slot.newPath).suffix().compare(QLatin1String("mp3"), Qt::CaseInsensitive) == 0 && prior.metadataRevision < 7;
        const bool stay = samePath && prior.sizeBytes == slot.sizeBytes && prior.sourceMtime == slot.sourceMtime
            && prior.compressionKbps == plan.compressionKbps && !needsOptimization;
        if (!prior.relativePath.isEmpty() && !samePath) {
            addRemoval(plan, removing, slot.libraryKey, prior.relativePath, slot.title);
        }
        if (stay) {
            SyncItemResult item;
            item.libraryKey = slot.libraryKey;
            item.title = slot.title;
            item.relativePath = slot.newPath;
            item.playlistName = slot.playlistName;
            item.sourcePath = slot.sourcePath;
            item.sizeBytes = slot.sizeBytes;
            item.sourceMtime = slot.sourceMtime;
            item.status = SyncStatus::Unchanged;
            item.message = syncStatusText(SyncStatus::Unchanged);
            plan.unchanged.append(item);
            continue;
        }
        qInfo() << "SYNC plan update" << slot.libraryKey << "old" << prior.relativePath << "new" << slot.newPath
                << "sizeMatch" << (prior.sizeBytes == slot.sizeBytes) << "mtimeMatch" << (prior.sourceMtime == slot.sourceMtime)
                << "compressionMatch" << (prior.compressionKbps == plan.compressionKbps) << "revision" << prior.metadataRevision;
        PlannedCopy copy;
        copy.libraryKey = slot.libraryKey;
        copy.sourcePath = slot.sourcePath;
        copy.relativePath = slot.newPath;
        copy.title = slot.title;
        copy.playlistName = slot.playlistName;
        copy.sizeBytes = slot.sizeBytes;
        copy.sourceMtime = slot.sourceMtime;
        plan.copies.append(copy);
        bytes += copy.sizeBytes;
    }
    for (const auto &art : plan.baseline.tracks)
        if (art.libraryKey.startsWith(QLatin1String("lmp:art:")) && !finalArtwork.contains(art.relativePath.toLower()))
            addRemoval(plan, removing, art.libraryKey, art.relativePath, art.title);
    QSet<QString> finalPaths = finalArtwork;
    for (const auto &item : plan.copies) finalPaths.insert(item.relativePath.toLower());
    for (const auto &item : plan.unchanged) finalPaths.insert(item.relativePath.toLower());
    for (const auto &playlist : plan.playlists) finalPaths.insert(playlist.relativePath.toLower());
    for (const auto &track : plan.baseline.tracks) {
        if (!finalPaths.contains(track.relativePath.toLower()))
            addRemoval(plan, removing, track.libraryKey, track.relativePath, track.title);
    }
    for (const auto &playlist : plan.baseline.playlists) {
        if (!finalPaths.contains(playlist.relativePath.toLower()))
            addRemoval(plan, removing, QStringLiteral("lmp:playlist:") + playlist.name, playlist.relativePath, playlist.name);
    }
    plan.removals.removeIf([&](const PlannedRemoval &item) { return finalPaths.contains(item.relativePath.toLower()); });
    plan.bytesToCopy = bytes;
    plan.relationshipFile = profile.hideRelationship ? QStringLiteral(".LMPSync.xml") : QStringLiteral("WMPInfo.xml");
    plan.orderDirectories = profile.sortForPlayback;
    plan.simplifyMp3Tags = true;

    if (dropped > 0) {
        plan.notices.append(QStringLiteral(
                                "Warning: %1 tracks were left off the device because they exceed the car stereo limit "
                                "(max %2 tracks, %3 folders, %4 files per folder).")
                                .arg(dropped)
                                .arg(limitText(profile.maxTracks))
                                .arg(limitText(profile.maxFolders))
                                .arg(limitText(profile.maxFilesPerFolder)));
    }
    if (foldersSplit > 0) {
        plan.notices.append(QStringLiteral("Split %1 folders so none holds more than %2 files.")
                                .arg(foldersSplit)
                                .arg(profile.maxFilesPerFolder));
    }
    if (flattened > 0) {
        plan.notices.append(QStringLiteral("Flattened %1 paths to %2 folder levels.").arg(flattened).arg(profile.maxDepth));
    }
    if (shortened > 0) {
        plan.notices.append(QStringLiteral("Shortened %1 file or folder names to %2 characters.")
                                .arg(shortened)
                                .arg(profile.maxNameLength));
    }
    if (simplifyMp3) {
        plan.notices.append(QStringLiteral("Buick compatibility: %1 planned tracks, %2 skipped, %3 folders, %4 bytes of source music scheduled for copying.")
            .arg(plan.copies.size() + plan.unchanged.size()).arg(plan.skipped.size()).arg(folderCount(items)).arg(bytes));
    }
    return plan;
}

bool orderDirectoryForPlayback(const QString &directory, const QStringList &fileNames, QString *error, QStringList *createdOrder)
{
    if (createdOrder) {
        createdOrder->clear();
    }
    QDir dir(directory);
    if (!dir.exists()) {
        if (error) {
            *error = QStringLiteral("Folder %1 is not on the device.").arg(directory);
        }
        return false;
    }
    QStringList desired;
    for (const QString &name : fileNames) {
        if (name.isEmpty() || name.contains(QLatin1Char('/')) || name == QLatin1String(".") || name == QLatin1String("..")) {
            continue;
        }
        if (QFileInfo(dir.filePath(name)).isFile()) {
            desired.append(name);
        }
    }
    if (desired.size() < 2) {
        if (createdOrder) {
            *createdOrder = desired;
        }
        return true;
    }
    QSet<QString> want;
    for (const QString &name : desired) {
        want.insert(name);
    }
    QStringList current;
    for (const QString &name : dir.entryList(QDir::Files, QDir::NoSort)) {
        if (want.contains(name)) {
            current.append(name);
        }
    }
    bool same = current.size() == desired.size();
    for (int i = 0; same && i < current.size(); ++i) {
        same = current.at(i) == desired.at(i);
    }
    if (same) {
        if (createdOrder) {
            *createdOrder = desired;
        }
        return true;
    }

    QString temp = QFileInfo(directory).dir().filePath(QStringLiteral(".lmp-reorder"));
    int extra = 0;
    while (QFileInfo::exists(temp)) {
        temp = QFileInfo(directory).dir().filePath(QStringLiteral(".lmp-reorder-%1").arg(++extra));
    }
    if (!QDir().mkpath(temp)) {
        if (error) {
            *error = QStringLiteral("Could not stage a folder rewrite in %1.").arg(directory);
        }
        return false;
    }
    for (const QString &name : desired) {
        if (!QFile::rename(dir.filePath(name), QDir(temp).filePath(name))) {
            finishFailedRewrite(dir, temp, desired, error,
                                QStringLiteral("Could not reorder %1.").arg(directory));
            return false;
        }
    }
    QStringList created;
    for (const QString &name : desired) {
        if (!QFile::rename(QDir(temp).filePath(name), dir.filePath(name))) {
            finishFailedRewrite(dir, temp, desired, error,
                                QStringLiteral("Could not write %1 back in playback order.").arg(name));
            return false;
        }
        created.append(name);
    }
    QDir(temp).rmdir(temp);
    if (createdOrder) {
        *createdOrder = created;
    }
    return true;
}

} // namespace lmp
