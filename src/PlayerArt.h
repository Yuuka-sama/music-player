#pragma once

#include "MusicPlayer.h"
#include <QIcon>
#include <QWidget>

enum class Glyph { Wave, Plus, Library, List, Add, Mic, Prev, Next, Back, Forward,
                   Play, Pause, Left, Right, Volume, Mute, More, Music, Album, Author };
QIcon symbol(Glyph glyph, QColor color = QColor("#ffedef"), qreal rotation = 0);
#ifdef Q_OS_WIN
bool applyTitleBarTheme(QWidget& window);
#endif

class QLabel;
class QPushButton;

class ScaledArt : public QWidget {
public:
    using QWidget::QWidget;
    void setWidthTransition(qreal progress, int widthChange);
protected:
    qreal fittedWidth(qreal limit) const;
private:
    qreal progress_ = 0;
    int widthChange_ = 0;
};

class Cover : public ScaledArt {
public:
    explicit Cover(QWidget* parent);
    void setImage(const QImage& image, bool hasSong = true);
    QPushButton* importButton() const { return import_; }
    const QImage& image() const { return art_; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QImage art_;
    QLabel* placeholder_;
    QPushButton* import_;
};

class Stage : public QWidget {
public:
    using QWidget::QWidget;
    void setBackdrop(const QImage& image);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QImage backdrop_;
};

class Headphones : public ScaledArt {
public:
    using ScaledArt::ScaledArt;
    void sample(const MusicPlayer::Levels& next);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    MusicPlayer::Levels levels_;
};
