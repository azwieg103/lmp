// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"
#include <atomic>

namespace lmp {

qint64 manifestReserveBytes(qint64 capacityBytes);

SyncPlan buildSyncPlan(const QList<TrackMeta> &tracks, const Manifest &manifest, const SyncOptions &options,
                       const std::atomic<bool> *cancel = nullptr);

} // namespace lmp
