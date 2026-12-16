#pragma once

#include <QImage>
#include <QString>

struct Track {
    QString path, title, artist;
    double duration = 0;
};

Track readTrack(const QString& path);
QImage readCover(const QString& path);
QByteArray readSongSample(const QString& path, double position);
QString clockText(double seconds);
