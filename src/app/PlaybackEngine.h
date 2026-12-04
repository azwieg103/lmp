// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <QtGlobal>

namespace lmp {

class PlaybackEngine : public QObject {
    Q_OBJECT
public:
    explicit PlaybackEngine(QObject *parent = nullptr);
    ~PlaybackEngine() override;

    void playFile(const QString &path);
    void pause();
    void resume();
    void toggle();
    void stop();
    void seek(qint64 positionMs);
    void setVolume(int percent);
    void setMuted(bool muted);
    void setGapless(bool enabled);
    void setFadeInMs(int ms);
    void setVolumeLeveling(bool enabled);
    void setOutputDevice(const QString &gstreamerSink);

    bool isPlaying() const;
    bool isPaused() const;
    int volume() const;
    bool isMuted() const;

signals:
    void positionChanged(qint64 positionMs, qint64 durationMs);
    void stateChanged(int state);
    void endOfStream();
    void errorOccurred(const QString &message);
    void spectrumUpdated(const QVector<float> &magnitudeDb);

private:
    void ensurePipeline();
    void pollBus();
    void pollPosition();
    void applyVolume();
    void setState(int state);

    struct Impl;
    Impl *impl_;
};

} // namespace lmp
