// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QTcpServer;
class QWebEngineView;

namespace lmp {

// Official YouTube IFrame Player inside the window. The video is not downloaded.
class YouTubeView : public QWidget {
    Q_OBJECT
public:
    explicit YouTubeView(QWidget *parent = nullptr);
    void playVideo(const QString &videoId);
    void play();
    void pause();
    void toggle();
    void stop();
    void seekTo(qint64 positionMs);
    void seekBy(qint64 deltaMs);
    void setVolume(int percent);
    bool isActive() const { return active_; }
    QString videoId() const { return videoId_; }

    void noteReady();
    void noteState(int state);
    void noteError(int code);
    void noteTime(qint64 positionMs, qint64 durationMs);

signals:
    void playbackChanged(bool playing);
    void positionChanged(qint64 positionMs, qint64 durationMs);
    void ended();
    void embeddingBlocked();

private:
    void ensureEngine();
    void run(const QString &script);
    void showFallback(bool on);

    QWebEngineView *view_ = nullptr;
    QTcpServer *server_ = nullptr;
    QWidget *fallback_ = nullptr;
    QLabel *fallbackText_ = nullptr;
    QString videoId_;
    QString pendingId_;
    bool ready_ = false;
    bool active_ = false;
    bool playing_ = false;
    qint64 positionMs_ = 0;
    int volumePercent_ = 100;
};

} // namespace lmp
