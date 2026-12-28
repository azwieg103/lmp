// SPDX-License-Identifier: GPL-3.0-or-later

#include "DeviceProbe.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <sys/statvfs.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <fcntl.h>
#include <unistd.h>
#include <atomic>
#include <QMutex>
#include <QElapsedTimer>
#include <QDebug>
#include <QMap>
#include <QStringList>

namespace lmp {
namespace {

bool jsonBool(const QJsonValue &value)
{
    if (value.isBool()) {
        return value.toBool();
    }
    if (value.isDouble()) {
        return value.toInt() != 0;
    }
    const QString text = value.toString().trimmed().toLower();
    return text == QLatin1String("1") || text == QLatin1String("true");
}

QString jsonString(const QJsonObject &object, const char *key)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (value.isNull() || value.isUndefined()) {
        return {};
    }
    return value.toString();
}

void walkLsblk(const QJsonObject &object, bool parentRemovable, const QString &parentTransport,
               const QString &parentPath, QList<VolumeInfo> *out)
{
    const QString type = jsonString(object, "type");
    const QString name = jsonString(object, "name");
    const QString kname = jsonString(object, "kname");
    const QString path = jsonString(object, "path");
    const bool removable = jsonBool(object.value(QLatin1String("rm")));
    const bool hotplug = jsonBool(object.value(QLatin1String("hotplug")));
    const QString transport = jsonString(object, "tran");
    const bool selfRemovable = looksRemovable(removable, hotplug, transport, parentRemovable, parentTransport);

    QStringList mounts;
    const QString single = jsonString(object, "mountpoint");
    if (!single.isEmpty()) {
        mounts.append(single);
    }
    const QJsonValue multi = object.value(QLatin1String("mountpoints"));
    if (multi.isArray()) {
        for (const QJsonValue &entry : multi.toArray()) {
            const QString mount = entry.toString();
            if (!mount.isEmpty() && !mounts.contains(mount)) {
                mounts.append(mount);
            }
        }
    }

    const bool partitionLike = type == QLatin1String("part") || type == QLatin1String("disk")
        || type == QLatin1String("rom");
    if (partitionLike && selfRemovable && !name.startsWith(QLatin1String("loop"))) {
        for (const QString &mount : mounts) {
            if (mountPointExcluded(mount)) {
                continue;
            }
            const QString fs = jsonString(object, "fstype");
            if (!filesystemEligible(fs)) {
                continue;
            }
            VolumeInfo info;
            const QString uuid = jsonString(object, "uuid");
            info.volumeKey = uuid.isEmpty() ? QStringLiteral("dev:%1").arg(path.isEmpty() ? name : path) : uuid;
            info.label = jsonString(object, "label");
            if (info.label.isEmpty()) {
                info.label = QStringLiteral("Removable Disk");
            }
            info.mountPoint = mount;
            info.devicePath = path.isEmpty() ? name : path;
            info.parentDevice = parentPath.isEmpty() ? info.devicePath : parentPath;
            info.fsType = fs;
            info.fsVersion = jsonString(object, "fsver");
            info.removable = true;
            qint64 capacity = 0;
            qint64 used = 0;
            if (readDeviceSpace(mount, &capacity, &used)) {
                info.capacityBytes = capacity;
                info.usedBytes = used;
            }
            out->append(info);
        }
    }

    const QString diskPath = (type == QLatin1String("disk")) ? (path.isEmpty() ? name : path) : parentPath;
    const QJsonArray children = object.value(QLatin1String("children")).toArray();
    for (const QJsonValue &child : children) {
        if (child.isObject()) {
            walkLsblk(child.toObject(), selfRemovable || removable, transport.isEmpty() ? parentTransport : transport,
                      diskPath, out);
        }
    }
    Q_UNUSED(kname);
}

} // namespace

QList<MountEntry> parseProcMounts(const QString &text)
{
    QList<MountEntry> entries;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.trimmed().isEmpty()) {
            continue;
        }
        const QStringList fields = line.split(QLatin1Char(' '));
        if (fields.size() < 3) {
            continue;
        }
        MountEntry entry;
        entry.device = fields.at(0);
        QString mount = fields.at(1);
        mount.replace(QLatin1String("\\040"), QLatin1String(" "));
        mount.replace(QLatin1String("\\011"), QLatin1String("\t"));
        mount.replace(QLatin1String("\\012"), QLatin1String("\n"));
        mount.replace(QLatin1String("\\134"), QLatin1String("\\"));
        entry.mountPoint = mount;
        entry.fsType = fields.at(2);
        entries.append(entry);
    }
    return entries;
}

