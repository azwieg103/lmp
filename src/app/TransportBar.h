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
    void setVolumeCeiling(int percent);
    void setMuted(bool muted);
    void setShuffle(bool on);
    void setRepeatMode(int mode);
    // The playback controls live in the right Now Playing pane, in three rows.
    QWidget *seekRow() const { return seekRow_; }
    QWidget *buttonRow() const { return buttonRow_; }
    QWidget *mixRow() const { return mixRow_; }

signals:
    void playPauseClicked();
    void stopClicked();
    void previousClicked();
    void rewindClicked();
    void rewindFiveClicked();
    void forwardFiveClicked();
    void forwardClicked();
    void nextClicked();
    void seekRequested(qint64 positionMs);
    void volumeChanged(int percent);
    void muteToggled();
    void shuffleToggled(bool on);
    void repeatClicked();

protected:
    void wheelEvent(QWheelEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshVolumeChrome();
    QIcon icon(const QString &kind) const;
    int seekValueAt(const QPoint &position) const;
    void showSeekBubble(const QPoint &globalPosition, qint64 targetMs) const;
    void previewSeek(int sliderValue);

    QPushButton *previous_ = nullptr;
    QPushButton *rewind_ = nullptr;
    QPushButton *play_ = nullptr;
    QPushButton *stop_ = nullptr;
    QPushButton *forward_ = nullptr;
    QPushButton *next_ = nullptr;
    QPushButton *shuffle_ = nullptr;
    QPushButton *repeat_ = nullptr;
    QPushButton *mute_ = nullptr;
    QSlider *seek_ = nullptr;
    QSlider *volume_ = nullptr;
    QLabel *volumeReadout_ = nullptr;
    QLabel *elapsed_ = nullptr;
    QLabel *duration_ = nullptr;
    QWidget *seekRow_ = nullptr;
    QWidget *buttonRow_ = nullptr;
    QWidget *mixRow_ = nullptr;
    bool seekHeld_ = false;
    bool adjusting_ = false;
    bool muted_ = false;
    qint64 durationMs_ = 0;
};

} // namespace lmp
