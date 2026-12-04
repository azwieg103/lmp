// SPDX-License-Identifier: GPL-3.0-or-later

#include "NowPlayingView.h"

#include "Visualizer.h"

#include <QContextMenuEvent>
#include <QEnterEvent>
#include <QEvent>
#include <QHideEvent>
#include <QPainter>
#include <QToolButton>
#include <QPainterPath>
#include <QPaintEvent>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace lmp {
namespace {

const QColor kDeep(QStringLiteral("#0a2754"));
const QColor kBlue(QStringLiteral("#0e3a78"));
const QColor kBar(QStringLiteral("#1e6fd4"));
const QColor kGreen(QStringLiteral("#11E365"));
const QColor kText(QStringLiteral("#f4f7fb"));

} // namespace

NowPlayingView::NowPlayingView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("nowPlaying"));
    setAutoFillBackground(false);
    setMinimumSize(320, 240);
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &NowPlayingView::advance);
    const auto makeArrow = [this](const QString &text, int delta) {
        auto *button = new QToolButton(this);
        button->setText(text);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(delta < 0 ? QStringLiteral("Previous visualization")
                                     : QStringLiteral("Next visualization"));
        button->setStyleSheet(QStringLiteral(
            "QToolButton { color: #EAF2FF; background: rgba(10, 39, 84, 170); border: 1px solid #11E365;"
            " border-radius: 14px; font-size: 18px; }"));
        button->setFixedSize(28, 28);
        button->hide();
        connect(button, &QToolButton::clicked, this, [this, delta] { emit stepVisualization(delta); });
        return button;
    };
    previousArrow_ = makeArrow(QStringLiteral("‹"), -1);
    nextArrow_ = makeArrow(QStringLiteral("›"), 1);
}

void NowPlayingView::setVideoMode(bool on)
{
    videoMode_ = on;
    if (!on) {
        videoFrame_ = QImage();
    }
    if (on) {
        previousArrow_->hide();
        nextArrow_->hide();
    }
    update();
}

void NowPlayingView::setVideoFrame(const QImage &frame)
{
    if (frame.isNull()) {
        return;
    }
    videoFrame_ = frame;
    if (!videoMode_) {
        videoMode_ = true;
        previousArrow_->hide();
        nextArrow_->hide();
    }
    update();
}

void NowPlayingView::setCompact(bool on)
{
    compact_ = on;
    setSizePolicy(QSizePolicy::Expanding, on ? QSizePolicy::Fixed : QSizePolicy::Expanding);
    update();
}

QSize NowPlayingView::videoFrameSize() const
{
    return videoFrame_.size();
}

void NowPlayingView::setStyle(Style style)
{
    style_ = style;
    if (style_ != Style::Alchemy) {
        particles_.clear();
    }
    update();
}

NowPlayingView::Style NowPlayingView::style() const
{
    return style_;
}

void NowPlayingView::setTrack(const QString &title, const QString &artist)
{
    title_ = title;
    artist_ = artist;
    update();
}

void NowPlayingView::setAlbumArt(const QPixmap &art)
{
    art_ = art;
    update();
}

void NowPlayingView::setMagnitudes(const QVector<float> &magnitudeDb)
{
    target_ = barLevels(magnitudeDb);
    if (!isVisible()) {
        shown_ = target_;
    }
}

void NowPlayingView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!timer_->isActive()) {
        timer_->start(33);
    }
}

void NowPlayingView::hideEvent(QHideEvent *event)
{
    timer_->stop();
    QWidget::hideEvent(event);
}

void NowPlayingView::advance()
{
    if (shown_.size() != target_.size()) {
        shown_ = target_;
        peaks_ = target_;
    }
    if (peaks_.size() != shown_.size()) {
        peaks_ = shown_;
    }
    for (int i = 0; i < shown_.size(); ++i) {
        shown_[i] += (target_.at(i) - shown_.at(i)) * 0.35f;
        peaks_[i] = qMax(shown_.at(i), peaks_.at(i) - 0.012f);
    }
    const float energy = spectrumEnergy(shown_);
    phase_ += 0.08f + energy * 0.25f;

    if (style_ == Style::Alchemy && !shown_.isEmpty()) {
        const int spawn = qBound(0, static_cast<int>(energy * 5.f), 4);
        for (int n = 0; n < spawn && particles_.size() < 96; ++n) {
            Particle particle;
            particle.band = QRandomGenerator::global()->bounded(shown_.size());
            particle.x = static_cast<float>(QRandomGenerator::global()->generateDouble());
            particle.y = 0.82f + static_cast<float>(QRandomGenerator::global()->generateDouble()) * 0.12f;
            particle.vx = (static_cast<float>(QRandomGenerator::global()->generateDouble()) - 0.5f) * 0.006f;
            particle.vy = -0.003f - shown_.at(particle.band) * 0.012f;
            particle.life = 1.f;
            particle.radius = 10.f + shown_.at(particle.band) * 42.f;
            particles_.append(particle);
        }
        for (Particle &particle : particles_) {
            particle.x += particle.vx;
            particle.y += particle.vy;
            particle.life -= 0.01f;
        }
        particles_.erase(std::remove_if(particles_.begin(), particles_.end(),
                                         [](const Particle &particle) { return particle.life <= 0.f; }),
                         particles_.end());
    }
    update();
}

