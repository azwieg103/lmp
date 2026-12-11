// SPDX-License-Identifier: GPL-3.0-or-later

#include "TransportBar.h"

#include <QColor>
#include <QHBoxLayout>
#include <QPaintEvent>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QHelpEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QFontMetrics>
#include <QPen>
#include <QPushButton>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QToolTip>
#include <QWheelEvent>

namespace lmp {
namespace {

class BoostVolumeSlider : public QSlider {
public:
    explicit BoostVolumeSlider(QWidget *parent = nullptr)
        : QSlider(Qt::Horizontal, parent)
    {
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QSlider::paintEvent(event);
        if (maximum() <= 100) {
            return;
        }
        QStyleOptionSlider option;
        initStyleOption(&option);
        const QRect groove = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        const int x100 = groove.x() + QStyle::sliderPositionFromValue(minimum(), maximum(), 100, groove.width());
        QPainter painter(this);
        painter.setPen(QPen(QColor(QStringLiteral("#EAF2FF")), 2));
        painter.drawLine(x100, groove.top() - 4, x100, groove.bottom() + 4);
        if (value() > 100) {
            const int xValue = groove.x() + QStyle::sliderPositionFromValue(minimum(), maximum(), value(), groove.width());
            painter.fillRect(QRect(x100, groove.top(), qMax(0, xValue - x100), groove.height()), QColor(255, 170, 40, 210));
        }
    }
};

} // namespace
namespace {

QString formatClock(qint64 ms)
{
    if (ms < 0) {
        ms = 0;
    }
    const qint64 seconds = ms / 1000;
    if (seconds >= 3600) {
        return QStringLiteral("%1:%2:%3")
            .arg(seconds / 3600)
            .arg((seconds / 60) % 60, 2, 10, QChar('0'))
            .arg(seconds % 60, 2, 10, QChar('0'));
    }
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
    } else if (kind == QLatin1String("speaker") || kind == QLatin1String("speaker-low")
               || kind == QLatin1String("speaker-mute")) {
        painter.drawRect(3, 8, 4, 6);
        QPolygonF polygon;
        polygon << QPointF(7, 8) << QPointF(12, 4) << QPointF(12, 18) << QPointF(7, 14);
        painter.drawPolygon(polygon);
        painter.setPen(QPen(QColor(QStringLiteral("#e8e8e8")), 1.6));
        if (kind == QLatin1String("speaker-mute")) {
            painter.drawLine(QPointF(14, 7), QPointF(20, 15));
            painter.drawLine(QPointF(20, 7), QPointF(14, 15));
        } else if (kind == QLatin1String("speaker-low")) {
            painter.drawArc(QRectF(12, 7, 6, 8), -50 * 16, 100 * 16);
        } else {
            painter.drawArc(QRectF(12, 5, 6, 12), -50 * 16, 100 * 16);
            painter.drawArc(QRectF(14, 3, 8, 16), -50 * 16, 100 * 16);
        }
    }
    return QIcon(pixmap);
}

TransportBar::TransportBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("transport"));
    previous_ = new QPushButton(this);
    rewind_ = new QPushButton(QStringLiteral("−10"), this);
    auto *rewindFive = new QPushButton(QStringLiteral("−5"), this);
    auto *forwardFive = new QPushButton(QStringLiteral("+5"), this);
    for (auto *button : {rewindFive, forwardFive}) {
        button->setAutoRepeat(true);
        button->setAutoRepeatDelay(400);
        button->setAutoRepeatInterval(400);
    }
    rewindFive->setToolTip(QStringLiteral("Rewind 5 seconds (hold to keep skipping)"));
    forwardFive->setToolTip(QStringLiteral("Fast forward 5 seconds (hold to keep skipping)"));
    play_ = new QPushButton(this);
    stop_ = new QPushButton(this);
    forward_ = new QPushButton(QStringLiteral("+10"), this);
    next_ = new QPushButton(this);
    rewind_->setAutoRepeat(true);
    rewind_->setAutoRepeatDelay(400);
    rewind_->setAutoRepeatInterval(400);
    forward_->setAutoRepeat(true);
    forward_->setAutoRepeatDelay(400);
    forward_->setAutoRepeatInterval(400);
    shuffle_ = new QPushButton(QStringLiteral("Shuffle"), this);
    repeat_ = new QPushButton(QStringLiteral("Repeat"), this);
    mute_ = new QPushButton(this);
    previous_->setIcon(icon(QStringLiteral("previous")));
    play_->setIcon(icon(QStringLiteral("play")));
    stop_->setIcon(icon(QStringLiteral("stop")));
    next_->setIcon(icon(QStringLiteral("next")));
    mute_->setIcon(icon(QStringLiteral("speaker")));
    mute_->setObjectName(QStringLiteral("volumeButton"));
    previous_->setToolTip(QStringLiteral("Previous"));
    rewind_->setToolTip(QStringLiteral("Rewind 10 seconds (hold to keep skipping)"));
    play_->setToolTip(QStringLiteral("Play"));
    stop_->setToolTip(QStringLiteral("Stop"));
    forward_->setToolTip(QStringLiteral("Fast forward 10 seconds (hold to keep skipping)"));
    next_->setToolTip(QStringLiteral("Next"));
    shuffle_->setCheckable(true);
    shuffle_->setToolTip(QStringLiteral("Shuffle playback"));
    repeat_->setToolTip(QStringLiteral("Repeat: off"));
    mute_->setToolTip(QStringLiteral("Mute"));
    for (QPushButton *button : {previous_, play_, stop_, next_, mute_}) {
        button->setFixedSize(36, 32);
    }
    for (QPushButton *button : {rewind_, rewindFive, forwardFive, forward_}) {
        const int textWidth = button->fontMetrics().horizontalAdvance(button->text()) + 18;
        button->setFixedSize(qMax(48, textWidth), 32);
    }

    elapsed_ = new QLabel(QStringLiteral("0:00"), this);
    duration_ = new QLabel(QStringLiteral("0:00"), this);
    seek_ = new QSlider(Qt::Horizontal, this);
    seek_->setRange(0, 1000);
    volume_ = new BoostVolumeSlider(this);
    volume_->setRange(0, 200);
    volume_->setValue(80);
    volume_->setFixedWidth(140);
    volume_->setObjectName(QStringLiteral("volumeSlider"));
    volumeReadout_ = new QLabel(QStringLiteral("80%"), this);
    volumeReadout_->setMinimumWidth(42);
    seek_->setObjectName(QStringLiteral("seekSlider"));
    seek_->setMouseTracking(true);
    seek_->installEventFilter(this);
    volume_->installEventFilter(this);
    volume_->setToolTip(QStringLiteral("Volume: 80%"));

    seekRow_ = new QWidget(this);
    auto *seekLayout = new QHBoxLayout(seekRow_);
    seekLayout->setContentsMargins(8, 4, 8, 4);
    seekLayout->addWidget(elapsed_);
    seekLayout->addWidget(seek_, 1);
    seekLayout->addWidget(duration_);

    buttonRow_ = new QWidget(this);
    buttonRow_->setObjectName(QStringLiteral("sideTransport"));
    auto *buttonLayout = new QHBoxLayout(buttonRow_);
    buttonLayout->setContentsMargins(8, 4, 8, 4);
    buttonLayout->addWidget(previous_);
    buttonLayout->addWidget(rewind_);
    buttonLayout->addWidget(rewindFive);
    buttonLayout->addWidget(play_);
    buttonLayout->addWidget(stop_);
    buttonLayout->addWidget(forwardFive);
    buttonLayout->addWidget(forward_);
    buttonLayout->addWidget(next_);
    buttonLayout->addStretch(1);

    mixRow_ = new QWidget(this);
    mixRow_->setObjectName(QStringLiteral("sideTransport"));
    auto *mixLayout = new QHBoxLayout(mixRow_);
    mixLayout->setContentsMargins(8, 6, 8, 6);
    mixLayout->addWidget(shuffle_);
    mixLayout->addWidget(repeat_);
    mixLayout->addStretch(1);
    mixLayout->addWidget(mute_);
    mixLayout->addWidget(volume_);
    mixLayout->addWidget(volumeReadout_);
    hide();

    connect(play_, &QPushButton::clicked, this, &TransportBar::playPauseClicked);
    connect(stop_, &QPushButton::clicked, this, &TransportBar::stopClicked);
    connect(previous_, &QPushButton::clicked, this, &TransportBar::previousClicked);
    connect(rewind_, &QPushButton::clicked, this, &TransportBar::rewindClicked);
    connect(rewindFive, &QPushButton::clicked, this, &TransportBar::rewindFiveClicked);
    connect(forwardFive, &QPushButton::clicked, this, &TransportBar::forwardFiveClicked);
    connect(forward_, &QPushButton::clicked, this, &TransportBar::forwardClicked);
    connect(next_, &QPushButton::clicked, this, &TransportBar::nextClicked);
    connect(shuffle_, &QPushButton::toggled, this, &TransportBar::shuffleToggled);
    connect(repeat_, &QPushButton::clicked, this, &TransportBar::repeatClicked);
    connect(mute_, &QPushButton::clicked, this, &TransportBar::muteToggled);
    connect(volume_, &QSlider::valueChanged, this, [this](int percent) {
        refreshVolumeChrome();
        if (volumeReadout_) {
            volumeReadout_->setText(QStringLiteral("%1%").arg(percent));
        }
        emit volumeChanged(percent);
    });
    connect(seek_, &QSlider::sliderReleased, this, [this] {
        seekHeld_ = false;
        const qint64 position = durationMs_ <= 0 ? 0 : (seek_->value() * durationMs_) / 1000;
        emit seekRequested(position);
        QToolTip::hideText();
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
    duration_->setText(formatClock(durationMs));
    if (!seekHeld_) {
        elapsed_->setText(formatClock(positionMs));
        adjusting_ = true;
        if (durationMs > 0) {
            const qint64 scaled = (positionMs * 1000) / durationMs;
            seek_->setValue(static_cast<int>(qBound(qint64(0), scaled, qint64(1000))));
        } else {
            seek_->setValue(0);
        }
        adjusting_ = false;
    }
}

int TransportBar::seekValueAt(const QPoint &position) const
{
    QStyleOptionSlider option;
    option.initFrom(seek_);
    option.orientation = Qt::Horizontal;
    option.minimum = seek_->minimum();
    option.maximum = seek_->maximum();
    option.sliderPosition = seek_->sliderPosition();
    option.sliderValue = seek_->value();
    option.upsideDown = seek_->invertedAppearance();
    const QRect groove = seek_->style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, seek_);
    // SH_Slider_AbsoluteSetButtons is the style hint for "click the groove to jump".
    // This slider always treats the left button that way, including when the active style pages instead.
    const int absoluteButtons = seek_->style()->styleHint(QStyle::SH_Slider_AbsoluteSetButtons, &option, seek_);
    Q_UNUSED(absoluteButtons);
    const int width = qMax(1, groove.width());
    return QStyle::sliderValueFromPosition(seek_->minimum(), seek_->maximum(), position.x() - groove.x(), width,
                                           option.upsideDown);
}

