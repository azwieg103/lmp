// SPDX-License-Identifier: GPL-3.0-or-later

#include "PlaylistFixDialog.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace lmp {
namespace {

QString pickDirectory(QWidget *parent, const QString &title, const QString &start)
{
    QFileDialog dialog(parent, title, start);
    dialog.setFileMode(QFileDialog::Directory);
    dialog.setOption(QFileDialog::ShowDirsOnly, true);
    dialog.setOption(QFileDialog::DontUseNativeDialog, false);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) {
        return {};
    }
    return dialog.selectedFiles().first();
}

} // namespace

PlaylistFixDialog::PlaylistFixDialog(QList<RepairRow> rows, const QList<LibraryTrackRef> &library, const QString &playlistAnchor,
                                     const QStringList &folderSuggestions, const QList<PathRewrite> &rewrites, QWidget *parent)
    : QDialog(parent)
    , rows_(std::move(rows))
    , library_(library)
    , anchor_(playlistAnchor)
    , suggestions_(folderSuggestions)
    , rewrites_(rewrites)
{
    setWindowTitle(QStringLiteral("Fix playlist paths"));
    resize(860, 520);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(QStringLiteral(
        "Broken entries stay in the playlist until you pick a file or remove the entry. Media files are not deleted."),
                                 this));
    auto *mapRow = new QHBoxLayout;
    oldLocation_ = new QLineEdit(this);
    newLocation_ = new QLineEdit(this);
    oldLocation_->setPlaceholderText(QStringLiteral("Old location"));
    newLocation_->setPlaceholderText(QStringLiteral("New location"));
    QStringList unresolved;
    for (const RepairRow &row : rows_) {
        if (row.chosenPath.isEmpty()) {
            unresolved.append(row.sourcePath);
        }
    }
    oldLocation_->setText(longestCommonPathPrefix(unresolved));
    if (!suggestions_.isEmpty()) {
        newLocation_->setText(suggestions_.first());
    }
    auto *browse = new QPushButton(QStringLiteral("Browse..."), this);
    auto *add = new QPushButton(QStringLiteral("Add pair"), this);
    mapRow->addWidget(new QLabel(QStringLiteral("Old"), this));
    mapRow->addWidget(oldLocation_, 1);
    mapRow->addWidget(new QLabel(QStringLiteral("New"), this));
    mapRow->addWidget(newLocation_, 1);
    mapRow->addWidget(browse);
    mapRow->addWidget(add);
    layout->addLayout(mapRow);
    pairs_ = new QListWidget(this);
    pairs_->setMaximumHeight(72);
    for (const PathRewrite &rewrite : rewrites_) {
        pairs_->addItem(rewrite.oldPrefix + QStringLiteral("  →  ") + rewrite.newPrefix);
    }
    layout->addWidget(pairs_);
    table_ = new QTableWidget(this);
    table_->setColumnCount(4);
    table_->setHorizontalHeaderLabels({QStringLiteral("Playlist"), QStringLiteral("Current path"), QStringLiteral("Suggested fix"),
                                        QStringLiteral("Confidence")});
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_, 1);
    auto *buttons = new QHBoxLayout;
    auto *high = new QPushButton(QStringLiteral("Accept high confidence"), this);
    auto *locate = new QPushButton(QStringLiteral("Locate..."), this);
    auto *remove = new QPushButton(QStringLiteral("Remove entry"), this);
    auto *undo = new QPushButton(QStringLiteral("Undo"), this);
    auto *previewButton = new QPushButton(QStringLiteral("Preview"), this);
    buttons->addWidget(high);
    buttons->addWidget(locate);
    buttons->addWidget(remove);
    buttons->addWidget(undo);
    buttons->addWidget(previewButton);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(box);
    connect(browse, &QPushButton::clicked, this, [this] { const QString path = pickFolder(); if (!path.isEmpty()) newLocation_->setText(path); });
    connect(add, &QPushButton::clicked, this, [this] {
        if (oldLocation_->text().trimmed().isEmpty() || newLocation_->text().trimmed().isEmpty()) {
            return;
        }
        rewrites_.append({oldLocation_->text().trimmed(), newLocation_->text().trimmed()});
        pairs_->addItem(rewrites_.last().oldPrefix + QStringLiteral("  →  ") + rewrites_.last().newPrefix);
        preview();
    });
    connect(high, &QPushButton::clicked, this, &PlaylistFixDialog::acceptHigh);
    connect(locate, &QPushButton::clicked, this, &PlaylistFixDialog::locate);
    connect(remove, &QPushButton::clicked, this, &PlaylistFixDialog::removeSelected);
    connect(undo, &QPushButton::clicked, this, &PlaylistFixDialog::undo);
    connect(previewButton, &QPushButton::clicked, this, &PlaylistFixDialog::preview);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    preview();
}

