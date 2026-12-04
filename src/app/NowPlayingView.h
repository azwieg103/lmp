// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QPixmap>
#include <QString>
#include <QVector>
#include <QWidget>
#include <QtGlobal>

class QTimer;
class QToolButton;

namespace lmp {

// Windows Media Player's Now Playing graphics window. Album art is the
// "visualization off" state. The other styles are drawn from spectrum levels
// in the same blue and green as the rest of the window. The numeric values
// are stored in settings, so Album art, Bars and Waves, and Ambience stay 0, 1, and 2.
class NowPlayingView : public QWidget {
    Q_OBJECT
public:
    enum class Style {
        AlbumArt = 0,
        BarsAndWaves = 1,
        Alchemy = 2,
        Bars = 3,
        Scope = 4,
        Peaks = 5,
        Battery = 6
    };
    static constexpr int kStyleCount = 7;

    explicit NowPlayingView(QWidget *parent = nullptr);

    void setStyle(Style style);
    Style style() const;
    void setTrack(const QString &title, const QString &artist);
    void setAlbumArt(const QPixmap &art);
    void setMagnitudes(const QVector<float> &magnitudeDb);
    void setVideoMode(bool on);
    void setVideoFrame(const QImage &frame);
    // Edge-to-edge picture with no caption, for the narrow right-hand tab.
    void setCompact(bool on);
    QSize videoFrameSize() const;

signals:
    void stepVisualization(int delta);
    void menuRequested(const QPoint &globalPosition);

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void advance();
    void placeArrows();
    void paintAlbumArt(QPainter &painter) const;
    void paintBars(QPainter &painter, bool peaks) const;
    void paintBarsAndWaves(QPainter &painter) const;
    void paintScope(QPainter &painter) const;
    void paintAlchemy(QPainter &painter) const;
    void paintBattery(QPainter &painter) const;
    void paintCaption(QPainter &painter) const;

    struct Particle {
        float x = 0;
        float y = 0;
        float vx = 0;
        float vy = 0;
        float life = 0;
        float radius = 0;
        int band = 0;
    };

    Style style_ = Style::BarsAndWaves;
    QString title_;
    QString artist_;
    QPixmap art_;
    QVector<float> target_;
    QVector<float> shown_;
    QVector<float> peaks_;
    QToolButton *previousArrow_ = nullptr;
    QToolButton *nextArrow_ = nullptr;
    QVector<Particle> particles_;
    float phase_ = 0;
    QTimer *timer_ = nullptr;
    QImage videoFrame_;
    bool videoMode_ = false;
    bool compact_ = false;
};

} // namespace lmp
