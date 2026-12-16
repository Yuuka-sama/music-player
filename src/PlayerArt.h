#pragma once

#include "MusicPlayer.h"
#include <QIcon>
#include <QWidget>

enum class Glyph { Wave, Plus, Library, List, Add, Mic, Prev, Next, Back, Forward,
                   Play, Pause, Left, Right, Volume, Mute, More, Music };
QIcon symbol(Glyph glyph, QColor color = QColor("#ffedef"));

class Cover : public QWidget {
public:
    using QWidget::QWidget;
    void setImage(const QImage& image);
    const QImage& image() const { return art_; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QImage art_;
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

class Headphones : public QWidget {
public:
    using QWidget::QWidget;
    void sample(const MusicPlayer::Levels& next);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    MusicPlayer::Levels levels_;
};