void TransportBar::showSeekBubble(const QPoint &globalPosition, qint64 targetMs) const
{
    const QString text = formatClock(targetMs) + QStringLiteral(" / ") + formatClock(durationMs_);
    QToolTip::showText(globalPosition, text, seek_);
}

void TransportBar::previewSeek(int sliderValue)
{
    adjusting_ = true;
    seek_->setValue(sliderValue);
    adjusting_ = false;
    const qint64 target = durationMs_ <= 0 ? 0 : (static_cast<qint64>(sliderValue) * durationMs_) / 1000;
    elapsed_->setText(formatClock(target));
}

bool TransportBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == volume_ && event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        const int steps = wheel->angleDelta().y() / 120;
        if (steps != 0) {
            volume_->setValue(qBound(volume_->minimum(), volume_->value() + steps * 5, volume_->maximum()));
        }
        return true;
    }
    if (watched != seek_) {
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton) {
            return false;
        }
        seekHeld_ = true;
        previewSeek(seekValueAt(mouse->position().toPoint()));
        showSeekBubble(mouse->globalPosition().toPoint(),
                       durationMs_ <= 0 ? 0 : (static_cast<qint64>(seek_->value()) * durationMs_) / 1000);
        return true;
    }
    if (event->type() == QEvent::MouseMove) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const int value = seekValueAt(mouse->position().toPoint());
        const qint64 target = durationMs_ <= 0 ? 0 : (static_cast<qint64>(value) * durationMs_) / 1000;
        if (mouse->buttons().testFlag(Qt::LeftButton) && seekHeld_) {
            previewSeek(value);
        }
        showSeekBubble(mouse->globalPosition().toPoint(), target);
        return seekHeld_;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton || !seekHeld_) {
            return false;
        }
        previewSeek(seekValueAt(mouse->position().toPoint()));
        seekHeld_ = false;
        const qint64 position = durationMs_ <= 0 ? 0 : (static_cast<qint64>(seek_->value()) * durationMs_) / 1000;
        emit seekRequested(position);
        QToolTip::hideText();
        return true;
    }
    if (event->type() == QEvent::Leave && !seekHeld_) {
        QToolTip::hideText();
    }
    if (event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        const int steps = wheel->angleDelta().y() / 120;
        if (steps != 0) {
            const int value = qBound(seek_->minimum(), seek_->value() + steps * 40, seek_->maximum());
            previewSeek(value);
            const qint64 position = durationMs_ <= 0 ? 0 : (static_cast<qint64>(value) * durationMs_) / 1000;
            emit seekRequested(position);
            showSeekBubble(wheel->globalPosition().toPoint(), position);
        }
        return true;
    }
    return false;
}

