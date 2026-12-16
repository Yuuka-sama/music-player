#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

struct Track {
    QString path, title, artist;
    double duration = 0;
    QString album;
    QStringList credits;
    int disc = 0, number = 0;
    int importBatch = 0;

    QStringList authors() const;
    bool needsTagRepair() const;
    void mergeTags(const Track& file);
};

Track readTrack(const QString& path);
QImage readCover(const QString& path);
bool saveTrackCover(const QString& path, const QImage& image);
QImage coverThumbnail(const QImage& art);
QByteArray readSongSample(const QString& path, double position);
QString clockText(double seconds);