void NowPlayingView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    if (videoMode_) {
        painter.fillRect(rect(), QColor(QStringLiteral("#061833")));
        if (!videoFrame_.isNull()) {
            const QRect area = compact_ ? rect() : rect().adjusted(24, 16, -24, -72);
            const QPixmap frame = QPixmap::fromImage(videoFrame_).scaled(area.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
            const QPoint origin = compact_ ? QPoint((width() - frame.width()) / 2, 0)
                                           : area.center() - QPoint(frame.width() / 2, frame.height() / 2);
            painter.drawPixmap(origin, frame);
        }
        if (!compact_) {
            paintCaption(painter);
        }
        return;
    }
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient background(0, 0, 0, height());
    background.setColorAt(0, kBlue);
    background.setColorAt(1, kDeep);
    painter.fillRect(rect(), background);
    if (style_ == Style::AlbumArt) {
        paintAlbumArt(painter);
    } else if (style_ == Style::Bars) {
        paintBars(painter, false);
    } else if (style_ == Style::BarsAndWaves) {
        paintBarsAndWaves(painter);
    } else if (style_ == Style::Scope) {
        paintScope(painter);
    } else if (style_ == Style::Peaks) {
        paintBars(painter, true);
    } else if (style_ == Style::Battery) {
        paintBattery(painter);
    } else {
        paintAlchemy(painter);
    }
    if (!compact_) {
        paintCaption(painter);
    }
}

void NowPlayingView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    placeArrows();
}

void NowPlayingView::enterEvent(QEnterEvent *event)
{
    if (!videoMode_) {
        previousArrow_->show();
        nextArrow_->show();
    }
    placeArrows();
    QWidget::enterEvent(event);
}

void NowPlayingView::leaveEvent(QEvent *event)
{
    previousArrow_->hide();
    nextArrow_->hide();
    QWidget::leaveEvent(event);
}

void NowPlayingView::contextMenuEvent(QContextMenuEvent *event)
{
    emit menuRequested(event->globalPos());
    event->accept();
}

void NowPlayingView::placeArrows()
{
    const int y = qMax(8, height() / 2 - 14);
    previousArrow_->move(8, y);
    nextArrow_->move(qMax(8, width() - 36), y);
    previousArrow_->raise();
    nextArrow_->raise();
}

void NowPlayingView::paintAlbumArt(QPainter &painter) const
{
    const int side = compact_ ? qMax(32, qMin(width() - 16, height() - 8)) : qMin(width(), height()) * 2 / 3;
    const int top = compact_ ? 4 : (height() - side) / 2 - 16;
    const QRect frame((width() - side) / 2, top, side, side);
    painter.setPen(QPen(kBar, 2));
    painter.setBrush(kDeep);
    painter.drawRoundedRect(frame, 8, 8);
    if (!art_.isNull()) {
        const QPixmap scaled = art_.scaled(frame.size() - QSize(16, 16), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter.drawPixmap(frame.center() - QPoint(scaled.width() / 2, scaled.height() / 2), scaled);
    } else {
        painter.setPen(kText);
        painter.drawText(frame, Qt::AlignCenter, QStringLiteral("No album art"));
    }
}

void NowPlayingView::paintBars(QPainter &painter, bool peaks) const
{
    const QRect area = compact_ ? rect().adjusted(8, 6, -8, -8) : rect().adjusted(28, 28, -28, -72);
    const int count = qMax(1, qMin(shown_.size(), 48));
    const float slot = static_cast<float>(area.width()) / static_cast<float>(count);
    const float gap = qMax(2.f, slot * 0.22f);
    for (int i = 0; i < count; ++i) {
        float level = 0.04f;
        int from = 0;
        int to = 1;
        if (!shown_.isEmpty()) {
            from = i * shown_.size() / count;
            to = qMax(from + 1, (i + 1) * shown_.size() / count);
            float sum = 0.f;
            for (int band = from; band < to && band < shown_.size(); ++band) {
                sum += shown_.at(band);
            }
            level = qMax(0.04f, sum / static_cast<float>(to - from));
        }
        const float barHeight = level * static_cast<float>(area.height());
        const QRectF bar(area.left() + i * slot + gap * 0.5f, area.bottom() - barHeight, slot - gap, barHeight);
        QLinearGradient fill(bar.topLeft(), bar.bottomLeft());
        fill.setColorAt(0, kGreen);
        fill.setColorAt(0.18, kBar);
        fill.setColorAt(1, kBlue);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(bar, 2, 2);
        if (peaks && !peaks_.isEmpty()) {
            float peak = 0.f;
            for (int band = from; band < to && band < peaks_.size(); ++band) {
                peak = qMax(peak, peaks_.at(band));
            }
            const float peakY = area.bottom() - peak * static_cast<float>(area.height());
            painter.setPen(QPen(kGreen, 2));
            painter.drawLine(QPointF(bar.left(), peakY), QPointF(bar.right(), peakY));
        }
    }
}

void NowPlayingView::paintBarsAndWaves(QPainter &painter) const
{
    paintBars(painter, false);
    const QRect area = compact_ ? rect().adjusted(8, 6, -8, -8) : rect().adjusted(28, 28, -28, -72);
    const float energy = spectrumEnergy(shown_);
    QPainterPath wave;
    const float mid = area.center().y();
    const float amplitude = (12.f + energy * area.height() * 0.28f);
    for (int x = 0; x <= area.width(); x += 3) {
        const float position = static_cast<float>(x) / static_cast<float>(qMax(1, area.width()));
        const float y = mid - std::sin(position * 12.f + phase_) * amplitude * (0.35f + 0.65f * std::sin(position * 3.f + phase_ * 0.5f));
        const QPointF point(area.left() + x, y);
        if (x == 0) {
            wave.moveTo(point);
        } else {
            wave.lineTo(point);
        }
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(214, 228, 245, 210), 2));
    painter.drawPath(wave);
    painter.setPen(QPen(QColor(17, 227, 101, 160), 1.4));
    painter.translate(0, 6);
    painter.drawPath(wave);
    painter.translate(0, -6);
}

