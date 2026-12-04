// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace lmp {

struct PlaylistEntry {
    QString path;
    QString source;
    QString title;
    QString artist;
    QString album;
    int durationSeconds = -1;
};

struct PlaylistDocument {
    QString name;
    QList<PlaylistEntry> entries;
    QString error;
};

QString xmlEscape(const QString &text);
QString wplDocument(const QString &title, const QStringList &mediaSrcs);
bool writeWplFile(const QString &filePath, const QString &title, const QStringList &mediaSrcs, QString *error);

bool writeM3uFile(const QString &filePath, const QList<PlaylistEntry> &entries, QString *error);

PlaylistDocument readPlaylistFile(const QString &filePath);

} // namespace lmp
