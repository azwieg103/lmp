// SPDX-License-Identifier: GPL-3.0-or-later

#include "Dialogs.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

namespace lmp {
namespace {

QString formatBytes(qint64 bytes)
{
    double value = bytes < 0 ? 0 : static_cast<double>(bytes);
    const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    const int precision = (unit == 0 || value >= 10.0) ? 0 : 1;
    return QString::number(value, 'f', precision) + QLatin1Char(' ') + QString::fromLatin1(units[unit]);
}

} // namespace

OptionsDialog::OptionsDialog(const QStringList &folders, bool rescanOnStartup, bool onlineArt, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Options"));
    resize(520, 360);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(QStringLiteral("Library folders"), this));
    folders_ = new QListWidget(this);
    folders_->addItems(folders);
    layout->addWidget(folders_, 1);
    auto *folderButtons = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("Add folder..."), this);
    auto *remove = new QPushButton(QStringLiteral("Remove"), this);
    folderButtons->addWidget(add);
    folderButtons->addWidget(remove);
    folderButtons->addStretch(1);
    layout->addLayout(folderButtons);
    rescan_ = new QCheckBox(QStringLiteral("Rescan library folders when LMP starts"), this);
    rescan_->setChecked(rescanOnStartup);
    layout->addWidget(rescan_);
    onlineArt_ = new QCheckBox(QStringLiteral("Look up missing album art online (MusicBrainz and Cover Art Archive)"), this);
    onlineArt_->setChecked(onlineArt);
    layout->addWidget(onlineArt_);
    auto *closeRow = new QHBoxLayout;
    closeRow->addStretch(1);
    auto *ok = new QPushButton(QStringLiteral("OK"), this);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    closeRow->addWidget(ok);
    closeRow->addWidget(cancel);
    layout->addLayout(closeRow);
    connect(add, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Add folder to library"));
        if (!path.isEmpty()) {
            folders_->addItem(path);
        }
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        qDeleteAll(folders_->selectedItems());
    });
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

QStringList OptionsDialog::folders() const
{
    QStringList paths;
    for (int i = 0; i < folders_->count(); ++i) {
        paths.append(folders_->item(i)->text());
    }
    return paths;
}

bool OptionsDialog::rescanOnStartup() const
{
    return rescan_->isChecked();
}

bool OptionsDialog::onlineArt() const
{
    return onlineArt_->isChecked();
}

