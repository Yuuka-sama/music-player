#pragma once

#include <QCache>
#include <QListWidget>
#include <QTimer>

// Reorder directly in the list model. External file drops still go to MainWindow.
class SongList final : public QListWidget {
public:
    explicit SongList(QWidget* parent);
    void setReorderEnabled(bool enabled);
    bool reorderEnabled() const { return enabled_; }
    void cancelDrag();
    QIcon thumbnail(const QString& path);
    void rememberCover(const QString& path, const QImage& art);
    void clearThumbnails();

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    int insertionRow() const;
    bool enabled_ = false;
    int source_ = -1;
    QPoint press_, pointer_;
    QTimer scroll_;
    QCache<QString,QIcon> thumbnails_{256};
    bool loading_ = false;
    int generation_ = 0;
};