QList<PathRewrite> PlaylistFixDialog::rewrites() const
{
    return rewrites_;
}

void PlaylistFixDialog::refill()
{
    table_->setRowCount(rows_.size());
    for (int i = 0; i < rows_.size(); ++i) {
        const RepairRow &row = rows_.at(i);
        table_->setItem(i, 0, new QTableWidgetItem(row.playlistName));
        table_->setItem(i, 1, new QTableWidgetItem(row.sourcePath));
        const QString suggestion = row.remove ? QStringLiteral("Remove from playlist") : row.chosenPath;
        table_->setItem(i, 2, new QTableWidgetItem(suggestion));
        table_->setItem(i, 3, new QTableWidgetItem(row.remove ? QString() : QStringLiteral("%1%  %2").arg(row.confidence).arg(row.reason)));
    }
    table_->resizeColumnsToContents();
}

void PlaylistFixDialog::preview()
{
    PlaylistDocument document;
    document.name = QStringLiteral("preview");
    for (const RepairRow &row : rows_) {
        PlaylistEntry entry;
        entry.source = row.sourcePath;
        entry.path = row.sourcePath;
        entry.title = row.title;
        entry.artist = row.artist;
        entry.album = row.album;
        entry.durationSeconds = row.durationSeconds;
        document.entries.append(entry);
    }
    const QList<ResolvedEntry> resolved = resolvePlaylist(document, anchor_, library_, rewrites_, [](const QString &path) {
        return QFileInfo::exists(path);
    });
    for (int i = 0; i < rows_.size() && i < resolved.size(); ++i) {
        if (rows_.at(i).remove) {
            continue;
        }
        rows_[i].chosenPath = resolved.at(i).best.path;
        rows_[i].confidence = resolved.at(i).best.confidence;
        rows_[i].reason = resolved.at(i).best.reason;
        rows_[i].candidates = resolved.at(i).candidates;
    }
    refill();
}

void PlaylistFixDialog::acceptHigh()
{
    undo_ = rows_;
    for (RepairRow &row : rows_) {
        if (!row.remove && row.confidence >= 75 && !row.chosenPath.isEmpty()) {
            continue;
        }
    }
    preview();
    undo_ = rows_;
    for (RepairRow &row : rows_) {
        if (row.confidence >= 75 && !row.chosenPath.isEmpty()) {
            row.remove = false;
        }
    }
    refill();
}

void PlaylistFixDialog::locate()
{
    const int row = currentRow();
    if (row < 0) {
        return;
    }
    const QString start = suggestions_.isEmpty() ? QString() : suggestions_.first();
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Locate song"), start,
        QStringLiteral("Audio (*.mp3 *.flac *.ogg *.m4a *.aac *.wav *.wma *.opus)"));
    if (path.isEmpty()) {
        return;
    }
    undo_ = rows_;
    rows_[row].chosenPath = path;
    rows_[row].confidence = 100;
    rows_[row].reason = QStringLiteral("Located");
    rows_[row].remove = false;
    refill();
}

void PlaylistFixDialog::removeSelected()
{
    const int row = currentRow();
    if (row < 0) {
        return;
    }
    undo_ = rows_;
    rows_[row].remove = true;
    rows_[row].chosenPath.clear();
    refill();
}

void PlaylistFixDialog::undo()
{
    if (undo_.isEmpty()) {
        return;
    }
    rows_ = undo_;
    undo_.clear();
    refill();
}

QString PlaylistFixDialog::pickFolder() const
{
    const QString start = suggestions_.isEmpty() ? newLocation_->text() : suggestions_.first();
    return pickDirectory(const_cast<PlaylistFixDialog *>(this), QStringLiteral("Where is this music?"), start);
}

int PlaylistFixDialog::currentRow() const
{
    return table_->currentRow();
}

} // namespace lmp
