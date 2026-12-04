// SPDX-License-Identifier: GPL-3.0-or-later

#include "Dialogs.h"

#include "Vehicle.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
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
    rescan_ = new QCheckBox(QStringLiteral("Rescan monitored folders when LMP starts"), this);
    rescan_->setChecked(rescanOnStartup);
    layout->addWidget(rescan_);
    onlineArt_ = new QCheckBox(
        QStringLiteral("Update album info and artwork for new or incomplete albums (MusicBrainz and Cover Art Archive)"),
        this);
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
    resize(640, 720);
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

    auto *vehicleBox = new QGroupBox(QStringLiteral("Vehicle / car stereo compatibility"), this);
    auto *vehicleLayout = new QVBoxLayout(vehicleBox);
    vehicle_ = new QCheckBox(QStringLiteral("Keep this device inside common head-unit index limits"), this);
    vehicle_->setChecked(device.vehicleEnabled);
    vehicleLayout->addWidget(vehicle_);
    preset_ = new QComboBox(this);
    preset_->addItems({QStringLiteral("Typical car stereo"), QStringLiteral("Strict (older unit)"),
                       QStringLiteral("Large library"), QStringLiteral("Custom")});
    vehicleLayout->addWidget(preset_);
    auto *limits = new QFormLayout;
    auto makeLimit = [this](int value) {
        auto *spin = new QSpinBox(this);
        spin->setRange(0, 100000);
        spin->setSpecialValueText(QStringLiteral("No limit"));
        spin->setValue(qMax(0, value));
        return spin;
    };
    maxFiles_ = makeLimit(device.vehicleMaxFiles);
    maxFolders_ = makeLimit(device.vehicleMaxFolders);
    maxTracks_ = makeLimit(device.vehicleMaxTracks);
    maxDepth_ = makeLimit(device.vehicleMaxDepth);
    maxDepth_->setRange(0, 32);
    maxName_ = makeLimit(device.vehicleMaxName);
    maxName_->setRange(8, 255);
    maxName_->setSpecialValueText(QString());
    limits->addRow(QStringLiteral("Max files per folder"), maxFiles_);
    limits->addRow(QStringLiteral("Max folders"), maxFolders_);
    limits->addRow(QStringLiteral("Max tracks"), maxTracks_);
    limits->addRow(QStringLiteral("Max folder depth"), maxDepth_);
    limits->addRow(QStringLiteral("Max name length"), maxName_);
    vehicleLayout->addLayout(limits);
    skipPlaylists_ = new QCheckBox(QStringLiteral("Skip playlists on the device"), this);
    skipArtwork_ = new QCheckBox(QStringLiteral("Skip album art and other sidecar files"), this);
    hideRelationship_ = new QCheckBox(QStringLiteral("Hide the relationship file"), this);
    sortOrder_ = new QCheckBox(QStringLiteral("Write files in playback order"), this);
    skipPlaylists_->setChecked(device.vehicleSkipPlaylists);
    skipArtwork_->setChecked(device.vehicleSkipArtwork);
    hideRelationship_->setChecked(device.vehicleHideRelationship);
    sortOrder_->setChecked(device.vehicleSort);
    vehicleLayout->addWidget(skipPlaylists_);
    vehicleLayout->addWidget(skipArtwork_);
    vehicleLayout->addWidget(hideRelationship_);
    vehicleLayout->addWidget(sortOrder_);
    layout->addWidget(vehicleBox);

    const VehicleProfile stored = vehicleProfileFromDevice(device);
    int presetIndex = 3;
    const VehicleProfile presets[] = {typicalVehicleProfile(), strictVehicleProfile(), largeVehicleProfile()};
    for (int i = 0; i < 3; ++i) {
        const VehicleProfile &candidate = presets[i];
        if (stored.maxFilesPerFolder == candidate.maxFilesPerFolder && stored.maxFolders == candidate.maxFolders
            && stored.maxTracks == candidate.maxTracks && stored.maxDepth == candidate.maxDepth
            && stored.maxNameLength == candidate.maxNameLength) {
            presetIndex = i;
            break;
        }
    }
    preset_->setCurrentIndex(presetIndex);
    connect(preset_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) { applyPreset(index); });
    const auto spins = {maxFiles_, maxFolders_, maxTracks_, maxDepth_, maxName_};
    for (QSpinBox *spin : spins) {
        connect(spin, qOverload<int>(&QSpinBox::valueChanged), this, [this] { markCustom(); });
    }
    auto refreshVehicle = [vehicleBox, this](bool on) {
        const auto children = vehicleBox->findChildren<QWidget *>();
        for (QWidget *child : children) {
            if (child != vehicle_) {
                child->setEnabled(on);
            }
        }
    };
    connect(vehicle_, &QCheckBox::toggled, this, refreshVehicle);
    refreshVehicle(vehicle_->isChecked());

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

void DeviceSetupDialog::applyPreset(int index)
{
    if (index < 0 || index > 2) {
        return;
    }
    const VehiclePreset ids[] = {VehiclePreset::Typical, VehiclePreset::Strict, VehiclePreset::Large};
    const VehicleProfile profile = vehicleProfileForPreset(ids[index]);
    fillingPreset_ = true;
    maxFiles_->setValue(profile.maxFilesPerFolder);
    maxFolders_->setValue(profile.maxFolders);
    maxTracks_->setValue(profile.maxTracks);
    maxDepth_->setValue(profile.maxDepth);
    maxName_->setValue(profile.maxNameLength);
    skipPlaylists_->setChecked(profile.skipPlaylists);
    skipArtwork_->setChecked(profile.skipArtwork);
    hideRelationship_->setChecked(profile.hideRelationship);
    sortOrder_->setChecked(profile.sortForPlayback);
    fillingPreset_ = false;
}

void DeviceSetupDialog::markCustom()
{
    if (fillingPreset_) {
        return;
    }
    preset_->setCurrentIndex(3);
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
    setup.vehicle.enabled = vehicle_->isChecked();
    setup.vehicle.maxFilesPerFolder = maxFiles_->value();
    setup.vehicle.maxFolders = maxFolders_->value();
    setup.vehicle.maxTracks = maxTracks_->value();
    setup.vehicle.maxDepth = maxDepth_->value();
    setup.vehicle.maxNameLength = maxName_->value();
    setup.vehicle.skipPlaylists = skipPlaylists_->isChecked();
    setup.vehicle.skipArtwork = skipArtwork_->isChecked();
    setup.vehicle.hideRelationship = hideRelationship_->isChecked();
    setup.vehicle.sortForPlayback = sortOrder_->isChecked();
    return setup;
}

} // namespace lmp
