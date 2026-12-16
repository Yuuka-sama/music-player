#include "MainWindow.h"
#include "PlayerArt.h"
#include "Recognition.h"
#include <QApplication>
#include <QDataStream>
#include <QFileDialog>
#include <QFontDatabase>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSlider>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QTimer>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#define CHECK(x) do { if (!(x)) { qCritical("Failed at line %d: %s", __LINE__, #x); return 1; } } while (0)

static void wheel(QWidget* target, int angle, int pixels = 0) {
    const auto pos = target->rect().center();
    QWheelEvent event(pos,target->mapToGlobal(pos),QPoint(0,pixels),QPoint(0,angle),
                      Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(target,&event);
}

static QStringList songOrder(QListWidget* songs) {
    QStringList result;
    for (int i=0; i<songs->count(); ++i)
        result.append(songs->item(i)->data(Qt::UserRole).toString());
    return result;
}

// Sample the upper strip of the actual painted cover after the row number.
static QColor rowCoverColor(QListWidget* songs, int row) {
    const auto rect = songs->visualItemRect(songs->item(row));
    const auto image = songs->viewport()->grab().toImage();
    const auto pt = (rect.topLeft()+QPoint(52,15))*image.devicePixelRatio();
    return image.valid(pt) ? image.pixelColor(pt) : QColor{};
}

static void dragSong(QListWidget* songs, int from, int to) {
    const QPoint start = songs->visualItemRect(songs->item(from)).center();
    const QPoint end = songs->visualItemRect(songs->item(to)).center() + QPoint(0,to>from ? 12 : -12);
    QTest::mousePress(songs->viewport(),Qt::LeftButton,Qt::NoModifier,start);
    QTest::mouseMove(songs->viewport(),end,20);
    QTest::mouseRelease(songs->viewport(),Qt::LeftButton,Qt::NoModifier,end);
}

// Start with isolated left audio, then play stereo. Use a short intro to exercise advance.
static bool tone(const QString& path, int seconds, const QString& album = {},
                 const QString& artist = {}, int number = 0, const QString& title = {}) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream s(&file);
    s.setByteOrder(QDataStream::LittleEndian);
    QByteArray info;
    if (!album.isEmpty()) {
        QDataStream tags(&info,QIODevice::WriteOnly);
        tags.setByteOrder(QDataStream::LittleEndian);
        tags.writeRawData("INFO",4);
        auto tag = [&](const char* key, const QString& text) {
            const auto value = text.toUtf8() + '\0';
            tags.writeRawData(key,4);
            tags << quint32(value.size());
            tags.writeRawData(value.constData(), value.size());
            if (value.size()%2) tags << quint8(0);
        };
        tag("IPRD",album);
        tag("IART",artist);
        if (!title.isEmpty()) tag("INAM",title);
        tag("ITRK",QString::number(number)+"/12");
    }
    quint32 bytes = seconds * 44100 * 4;
    s.writeRawData("RIFF",4);
    s << quint32(36+bytes+(info.isEmpty() ? 0 : info.size()+8));
    s.writeRawData("WAVEfmt ",8);
    s << quint32(16) << quint16(1) << quint16(2) << quint32(44100)
      << quint32(44100*4) << quint16(4) << quint16(16);
    if (!info.isEmpty()) {
        s.writeRawData("LIST",4);
        s << quint32(info.size());
        s.writeRawData(info.constData(), info.size());
    }
    s.writeRawData("data",4);
    s << bytes;
    for (int i=0; i<seconds*44100; ++i)
        s << qint16(16000*std::sin(i*.065)*std::sin(i*.004))
          << qint16(i<44100 ? 0 : 13000*std::sin(i*.073)*std::cos(i*.008));
    return s.status() == QDataStream::Ok;
}

// Add a second set of WAV metadata as UTF-8 ID3v2.4 text frames.
static bool appendUnicodeTags(const QString& path) {
    QByteArray frames;
    auto sizeBytes = [](int n) {
        QByteArray result(4,0);
        for (int i=3;i>=0;--i,n>>=7) result[i]=char(n & 127);
        return result;
    };
    auto frame = [&](const char* name, const QString& value) {
        const QByteArray data = QByteArray(1,3) + value.toUtf8();
        frames += QByteArray(name) + sizeBytes(data.size()) + QByteArray(2,0) + data;
    };
    frame("TIT2","星の海");
    frame("TPE1","月と風");
    frame("TALB","夜の曲集");
    const auto id3 = QByteArray("ID3\4\0\0",6) + sizeBytes(frames.size()) + frames;
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite) || !file.seek(file.size())) return false;
    QDataStream s(&file);
    s.setByteOrder(QDataStream::LittleEndian);
    s.writeRawData("id3 ",4);
    s << quint32(id3.size());
    s.writeRawData(id3.constData(),id3.size());
    if (id3.size()%2) s << quint8(0);
    if (!file.seek(4)) return false;
    s << quint32(file.size()-8);
    return s.status()==QDataStream::Ok;
}

