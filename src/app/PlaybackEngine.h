// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QtGlobal>

#include <atomic>

namespace lmp {

class PlaybackEngine : public QObject {
    Q_OBJECT
public:
    explicit PlaybackEngine(QObject *parent = nullptr);
    ~PlaybackEngine() override;

    void playFile(const QString &path);
    // Draws video frames into Now Playing. Frames are copied out of an appsink,
    // so the picture does not need a window handle on Wayland or X11.
    void playVideo(const QString &path);
    // Plays an http(s) URL. bearerToken is sent as Authorization on souphttpsrc.
    // The stream is not written to a file.
    void playStream(const QUrl &url, const QByteArray &bearerToken, bool video);
    bool httpSourceAcceptsAuthorization() const;
    bool hasVideo() const;
    void pause();
    void resume();
    void toggle();
    void stop();
    void seek(qint64 positionMs);
    void seekFast(qint64 positionMs);
    void setPlaybackRate(double rate);
    double playbackRate() const;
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
    void videoFrameReady(const QImage &frame);
    void videoAvailabilityChanged(bool hasVideo);

private:
    friend int deliverVideoSample(void *sink, void *engine);
    std::atomic<bool> acceptVideo_{false};

    void ensurePipeline();
    void restartAudio();
    void configureStreamSource(void *source);
    friend void attachStreamHeaders(void *playbin, void *source, void *engine);
    void failOverAudio(const QString &text, const QString &source);
    void noteVideoStreams(bool settled);
    bool attachVideoSink();
    void pollBus();
    void pollPosition();
    void applyVolume();
    void setState(int state);

    struct Impl;
    Impl *impl_;
};

} // namespace lmp
