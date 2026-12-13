// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

#include <atomic>
#include <functional>

namespace lmp {

// Returns the backup path, or an empty string with details if both destinations fail.
QString backupManifestFile(const QString &sourcePath, const QString &deviceBackupPath,
                           const QString &localBackupPath, QString *error);
bool appendManifestJournal(const QString &root, const QString &partnership, const ManifestTrack &track, QString *error);
bool markManifestPending(const QString &deviceRoot, QString *error);
ManifestLoad readManifest(const QString &deviceRoot);
Manifest reconstructManifest(const QString &deviceRoot, const QList<TrackMeta> &library,
                             Manifest backup, std::atomic<bool> *cancel = nullptr,
                             const SyncOptions &options = {},
                             const std::function<void(int, const QString &)> &progress = {});
bool writeManifest(const QString &deviceRoot, const Manifest &manifest, QString *error,
                   const QString &fileName = QStringLiteral("WMPInfo.xml"), bool keepPrevious = true);

} // namespace lmp
