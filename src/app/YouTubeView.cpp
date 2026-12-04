// SPDX-License-Identifier: GPL-3.0-or-later

#include "YouTubeView.h"

#include "YouTubeSync.h"

#include <QDesktopServices>
#include <QFile>
#include <QHostAddress>
#include <QColor>
#include <QJsonArray>
#include <QSizePolicy>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QVBoxLayout>
#include <QWebEngineDownloadRequest>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineView>

namespace lmp {
namespace {

class PlayerPage : public QWebEnginePage {
public:
    explicit PlayerPage(QWebEngineProfile *profile, YouTubeView *view)
        : QWebEnginePage(profile, view)
        , view_(view)
    {
    }

protected:
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel, const QString &message, int, const QString &) override
    {
        if (!view_ || !message.startsWith(QLatin1String("lmp|"))) {
            return;
        }
        const QStringList parts = message.split(QLatin1Char('|'));
        if (parts.size() < 2) {
            return;
        }
        if (parts.at(1) == QLatin1String("ready")) {
            view_->noteReady();
        } else if (parts.at(1) == QLatin1String("state") && parts.size() > 2) {
            view_->noteState(parts.at(2).toInt());
        } else if (parts.at(1) == QLatin1String("error") && parts.size() > 2) {
            view_->noteError(parts.at(2).toInt());
        } else if (parts.at(1) == QLatin1String("time") && parts.size() > 3) {
            view_->noteTime(parts.at(2).toLongLong(), parts.at(3).toLongLong());
        }
    }

private:
    YouTubeView *view_ = nullptr;
};

class HtmlServer : public QTcpServer {
public:
    explicit HtmlServer(QObject *parent = nullptr)
        : QTcpServer(parent)
    {
    }

    void setHtml(const QString &html) { html_ = html; }

protected:
    void incomingConnection(qintptr handle) override
    {
        auto *socket = new QTcpSocket(this);
        if (!socket->setSocketDescriptor(handle)) {
            delete socket;
            return;
        }
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
            socket->readAll();
            const QByteArray body = html_.toUtf8();
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n");
            socket->write(body);
            socket->disconnectFromHost();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
    }

private:
    QString html_;
};

} // namespace

YouTubeView::YouTubeView(QWidget *parent)
    : QWidget(parent)
{
    // The widget is only a placeholder until a YouTube entry plays. Creating
    // QWebEngineView here would start Chromium on every launch.
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void YouTubeView::ensureEngine()
{
    if (view_) {
        return;
    }
    auto *server = new HtmlServer(this);
    server->listen(QHostAddress::LocalHost, 0);
    server_ = server;
    QFile page(QStringLiteral(":/youtube/player.html"));
    page.open(QIODevice::ReadOnly);
    QString html = QString::fromUtf8(page.readAll());
    html.replace(QStringLiteral("ORIGIN"), QStringLiteral("http://127.0.0.1:%1").arg(server_->serverPort()));
    server->setHtml(html);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    view_ = new QWebEngineView(this);
    view_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    view_->setMinimumSize(320, 180);
    auto *profile = new QWebEngineProfile(QStringLiteral("lmp-youtube"), view_);
    auto *enginePage = new PlayerPage(profile, this);
    view_->setPage(enginePage);
    enginePage->setBackgroundColor(QColor(QStringLiteral("#061833")));
    connect(profile, &QWebEngineProfile::downloadRequested, profile, [](QWebEngineDownloadRequest *item) {
        item->cancel();
    });
    enginePage->settings()->setAttribute(QWebEngineSettings::PlaybackRequiresUserGesture, false);
    enginePage->settings()->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, true);
    layout->addWidget(view_);

    fallback_ = new QWidget(this);
    auto *fallbackLayout = new QVBoxLayout(fallback_);
    fallbackText_ = new QLabel(QStringLiteral("This video cannot be played inside Linux Media Player."), fallback_);
    fallbackText_->setWordWrap(true);
    fallbackText_->setAlignment(Qt::AlignCenter);
    auto *openButton = new QPushButton(QStringLiteral("Open on YouTube"), fallback_);
    fallbackLayout->addStretch(1);
    fallbackLayout->addWidget(fallbackText_);
    fallbackLayout->addWidget(openButton, 0, Qt::AlignHCenter);
    fallbackLayout->addStretch(1);
    fallback_->hide();
    layout->addWidget(fallback_);
    connect(openButton, &QPushButton::clicked, this, [this] {
        if (!videoId_.isEmpty()) {
            QDesktopServices::openUrl(QUrl(youtubeWatchUrl(videoId_)));
        }
    });
    view_->load(QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(server_->serverPort())));
}

