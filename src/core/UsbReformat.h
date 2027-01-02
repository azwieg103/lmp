// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeviceProbe.h"

#include <QString>
#include <QStringList>

namespace lmp {

struct UsbReformatCheck {
    bool allowed = false;
    QString reason;
};

QString udisksFormatType(const QString &fsType);
QString preservedVolumeLabel(const QString &label);
QString usbReformatConfirmToken(const VolumeInfo &volume);
bool usbReformatConfirmationMatches(const QString &typed, const VolumeInfo &volume);
QString usbReformatWarningText(const VolumeInfo &volume);
QString formatByteSize(qint64 bytes);
bool pathIsOnVolume(const QString &path, const VolumeInfo &volume);
bool volumeHostsSystemMount(const VolumeInfo &volume);
UsbReformatCheck usbReformatEligibility(const VolumeInfo &volume, const QStringList &protectedPaths);
QString usbReformatDbusError(const QString &errorName, const QString &errorMessage);

} // namespace lmp
