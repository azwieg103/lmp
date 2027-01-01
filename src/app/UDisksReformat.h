// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeviceProbe.h"
#include "UsbReformat.h"

#include <QString>

namespace lmp {

struct UDisksReformatResult {
    bool ok = false;
    QString error;
    QString mountPoint;
    QString volumeKey;
    QString label;
    QString fsType;
    QString devicePath;
};

UDisksReformatResult reformatUsbVolume(const VolumeInfo &volume);

} // namespace lmp
