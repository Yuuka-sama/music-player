#pragma once

#include "MusicPlayer.h"
#include "Track.h"
#include <QMainWindow>
#include <QMap>
#include <QSettings>

class Stage;
class Headphones;
class Cover;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;
class QMenu;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;
    void importFiles(const QStringList& paths);

protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void setupSidebar();
    void setupStage();
    void chooseFiles();
    void loadLibrary();
    void saveLibrary();
    void refreshLists();
    void refreshTracks();
    void playlistMenu(const QPoint& point);
    void trackMenu(const QPoint& point);
    void fillAddMenu(QMenu& menu, const QString& path);
    void createList(const QString& path = {});
    void showTrack(const QString& path);
    void updateLabels();
    void playTrack(const QString& path);
    void togglePlayback();
    void skip(int direction);
    void seek(double position);
    void tick();
    void recognize();
    void setCollapsed(bool collapsed);

    MusicPlayer player_;
    QSettings settings_{QSettings::IniFormat, QSettings::UserScope, "MyPlayer", "library"};
    QMap<QString, Track> tracks_;
    QMap<QString, QStringList> lists_;
    QString selected_, current_, playingList_;
    bool loaded_ = false;
    bool importing_ = false;
    bool wasPlaying_ = false;
    int previousVolume_ = 80;

    QWidget* sidebar_;
    Stage* stage_;
    Cover* cover_;
    Headphones* headphones_;
    QListWidget *listsView_, *songsView_;
    QLabel *title_, *artist_, *status_, *elapsed_, *duration_, *count_, *empty_;
    QPushButton *collapse_, *play_, *add_, *mute_, *import_;
    QSlider *progress_, *volume_;
    QList<QPushButton*> transport_;
};