QString diskParentName(const QString &kernelName)
{
    QString name = kernelName;
    if (name.startsWith(QLatin1String("/dev/"))) {
        name = name.mid(5);
    }
    if (name.startsWith(QLatin1String("nvme")) || name.startsWith(QLatin1String("mmcblk"))) {
        const int part = name.lastIndexOf(QLatin1Char('p'));
        if (part > 0 && part < name.size() - 1) {
            bool digits = true;
            for (int i = part + 1; i < name.size(); ++i) {
                if (!name.at(i).isDigit()) {
                    digits = false;
                    break;
                }
            }
            if (digits) {
                return name.left(part);
            }
        }
        return name;
    }
    while (!name.isEmpty() && name.back().isDigit()) {
        name.chop(1);
    }
    return name.isEmpty() ? kernelName : name;
}

bool looksRemovable(bool removable, bool hotplug, const QString &transport,
                    bool parentRemovable, const QString &parentTransport)
{
    const QString self = transport.toLower();
    const QString parent = parentTransport.toLower();
    if (removable || hotplug || parentRemovable) {
        return true;
    }
    return self == QLatin1String("usb") || self == QLatin1String("mmc")
        || parent == QLatin1String("usb") || parent == QLatin1String("mmc");
}

Fat32Status fat32Status(const QString &filesystem, const QString &version)
{
    const auto type = filesystem.trimmed().toLower();
    const auto revision = version.trimmed().toUpper();
    const bool fat = type == QLatin1String("vfat") || type == QLatin1String("msdos") || type == QLatin1String("fat");
    if (!type.isEmpty() && !fat) return Fat32Status::Incompatible;
    if (fat && revision == QLatin1String("FAT32")) return Fat32Status::Verified;
    if (!revision.isEmpty()) return Fat32Status::Incompatible;
    return Fat32Status::Unknown;
}

bool filesystemEligible(const QString &fsType)
{
    const QString fs = fsType.toLower();
    if (fs.isEmpty()) {
        return true;
    }
    static const char *blocked[] = {
        "proc", "sysfs", "devtmpfs", "tmpfs", "devpts", "cgroup", "cgroup2",
        "squashfs", "overlay", "autofs", "nsfs", "ramfs", "bpf", "tracefs",
        "securityfs", "pstore", "configfs", "fusectl", "mqueue", "debugfs",
        "hugetlbfs", "iso9660"
    };
    for (const char *name : blocked) {
        if (fs == QLatin1String(name)) {
            return false;
        }
    }
    return true;
}

bool mountPointExcluded(const QString &mountPoint)
{
    const QString path = QDir::cleanPath(mountPoint);
    static const char *blocked[] = {
        "/", "/boot", "/boot/efi", "/home", "/usr", "/var", "/opt", "/tmp", "/root"
    };
    for (const char *name : blocked) {
        if (path == QLatin1String(name)) {
            return true;
        }
    }
    return path.startsWith(QLatin1String("/sys")) || path.startsWith(QLatin1String("/proc"))
        || path.startsWith(QLatin1String("/dev")) || path.startsWith(QLatin1String("/run/user"));
}

QList<VolumeInfo> parseLsblkJson(const QByteArray &json)
{
    QList<VolumeInfo> volumes;
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return volumes;
    }
    const QJsonArray devices = document.object().value(QLatin1String("blockdevices")).toArray();
    for (const QJsonValue &device : devices) {
        if (device.isObject()) {
            walkLsblk(device.toObject(), false, QString(), QString(), &volumes);
        }
    }
    return volumes;
}

bool readDeviceSpace(const QString &mountPoint, qint64 *capacity, qint64 *used)
{
    struct statvfs stat {};
    if (statvfs(mountPoint.toLocal8Bit().constData(), &stat) != 0) {
        return false;
    }
    const qint64 block = stat.f_frsize > 0 ? static_cast<qint64>(stat.f_frsize) : static_cast<qint64>(stat.f_bsize);
    if (capacity) {
        *capacity = static_cast<qint64>(stat.f_blocks) * block;
    }
    if (used) {
        // f_bavail is the space an unprivileged writer can still use. f_bfree
        // includes reserved blocks and made the Sync tab overstate free space.
        const qint64 available = static_cast<qint64>(stat.f_bavail) * block;
        const qint64 capacityBytes = static_cast<qint64>(stat.f_blocks) * block;
        *used = capacityBytes > available ? capacityBytes - available : 0;
    }
    return true;
}

QString testDiscoveryError;

