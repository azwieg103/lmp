// SPDX-License-Identifier: GPL-3.0-or-later

#include "UsbReformat.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

#include <sys/stat.h>

namespace lmp {
namespace {

QString cleanedDevice(QString path)
{
    path = path.trimmed();
    if (path.startsWith(QLatin1String("/dev/"))) {
        return QDir::cleanPath(path);
    }
    return path;
}

bool sameBlockDevice(const QString &left, const QString &right)
{
    if (left.isEmpty() || right.isEmpty()) {
        return false;
    }
    if (cleanedDevice(left) == cleanedDevice(right)) {
        return true;
    }
    struct stat a {}, b {};
    if (::stat(QFile::encodeName(left).constData(), &a) || ::stat(QFile::encodeName(right).constData(), &b)) {
        return false;
    }
    if (S_ISBLK(a.st_mode) && S_ISBLK(b.st_mode)) {
        return a.st_rdev == b.st_rdev;
    }
    return a.st_dev == b.st_dev;
}

QString storageDeviceForPath(const QString &path)
{
    if (path.trimmed().isEmpty()) {
        return {};
    }
    QStorageInfo storage(path);
    if (!storage.isValid()) {
        storage = QStorageInfo(QFileInfo(path).absolutePath());
    }
    return QString::fromLocal8Bit(storage.device());
}

} // namespace

QString udisksFormatType(const QString &fsType)
{
    const QString fs = fsType.trimmed().toLower();
    if (fs == QLatin1String("vfat") || fs == QLatin1String("fat") || fs == QLatin1String("msdos")
        || fs == QLatin1String("fat32") || fs == QLatin1String("fat16")) {
        return QStringLiteral("vfat");
    }
    if (fs == QLatin1String("exfat")) {
        return QStringLiteral("exfat");
    }
    if (fs == QLatin1String("ntfs") || fs == QLatin1String("ntfs3")) {
        return QStringLiteral("ntfs");
    }
    if (fs == QLatin1String("ext4") || fs == QLatin1String("ext3") || fs == QLatin1String("ext2")) {
        return fs;
    }
    return fs;
}

QString preservedVolumeLabel(const QString &label)
{
    return label.trimmed();
}

QString usbReformatConfirmToken(const VolumeInfo &volume)
{
    const QString label = preservedVolumeLabel(volume.label);
    if (!label.isEmpty() && label != QLatin1String("Removable Disk")) {
        return label;
    }
    return volume.devicePath;
}

bool usbReformatConfirmationMatches(const QString &typed, const VolumeInfo &volume)
{
    return typed.trimmed() == usbReformatConfirmToken(volume);
}

QString formatByteSize(qint64 bytes)
{
    if (bytes < 0) {
        bytes = 0;
    }
    const double kib = 1024.0;
    if (bytes < 1024) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    if (bytes < 1024 * 1024) {
        return QStringLiteral("%1 KiB").arg(bytes / kib, 0, 'f', 1);
    }
    if (bytes < 1024LL * 1024 * 1024) {
        return QStringLiteral("%1 MiB").arg(bytes / (kib * kib), 0, 'f', 1);
    }
    return QStringLiteral("%1 GiB").arg(bytes / (kib * kib * kib), 0, 'f', 1);
}

QString usbReformatWarningText(const VolumeInfo &volume)
{
    return QStringLiteral(
               "ALL data on this drive will be erased.\n\n"
               "Device: %1\n"
               "Size: %2\n"
               "Label: %3\n"
               "Filesystem: %4\n"
               "Mount: %5\n\n"
               "LMP will unmount the drive, recreate a %4 filesystem with the same label, "
               "restore this device's sync settings, and start a full resync.\n\n"
               "Type %6 to confirm.")
        .arg(volume.devicePath,
             formatByteSize(volume.capacityBytes),
             preservedVolumeLabel(volume.label).isEmpty() ? QStringLiteral("(none)") : preservedVolumeLabel(volume.label),
             volume.fsType.isEmpty() ? QStringLiteral("(unknown)") : volume.fsType,
             volume.mountPoint,
             usbReformatConfirmToken(volume));
}

bool pathIsOnVolume(const QString &path, const VolumeInfo &volume)
{
    if (path.trimmed().isEmpty() || volume.mountPoint.isEmpty()) {
        return false;
    }
    const QString cleanPath = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const QString mount = QDir::cleanPath(volume.mountPoint);
    if (cleanPath == mount || cleanPath.startsWith(mount + QLatin1Char('/'))) {
        return true;
    }
    const QString pathDevice = storageDeviceForPath(path);
    if (pathDevice.isEmpty()) {
        return false;
    }
    return sameBlockDevice(pathDevice, volume.devicePath) || sameBlockDevice(pathDevice, volume.parentDevice);
}

bool volumeHostsSystemMount(const VolumeInfo &volume)
{
    static const char *mounts[] = {"/", "/boot", "/boot/efi", "/usr", "/home", "/var"};
    for (const char *mount : mounts) {
        const QString device = storageDeviceForPath(QLatin1String(mount));
        if (device.isEmpty()) {
            continue;
        }
        if (sameBlockDevice(device, volume.devicePath) || sameBlockDevice(device, volume.parentDevice)) {
            return true;
        }
        const QString parent = QStringLiteral("/dev/") + diskParentName(device);
        if (sameBlockDevice(parent, volume.parentDevice) || sameBlockDevice(parent, volume.devicePath)) {
            return true;
        }
    }
    return mountPointExcluded(volume.mountPoint);
}

UsbReformatCheck usbReformatEligibility(const VolumeInfo &volume, const QStringList &protectedPaths)
{
    UsbReformatCheck check;
    if (volume.volumeKey.startsWith(QLatin1String("folder:"))) {
        check.reason = QStringLiteral("Folder sync targets cannot be reformatted.");
        return check;
    }
    if (!volume.removable) {
        check.reason = QStringLiteral("Only removable USB drives can be reformatted.");
        return check;
    }
    if (volume.devicePath.isEmpty() || !volume.devicePath.startsWith(QLatin1String("/dev/"))) {
        check.reason = QStringLiteral("The selected volume is not a block device.");
        return check;
    }
    struct stat node {};
    if (::stat(QFile::encodeName(volume.devicePath).constData(), &node) || !S_ISBLK(node.st_mode)) {
        check.reason = QStringLiteral("%1 is not a block device.").arg(volume.devicePath);
        return check;
    }
    if (volume.mountPoint.isEmpty() || mountPointExcluded(volume.mountPoint)) {
        check.reason = QStringLiteral("The drive is not mounted at a removable-media path.");
        return check;
    }
    if (volumeHostsSystemMount(volume)) {
        check.reason = QStringLiteral("Refusing to reformat the root, boot, or system disk.");
        return check;
    }
    const QString formatType = udisksFormatType(volume.fsType);
    if (formatType.isEmpty()) {
        check.reason = QStringLiteral("The current filesystem type is unknown, so it cannot be preserved.");
        return check;
    }
    for (const QString &path : protectedPaths) {
        if (pathIsOnVolume(path, volume)) {
            check.reason = QStringLiteral("Refusing to reformat a drive that holds the music library (%1).").arg(path);
            return check;
        }
    }
    check.allowed = true;
    return check;
}

QString usbReformatDbusError(const QString &errorName, const QString &errorMessage)
{
    const QString combined = errorName + QLatin1Char(' ') + errorMessage;
    if (combined.contains(QLatin1String("NotAuthorized"), Qt::CaseInsensitive)
        || combined.contains(QLatin1String("not authorized"), Qt::CaseInsensitive)
        || combined.contains(QLatin1String("Authorization"), Qt::CaseInsensitive)
        || combined.contains(QLatin1String("polkit"), Qt::CaseInsensitive)
        || errorName.contains(QLatin1String("AccessDenied"), Qt::CaseInsensitive)) {
        return QStringLiteral("UDisks2 authorization was denied. Formatting the drive requires permission. %1")
            .arg(errorMessage.isEmpty() ? errorName : errorMessage);
    }
    if (errorName.contains(QLatin1String("DeviceBusy"), Qt::CaseInsensitive)
        || errorMessage.contains(QLatin1String("busy"), Qt::CaseInsensitive)) {
        return QStringLiteral("The drive is busy and could not be unmounted or formatted. Close files using it and retry. %1")
            .arg(errorMessage);
    }
    if (!errorMessage.isEmpty() && !errorName.isEmpty()) {
        return QStringLiteral("UDisks2 failed (%1): %2").arg(errorName, errorMessage);
    }
    if (!errorMessage.isEmpty()) {
        return QStringLiteral("UDisks2 failed: %1").arg(errorMessage);
    }
    if (!errorName.isEmpty()) {
        return QStringLiteral("UDisks2 failed: %1").arg(errorName);
    }
    return QStringLiteral("UDisks2 failed.");
}

} // namespace lmp
