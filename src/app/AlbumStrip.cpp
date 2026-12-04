// SPDX-License-Identifier: GPL-3.0-or-later

#include "AlbumStrip.h"

#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPixmap>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace lmp {
namespace {

QFrame *tileAt(QLayout *layout, int index)
{
    QLayoutItem *item = layout->itemAt(index);
    return item ? qobject_cast<QFrame *>(item->widget()) : nullptr;
}

QString albumOf(QObject *watched)
{
    QWidget *widget = qobject_cast<QWidget *>(watched);
    while (widget) {
        const QString name = widget->property("albumName").toString();
        if (!name.isEmpty()) {
            return name;
        }
        widget = widget->parentWidget();
    }
    return {};
}

} // namespace

AlbumStrip::AlbumStrip(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    area_ = new QScrollArea(this);
    area_->setWidgetResizable(true);
    area_->setFrameShape(QFrame::NoFrame);
    area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    area_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area_->setFixedHeight(214);
    row_ = new QWidget(area_);
    rowLayout_ = new QHBoxLayout(row_);
    rowLayout_->setContentsMargins(4, 4, 4, 4);
    rowLayout_->setSpacing(12);
    rowLayout_->addStretch(1);
    area_->setWidget(row_);
    layout->addWidget(area_);
    loader_ = new QTimer(this);
    loader_->setInterval(0);
    connect(loader_, &QTimer::timeout, this, &AlbumStrip::loadNextArt);
    connect(area_->horizontalScrollBar(), &QScrollBar::sliderPressed, this, &AlbumStrip::noteUserScroll);
    area_->viewport()->installEventFilter(this);
}

void AlbumStrip::setAlbums(const QList<Album> &albums)
{
    albums_ = albums;
    ++generation_;
    rebuild();
}

void AlbumStrip::highlightAlbum(const QString &name)
{
    highlighted_ = name;
    for (int i = 0; i < rowLayout_->count(); ++i) {
        QFrame *tile = tileAt(rowLayout_, i);
        if (!tile) {
            continue;
        }
        const QString album = tile->property("albumName").toString();
        const bool playing = !name.isEmpty() && album.compare(name, Qt::CaseInsensitive) == 0;
        const bool picked = !selected_.isEmpty() && album.compare(selected_, Qt::CaseInsensitive) == 0;
        const QString border = playing ? QStringLiteral("#11E365") : picked ? QStringLiteral("#7eb6ff") : QStringLiteral("#12386e");
        tile->setStyleSheet(QStringLiteral("QFrame { background: #0a2754; border: 3px solid %1; border-radius: 8px; }").arg(border));
        if (auto *title = tile->findChild<QLabel *>(QStringLiteral("albumTitle"))) {
            QFont font = title->font();
            font.setBold(playing);
            title->setFont(font);
        }
    }
    scrollToHighlighted();
}

void AlbumStrip::selectAlbum(const QString &name)
{
    selected_ = name;
    highlightAlbum(highlighted_);
}

void AlbumStrip::rebuild()
{
    loader_->stop();
    while (QLayoutItem *item = rowLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const Album &album : albums_) {
        auto *tile = new QFrame(row_);
        tile->setProperty("albumName", album.name);
        tile->setFixedWidth(172);
        auto *column = new QVBoxLayout(tile);
        column->setContentsMargins(4, 4, 4, 4);
        auto *cover = new QLabel(tile);
        cover->setObjectName(QStringLiteral("albumCover"));
        cover->setFixedSize(160, 160);
        cover->setAlignment(Qt::AlignCenter);
        cover->setText(QStringLiteral("…"));
        cover->setStyleSheet(QStringLiteral("border: none; color: #C5D4EE; background: #071833;"));
        auto *title = new QLabel(album.name.isEmpty() ? QStringLiteral("Unknown album") : album.name, tile);
        title->setObjectName(QStringLiteral("albumTitle"));
        title->setWordWrap(true);
        title->setStyleSheet(QStringLiteral("border: none; color: #EAF2FF;"));
        const QString year = album.year > 0 ? QString::number(album.year) : QString();
        const QString count = album.tracks == 1 ? QStringLiteral("1 song") : QStringLiteral("%1 songs").arg(album.tracks);
        auto *meta = new QLabel(year.isEmpty() ? count : year + QStringLiteral(" · ") + count, tile);
        meta->setStyleSheet(QStringLiteral("border: none; color: #C5D4EE;"));
        column->addWidget(cover);
        column->addWidget(title);
        column->addWidget(meta);
        tile->installEventFilter(this);
        cover->installEventFilter(this);
        title->installEventFilter(this);
        rowLayout_->addWidget(tile);
    }
    rowLayout_->addStretch(1);
    loadIndex_ = 0;
    if (!albums_.isEmpty()) {
        loader_->start();
    }
    highlightAlbum(highlighted_);
    setVisible(!albums_.isEmpty());
}

void AlbumStrip::loadNextArt()
{
    const int generation = generation_;
    if (loadIndex_ >= albums_.size()) {
        loader_->stop();
        return;
    }
    const int index = loadIndex_++;
    QPixmap pixmap;
    if (!albums_.at(index).artPath.isEmpty()) {
        pixmap.load(albums_.at(index).artPath);
    }
    if (generation != generation_) {
        return;
    }
    QFrame *tile = tileAt(rowLayout_, index);
    auto *cover = tile ? tile->findChild<QLabel *>(QStringLiteral("albumCover")) : nullptr;
    if (!cover) {
        return;
    }
    if (pixmap.isNull()) {
        cover->setPixmap({});
        cover->setText(QStringLiteral("No art"));
    } else {
        cover->setText({});
        cover->setPixmap(pixmap.scaled(cover->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

void AlbumStrip::scrollToHighlighted()
{
    if (highlighted_.isEmpty() || QDateTime::currentMSecsSinceEpoch() < followPausedUntil_) {
        return;
    }
    for (int i = 0; i < rowLayout_->count(); ++i) {
        QFrame *tile = tileAt(rowLayout_, i);
        if (!tile || tile->property("albumName").toString().compare(highlighted_, Qt::CaseInsensitive) != 0) {
            continue;
        }
        scrolling_ = true;
        area_->ensureWidgetVisible(tile, tile->width() / 2, 0);
        scrolling_ = false;
        break;
    }
}

void AlbumStrip::noteUserScroll()
{
    if (scrolling_) {
        return;
    }
    followPausedUntil_ = QDateTime::currentMSecsSinceEpoch() + 10000;
    emit userScrolled();
}

bool AlbumStrip::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel) {
        noteUserScroll();
    }
    const QString album = albumOf(watched);
    if (!album.isEmpty() && event->type() == QEvent::MouseButtonDblClick) {
        emit albumPlayed(album);
        return true;
    }
    if (!album.isEmpty() && event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::RightButton) {
            emit albumMenuRequested(album, mouse->globalPosition().toPoint());
            return true;
        }
        if (mouse->button() == Qt::LeftButton) {
            emit albumClicked(album);
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace lmp