static QList<VolumeInfo> discover(QString *error)
{
    if (error) error->clear();
    if (!testDiscoveryError.isEmpty()) {
        if (error) *error = testDiscoveryError;
        return {};
    }
    QProcess process;
    process.start(QStringLiteral("lsblk"),
                  {QStringLiteral("-J"), QStringLiteral("-o"),
                   QStringLiteral("NAME,PATH,LABEL,UUID,FSTYPE,FSVER,TRAN,RM,HOTPLUG,TYPE,MOUNTPOINT")});
    if (process.waitForFinished(4000) && process.exitCode() == 0) {
        const QList<VolumeInfo> parsed = parseLsblkJson(process.readAllStandardOutput());
        if (!parsed.isEmpty() || process.readAllStandardError().isEmpty()) {
            return parsed;
        }
    }
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (!mounts.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = QStringLiteral("Device discovery failed: lsblk was unavailable and /proc/mounts could not be read.");
        }
        return {};
    }
    QList<VolumeInfo> volumes;
    for (const MountEntry &entry : parseProcMounts(QString::fromUtf8(mounts.readAll()))) {
        if (!entry.device.startsWith(QLatin1String("/dev/"))) {
            continue;
        }
        if (mountPointExcluded(entry.mountPoint) || !filesystemEligible(entry.fsType)) {
            continue;
        }
        const QString kernel = entry.device.mid(5);
        const QString parent = diskParentName(kernel);
        QFile removableFile(QStringLiteral("/sys/block/%1/removable").arg(parent));
        bool removable = false;
        if (removableFile.open(QIODevice::ReadOnly)) {
            removable = removableFile.readAll().trimmed() == "1";
        }
        if (!removable) {
            continue;
        }
        VolumeInfo info;
        info.volumeKey = QStringLiteral("dev:%1").arg(entry.device);
        info.label = QFileInfo(entry.mountPoint).fileName();
        if (info.label.isEmpty()) {
            info.label = QStringLiteral("Removable Disk");
        }
        info.mountPoint = entry.mountPoint;
        info.devicePath = entry.device;
        info.parentDevice = QStringLiteral("/dev/") + parent;
        info.fsType = entry.fsType;
        info.removable = true;
        readDeviceSpace(entry.mountPoint, &info.capacityBytes, &info.usedBytes);
        volumes.append(info);
    }
    return volumes;
}


quint64 currentMountId(const QString &root)
{
    struct statx st {};
    if (::statx(AT_FDCWD, QFile::encodeName(root).constData(), AT_SYMLINK_NOFOLLOW,
                STATX_MNT_ID | STATX_TYPE, &st) || !S_ISDIR(st.stx_mode)) return 0;
    return st.stx_mnt_id;
}

bool deviceCurrent(const VolumeInfo &v)
{
    if (v.volumeKey.startsWith(QStringLiteral("folder:"))) return QFileInfo(v.mountPoint).isDir();
    struct stat node {}, dir {};
    return v.mountId && v.mountId == currentMountId(v.mountPoint)
        && !::stat(QFile::encodeName(v.devicePath).constData(), &node) && S_ISBLK(node.st_mode)
        && !::stat(QFile::encodeName(v.mountPoint).constData(), &dir) && dir.st_dev == node.st_rdev;
}

