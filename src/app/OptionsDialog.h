// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"

#include <QDialog>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QSpinBox;
class QTabWidget;

namespace lmp {

class OptionsDialog : public QDialog {
    Q_OBJECT
public:
    OptionsDialog(const Settings &settings, const QStringList &folders, QWidget *parent = nullptr);
    Settings settings() const;
    bool clearHistoryRequested() const { return clearHistory_; }
    QStringList folders() const;

private:
    void load(const Settings &settings);
    Settings collect() const;
    void addPlayer(QTabWidget *tabs);
    void addLibrary(QTabWidget *tabs);
    void addAlbum(QTabWidget *tabs);
    void addRip(QTabWidget *tabs);
    void addDevices(QTabWidget *tabs);
    void addStreaming(QTabWidget *tabs);
    void addAppearance(QTabWidget *tabs);
    void addPrivacy(QTabWidget *tabs);
    void addPerformance(QTabWidget *tabs);
    void addAdvanced(QTabWidget *tabs);
    void addGoogle(QTabWidget *tabs);

    QComboBox *startup_ = nullptr;
    QComboBox *visualization_ = nullptr;
    QSpinBox *volume_ = nullptr;
    QComboBox *maxVolume_ = nullptr;
    QComboBox *repeat_ = nullptr;
    QCheckBox *shuffle_ = nullptr;
    QCheckBox *crossfade_ = nullptr;
    QSpinBox *crossfadeMs_ = nullptr;
    QCheckBox *leveling_ = nullptr;
    QCheckBox *gapless_ = nullptr;
    QCheckBox *showVideo_ = nullptr;
    QCheckBox *recordHistory_ = nullptr;
    bool clearHistory_ = false;
    QLineEdit *output_ = nullptr;
    QListWidget *folders_ = nullptr;
    QCheckBox *rescan_ = nullptr;
    QCheckBox *scanPictures_ = nullptr;
    QCheckBox *scanVideos_ = nullptr;
    QCheckBox *embeddedArt_ = nullptr;
    QCheckBox *neverDelete_ = nullptr;
    QLineEdit *picturesFolder_ = nullptr;
    QLineEdit *videosFolder_ = nullptr;
    QCheckBox *videoSubfolders_ = nullptr;
    QCheckBox *online_ = nullptr;
    QCheckBox *albumAfterScan_ = nullptr;
    QSpinBox *artSize_ = nullptr;
    QCheckBox *folderJpg_ = nullptr;
    QCheckBox *writeTags_ = nullptr;
    QLineEdit *acoustid_ = nullptr;
    QLineEdit *ripFolder_ = nullptr;
    QLineEdit *ripPattern_ = nullptr;
    QComboBox *ripFormat_ = nullptr;
    QSpinBox *ripQuality_ = nullptr;
    QCheckBox *ripLibrary_ = nullptr;
    QCheckBox *ripArt_ = nullptr;
    QCheckBox *ripEject_ = nullptr;
    QSpinBox *reserved_ = nullptr;
    QCheckBox *shuffleFill_ = nullptr;
    QCheckBox *autoSync_ = nullptr;
    QCheckBox *vehicleDefault_ = nullptr;
    QCheckBox *streamOn_ = nullptr;
    QLineEdit *streamName_ = nullptr;
    QCheckBox *allowLocal_ = nullptr;
    QPlainTextEdit *allowed_ = nullptr;
    QPlainTextEdit *denied_ = nullptr;
    QSpinBox *port_ = nullptr;
    QComboBox *logLevel_ = nullptr;
    QLineEdit *cachePath_ = nullptr;
    QPlainTextEdit *raw_ = nullptr;
    QLineEdit *googleClientId_ = nullptr;
    QLineEdit *googleSecret_ = nullptr;
    QCheckBox *googleYouTube_ = nullptr;
    QCheckBox *googlePhotos_ = nullptr;
    QCheckBox *googleAuto_ = nullptr;
    QSpinBox *googleMinutes_ = nullptr;
    QCheckBox *googleLiked_ = nullptr;
    QLineEdit *googlePhotosFolder_ = nullptr;
    QLabel *googleAccount_ = nullptr;
    bool googleSecretEdited_ = false;
    Settings original_;
public:
    QString googleClientSecret() const;
    bool googleSecretEdited() const { return googleSecretEdited_; }
    void setGoogleAccount(const QString &label);

signals:
    void googleSignInRequested();
    void googleSignOutRequested();
};

} // namespace lmp
