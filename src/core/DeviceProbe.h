// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

namespace lmp {

struct VolumeInfo {
    QString volumeKey;
    QString label;
    QString mountPoint;
    QString devicePath;
    QString parentDevice;
    QString fsType;
    QString fsVersion;
    qint64 capacityBytes = 0;
    qint64 usedBytes = 0;
    bool removable = false;
    quint64 mountId = 0;
};

enum class Fat32Status { Verified, Incompatible, Unknown };
Fat32Status fat32Status(const QString &filesystem, const QString &version);

struct MountEntry {
    QString device;
    QString mountPoint;
    QString fsType;
};

QList<MountEntry> parseProcMounts(const QString &text);
QString diskParentName(const QString &kernelName);
bool looksRemovable(bool removable, bool hotplug, const QString &transport,
                    bool parentRemovable, const QString &parentTransport);
bool filesystemEligible(const QString &fsType);
bool mountPointExcluded(const QString &mountPoint);
QList<VolumeInfo> parseLsblkJson(const QByteArray &json);
struct DiscoveryStats { quint64 requests = 0, hits = 0, executions = 0; qint64 elapsedMs = 0; };
DiscoveryStats discoveryStats();
bool canOfferForceUnmount(const QString &error, bool alreadyForced, bool active);
void invalidateDevices();
QList<VolumeInfo> probeVolumes();
QString discoveryVolumeIdentity(const VolumeInfo &volume);
bool discoveryVolumesChanged(const QList<VolumeInfo> &before, const QList<VolumeInfo> &after);
QString discoveryChangeMessage(const QList<VolumeInfo> &before, const QList<VolumeInfo> &after);
void setDiscoveryErrorForTest(const QString &error);
void resetDiscoveryLogForTest();
quint64 currentMountId(const QString &root);
bool deviceCurrent(const VolumeInfo &volume);
bool flushDevice(const QString &root, quint64 expected);
bool readDeviceSpace(const QString &mountPoint, qint64 *capacity, qint64 *used);

} // namespace lmp
