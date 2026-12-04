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
    qint64 capacityBytes = 0;
    qint64 usedBytes = 0;
    bool removable = false;
};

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
QList<VolumeInfo> probeVolumes();
bool readDeviceSpace(const QString &mountPoint, qint64 *capacity, qint64 *used);

} // namespace lmp