DeviceSetupDialog::DeviceSetupDialog(const DeviceRecord &device, const QList<PlaylistRecord> &playlists,
                                     const QList<qint64> &selectedIds, qint64 capacityBytes, QWidget *parent)
    : QDialog(parent)
    , capacityBytes_(capacityBytes)
{
    setWindowTitle(QStringLiteral("Set Up Sync"));
    resize(640, 460);
    auto *layout = new QVBoxLayout(this);
    auto *nameRow = new QHBoxLayout;
    nameRow->addWidget(new QLabel(QStringLiteral("Device name"), this));
    name_ = new QLineEdit(device.displayName, this);
    nameRow->addWidget(name_, 1);
    layout->addLayout(nameRow);

    reserveLabel_ = new QLabel(this);
    layout->addWidget(reserveLabel_);
    reserve_ = new QSlider(Qt::Horizontal, this);
    reserve_->setRange(0, 100);
    reserve_->setValue(qBound(0, device.reservedPercent, 100));
    layout->addWidget(reserve_);
    connect(reserve_, &QSlider::valueChanged, this, [this] { updateReserveLabel(); });
    updateReserveLabel();

    shuffle_ = new QCheckBox(QStringLiteral("Shuffle what syncs when the selection does not fit"), this);
    shuffle_->setChecked(device.shuffleWhatSyncs);
    autoSync_ = new QCheckBox(QStringLiteral("Start sync automatically when this device connects"), this);
    autoSync_->setChecked(device.autoSync);
    layout->addWidget(shuffle_);
    layout->addWidget(autoSync_);

    layout->addWidget(new QLabel(QStringLiteral("Playlists to sync, highest priority first"), this));
    auto *lists = new QHBoxLayout;
    available_ = new QListWidget(this);
    chosen_ = new QListWidget(this);
    for (const PlaylistRecord &playlist : playlists) {
        if (selectedIds.contains(playlist.id)) {
            continue;
        }
        auto *item = new QListWidgetItem(playlist.name);
        item->setData(Qt::UserRole, playlist.id);
        available_->addItem(item);
    }
    for (qint64 id : selectedIds) {
        QString name;
        for (const PlaylistRecord &playlist : playlists) {
            if (playlist.id == id) {
                name = playlist.name;
                break;
            }
        }
        if (name.isEmpty()) {
            continue;
        }
        auto *item = new QListWidgetItem(name);
        item->setData(Qt::UserRole, id);
        chosen_->addItem(item);
    }
    lists->addWidget(available_, 1);
    auto *moveButtons = new QVBoxLayout;
    auto *add = new QPushButton(QStringLiteral("Add ->"), this);
    auto *remove = new QPushButton(QStringLiteral("<- Remove"), this);
    auto *up = new QPushButton(QStringLiteral("Priority up"), this);
    auto *down = new QPushButton(QStringLiteral("Priority down"), this);
    moveButtons->addStretch(1);
    moveButtons->addWidget(add);
    moveButtons->addWidget(remove);
    moveButtons->addWidget(up);
    moveButtons->addWidget(down);
    moveButtons->addStretch(1);
    lists->addLayout(moveButtons);
    lists->addWidget(chosen_, 1);
    layout->addLayout(lists, 1);

    auto *closeRow = new QHBoxLayout;
    closeRow->addStretch(1);
    auto *ok = new QPushButton(QStringLiteral("OK"), this);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    closeRow->addWidget(ok);
    closeRow->addWidget(cancel);
    layout->addLayout(closeRow);

    connect(add, &QPushButton::clicked, this, [this] {
        const auto selected = available_->selectedItems();
        for (QListWidgetItem *item : selected) {
            chosen_->addItem(available_->takeItem(available_->row(item)));
        }
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const auto selected = chosen_->selectedItems();
        for (QListWidgetItem *item : selected) {
            available_->addItem(chosen_->takeItem(chosen_->row(item)));
        }
    });
    connect(up, &QPushButton::clicked, this, [this] { moveSelected(true); });
    connect(down, &QPushButton::clicked, this, [this] { moveSelected(false); });
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

void DeviceSetupDialog::moveSelected(bool up)
{
    const int row = chosen_->currentRow();
    if (row < 0) {
        return;
    }
    const int target = up ? row - 1 : row + 1;
    if (target < 0 || target >= chosen_->count()) {
        return;
    }
    QListWidgetItem *item = chosen_->takeItem(row);
    chosen_->insertItem(target, item);
    chosen_->setCurrentRow(target);
}

void DeviceSetupDialog::updateReserveLabel()
{
    const int percent = reserve_->value();
    const qint64 reserved = capacityBytes_ > 0 ? (capacityBytes_ * percent) / 100 : 0;
    const QString amount = capacityBytes_ > 0 ? formatBytes(reserved) : QStringLiteral("unknown size");
    reserveLabel_->setText(QStringLiteral("Reserve space for other files: %1% (%2). "
                                          "This is Windows Media Player's PercentSpaceReserved.")
                               .arg(percent)
                               .arg(amount));
}

DeviceSetupResult DeviceSetupDialog::result() const
{
    DeviceSetupResult setup;
    setup.displayName = name_->text().trimmed();
    setup.reservedPercent = reserve_->value();
    setup.shuffleWhatSyncs = shuffle_->isChecked();
    setup.autoSync = autoSync_->isChecked();
    for (int i = 0; i < chosen_->count(); ++i) {
        setup.playlistIds.append(chosen_->item(i)->data(Qt::UserRole).toLongLong());
    }
    return setup;
}

} // namespace lmp
