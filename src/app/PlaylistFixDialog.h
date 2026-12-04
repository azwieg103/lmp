// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PlaylistResolve.h"

#include <QDialog>

class QLineEdit;
class QListWidget;
class QTableWidget;

namespace lmp {

struct RepairRow {
    QString playlistName;
    QString playlistFile;
    qint64 playlistId = 0;
    qint64 gapId = 0;
    qint64 itemId = 0;
    QString sourcePath;
    QString title;
    QString artist;
    QString album;
    int durationSeconds = -1;
    QString chosenPath;
    int confidence = 0;
    QString reason;
    bool remove = false;
    QList<ResolveHit> candidates;
};

class PlaylistFixDialog : public QDialog {
    Q_OBJECT
public:
    PlaylistFixDialog(QList<RepairRow> rows, const QList<LibraryTrackRef> &library, const QString &playlistAnchor,
                      const QStringList &folderSuggestions, const QList<PathRewrite> &rewrites, QWidget *parent = nullptr);
    QList<RepairRow> rows() const { return rows_; }
    QList<PathRewrite> rewrites() const;

private:
    void refill();
    void preview();
    void acceptHigh();
    void locate();
    void removeSelected();
    void undo();
    QString pickFolder() const;
    int currentRow() const;

    QList<RepairRow> rows_;
    QList<RepairRow> undo_;
    QList<LibraryTrackRef> library_;
    QString anchor_;
    QStringList suggestions_;
    QLineEdit *oldLocation_ = nullptr;
    QLineEdit *newLocation_ = nullptr;
    QListWidget *pairs_ = nullptr;
    QTableWidget *table_ = nullptr;
    QList<PathRewrite> rewrites_;
};

} // namespace lmp
