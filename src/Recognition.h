#pragma once

#include <QDialog>
#include <QNetworkAccessManager>

class QLabel;
class QPushButton;
class QLineEdit;
class QTimer;

class Recognition : public QDialog {
public:
    Recognition(const QString& path, double position, QWidget* parent);
    ~Recognition() override;
    QString title, artist, album;

private:
    void listen();
    void stopListening();
    void upload(const QByteArray& pcm);
    void busy(const QString& text, bool active = true);

    QNetworkAccessManager network_;
    QLabel* status_;
    QPushButton *mic_, *song_, *apply_;
    QLineEdit* token_;
    QTimer* timer_;
    quint32 device_ = 0;
    bool fromSong_ = false;
    bool hasSong_ = false;
};
