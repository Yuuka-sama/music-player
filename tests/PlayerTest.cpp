#include "MainWindow.h"
#include "PlayerArt.h"
#include "Recognition.h"
#include <QApplication>
#include <QDataStream>
#include <QFontDatabase>
#include <QInputDialog>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cmath>

#define CHECK(x) do { if (!(x)) { qCritical("Failed at line %d: %s", __LINE__, #x); return 1; } } while (0)

// Start with isolated left audio, then play stereo. Use a short intro to exercise advance.
static bool tone(const QString& path, int seconds) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream s(&file);
    s.setByteOrder(QDataStream::LittleEndian);
    quint32 bytes = seconds * 44100 * 4;
    s.writeRawData("RIFF",4);
    s << quint32(36+bytes);
    s.writeRawData("WAVEfmt ",8);
    s << quint32(16) << quint16(1) << quint16(2) << quint32(44100)
      << quint32(44100*4) << quint16(4) << quint16(16);
    s.writeRawData("data",4);
    s << bytes;
    for (int i=0; i<seconds*44100; ++i)
        s << qint16(16000*std::sin(i*.065)*std::sin(i*.004))
          << qint16(i<44100 ? 0 : 13000*std::sin(i*.073)*std::cos(i*.008));
    return s.status() == QDataStream::Ok;
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    qputenv("QT_FORCE_STDERR_LOGGING","1");
    qputenv("SDL_AUDIODRIVER","dummy");
    QApplication app(argc,argv);
    for (const auto* font : {"msyh.ttc","msyhbd.ttc","segoeui.ttf"})
        QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + "/Fonts/" + font);
    QTemporaryDir dir(QDir::currentPath()+"/test-XXXXXX");
    CHECK(dir.isValid());
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
    const QString song = dir.filePath("林间 - 落日余晖.wav");
    const QString intro = dir.filePath("Intro.wav");
    CHECK(tone(song,16) && tone(intro,1));
    const Track track = readTrack(song);
    CHECK(track.title == "落日余晖" && track.artist == "林间" && track.duration == 16);
    CHECK(readSongSample(song,1).size() == 320000);
    CHECK(!QFile::exists(":/reference.png"));
    CHECK(readCover(song).isNull());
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
        w.findChild<QPushButton*>("collapse")->click();
        QTest::qWait(100);
        CHECK(!songs->isVisible());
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
    }
    qInfo("All checks passed");
    return 0;
}
