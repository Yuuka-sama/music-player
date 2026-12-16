#include "SongList.h"
#include "Track.h"

#include <QApplication>
#include <QFutureWatcher>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QtConcurrentRun>

SongList::SongList(QWidget* parent) : QListWidget(parent) {
    // QListWidget also clears its model after our member objects have been destroyed.
    connect(model(), &QAbstractItemModel::modelAboutToBeReset, &scroll_, [this]{ cancelDrag(); });
    scroll_.setInterval(16);
    connect(&scroll_, &QTimer::timeout, this, [this] {
        constexpr int margin = 24;
        if (!viewport()->rect().contains(pointer_)) return;
        int distance = pointer_.y() < margin ? pointer_.y() - margin
                     : qMax(0, pointer_.y() - (viewport()->height() - margin));
        if (distance) {
            auto* bar = verticalScrollBar();
            bar->setValue(bar->value() + qRound(distance * .45));
            viewport()->update();
        }
    });
}

void SongList::clearThumbnails() {
    ++generation_;
    thumbnails_.clear();
    viewport()->update();
}

void SongList::rememberCover(const QString& path, const QImage& art) {
    if (path.isEmpty()) return;
    const auto image = coverThumbnail(art);
    thumbnails_.insert(path,new QIcon(QPixmap::fromImage(image)));
    viewport()->update();
}

QIcon SongList::thumbnail(const QString& path) {
    if (path.isEmpty()) return {};
    if (auto* icon = thumbnails_.object(path)) return *icon;
    // Only painted rows request artwork. Limit decoding to one job and recheck
    // visible rows on completion instead of queuing every song scrolled past.
    if (loading_) return {};
    loading_ = true;
    auto* job = new QFutureWatcher<QImage>(this);
    connect(job,&QFutureWatcher<QImage>::finished,this,[this,job,path,generation=generation_]{
        loading_ = false;
        if (generation == generation_ && !thumbnails_.contains(path))
            thumbnails_.insert(path,new QIcon(QPixmap::fromImage(job->result())));
        job->deleteLater();
        viewport()->update();
    });
    job->setFuture(QtConcurrent::run([path]{return coverThumbnail(readCover(path));}));
    return {};
}

void SongList::setReorderEnabled(bool enabled) {
    if (!enabled) cancelDrag();
    enabled_ = enabled;
}

void SongList::cancelDrag() {
    source_ = -1;
    if (!scroll_.isActive()) return;
    scroll_.stop();
    viewport()->setCursor(Qt::PointingHandCursor);
    viewport()->update();
}

void SongList::hideEvent(QHideEvent* event) {
    cancelDrag();
    QListWidget::hideEvent(event);
}

void SongList::mousePressEvent(QMouseEvent* event) {
    cancelDrag();
    if (enabled_ && event->button() == Qt::LeftButton) {
        press_ = event->position().toPoint();
        source_ = indexAt(press_).row();
        if (source_ >= 0) return;
    }
    QListWidget::mousePressEvent(event);
}

void SongList::mouseMoveEvent(QMouseEvent* event) {
    if (!(event->buttons() & Qt::LeftButton)) cancelDrag();
    if (source_ < 0) return QListWidget::mouseMoveEvent(event);
    pointer_ = event->position().toPoint();
    if (!scroll_.isActive()) {
        if ((pointer_ - press_).manhattanLength() < QApplication::startDragDistance()) return;
        scroll_.start();
        viewport()->setCursor(Qt::ClosedHandCursor);
    }
    viewport()->update();
}

// The destination is a gap in the original list, before the source is removed.
int SongList::insertionRow() const {
    if (!viewport()->rect().contains(pointer_)) return -1;
    const auto index = indexAt(pointer_);
    if (!index.isValid()) return count();
    const int center = visualRect(index).center().y();
    return index.row() + (pointer_.y() > center || (pointer_.y() == center && index.row() > source_));
}

void SongList::mouseReleaseEvent(QMouseEvent* event) {
    if (source_ < 0 || event->button() != Qt::LeftButton)
        return QListWidget::mouseReleaseEvent(event);
    pointer_ = event->position().toPoint();
    const int from = source_;
    const int before = insertionRow();
    const bool dragged = scroll_.isActive();
    cancelDrag();
    if (!dragged) {
        if (indexAt(pointer_).row() == from) emit itemClicked(item(from));
    } else if (before >= 0 && before != from && before != from + 1) {
        model()->moveRow({},from,{},before);
    }
}

void SongList::paintEvent(QPaintEvent* event) {
    QListWidget::paintEvent(event);
    if (!scroll_.isActive()) return;
    QPainter painter(viewport());
    painter.fillRect(visualItemRect(item(source_)),QColor(255,130,148,35));
    const int before = insertionRow();
    if (before < 0 || before == source_ || before == source_ + 1) return;
    int y = before == count() ? visualItemRect(item(count()-1)).bottom()+1
                              : visualItemRect(item(before)).top();
    y = qBound(1,y,viewport()->height()-2);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#ff8294"),2,Qt::SolidLine,Qt::RoundCap));
    painter.drawLine(5,y,viewport()->width()-5,y);
}