int main(int argc, char** argv) {
    const bool nativeTitle = argc == 2 && QByteArray(argv[1]) == "--native-title";
    qputenv("QT_QPA_PLATFORM",nativeTitle ? "windows" : "offscreen");
    qputenv("QT_FORCE_STDERR_LOGGING","1");
    qputenv("SDL_AUDIODRIVER","dummy");
    QApplication app(argc,argv);
    for (const auto* font : {"msyh.ttc","msyhbd.ttc","segoeui.ttf"})
        QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + "/Fonts/" + font);
    QTemporaryDir dir(QDir::currentPath()+"/test-XXXXXX");
    CHECK(dir.isValid());
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
#ifdef Q_OS_WIN
    if (nativeTitle) {
        MainWindow w;
        w.setAttribute(Qt::WA_DontShowOnScreen);
        const HWND hwnd = reinterpret_cast<HWND>(w.winId());
        w.show();
        QTest::qWait(100);
        CHECK(applyTitleBarTheme(w));
        const auto controls = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        CHECK((GetWindowLongPtr(hwnd,GWL_STYLE) & controls) == controls);
        qInfo("Windows accepted the title bar colors and retained native controls");
        return 0;
    }
#endif
    {
        Headphones headphones;
        headphones.setAttribute(Qt::WA_TranslucentBackground);
        headphones.resize(328,252);
        auto render = [&] { return headphones.grab().toImage(); };
        const auto silent = render();
        MusicPlayer::Levels loud;
        loud.left.fill(1.f);
        loud.right.fill(1.f);
        for (int i=0;i<12;++i) headphones.sample(loud);
        const auto peak = render();
        CHECK(peak.save("headphones-peak.png"));
        // The centre bar extends 70 design pixels above its idle height, up from 35.
        auto alpha = [&](int y) { return peak.pixelColor(QPoint(164,y)*peak.devicePixelRatio()).alpha(); };
        CHECK(alpha(92)>200 && alpha(88)==0 && alpha(232)>200 && alpha(236)==0);
        for (int x=0;x<peak.width();++x)
            CHECK(!peak.pixelColor(x,0).alpha() && !peak.pixelColor(x,peak.height()-1).alpha());
        for (int y=0;y<peak.height();++y)
            CHECK(!peak.pixelColor(0,y).alpha() && !peak.pixelColor(peak.width()-1,y).alpha());
        for (int i=0;i<32;++i) headphones.sample({});
        CHECK(render()==silent);
    }
    const QString song = dir.filePath("林间 - 落日余晖.wav");
    const QString intro = dir.filePath("Intro.wav");
    CHECK(tone(song,16) && tone(intro,1));
    const Track track = readTrack(song);
    CHECK(track.title == "落日余晖" && track.artist == "林间" && track.duration == 16);
    CHECK(readSongSample(song,1).size() == 320000);
    CHECK(!QFile::exists(":/reference.png"));
    CHECK(readCover(song).isNull());
    {
        const auto dual = dir.filePath("07 - filename.wav");
        CHECK(tone(dual,1,"?? Vol.1","Band??",7,"07 - ??"));
        const auto fallback = readTrack(dual);
        CHECK(fallback.title=="filename" && fallback.artist.isEmpty() && fallback.album.isEmpty());
        CHECK(appendUnicodeTags(dual));
        const auto recovered = readTrack(dual);
        CHECK(recovered.title=="星の海" && recovered.album=="夜の曲集" && recovered.artist=="月と風");
        CHECK(!recovered.needsTagRepair() && recovered.number==7);
        Track edited{dual,"Ready?","自定义歌手"};
        edited.album = QString("Music %1").arg(QChar::ReplacementCharacter);
        edited.disc=2;
        CHECK(edited.needsTagRepair());
        edited.mergeTags(recovered);
        CHECK(!edited.needsTagRepair() && edited.title=="Ready?" && edited.artist=="自定义歌手");
        CHECK(edited.album=="夜の曲集" && edited.disc==2);
        QSettings settings(QSettings::IniFormat,QSettings::UserScope,"MyPlayer","library");
        QJsonObject entry{{"path",dual},{"title","07 - ??"},{"artist","Band??"},{"album","?? Vol.1"},{"batch",9}};
        QJsonObject lists{{"收藏",QJsonArray{dual}}};
        settings.setValue("library",QJsonDocument(QJsonObject{{"tracks",QJsonArray{entry}},
            {"lists",lists},{"selected","收藏"}}).toJson());
        settings.sync();
        {
            MainWindow w;
            auto* songs = w.findChild<QListWidget*>("songs");
            CHECK(QTest::qWaitFor([&]{return songs->count()==1 && songs->item(0)->text()=="星の海";},4000));
        }
        settings.sync();
        const auto saved = QJsonDocument::fromJson(settings.value("library").toByteArray()).object();
        const auto repaired = saved["tracks"].toArray().first().toObject();
        CHECK(repaired["artist"]=="月と風" && repaired["album"]=="夜の曲集" && repaired["batch"]==9);
        CHECK(saved["lists"].toObject()==lists && saved["selected"]=="收藏");
        settings.clear();
        settings.sync();
    }
    {
        Cover cover(nullptr);
        cover.resize(360,360);
        cover.setImage({});
        const auto placeholder = cover.grab().toImage();
        CHECK(cover.image().isNull());
        QImage embedded(200,200,QImage::Format_RGB32);
        embedded.fill(Qt::blue);
        cover.setImage(embedded);
        CHECK(cover.grab().toImage().pixelColor(180,180) == QColor(Qt::blue));
        cover.setImage({});
        CHECK(cover.grab().toImage() == placeholder);
    }
    if (argc > 1) {
        Track tagged = readTrack(QString::fromLocal8Bit(argv[1]));
        CHECK(tagged.title == "Tagged song" && tagged.artist == "Tagged artist");
        CHECK(!readCover(tagged.path).isNull());
    }
    {
        MusicPlayer player;
        CHECK(player.open(song.toUtf8().toStdString()));
        player.play();
        QTest::qWait(250);
        const auto levels = player.levels();
        CHECK(*std::max_element(levels.left.begin(),levels.left.end()) > .01f);
        CHECK(*std::max_element(levels.right.begin(),levels.right.end()) == 0);
        player.pause();
        const double pos = player.getPosition();
        QTest::qWait(80);
        CHECK(pos > 0 && pos == player.getPosition() && player.levels().left[0] == 0);
        player.seekBy(10);
        QTest::qWait(100);
        CHECK(std::abs(player.getPosition()-pos-10) < .01);
        player.seekBy(-10);
        QTest::qWait(100);
        CHECK(std::abs(player.getPosition()-pos) < .01);
        player.play();
        QTest::qWait(100);
        CHECK(player.getPosition() > pos);
    }
    {
        MainWindow w;
        w.show();
        QTest::qWait(120);
        CHECK(w.grab().save("empty.png"));
        auto* icon = w.findChild<QWidget*>("headphones");
        CHECK(icon && icon->isVisible());
        const auto iconScale = [icon]{ return std::min(icon->width()/328.,icon->height()/252.); };
        const auto largeScale = iconScale();
        w.resize(940,570);
        QTest::qWait(50);
        const auto compactScale = iconScale();
        w.resize(1920,1080);
        QTest::qWait(50);
        qInfo("Headphone scales at default, compact and large sizes: %.3f %.3f %.3f",
              largeScale,compactScale,iconScale());
        CHECK(std::abs(largeScale-1.30*277/252.)<.03);
        CHECK(std::abs(compactScale-1.30*184/252.)<.03);
        CHECK(std::abs(iconScale()-416/252.)<.01);
        w.resize(1230,700);
        QTest::qWait(50);
        CHECK(!w.findChild<QPushButton*>("importCover")->isVisible());
        {
            Recognition d({},0,&w);
            d.show();
            QTest::qWait(80);
            CHECK(d.grab().save("recognition.png"));
            for (auto* b : d.findChildren<QPushButton*>())
                if (b->text()=="识别当前歌曲") CHECK(!b->isEnabled());
            d.reject();
        }
        auto* create = w.findChild<QPushButton*>("createList");
        auto* lists = w.findChild<QListWidget*>("playlists");
        auto* songs = w.findChild<QListWidget*>("songs");
        auto* play = w.findChild<QPushButton*>("play");
        auto* slider = w.findChild<QSlider*>("progress");
        CHECK(create && lists && songs && play && slider);
        QTimer::singleShot(50, &w,[]{
            if (auto* d = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                d->setTextValue("夜间漫游");
                d->accept();
            }
        });
        create->click();
        CHECK(lists->count()==2 && lists->currentRow()==1);
        w.importFiles({intro,song,song});
        CHECK(QTest::qWaitFor([&]{return songs->count()==2;},3000));
        CHECK(QTest::qWaitFor([&]{return songs->item(1)->data(Qt::UserRole+3).toBool();},3000));
        QTest::qWait(400);
        CHECK(play->toolTip().startsWith("暂停"));
        w.activateWindow();
        QTest::qWait(60);
        QTest::keyClick(&w,Qt::Key_Right);
        QTest::qWait(300);
        CHECK(slider->value()>6000);
        for (auto* b : w.findChildren<QPushButton*>())
            if (b->toolTip().startsWith("回退")) b->click();
        QTest::qWait(200);
        CHECK(slider->value()<3000);
        for (auto* b : w.findChildren<QPushButton*>())
            if (b->toolTip().startsWith("快进")) b->click();
        QTest::qWait(150);
        CHECK(slider->value()>6000);
        CHECK(w.grab().save("playing.png"));
        play->click();
        QTest::qWait(80);
        CHECK(play->toolTip().startsWith("播放"));
        QTest::mouseClick(slider,Qt::LeftButton,Qt::NoModifier,QPoint(slider->width()/2,9));
        QTest::qWait(120);
        CHECK(std::abs(slider->value()-5000)<50);
        w.resize(940,570);
        QTest::qWait(150);
        CHECK(w.grab().save("compact.png"));
        auto* toggle = w.findChild<QPushButton*>("collapse");
        auto* side = w.findChild<QWidget*>("side");
        auto* motion = w.findChild<QVariantAnimation*>("sidebarMotion");
        CHECK(motion && toggle && side && motion->duration()==500);
        const auto openWidth = side->width();
        const auto pausedAt = slider->value();
        toggle->click();
        motion->setCurrentTime(250);
        CHECK(side->x()==-openWidth/2 && side->width()==openWidth && songs->isVisible());
        CHECK(toggle->geometry().center().x()+1==openWidth/2);
        CHECK(w.grab().save("sidebar-midpoint.png"));
        toggle->click();
        CHECK(side->x()==-openWidth/2 && motion->direction()==QAbstractAnimation::Backward);
        CHECK(QTest::qWaitFor([&]{return motion->state()==QAbstractAnimation::Stopped;},1200));
        CHECK(side->x()==0 && songs->isVisible());
        toggle->click();
        CHECK(QTest::qWaitFor([&]{return motion->state()==QAbstractAnimation::Stopped;},1200));
        CHECK(!songs->isVisible() && toggle->x()==0 && slider->value()==pausedAt);
        CHECK(w.grab().save("collapsed.png"));
    }
    {
        MainWindow w;
        w.show();
        QTest::qWait(80);
        auto* lists = w.findChild<QListWidget*>("playlists");
        CHECK(lists->count()==2 && lists->currentItem());
        CHECK(lists->currentItem()->text()=="夜间漫游");
        CHECK(w.findChild<QListWidget*>("songs")->count()==2);
        CHECK(lists->isHidden() || !lists->isVisible());
        auto* motion = w.findChild<QVariantAnimation*>("sidebarMotion");
        CHECK(motion->state()==QAbstractAnimation::Stopped && motion->currentTime()==500);
        w.findChild<QPushButton*>("collapse")->click();
        motion->setCurrentTime(250);
        w.resize(1100,800);
        QTest::qWait(40);
        CHECK(lists->isVisible());
        CHECK(QTest::qWaitFor([&]{return motion->state()==QAbstractAnimation::Stopped;},1200));
        CHECK(w.findChild<QWidget*>("side")->x()==0 && lists->count()==2);
    }
    const auto first = dir.filePath("晚风.wav");
    CHECK(QDir(dir.path()).mkdir("coast") && QDir(dir.path()).mkdir("summer"));
    const auto second = dir.filePath("coast/潮汐.wav");
    const auto third = dir.filePath("summer/夏日来信.wav");
    // Distinct test covers in temporary folders. The first track has no artwork.
    for (bool coast : {false,true}) {
        QImage image(480,400,QImage::Format_RGB32);
        QPainter painter(&image);
        QLinearGradient sky(0,0,0,400);
        sky.setColorAt(0,coast ? "#2e65a6" : "#e45558");
        sky.setColorAt(.59,coast ? "#a1dfee" : "#ffcf8d");
        sky.setColorAt(1,coast ? "#23417a" : "#7c123d");
        painter.fillRect(image.rect(),sky);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#ffebbd"));
        painter.drawEllipse(QPoint(236,152),62,62);
        for (int i=0;i<8;++i) {
            painter.setBrush(coast ? QColor(7,45,106,75) : QColor(125,14,60,75));
            painter.drawPolygon(QPolygon{{0,230+i*18},{130,200+i*25},{290,245+i*16},
                                         {480,174+i*32},{480,400},{0,400}});
        }
        painter.end();
        CHECK(image.save(dir.filePath(coast ? "coast/cover.png" : "summer/cover.jpg")));
    }
    CHECK(tone(first,8,"海岸线","林间",1));
    CHECK(tone(second,8,"海岸线","林间;小宇",2));
    CHECK(tone(third,8,"夏日来信","小宇",1));
    CHECK(readTrack(second).album=="海岸线" && readTrack(second).number==2);
    CHECK(readTrack(second).authors().size()==2);
    Track collaboration;
    collaboration.artist = "AC/DC";
    collaboration.credits = {"AC/DC;林间", "林间 / 小宇"};
    CHECK(collaboration.authors() == QStringList({"AC/DC", "林间", "小宇"}));
    {
        // Simulate a pre-category library with a previously recognized title.
        QSettings legacy(QSettings::IniFormat,QSettings::UserScope,"MyPlayer","library");
        legacy.setValue("collapsed",false);
        QJsonObject file{{"path",second},{"title","潮汐 · 合作版"},{"artist","林间;小宇"},{"duration",8}};
        QJsonObject root{{"tracks",QJsonArray{file}},{"lists",QJsonObject{{"海岸线",QJsonArray{second}}}}};
        legacy.setValue("library",QJsonDocument(root).toJson());
        legacy.sync();
    }
    {
        MainWindow w;
        w.show();
        auto* lists = w.findChild<QListWidget*>("playlists");
        auto* songs = w.findChild<QListWidget*>("songs");
        auto* filter = w.findChild<QLineEdit*>("groupFilter");
        auto* albums = w.findChild<QPushButton*>("byAlbum");
        auto* authors = w.findChild<QPushButton*>("byAuthor");
        auto* playlists = w.findChild<QPushButton*>("byPlaylist");
        CHECK(lists && songs && filter && albums && authors && playlists);
        albums->click();
        CHECK(QTest::qWaitFor([&]{return lists->currentItem() && lists->currentItem()->text()=="海岸线";},3000));
        CHECK(songs->item(0)->text()=="潮汐 · 合作版");
        w.importFiles({third,first,intro});
        CHECK(QTest::qWaitFor([&]{return lists->count()==3 && songs->count()==2;},3000));
        CHECK(songs->item(0)->text()=="晚风");
        CHECK(lists->item(2)->text()=="未知专辑");
        CHECK(QTest::qWaitFor([&]{return !lists->item(0)->icon().isNull() &&
                                         !lists->item(1)->icon().isNull();},3000));
        CHECK(lists->item(2)->icon().isNull());
        CHECK(lists->item(0)->icon().pixmap(38,38).toImage().pixelColor(15,3).red()>180);
        CHECK(lists->item(1)->icon().pixmap(38,38).toImage().pixelColor(15,3).blue()>140);
        QTest::mouseClick(songs->viewport(),Qt::LeftButton,Qt::NoModifier,
                          songs->visualItemRect(songs->item(0)).center());
        QTest::qWait(200);
        CHECK(songs->item(0)->data(Qt::UserRole+3).toBool());
        CHECK(w.grab().save("albums.png"));
        authors->click();
        CHECK(lists->count()==3 && lists->item(2)->text()=="未知作者");
        filter->setText("不存在");
        CHECK(!lists->count() && !songs->count());
        filter->setText("小宇");
        CHECK(lists->count()==1 && songs->count()==2);
        filter->clear();
        CHECK(lists->currentItem()->text()=="小宇");
        for (auto* b : w.findChildren<QPushButton*>())
            if (b->toolTip()=="下一首") b->click();
        QTest::qWait(200);
        CHECK(songs->item(0)->text()=="潮汐 · 合作版" && songs->item(0)->data(Qt::UserRole+3).toBool());
        CHECK(w.grab().save("authors.png"));
        playlists->click();
        lists->setCurrentRow(1);
        CHECK(lists->currentItem()->text()=="海岸线" && songs->count()==1);
        albums->click();
        CHECK(songs->count()==2);
        auto* selectAlbums = w.findChild<QPushButton*>("selectAlbums");
        auto* selectSongs = w.findChild<QPushButton*>("selectSongs");
        auto* add = w.findChild<QPushButton*>("addSelection");
        CHECK(selectAlbums && selectSongs && add);
        selectSongs->click();
        CHECK(songs->selectedItems().size()==2 && add->isVisible());
        QTest::mouseClick(songs->viewport(),Qt::LeftButton,Qt::NoModifier,
                          songs->visualItemRect(songs->item(0)).center());
        CHECK(songs->selectedItems().size()==1 && songs->item(1)->data(Qt::UserRole+3).toBool());
        QTest::keyClick(&w,Qt::Key_A,Qt::ControlModifier);
        CHECK(songs->selectedItems().size()==2);
        QTest::keyClick(&w,Qt::Key_Escape);
        CHECK(songs->selectedItems().isEmpty() && !add->isVisible());
        filter->setText("海岸");
        selectAlbums->click();
        CHECK(lists->selectedItems().size()==1 && songs->selectedItems().size()==2);
        selectAlbums->click();
        filter->clear();
        selectAlbums->click();
        CHECK(lists->selectedItems().size()==3 && songs->selectedItems().size()==4);
        CHECK(w.grab().save("album-selection.png"));
        songs->item(0)->setSelected(false);
        QTest::mouseClick(lists->viewport(),Qt::LeftButton,Qt::NoModifier,
                          lists->visualItemRect(lists->item(2)).center());
        CHECK(!songs->item(0)->isSelected() && songs->selectedItems().size()==2);
        QTest::keyClick(&w,Qt::Key_A,Qt::ControlModifier);
        CHECK(lists->selectedItems().size()==2 && songs->selectedItems().size()==3);
        for (auto* b : w.findChildren<QPushButton*>())
            if (b->toolTip()=="下一首") b->click();
        CHECK(songs->selectedItems().size()==3);
        QTimer::singleShot(80,&w,[]{
            if (auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                for (auto* action : popup->actions())
                    if (action->text()=="海岸线") action->trigger();
                popup->close();
            }
        });
        add->click();
        playlists->click();
        CHECK(lists->currentItem()->text()=="海岸线" && songs->count()==3);
        CHECK(songs->item(0)->text()=="潮汐 · 合作版" && songs->item(1)->text()=="夏日来信");
        CHECK(!add->isVisible() && songs->selectedItems().isEmpty());
        authors->click();
    }
    {
        MainWindow w;
        w.show();
        CHECK(w.findChild<QPushButton*>("byAuthor")->isChecked());
        CHECK(w.findChild<QListWidget*>("playlists")->currentItem()->text()=="小宇");
        CHECK(w.findChild<QListWidget*>("songs")->count()==2);
        for (const auto* name : {"playlists","songs"}) {
            auto* list = w.findChild<QListWidget*>(name);
            for (int i=0; i<25; ++i) list->addItem(QString::number(i));
            QTest::qWait(50);
            auto* bar = list->verticalScrollBar();
            CHECK(bar->maximum() > 200);
            bar->setValue(0);
            QList<int> frames;
            const auto connection = QObject::connect(bar,&QScrollBar::valueChanged,[&](int v){frames.append(v);});
            wheel(list->viewport(),-120);
            CHECK(bar->value()==0);
            QTest::qWait(260);
            CHECK(bar->value()==28 && frames.size()>=3);
            CHECK(std::is_sorted(frames.cbegin(),frames.cend()));
            QObject::disconnect(connection);
            wheel(list->viewport(),-120);
            wheel(list->viewport(),-120);
            wheel(list->viewport(),-60);
            QTest::qWait(300);
            CHECK(bar->value()==98);
            wheel(bar,-240);
            QTest::qWait(35);
            const int turn = bar->value();
            CHECK(turn > 98 && turn < 154);
            wheel(list->viewport(),120);
            QTest::qWait(260);
            CHECK(bar->value()==turn-28);
            wheel(list->viewport(),-120);
            wheel(list->viewport(),0,-7);
            CHECK(bar->value()==turn-21);
            QTest::qWait(220);
            CHECK(bar->value()==turn-21);
            bar->setValue(bar->maximum()-3);
            wheel(list->viewport(),-120);
            QTest::qWait(160);
            CHECK(bar->value()==bar->maximum());
            wheel(list->viewport(),120);
            bar->setValue(0);
            QTest::qWait(220);
            CHECK(bar->value()==0);
        }
    }
    const QStringList original{first,intro,second,third,song};
    const QStringList manual{second,song,third,intro,first};
    {
        QSettings settings(QSettings::IniFormat,QSettings::UserScope,"MyPlayer","library");
        auto metadata = [](QString path, QString artist, QString album, int disc, int number) {
            const auto track = readTrack(path);
            return QJsonObject{{"path",path},{"title",track.title},{"duration",track.duration},
                               {"artist",artist},{"album",album},{"disc",disc},{"number",number}};
        };
        QJsonArray tracks{metadata(first,"张三","乐章 2",2,1),metadata(intro,"","",0,0),
                          metadata(second,"陈星","乐章 10",1,1),metadata(third,"张三","乐章 2",1,2),
                          metadata(song,"陈星","乐章 2",1,1)};
        QJsonObject root{{"tracks",tracks},{"selected","我的收藏"},
                         {"lists",QJsonObject{{"我的收藏",QJsonArray::fromStringList(original)},
                                              {"旅行",QJsonArray::fromStringList(original)}}}};
        settings.setValue("library",QJsonDocument(root).toJson());
        settings.sync();
    }
    {
        MainWindow w;
        w.resize(1230,800);
        w.show();
        QTest::qWait(100);
        auto* songs = w.findChild<QListWidget*>("songs");
        auto* artist = w.findChild<QPushButton*>("sortArtist");
        auto* album = w.findChild<QPushButton*>("sortAlbum");
        auto* play = w.findChild<QPushButton*>("play");
        auto* slider = w.findChild<QSlider*>("progress");
        CHECK(artist && artist->isVisible() && album && album->isVisible());
        CHECK(songOrder(songs)==original);
        CHECK(QTest::qWaitFor([&]{return rowCoverColor(songs,2).blue()>140 &&
                                         rowCoverColor(songs,3).red()>180;},3000));
        CHECK(rowCoverColor(songs,0).blue()<100);
        QTest::mouseClick(songs->viewport(),Qt::LeftButton,Qt::NoModifier,
                          songs->visualItemRect(songs->item(0)).center());
        QTest::qWait(200);
        CHECK(play->toolTip().startsWith("暂停"));
        play->click();
        QTest::qWait(100);
        const int position = slider->value();
        CHECK(position>0);
        artist->click();
        CHECK(songOrder(songs)==QStringList({second,song,first,third,intro}));
        album->click();
        CHECK(songOrder(songs)==QStringList({song,third,first,second,intro}));
        CHECK(songs->item(2)->data(Qt::UserRole+3).toBool());
        CHECK(rowCoverColor(songs,1).red()>180 && rowCoverColor(songs,3).blue()>140);
        CHECK(w.grab().save("playlist-order.png"));
        const QPoint start = songs->visualItemRect(songs->item(0)).center();
        const QPoint drop = songs->visualItemRect(songs->item(2)).center() + QPoint(0,12);
        QTest::mousePress(songs->viewport(),Qt::LeftButton,Qt::NoModifier,start);
        QTest::mouseMove(songs->viewport(),drop,20);
        CHECK(w.grab().save("playlist-drag.png"));
        QTest::keyClick(&w,Qt::Key_Escape);
        QTest::mouseRelease(songs->viewport(),Qt::LeftButton,Qt::NoModifier,drop);
        CHECK(songOrder(songs)==QStringList({song,third,first,second,intro}));
        dragSong(songs,2,4);
        CHECK(songOrder(songs)==QStringList({song,third,second,intro,first}));
        dragSong(songs,2,0);
        CHECK(songOrder(songs)==manual);
        CHECK(rowCoverColor(songs,0).blue()>140 && rowCoverColor(songs,2).red()>180);
        CHECK(songs->item(4)->data(Qt::UserRole+3).toBool());
        CHECK(play->toolTip().startsWith("播放") && slider->value()==position);
        for (auto* b : w.findChildren<QPushButton*>())
            if (b->toolTip()=="下一首") b->click();
        CHECK(songs->item(0)->data(Qt::UserRole+3).toBool());
        QTest::qWait(200);
        CHECK(w.grab().save("playlist-covers.png"));
        w.findChild<QPushButton*>("selectSongs")->click();
        CHECK(rowCoverColor(songs,0).blue()>140 && rowCoverColor(songs,2).red()>180);
        CHECK(!artist->isVisible() && !album->isVisible());
        dragSong(songs,0,2);
        CHECK(songOrder(songs)==manual);
        w.findChild<QPushButton*>("selectSongs")->click();
        auto* lists = w.findChild<QListWidget*>("playlists");
        lists->setCurrentItem(lists->findItems("旅行",Qt::MatchExactly).first());
        CHECK(songOrder(songs)==original);
        lists->setCurrentRow(0);
        CHECK(!artist->isVisible() && !album->isVisible() && songOrder(songs)==original);
        w.findChild<QPushButton*>("byAlbum")->click();
        CHECK(!artist->isVisible() && !album->isVisible());
        w.findChild<QPushButton*>("byPlaylist")->click();
        lists->setCurrentItem(lists->findItems("我的收藏",Qt::MatchExactly).first());
    }
    {
        MainWindow w;
        auto* songs = w.findChild<QListWidget*>("songs");
        CHECK(songOrder(songs)==manual);
        w.resize(940,570);
        w.show();
        QTest::qWait(100);
        songs->scrollToTop();
        const auto start = songs->visualItemRect(songs->item(0)).center();
        const QPoint edge(start.x(),songs->viewport()->height()-4);
        QTest::mousePress(songs->viewport(),Qt::LeftButton,Qt::NoModifier,start);
        QTest::mouseMove(songs->viewport(),edge,20);
        auto* bar = songs->verticalScrollBar();
        CHECK(bar->maximum()>0 && QTest::qWaitFor([&]{return bar->value()==bar->maximum();},1500));
        QTest::mouseRelease(songs->viewport(),Qt::LeftButton,Qt::NoModifier,edge);
        CHECK(songOrder(songs)==QStringList({song,third,intro,first,second}));
    }
    const QStringList newest{third,second,first,song,intro};
    {
        QSettings settings(QSettings::IniFormat,QSettings::UserScope,"MyPlayer","library");
        QJsonObject lists;
        for (auto name : {"我的收藏","学习","通勤","旅行","夜晚"}) lists.insert(name,QJsonArray{});
        settings.setValue("library",QJsonDocument(QJsonObject{{"lists",lists}}).toJson());
        settings.sync();
        MainWindow w;
        w.resize(940,570);
        w.show();
        QTest::qWait(100);
        auto* groups = w.findChild<QListWidget*>("playlists");
        auto* songs = w.findChild<QListWidget*>("songs");
        CHECK(groups->count()==6 && groups->verticalScrollBar()->maximum()==0);
        CHECK(groups->visualItemRect(groups->item(5)).bottom()<groups->viewport()->height());
        groups->setCurrentRow(1);
        w.importFiles({song,intro});
        CHECK(QTest::qWaitFor([&]{return songs->count()==2;},3000));
        groups->setCurrentRow(0);
        w.importFiles({first});
        CHECK(QTest::qWaitFor([&]{return songs->count()==3;},3000));
        w.importFiles({third,first,second,third});
        CHECK(QTest::qWaitFor([&]{return songs->count()==5;},3000));
        QTest::qWait(150);
        CHECK(songOrder(songs)==newest && songs->verticalScrollBar()->value()==0);
        CHECK(songs->viewport()->height()>=60);
        CHECK(w.grab().save("five-playlists-compact.png"));
        groups->setCurrentRow(1);
        CHECK(songOrder(songs)==QStringList({song,intro}));
        groups->setCurrentRow(0);
        CHECK(songs->verticalScrollBar()->value()==0);
    }
    {
        MainWindow w;
        w.show();
        auto* songs = w.findChild<QListWidget*>("songs");
        CHECK(songOrder(songs)==newest);
        CHECK(QTest::qWaitFor([&]{return rowCoverColor(songs,0).red()>180 &&
                                         rowCoverColor(songs,1).blue()>140;},3000));
        CHECK(w.grab().save("five-playlists.png"));
        auto* import = w.findChild<QPushButton*>("importCover");
        auto* play = w.findChild<QPushButton*>("play");
        const auto clickRow = [songs](int row) {
            QTest::mouseClick(songs->viewport(),Qt::LeftButton,Qt::NoModifier,
                              songs->visualItemRect(songs->item(row)).center());
        };
        clickRow(0);
        CHECK(!import->isVisible());
        clickRow(2);
        play->click();
        QTest::qWait(80);
        CHECK(import->isVisible() && play->toolTip().startsWith("播放"));
        CHECK(w.grab().save("import-cover.png"));
        bool warned = false;
        auto choose = [import,&warned](const QString& file) {
            QTimer drive;
            int retries = 0;
            warned = false;
            QObject::connect(&drive,&QTimer::timeout,import,[&]{
                auto* modal = QApplication::activeModalWidget();
                if (auto* warning = qobject_cast<QMessageBox*>(modal)) {
                    warned = true;
                    warning->accept();
                    return;
                }
                auto* picker = qobject_cast<QFileDialog*>(modal);
                if (!picker) return;
                if (++retries>30) { picker->reject(); return; }
                if (file.isEmpty()) { picker->reject(); return; }
                if (auto* name = picker->findChild<QLineEdit*>("fileNameEdit"))
                    name->setText(QDir::toNativeSeparators(file));
                QMetaObject::invokeMethod(picker,"accept");
            });
            drive.start(80);
            import->click();
        };
        choose({});
        CHECK(import->isVisible() && readCover(first).isNull());
        const auto source = dir.filePath("新封面.png");
        {
            QFile bad(source);
            CHECK(bad.open(QIODevice::WriteOnly) && bad.write("broken")==6);
        }
        choose(source);
        CHECK(warned && import->isVisible() && readCover(first).isNull());
        QImage chosen(dir.filePath("summer/cover.jpg"));
        CHECK(chosen.save(source));
        choose(source);
        CHECK(!import->isVisible() && play->toolTip().startsWith("播放"));
        CHECK(QFile::remove(source));
        CHECK(readCover(first).size()==QSize(400,400) && readCover(song).isNull());
        CHECK(rowCoverColor(songs,2).red()>180);
        CHECK(w.grab().save("imported-cover.png"));
        w.findChild<QPushButton*>("byAlbum")->click();
        auto* lists = w.findChild<QListWidget*>("playlists");
        auto* album = lists->findItems("海岸线",Qt::MatchExactly).first();
        CHECK(QTest::qWaitFor([&]{return !album->icon().isNull() &&
            album->icon().pixmap(38,38).toImage().pixelColor(15,3).red()>180;},3000));
        w.findChild<QPushButton*>("byPlaylist")->click();
    }
    {
        MainWindow w;
        w.show();
        CHECK(!w.findChild<QPushButton*>("importCover")->isVisible());
        auto* songs = w.findChild<QListWidget*>("songs");
        CHECK(songOrder(songs)==newest && rowCoverColor(songs,2).red()>180);
        CHECK(readCover(first).size()==QSize(400,400));
    }
    // Let outstanding thumbnail reads release their files before the temporary library is deleted.
    CHECK(QThreadPool::globalInstance()->waitForDone(5000));
    qInfo("All checks passed");
    return 0;
}
