// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

#include <atomic>

namespace lmp {

bool markManifestPending(const QString &deviceRoot, QString *error);
ManifestLoad readManifest(const QString &deviceRoot);
Manifest reconstructManifest(const QString &deviceRoot, const QList<TrackMeta> &library,
                             Manifest backup, std::atomic<bool> *cancel = nullptr,
                             const SyncOptions &options = {});
bool writeManifest(const QString &deviceRoot, const Manifest &manifest, QString *error,
                   const QString &fileName = QStringLiteral("WMPInfo.xml"));

} // namespace lmp