bool flushDevice(const QString &root, quint64 expected)
{
    const int fd = ::open(QFile::encodeName(root).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    struct statx st {};
    const bool ok = expected && !::statx(fd, "", AT_EMPTY_PATH, STATX_MNT_ID, &st)
        && st.stx_mnt_id == expected && !::syncfs(fd);
    ::close(fd);
    return ok;
}

namespace {
QMutex discoveryLock;
DiscoveryStats stats;
std::atomic<quint64> generation{1};
QList<VolumeInfo> lastLoggedVolumes;
QString lastLoggedError;
bool haveLoggedSnapshot = false;
}

QString discoveryVolumeIdentity(const VolumeInfo &volume)
{
    return volume.volumeKey + QLatin1Char('|') + volume.mountPoint + QLatin1Char('|')
        + volume.label + QLatin1Char('|') + volume.devicePath + QLatin1Char('|')
        + QString::number(volume.mountId);
}

bool discoveryVolumesChanged(const QList<VolumeInfo> &before, const QList<VolumeInfo> &after)
{
    if (before.size() != after.size()) return true;
    QStringList left;
    QStringList right;
    left.reserve(before.size());
    right.reserve(after.size());
    for (const auto &volume : before) left.append(discoveryVolumeIdentity(volume));
    for (const auto &volume : after) right.append(discoveryVolumeIdentity(volume));
    left.sort();
    right.sort();
    return left != right;
}

QString discoveryChangeMessage(const QList<VolumeInfo> &before, const QList<VolumeInfo> &after)
{
    QMap<QString, VolumeInfo> previous;
    QMap<QString, VolumeInfo> current;
    for (const auto &volume : before) previous.insert(volume.volumeKey, volume);
    for (const auto &volume : after) current.insert(volume.volumeKey, volume);
    QStringList added;
    QStringList removed;
    QStringList updated;
    for (auto it = current.cbegin(); it != current.cend(); ++it) {
        if (!previous.contains(it.key())) {
            added.append(it.value().label + QLatin1Char(' ') + it.value().mountPoint);
        } else if (discoveryVolumeIdentity(previous.value(it.key())) != discoveryVolumeIdentity(it.value())) {
            updated.append(it.value().label + QLatin1Char(' ') + it.value().mountPoint);
        }
    }
    for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
        if (!current.contains(it.key())) {
            removed.append(it.value().label + QLatin1Char(' ') + it.value().mountPoint);
        }
    }
    QStringList parts;
    parts.append(QStringLiteral("DISCOVERY changed"));
    parts.append(QStringLiteral("volumes"));
    parts.append(QString::number(after.size()));
    if (!added.isEmpty()) parts.append(QStringLiteral("added") + QLatin1Char(' ') + added.join(QLatin1String(", ")));
    if (!removed.isEmpty()) parts.append(QLatin1String("removed") + QLatin1Char(' ') + removed.join(QLatin1String(", ")));
    if (!updated.isEmpty()) parts.append(QLatin1String("updated") + QLatin1Char(' ') + updated.join(QLatin1String(", ")));
    return parts.join(QLatin1Char(' '));
}

void setDiscoveryErrorForTest(const QString &error)
{
    QMutexLocker lock(&discoveryLock);
    testDiscoveryError = error;
}

void resetDiscoveryLogForTest()
{
    QMutexLocker lock(&discoveryLock);
    lastLoggedVolumes.clear();
    lastLoggedError.clear();
    haveLoggedSnapshot = false;
}

bool canOfferForceUnmount(const QString &error, bool alreadyForced, bool active)
{
    return !active && !alreadyForced && (error.contains(QStringLiteral("DeviceBusy"), Qt::CaseInsensitive)
        || error.contains(QStringLiteral("target is busy"), Qt::CaseInsensitive));
}

void invalidateDevices() { ++generation; }

DiscoveryStats discoveryStats()
{
    QMutexLocker lock(&discoveryLock);
    return stats;
}

QList<VolumeInfo> probeVolumes()
{
    static QList<VolumeInfo> snapshot;
    static QElapsedTimer age;
    static quint64 published = 0;
    QList<VolumeInfo> result;
    DiscoveryStats snapshotStats;
    QString error;
    QString logWarning;
    QString logChange;
    bool executed = false;
    {
        QMutexLocker lock(&discoveryLock);
        ++stats.requests;
        const auto requested = generation.load();
        if (published == requested && age.isValid() && age.elapsed() < 30000) {
            ++stats.hits;
        } else {
            ++stats.executions;
            QElapsedTimer timer;
            timer.start();
            snapshot = discover(&error);
            for (auto &v : snapshot) v.mountId = currentMountId(v.mountPoint);
            published = requested;
            age.start();
            stats.elapsedMs += timer.elapsed();
            executed = true;
        }
        snapshotStats = stats;
        result = snapshot;
        if (executed) {
            if (!error.isEmpty()) {
                if (error != lastLoggedError) {
                    logWarning = error;
                    lastLoggedError = error;
                }
            } else {
                const bool recovered = !lastLoggedError.isEmpty();
                lastLoggedError.clear();
                if (!haveLoggedSnapshot || recovered || discoveryVolumesChanged(lastLoggedVolumes, result)) {
                    logChange = discoveryChangeMessage(lastLoggedVolumes, result);
                    lastLoggedVolumes = result;
                    haveLoggedSnapshot = true;
                }
            }
        }
    }

    if (qEnvironmentVariableIntValue("LMP_DISCOVERY_DEBUG") > 0) {
        qDebug() << "DISCOVERY requests/hits/processes/ms" << snapshotStats.requests << snapshotStats.hits
                 << snapshotStats.executions << snapshotStats.elapsedMs;
    }
    if (!logWarning.isEmpty()) qWarning() << "DISCOVERY failed" << logWarning;
    if (!logChange.isEmpty()) qInfo().noquote() << logChange;
    return result;
}

} // namespace lmp
