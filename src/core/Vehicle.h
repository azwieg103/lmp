// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Database.h"
#include "SyncTypes.h"

#include <atomic>

namespace lmp {

enum class VehiclePreset { Strict, Typical, Large, BuickRegal2017, BuickRegal2013, Ram2016, Malibu2013 };

VehicleProfile strictVehicleProfile();
VehicleProfile typicalVehicleProfile();
VehicleProfile largeVehicleProfile();
VehicleProfile buickRegal2017Profile();
VehicleProfile buickRegal2013Profile();
VehicleProfile ram2016Profile();
VehicleProfile malibu2013Profile();
VehicleProfile vehicleProfileForPreset(VehiclePreset preset);

VehicleProfile vehicleProfileFromDevice(const DeviceRecord &device);
void storeVehicleProfile(DeviceRecord &device, const VehicleProfile &profile);

// Rewrite a finished sync plan so the device stays inside the profile. Tracks
// that still do not fit are marked Exceeds vehicle limit and are not copied.
SyncPlan applyVehicleProfile(SyncPlan plan, const VehicleProfile &profile, const std::atomic<bool> *cancel = nullptr);

// Move the named files out of the directory and back in the requested order.
// On FAT that order is the order a head unit walks. createdOrder receives the
// names as they were placed, which is the requested list when every file exists.
bool orderDirectoryForPlayback(const QString &directory, const QStringList &fileNames, QString *error,
                               QStringList *createdOrder = nullptr);

} // namespace lmp