void YouTubeView::run(const QString &script)
{
    if (view_ && view_->page()) {
        view_->page()->runJavaScript(script);
    }
}

void YouTubeView::showFallback(bool on)
{
    if (view_) {
        view_->setVisible(!on);
    }
    if (fallback_) {
        fallback_->setVisible(on);
    }
}

void YouTubeView::playVideo(const QString &videoId)
{
    ensureEngine();
    videoId_ = videoId.trimmed();
    active_ = !videoId_.isEmpty();
    playing_ = false;
    positionMs_ = 0;
    showFallback(false);
    const QString literal = QString::fromUtf8(QJsonDocument(QJsonArray{videoId_}).toJson(QJsonDocument::Compact));
    const QString quoted = literal.mid(1, literal.size() - 2);
    if (!ready_) {
        pendingId_ = videoId_;
        return;
    }
    run(QStringLiteral("load(%1); volume(%2);").arg(quoted).arg(qBound(0, volumePercent_, 100)));
}

void YouTubeView::noteReady()
{
    ready_ = true;
    if (active_ && !pendingId_.isEmpty()) {
        const QString id = pendingId_;
        pendingId_.clear();
        playVideo(id);
    }
}

void YouTubeView::play()
{
    run(QStringLiteral("ctl('play');"));
}

void YouTubeView::pause()
{
    run(QStringLiteral("ctl('pause');"));
}

void YouTubeView::toggle()
{
    if (playing_) {
        pause();
    } else {
        play();
    }
}

void YouTubeView::stop()
{
    playing_ = false;
    active_ = false;
    pendingId_.clear();
    run(QStringLiteral("ctl('stop');"));
    emit playbackChanged(false);
}

void YouTubeView::seekTo(qint64 positionMs)
{
    run(QStringLiteral("seek(%1);").arg(qMax<qint64>(0, positionMs) / 1000.0, 0, 'f', 3));
}

void YouTubeView::seekBy(qint64 deltaMs)
{
    seekTo(positionMs_ + deltaMs);
}

void YouTubeView::setVolume(int percent)
{
    volumePercent_ = qBound(0, percent, 100);
    run(QStringLiteral("volume(%1);").arg(volumePercent_));
}

void YouTubeView::noteState(int state)
{
    if (!active_) {
        return;
    }
    if (state == 1) {
        playing_ = true;
        emit playbackChanged(true);
    } else if (state == 2) {
        playing_ = false;
        emit playbackChanged(false);
    } else if (state == 0 && active_) {
        playing_ = false;
        emit playbackChanged(false);
        emit ended();
    }
}

void YouTubeView::noteError(int code)
{
    if (code == 101 || code == 150) {
        playing_ = false;
        if (fallbackText_) {
            fallbackText_->setText(QStringLiteral("The owner of this video does not allow playback in another app."));
        }
        showFallback(true);
        emit embeddingBlocked();
        emit playbackChanged(false);
        return;
    }
    if (fallbackText_) {
        fallbackText_->setText(QStringLiteral("YouTube could not play this video."));
    }
    showFallback(true);
    emit playbackChanged(false);
}

void YouTubeView::noteTime(qint64 positionMs, qint64 durationMs)
{
    positionMs_ = qMax<qint64>(0, positionMs);
    emit positionChanged(positionMs_, qMax<qint64>(0, durationMs));
}

} // namespace lmp
