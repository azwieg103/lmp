// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Database.h"
#include "SyncTypes.h"

#include <QDialog>
#include <QList>
#include <QtGlobal>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSlider;
class QSpinBox;

namespace lmp {

class OptionsDialog : public QDialog {
    Q_OBJECT
public:
    OptionsDialog(const QStringList &folders, bool rescanOnStartup, bool onlineArt, QWidget *parent = nullptr);
    QStringList folders() const;
    bool rescanOnStartup() const;
    bool onlineArt() const;

private:
    QListWidget *folders_ = nullptr;
    QCheckBox *rescan_ = nullptr;
    QCheckBox *onlineArt_ = nullptr;
};

struct DeviceSetupResult {
    QString displayName;
    int reservedPercent = 0;
    bool shuffleWhatSyncs = false;
    bool autoSync = false;
    QList<qint64> playlistIds;
    VehicleProfile vehicle;
};

class DeviceSetupDialog : public QDialog {
    Q_OBJECT
public:
    DeviceSetupDialog(const DeviceRecord &device, const QList<PlaylistRecord> &playlists,
                      const QList<qint64> &selectedIds, qint64 capacityBytes, QWidget *parent = nullptr);
    DeviceSetupResult result() const;

private:
    void moveSelected(bool up);
    void updateReserveLabel();
    void applyPreset(int index);
    void markCustom();

    QLineEdit *name_ = nullptr;
    QSlider *reserve_ = nullptr;
    QCheckBox *shuffle_ = nullptr;
    QCheckBox *autoSync_ = nullptr;
    QCheckBox *vehicle_ = nullptr;
    QComboBox *preset_ = nullptr;
    QSpinBox *maxFiles_ = nullptr;
    QSpinBox *maxFolders_ = nullptr;
    QSpinBox *maxTracks_ = nullptr;
    QSpinBox *maxDepth_ = nullptr;
    QSpinBox *maxName_ = nullptr;
    QCheckBox *skipPlaylists_ = nullptr;
    QCheckBox *skipArtwork_ = nullptr;
    QCheckBox *hideRelationship_ = nullptr;
    QCheckBox *sortOrder_ = nullptr;
    QListWidget *available_ = nullptr;
    QListWidget *chosen_ = nullptr;
    QLabel *reserveLabel_ = nullptr;
    qint64 capacityBytes_ = 0;
    bool fillingPreset_ = false;
};

} // namespace lmp
