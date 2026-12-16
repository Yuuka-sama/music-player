#pragma once

#include "MusicPlayer.h"
#include "Track.h"
#include <QMainWindow>
#include <QHash>
#include <QMap>
#include <QSettings>
#include <QSet>

class Stage;
class Headphones;
class Cover;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;
class QMenu;
class QButtonGroup;
class QLineEdit;
class SongList;
class QVariantAnimation;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;
    void importFiles(const QStringList& paths);

protected:
    void showEvent(QShowEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    enum class View { Playlists, Albums, Authors };
    using Groups = QMap<QString, QStringList>;
    const Groups& groups(View view) const;
    QString& selection();
    void selectView(View view);
    void rebuildCategories();
    void scanLegacyTracks();
    void setupSidebar();
    void setupStage();
    void chooseFiles();
    void importCover();
    void loadLibrary();
    void saveLibrary();
    void refreshLists();
    void refreshTracks(bool followPlayback = false);
    bool customPlaylist() const;
    enum class SortBy { Artist, Album };
    void sortPlaylist(SortBy field);
    void loadVisibleCovers();
    void setAlbumSelection(bool enabled);
    void selectSongs(bool enabled);
    void updateSelection();
    QStringList selectedSongs() const;
    void playlistMenu(const QPoint& point);
    void trackMenu(const QPoint& point);
    void fillAddMenu(QMenu& menu, const QStringList& paths);
    void createList(const QStringList& paths = {});
    void showTrack(const QString& path);
    void updateLabels();
    void playTrack(const QString& path);
    void togglePlayback();
    void skip(int direction);
    void seek(double position);
    void tick();
    void recognize();
    void setCollapsed(bool collapsed);
    void layoutPlayer();

    MusicPlayer player_;
    QSettings settings_{QSettings::IniFormat, QSettings::UserScope, "MyPlayer", "library"};
    QMap<QString, Track> tracks_;
    Groups lists_, albums_, authors_;
    QHash<QString, QImage> thumbnails_;
    bool loadingCover_ = false;
    int coverGeneration_ = 0;
    QSet<QString> unscanned_;
    View view_ = View::Playlists, playingView_ = View::Playlists;
    QString selected_, selectedAlbum_, selectedAuthor_, current_, playingList_;
    bool loaded_ = false;
    bool importing_ = false;
    bool wasPlaying_ = false;
    int previousVolume_ = 80;

    QWidget* sidebar_;
    QVariantAnimation* sidebarMotion_;
    bool collapsed_ = false;
    QWidget* playlistHeader_;
    QButtonGroup* tabs_;
    QLineEdit* filter_;
    Stage* stage_;
    Cover* cover_;
    Headphones* headphones_;
    QListWidget* listsView_;
    SongList* songsView_;
    QLabel *title_, *artist_, *status_, *elapsed_, *duration_, *count_, *empty_;
    QLabel* songsHeading_;
    QPushButton *allAlbums_, *allSongs_, *addSelected_;
    QPushButton *sortArtist_, *sortAlbum_;
    QPushButton *collapse_, *play_, *add_, *mute_, *import_;
    QSlider *progress_, *volume_;
    QList<QPushButton*> transport_;
};
