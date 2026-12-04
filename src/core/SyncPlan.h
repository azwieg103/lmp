// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

namespace lmp {

SyncPlan buildSyncPlan(const QList<TrackMeta> &tracks, const Manifest &manifest, const SyncOptions &options);

} // namespace lmp
