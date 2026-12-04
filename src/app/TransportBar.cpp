// SPDX-License-Identifier: GPL-3.0-or-later

#include "TransportBar.h"

#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSlider>

namespace lmp {
namespace {

QString formatClock(qint64 ms)
{
    if (ms < 0) {
        ms = 0;
    }
    const qint64 seconds = ms / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
}

} // namespace

QIcon TransportBar::icon(const QString &kind) const
{
    QPixmap pixmap(22, 22);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#e8e8e8")));
    if (kind == QLatin1String("play")) {
        QPolygonF polygon;
        polygon << QPointF(6, 4) << QPointF(17, 11) << QPointF(6, 18);
        painter.drawPolygon(polygon);
    } else if (kind == QLatin1String("pause")) {
        painter.drawRect(6, 4, 4, 14);
        painter.drawRect(12, 4, 4, 14);
    } else if (kind == QLatin1String("stop")) {
        painter.drawRect(6, 6, 10, 10);
    } else if (kind == QLatin1String("previous") || kind == QLatin1String("next")) {
        const bool forward = kind == QLatin1String("next");
        if (forward) {
            painter.drawRect(15, 4, 2, 14);
            QPolygonF polygon;
            polygon << QPointF(4, 4) << QPointF(13, 11) << QPointF(4, 18);
            painter.drawPolygon(polygon);
        } else {
            painter.drawRect(5, 4, 2, 14);
            QPolygonF polygon;
            polygon << QPointF(18, 4) << QPointF(9, 11) << QPointF(18, 18);
            painter.drawPolygon(polygon);
        }
    } else if (kind == QLatin1String("speaker")) {
        painter.drawRect(4, 8, 4, 6);
        QPolygonF polygon;
        polygon << QPointF(8, 8) << QPointF(14, 4) << QPointF(14, 18) << QPointF(8, 14);
        painter.drawPolygon(polygon);
    }
    return QIcon(pixmap);
}

TransportBar::TransportBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("transport"));
    previous_ = new QPushButton(this);
    play_ = new QPushButton(this);
    stop_ = new QPushButton(this);
    next_ = new QPushButton(this);
    shuffle_ = new QPushButton(QStringLiteral("Shuffle"), this);
    repeat_ = new QPushButton(QStringLiteral("Repeat"), this);
    mute_ = new QPushButton(this);
    previous_->setIcon(icon(QStringLiteral("previous")));
    play_->setIcon(icon(QStringLiteral("play")));
    stop_->setIcon(icon(QStringLiteral("stop")));
    next_->setIcon(icon(QStringLiteral("next")));
    mute_->setIcon(icon(QStringLiteral("speaker")));
    previous_->setToolTip(QStringLiteral("Previous"));
    play_->setToolTip(QStringLiteral("Play"));
    stop_->setToolTip(QStringLiteral("Stop"));
    next_->setToolTip(QStringLiteral("Next"));
    shuffle_->setCheckable(true);
    shuffle_->setToolTip(QStringLiteral("Shuffle playback"));
    repeat_->setToolTip(QStringLiteral("Repeat: off"));
    mute_->setToolTip(QStringLiteral("Mute"));
    for (QPushButton *button : {previous_, play_, stop_, next_, mute_}) {
        button->setFixedSize(36, 32);
    }

    elapsed_ = new QLabel(QStringLiteral("0:00"), this);
    duration_ = new QLabel(QStringLiteral("0:00"), this);
    seek_ = new QSlider(Qt::Horizontal, this);
    seek_->setRange(0, 1000);
    volume_ = new QSlider(Qt::Horizontal, this);
    volume_->setRange(0, 100);
    volume_->setValue(80);
    volume_->setFixedWidth(100);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->addWidget(previous_);
    layout->addWidget(play_);
    layout->addWidget(stop_);
    layout->addWidget(next_);
    layout->addWidget(elapsed_);
    layout->addWidget(seek_, 1);
    layout->addWidget(duration_);
    layout->addSpacing(12);
    layout->addWidget(shuffle_);
    layout->addWidget(repeat_);
    layout->addWidget(mute_);
    layout->addWidget(volume_);

    connect(play_, &QPushButton::clicked, this, &TransportBar::playPauseClicked);
    connect(stop_, &QPushButton::clicked, this, &TransportBar::stopClicked);
    connect(previous_, &QPushButton::clicked, this, &TransportBar::previousClicked);
    connect(next_, &QPushButton::clicked, this, &TransportBar::nextClicked);
    connect(shuffle_, &QPushButton::toggled, this, &TransportBar::shuffleToggled);
    connect(repeat_, &QPushButton::clicked, this, &TransportBar::repeatClicked);
    connect(mute_, &QPushButton::clicked, this, &TransportBar::muteToggled);
    connect(volume_, &QSlider::valueChanged, this, &TransportBar::volumeChanged);
    connect(seek_, &QSlider::sliderPressed, this, [this] { seekHeld_ = true; });
    connect(seek_, &QSlider::sliderReleased, this, [this] {
        seekHeld_ = false;
        const qint64 position = durationMs_ <= 0 ? 0 : (seek_->value() * durationMs_) / 1000;
        emit seekRequested(position);
    });
}

void TransportBar::setPlaying(bool playing)
{
    play_->setIcon(icon(playing ? QStringLiteral("pause") : QStringLiteral("play")));
    play_->setToolTip(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
}

void TransportBar::setPosition(qint64 positionMs, qint64 durationMs)
{
    durationMs_ = durationMs;
    elapsed_->setText(formatClock(positionMs));
    duration_->setText(formatClock(durationMs));
    if (!seekHeld_ && durationMs > 0) {
        const qint64 scaled = (positionMs * 1000) / durationMs;
        seek_->setValue(static_cast<int>(qBound(qint64(0), scaled, qint64(1000))));
    } else if (durationMs <= 0 && !seekHeld_) {
        seek_->setValue(0);
    }
}

void TransportBar::setVolume(int percent)
{
    volume_->blockSignals(true);
    volume_->setValue(percent);
    volume_->blockSignals(false);
}

void TransportBar::setShuffle(bool on)
{
    shuffle_->blockSignals(true);
    shuffle_->setChecked(on);
    shuffle_->blockSignals(false);
}

void TransportBar::setRepeatMode(int mode)
{
    const QString label = mode == 1 ? QStringLiteral("Repeat: all")
        : mode == 2 ? QStringLiteral("Repeat: one")
                    : QStringLiteral("Repeat: off");
    repeat_->setText(mode == 0 ? QStringLiteral("Repeat") : mode == 1 ? QStringLiteral("Repeat all") : QStringLiteral("Repeat 1"));
    repeat_->setToolTip(label);
}

} // namespace lmp
