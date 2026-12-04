// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>
#include <QtGlobal>

class QWheelEvent;

class QPushButton;
class QSlider;
class QLabel;

namespace lmp {

class TransportBar : public QWidget {
    Q_OBJECT
public:
    explicit TransportBar(QWidget *parent = nullptr);

    void setPlaying(bool playing);
    void setPosition(qint64 positionMs, qint64 durationMs);
    void setVolume(int percent);
    void setMuted(bool muted);
    void setShuffle(bool on);
    void setRepeatMode(int mode);
    // Hide seek, shuffle, repeat, and volume when those controls live in the side pane.
    void setAuxiliaryVisible(bool visible);

signals:
    void playPauseClicked();
    void stopClicked();
    void previousClicked();
    void nextClicked();
    void seekRequested(qint64 positionMs);
    void volumeChanged(int percent);
    void muteToggled();
    void shuffleToggled(bool on);
    void repeatClicked();

protected:
    void wheelEvent(QWheelEvent *event) override;

private:
    void refreshVolumeChrome();
    QIcon icon(const QString &kind) const;

    QPushButton *previous_ = nullptr;
    QPushButton *play_ = nullptr;
    QPushButton *stop_ = nullptr;
    QPushButton *next_ = nullptr;
    QPushButton *shuffle_ = nullptr;
    QPushButton *repeat_ = nullptr;
    QPushButton *mute_ = nullptr;
    QSlider *seek_ = nullptr;
    QSlider *volume_ = nullptr;
    QLabel *elapsed_ = nullptr;
    QLabel *duration_ = nullptr;
    bool seekHeld_ = false;
    bool muted_ = false;
    qint64 durationMs_ = 0;
};

} // namespace lmp
