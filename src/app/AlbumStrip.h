// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class QHBoxLayout;
class QScrollArea;
class QTimer;

namespace lmp {

// One cover per album, the same 160px box the old four-up mosaic used,
// laid out in a horizontal row.
class AlbumStrip : public QWidget {
    Q_OBJECT
public:
    struct Album {
        QString name;
        int year = 0;
        int tracks = 0;
        QString artPath;
    };

    explicit AlbumStrip(QWidget *parent = nullptr);
    void setAlbums(const QList<Album> &albums);
    void highlightAlbum(const QString &name);
    void selectAlbum(const QString &name);

signals:
    void albumClicked(const QString &name);
    void albumPlayed(const QString &name);
    void albumMenuRequested(const QString &name, const QPoint &globalPos);
    void userScrolled();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuild();
    void loadNextArt();
    void scrollToHighlighted();
    void noteUserScroll();

    QScrollArea *area_ = nullptr;
    QWidget *row_ = nullptr;
    QHBoxLayout *rowLayout_ = nullptr;
    QTimer *loader_ = nullptr;
    QList<Album> albums_;
    QString highlighted_;
    QString selected_;
    int loadIndex_ = 0;
    int generation_ = 0;
    bool scrolling_ = false;
    qint64 followPausedUntil_ = 0;
};

} // namespace lmp
