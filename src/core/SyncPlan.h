// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

namespace lmp {

qint64 manifestReserveBytes(qint64 capacityBytes);
qint64 syncReserveBytes(qint64 capacityBytes, int reservedPercent, qint64 minimumFreeBytes);

SyncPlan buildSyncPlan(const QList<TrackMeta> &tracks, const Manifest &manifest, const SyncOptions &options);

} // namespace lmp