void TransportBar::refreshVolumeChrome()
{
    const int percent = volume_->value();
    QString kind = QStringLiteral("speaker");
    if (muted_ || percent == 0) {
        kind = QStringLiteral("speaker-mute");
    } else if (percent < 34) {
        kind = QStringLiteral("speaker-low");
    }
    mute_->setIcon(icon(kind));
    volume_->setToolTip(muted_ ? QStringLiteral("Muted") : QStringLiteral("Volume: %1%").arg(percent));
    if (volumeReadout_) {
        volumeReadout_->setText(QStringLiteral("%1%").arg(percent));
    }
    mute_->setToolTip(muted_ ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
}

void TransportBar::setVolumeCeiling(int percent)
{
    const int ceiling = percent < 125 ? 100 : percent > 200 ? 200 : percent;
    const int allowed = ceiling == 125 || ceiling == 150 || ceiling == 200 ? ceiling : 100;
    volume_->setMaximum(allowed);
    if (volume_->value() > allowed) {
        volume_->setValue(allowed);
    }
    volume_->update();
}

void TransportBar::setVolume(int percent)
{
    volume_->blockSignals(true);
    volume_->setValue(percent);
    volume_->blockSignals(false);
    refreshVolumeChrome();
}

void TransportBar::setMuted(bool muted)
{
    muted_ = muted;
    refreshVolumeChrome();
}

void TransportBar::wheelEvent(QWheelEvent *event)
{
    const QPoint point = event->position().toPoint();
    QSlider *slider = nullptr;
    if (volume_->geometry().contains(point)) {
        slider = volume_;
    } else if (seek_->geometry().contains(point)) {
        slider = seek_;
    }
    if (!slider) {
        QWidget::wheelEvent(event);
        return;
    }
    const int steps = event->angleDelta().y() / 120;
    if (steps != 0) {
        const int delta = slider == volume_ ? steps * 5 : steps * 40;
        slider->setValue(qBound(slider->minimum(), slider->value() + delta, slider->maximum()));
        if (slider == seek_) {
            const qint64 position = durationMs_ <= 0 ? 0 : (seek_->value() * durationMs_) / 1000;
            emit seekRequested(position);
        }
    }
    event->accept();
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
