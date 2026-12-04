// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

#include <QSet>
#include <QString>

namespace lmp {

QString sanitizeComponent(const QString &raw);
QString normalizeExtension(const QString &extension);
bool isReservedDeviceName(const QString &stem);

// Assign Music/<Album Artist>/<Album>/<NN Title>.ext, avoiding usedLower
// (case-insensitive). Inserts the chosen path into usedLower.
QString assignTrackRelativePath(const TrackMeta &meta, QSet<QString> &usedLower);

QString assignPlaylistRelativePath(const QString &playlistName, QSet<QString> &usedLower);

// Path stored in a device .wpl, relative to the Playlists directory.
QString deviceMediaSrc(const QString &relativePath);

// True when relative stays inside a device root and does not traverse a symlink.
bool pathContained(const QString &deviceRoot, const QString &relativePath);

QString resolvedDevicePath(const QString &deviceRoot, const QString &relativePath, QString *error);

} // namespace lmp
