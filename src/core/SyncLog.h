// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

#include <QString>
#include <QStringList>

namespace lmp {

QString drmEncryptedTrackMessage();
QString sanitizeSyncError(const QString &program, const QString &rawError);
bool asfFileIsEncrypted(const QString &path);
int mp3BitrateKbps(const QString &path);
bool mp3ExceedsCompression(const QString &path, int compressionKbps);

bool isDiscoveryLogLine(const QString &line);
bool isSyncLogLine(const QString &line);
QString unescapeLogLine(const QString &line);
QString cleanSyncLogLine(const QString &line);
QStringList filterSyncLogLines(const QStringList &lines);
QString formatSyncLog(const SyncReport *report, const QStringList &logLines, bool syncInProgress = false);

void appendSessionLogLine(const QString &line);
QStringList sessionLogLines();
QString userSyncLogPath();
void persistUserLogLine(const QString &line);
QStringList loadSyncLogLines(const QStringList &extraPaths = {});

} // namespace lmp
