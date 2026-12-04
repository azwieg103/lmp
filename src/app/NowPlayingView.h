// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QPixmap>
#include <QString>
#include <QVector>
#include <QWidget>
#include <QtGlobal>

class QTimer;

namespace lmp {

// Windows Media Player's Now Playing graphics window. Album art is the
// "visualization off" state. The other styles are drawn from spectrum levels
// in the same blue and green as the rest of the window.
class NowPlayingView : public QWidget {
    Q_OBJECT
public:
    enum class Style { AlbumArt, BarsAndWaves, Alchemy };

    explicit NowPlayingView(QWidget *parent = nullptr);

    void setStyle(Style style);
    Style style() const;
    void setTrack(const QString &title, const QString &artist);
    void setAlbumArt(const QPixmap &art);
    void setMagnitudes(const QVector<float> &magnitudeDb);
    void setVideoMode(bool on);
    void setVideoFrame(const QImage &frame);

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void advance();
    void paintAlbumArt(QPainter &painter) const;
    void paintBarsAndWaves(QPainter &painter) const;
    void paintAlchemy(QPainter &painter) const;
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
    QVector<Particle> particles_;
    float phase_ = 0;
    QTimer *timer_ = nullptr;
    QImage videoFrame_;
    bool videoMode_ = false;
};

} // namespace lmp
