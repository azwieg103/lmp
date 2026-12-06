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
                       QStringLiteral("Large library"), QStringLiteral("Buick Regal (2017) — IntelliLink"), QStringLiteral("Buick Regal (2013) — IntelliLink"), QStringLiteral("Custom")});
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
    int presetIndex = 5;
    const VehicleProfile presets[] = {typicalVehicleProfile(), strictVehicleProfile(), largeVehicleProfile(), buickRegal2017Profile(), buickRegal2013Profile()};
    for (int i = 0; i < 5; ++i) {
        const VehicleProfile &candidate = presets[i];
        if (stored.maxFilesPerFolder == candidate.maxFilesPerFolder && stored.maxFolders == candidate.maxFolders
            && stored.maxTracks == candidate.maxTracks && stored.maxDepth == candidate.maxDepth
            && stored.maxNameLength == candidate.maxNameLength) {
            presetIndex = i;
            break;
        }
    }
    if (stored.buickModelYear == 2013) presetIndex = 4;
    if (stored.buickModelYear == 2017) presetIndex = 3;
    buickModelYear_ = stored.buickModelYear;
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

    syncEntireLibrary_ = new QCheckBox(QStringLiteral("Sync all music in my library"), this);
    syncEntireLibrary_->setChecked(device.syncEntireLibrary);
    syncEntireLibrary_->setToolTip(QStringLiteral("Include every music track, even if it is not in a playlist. Selected playlists retain priority."));
    layout->addWidget(syncEntireLibrary_);
    compression_ = new QComboBox(this);
    compression_->addItem(QStringLiteral("Original quality (no compression)"), 0);
    for (int rate : {256, 192, 160, 128, 96})
        compression_->addItem(QStringLiteral("MP3 compression: %1 kbps").arg(rate), rate);
    compression_->setCurrentIndex(qMax(0, compression_->findData(device.compressionKbps)));
    compression_->setToolTip(QStringLiteral("Convert other music formats to CBR MP3 and reduce higher-bitrate MP3 copies. Only device copies are changed."));
    auto refreshCompression = [this] {
        const bool fixed = vehicle_->isChecked() && buickModelYear_ == 2013;
        compression_->setEnabled(!fixed);
        if (fixed) compression_->setCurrentIndex(compression_->findData(128));
    };
    connect(vehicle_, &QCheckBox::toggled, this, refreshCompression);
    connect(preset_, &QComboBox::currentIndexChanged, this, refreshCompression);
    refreshCompression();
    layout->addWidget(compression_);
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
    if (index < 0 || index > 4) {
        return;
    }
    const VehiclePreset ids[] = {VehiclePreset::Typical, VehiclePreset::Strict, VehiclePreset::Large, VehiclePreset::BuickRegal2017, VehiclePreset::BuickRegal2013};
    const VehicleProfile profile = vehicleProfileForPreset(ids[index]);
    fillingPreset_ = true;
    buickModelYear_ = profile.buickModelYear;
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
    preset_->setCurrentIndex(5);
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
    setup.syncEntireLibrary = syncEntireLibrary_->isChecked();
    setup.compressionKbps = compression_->currentData().toInt();
    for (int i = 0; i < chosen_->count(); ++i) {
        setup.playlistIds.append(chosen_->item(i)->data(Qt::UserRole).toLongLong());
    }
    setup.vehicle.enabled = vehicle_->isChecked();
    setup.vehicle.buickModelYear = buickModelYear_;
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