void NowPlayingView::paintAlchemy(QPainter &painter) const
{
    painter.setPen(Qt::NoPen);
    for (const Particle &particle : particles_) {
        const float level = shown_.value(particle.band);
        const QPointF center(particle.x * width(), particle.y * height());
        const float radius = particle.radius * (0.6f + level);
        QRadialGradient glow(center, radius);
        QColor core = level > 0.55f ? kGreen : kBar;
        core.setAlphaF(qBound(0.f, particle.life * 0.85f, 1.f));
        QColor edge = kDeep;
        edge.setAlpha(0);
        glow.setColorAt(0, core);
        glow.setColorAt(1, edge);
        painter.setBrush(glow);
        painter.drawEllipse(center, radius, radius);
    }
    if (particles_.isEmpty()) {
        painter.setPen(kText);
        painter.drawText(rect().adjusted(0, 0, 0, -48), Qt::AlignCenter, QStringLiteral("Ambience"));
    }
}

void NowPlayingView::paintScope(QPainter &painter) const
{
    const QRect area = compact_ ? rect().adjusted(8, 6, -8, -8) : rect().adjusted(28, 36, -28, -80);
    QPainterPath wave;
    const int count = qMax(2, shown_.size());
    for (int i = 0; i < count; ++i) {
        const float level = shown_.isEmpty() ? 0.2f : shown_.at(qMin(i, shown_.size() - 1));
        const float x = area.left() + static_cast<float>(area.width()) * i / static_cast<float>(count - 1);
        const float y = area.center().y() - (level - 0.5f) * area.height();
        const QPointF point(x, y);
        if (i == 0) {
            wave.moveTo(point);
        } else {
            wave.lineTo(point);
        }
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(kBar, 3));
    painter.drawPath(wave);
    painter.setPen(QPen(kGreen, 1.5));
    painter.drawPath(wave.translated(0, 5));
}

void NowPlayingView::paintBattery(QPainter &painter) const
{
    const QRect area = compact_ ? rect().adjusted(8, 6, -8, -8) : rect().adjusted(36, 36, -36, -84);
    const int count = 8;
    const float slot = static_cast<float>(area.width()) / count;
    for (int i = 0; i < count; ++i) {
        float level = 0.15f;
        if (!shown_.isEmpty()) {
            const int band = i * shown_.size() / count;
            level = qBound(0.12f, shown_.at(qMin(band, shown_.size() - 1)), 1.f);
        }
        const float radius = slot * 0.28f * (0.45f + level);
        const QPointF center(area.left() + slot * (i + 0.5f), area.center().y());
        painter.setPen(QPen(kGreen, 2));
        painter.setBrush(kBar);
        painter.drawEllipse(center, radius, radius);
        painter.setBrush(kDeep);
        painter.drawEllipse(center, radius * 0.45f, radius * 0.45f);
    }
}

void NowPlayingView::paintCaption(QPainter &painter) const
{
    const QRect band(0, height() - 56, width(), 56);
    painter.fillRect(band, QColor(10, 39, 84, 210));
    painter.setPen(kText);
    QFont titleFont = font();
    titleFont.setPointSize(titleFont.pointSize() + 3);
    titleFont.setBold(true);
    painter.setFont(titleFont);
    const QString title = title_.isEmpty() ? QStringLiteral("Now Playing") : title_;
    painter.drawText(band.adjusted(16, 6, -16, -24), Qt::AlignLeft | Qt::AlignVCenter, title);
    painter.setFont(font());
    painter.setPen(kGreen);
    painter.drawText(band.adjusted(16, 28, -16, -4), Qt::AlignLeft | Qt::AlignVCenter, artist_);
}

} // namespace lmp
