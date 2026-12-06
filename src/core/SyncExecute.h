// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

#include <atomic>
#include <functional>

namespace lmp {

bool syncSourceIsMusic(const QString &path);

SyncReport executeSyncPlan(const QString &deviceRoot,
                           const SyncPlan &plan,
                           const std::function<void(const SyncProgress &)> &progress,
                           std::atomic<bool> *cancel);

} // namespace lmp
