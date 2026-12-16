#include "MainWindow.h"
#include "PlayerArt.h"
#include "Recognition.h"

#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QtConcurrentRun>
#include <algorithm>

namespace {
const QString all = "全部歌曲";
const QColor accent("#ff8294");

QPushButton* button(QWidget* parent, Glyph icon, const QString& hint, int size, int extent = 38) {
    auto* b = new QPushButton(parent);
    b->setIcon(symbol(icon));
    b->setIconSize({size,size});
    b->setFixedSize(extent,extent);
    b->setFocusPolicy(Qt::NoFocus);
    b->setCursor(Qt::PointingHandCursor);
    b->setToolTip(hint);
    b->setAccessibleName(hint);
    return b;
}

QLabel* label(const QString& text, int size, const QString& color, bool bold = false) {
    auto* l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setStyleSheet(QString("font-size:%1px;color:%2;font-weight:%3;")
                     .arg(size).arg(color).arg(bold ? 600 : 400));
    return l;
}

// Seek on a click anywhere on the groove, with a scrub preview during dragging.
class Slider : public QSlider {
public:
    explicit Slider(QWidget* parent) : QSlider(Qt::Horizontal, parent) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedHeight(20);
    }
    void moveTo(QMouseEvent* event) {
        setSliderPosition(QStyle::sliderValueFromPosition(minimum(), maximum(),
                          qRound(event->position().x()) - 6, width()-12));
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) { setSliderDown(true); moveTo(event); }
    }
    void mouseMoveEvent(QMouseEvent* event) override { if (isSliderDown()) moveTo(event); }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (isSliderDown()) { moveTo(event); setSliderDown(false); }
    }
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

class SongRow : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {120,60}; }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        QRect r = opt.rect.adjusted(0,2,0,-2);
        bool active = idx.data(Qt::UserRole+3).toBool();
        if (active || (opt.state & QStyle::State_MouseOver)) {
            p->setPen(Qt::NoPen);
            p->setBrush(active ? QColor("#57202e") : QColor("#391822"));
            p->drawRoundedRect(r,9,9);
        }
        auto text = [&](QRect rect, const QString& value, int size, QColor color, int align = Qt::AlignLeft) {
            QFont font = opt.font;
            font.setPixelSize(size);
            p->setFont(font); p->setPen(color);
            p->drawText(rect,align | Qt::AlignVCenter,QFontMetrics(font).elidedText(value,Qt::ElideRight,rect.width()));
        };
        const QColor dim("#c09ba4");
        if (active) symbol(Glyph::Wave,accent).paint(p,r.left()+10,r.center().y()-8,16,16);
        else text(QRect(r.left()+4,r.top(),28,r.height()),QString::number(idx.row()+1),12,dim,Qt::AlignCenter);
        text(r.adjusted(36,6,-52,-28),idx.data().toString(),14,active ? accent : QColor("#fff3f5"));
        text(r.adjusted(36,29,-14,-5),idx.data(Qt::UserRole+1).toString(),12,dim);
        text(r.adjusted(r.width()-52,0,-10,0),idx.data(Qt::UserRole+2).toString(),11,dim,Qt::AlignRight);
        p->restore();
    }
};

QString artistName(const Track& t) { return t.artist.isEmpty() ? QString("未知歌手") : t.artist; }
}

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("绯音音乐");
    setWindowIcon(symbol(Glyph::Wave, accent));
    setAcceptDrops(true);
    setMinimumSize(940,570);
    resize(1230,700);
    setStyleSheet(R"(
        QWidget { font-family:"Microsoft YaHei UI"; font-size:14px; color:#fff1f3; }
        QWidget#side, QDialog, QMessageBox, QMenu { background:#240d16; }
        QDialog QPushButton, QLineEdit { background:#51202e; border:1px solid #753342;
                                        border-radius:7px; padding:8px; }
        QLineEdit { background:#30121c; }
        QMenu { padding:6px; border:1px solid #6b3340; }
        QMenu::item { padding:8px 22px; border-radius:5px; }
        QMenu::item:selected, QDialog QPushButton:hover { background:#753342; }
        QToolTip { color:#fff0f0; background:#401623; border:1px solid #7d414e; padding:4px; }
        QPushButton { border:0; border-radius:12px; background:transparent; }
        QPushButton:hover { background:rgba(255,216,218,27); }
        QPushButton:pressed { background:rgba(255,216,218,46); }
        QPushButton#import { background:#ff8092; color:#300711; font-weight:600; }
        QPushButton#import:hover { background:#ff9eac; }
        QPushButton#pill { background:rgba(255,226,228,16); border:1px solid rgba(255,226,228,43); border-radius:18px; }
        QPushButton#pill:hover, QPushButton#collapse:hover { background:#7b2a3c; }
        QPushButton#play { background:#ffefeb; border-radius:31px; }
        QPushButton#play:hover { background:#ffbac6; }
        QPushButton#collapse { border-radius:10px; background:#592132; }
        QListWidget { background:transparent; border:none; outline:none; }
        QListWidget::item { height:40px; border-radius:8px; padding-left:10px; }
        QListWidget::item:hover { background:#391822; }
        QListWidget::item:selected { background:#52202c; color:#ff92a1; }
        QScrollBar:vertical { width:5px; background:transparent; }
        QScrollBar::handle:vertical { background:#713644; border-radius:2px; min-height:20px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QSlider::groove:horizontal { height:4px; border-radius:2px; background:rgba(255,220,226,56); }
        QSlider::sub-page:horizontal { background:#ff899b; border-radius:2px; }
        QSlider::handle:horizontal { background:#ffe6e8; width:12px; margin:-4px 0; border-radius:6px; }
    )");

    auto* root = new QWidget(this);
    setCentralWidget(root);
    auto* row = new QHBoxLayout(root);
    row->setSpacing(0); row->setContentsMargins(0,0,0,0);
    sidebar_ = new QWidget(root);
    stage_ = new Stage(root);
    row->addWidget(sidebar_);
    row->addWidget(stage_,1);
    setupSidebar();
    setupStage();
    collapse_ = button(root,Glyph::Left,"收起歌曲列表",16,20);
    collapse_->setObjectName("collapse");
    collapse_->setFixedHeight(54);
    connect(collapse_,&QPushButton::clicked,this,[this]{setCollapsed(!sidebar_->isHidden());});
    setCollapsed(settings_.value("collapsed",false).toBool());
    loadLibrary();

    auto* timer = new QTimer(this);
    connect(timer,&QTimer::timeout,this,&MainWindow::tick);
    timer->start(30);
    new QShortcut(QKeySequence(Qt::Key_Space),this,[this]{togglePlayback();});
    new QShortcut(QKeySequence(Qt::Key_Left),this,[this]{seek(player_.getPosition()-10);});
    new QShortcut(QKeySequence(Qt::Key_Right),this,[this]{seek(player_.getPosition()+10);});
    new QShortcut(QKeySequence::Open,this,[this]{chooseFiles();});
}

MainWindow::~MainWindow() { saveLibrary(); }

void MainWindow::setupSidebar() {
    sidebar_->setObjectName("side");
    sidebar_->setFixedWidth(250);
    auto* col = new QVBoxLayout(sidebar_);
    col->setContentsMargins(18,26,18,22); col->setSpacing(10);
    auto* brand = new QHBoxLayout;
    brand->setSpacing(11);
    auto* mark = new QLabel;
    mark->setPixmap(symbol(Glyph::Wave,accent).pixmap(32,32));
    brand->addSpacing(6); brand->addWidget(mark);
    brand->addWidget(label("绯音音乐",20,"#fff3f4",true));
    brand->addStretch();
    col->addLayout(brand);
    col->addSpacing(18);
    auto* header = new QHBoxLayout;
    header->addSpacing(7);
    header->addWidget(label("我的歌单",13,"#c79da7",true));
    header->addStretch();
    auto* create = button(sidebar_,Glyph::Plus,"新建歌单",19,28);
    create->setObjectName("createList");
    header->addWidget(create);
    col->addLayout(header);
    listsView_ = new QListWidget(sidebar_);
    listsView_->setObjectName("playlists");
    listsView_->setIconSize({19,19});
    col->addWidget(listsView_);
    col->addSpacing(6);
    auto* rule = new QWidget;
    rule->setFixedHeight(1); rule->setStyleSheet("background:#48202d;");
    col->addWidget(rule);
    col->addSpacing(6);
    auto* line = new QHBoxLayout;
    line->addSpacing(7);
    line->addWidget(label("歌曲列表",13,"#c79da7",true));
    line->addStretch();
    count_ = label("",12,"#ba909c");
    line->addWidget(count_); line->addSpacing(7);
    col->addLayout(line);
    songsView_ = new QListWidget(sidebar_);
    songsView_->setObjectName("songs");
    songsView_->setItemDelegate(new SongRow(songsView_));
    songsView_->setSelectionMode(QAbstractItemView::NoSelection);
    songsView_->setMouseTracking(true);
    col->addWidget(songsView_,1);
    empty_ = label("还没有歌曲\n拖入音频文件即可添加",13,"#b58996");
    empty_->setAlignment(Qt::AlignCenter);
    col->addWidget(empty_,1);
    import_ = button(sidebar_,Glyph::Plus,"导入音乐 (Ctrl+O)",19,44);
    import_->setObjectName("import");
    import_->setFixedWidth(214);
    import_->setIcon(symbol(Glyph::Plus,QColor("#350914")));
    import_->setText("  导入音乐");
    col->addWidget(import_);
    for (auto* list : {listsView_,songsView_}) {
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setFocusPolicy(Qt::NoFocus);
        list->viewport()->setCursor(Qt::PointingHandCursor);
    }
    connect(import_,&QPushButton::clicked,this,&MainWindow::chooseFiles);
    connect(create,&QPushButton::clicked,this,[this]{createList();});
    connect(listsView_,&QListWidget::currentTextChanged,this,[this](const QString& name){
        if (!lists_.contains(name)) return;
        selected_ = name;
        refreshTracks();
    });
    connect(songsView_,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){
        playingList_ = selected_;
        playTrack(item->data(Qt::UserRole).toString());
    });
    connect(listsView_,&QListWidget::customContextMenuRequested,this,&MainWindow::playlistMenu);
    connect(songsView_,&QListWidget::customContextMenuRequested,this,&MainWindow::trackMenu);
}

void MainWindow::setupStage() {
    auto* outer = new QVBoxLayout(stage_);
    outer->setContentsMargins(28,22,38,40);
    outer->setSpacing(0);
    auto* header = new QHBoxLayout;
    header->addSpacing(16);
    auto* signal = new QLabel;
    signal->setPixmap(symbol(Glyph::Wave,accent).pixmap(16,16));
    header->addWidget(signal); header->addSpacing(4);
    status_ = label("等待播放",13,"#f3cbd0",true);
    header->addWidget(status_);
    header->addStretch();
    mute_ = button(stage_,Glyph::Volume,"静音",21,32);
    volume_ = new Slider(stage_);
    volume_->setRange(0,100);
    volume_->setFixedWidth(94);
    volume_->setAccessibleName("音量");
    header->addWidget(mute_); header->addWidget(volume_); header->addSpacing(18);
    auto* recognizeButton = button(stage_,Glyph::Mic,"听歌识曲",18,36);
    recognizeButton->setFixedWidth(116);
    recognizeButton->setText(" 听歌识曲");
    recognizeButton->setObjectName("pill");
    header->addWidget(recognizeButton);
    outer->addLayout(header);
    connect(recognizeButton,&QPushButton::clicked,this,&MainWindow::recognize);
    connect(volume_,&QSlider::valueChanged,this,[this](int value){
        player_.setVolume(value/100.f);
        mute_->setIcon(symbol(value ? Glyph::Volume : Glyph::Mute));
        mute_->setToolTip(value ? "静音" : "恢复音量");
        volume_->setToolTip(QString("音量 %1%").arg(value));
    });
    connect(mute_,&QPushButton::clicked,this,[this]{
        if (volume_->value()) { previousVolume_ = volume_->value(); volume_->setValue(0); }
        else volume_->setValue(previousVolume_);
    });
    volume_->setValue(settings_.value("volume",80).toInt());
    player_.setVolume(volume_->value()/100.f);
    if (!volume_->value()) mute_->setIcon(symbol(Glyph::Mute));

    auto* body = new QHBoxLayout;
    body->setSpacing(22);
    outer->addLayout(body,1);
    cover_ = new Cover(stage_);
    body->addWidget(cover_,54);
    auto* deck = new QVBoxLayout;
    body->addLayout(deck,46);
    deck->setSpacing(0);
    deck->addStretch(1);
    headphones_ = new Headphones(stage_);
    headphones_->setMinimumHeight(155);
    headphones_->setMaximumHeight(320);
    deck->addWidget(headphones_,5);
    deck->addSpacing(23);
    auto* info = new QHBoxLayout;
    auto* names = new QVBoxLayout;
    title_ = label("",23,"#fff3ef",true);
    artist_ = label("",14,"#e4b4bf");
    for (auto* l : {title_,artist_}) l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    names->addWidget(title_); names->addSpacing(5); names->addWidget(artist_);
    info->addLayout(names,1);
    add_ = button(stage_,Glyph::Add,"添加到歌单",23);
    info->addWidget(add_);
    deck->addLayout(info);
    deck->addSpacing(22);
    auto* controls = new QHBoxLayout;
    controls->setSpacing(0);
    auto* prev = button(stage_,Glyph::Prev,"上一首",18);
    auto* back = button(stage_,Glyph::Back,"回退 10 秒 (←)",27);
    play_ = button(stage_,Glyph::Play,"播放 (空格)",28,62);
    play_->setObjectName("play");
    auto* forward = button(stage_,Glyph::Forward,"快进 10 秒 (→)",27);
    auto* next = button(stage_,Glyph::Next,"下一首",18);
    transport_ = {prev,back,forward,next};
    controls->addStretch(2);
    for (auto* b : {prev,back,play_,forward,next}) {
        controls->addWidget(b);
        controls->addStretch(b == next ? 2 : 1);
    }
    deck->addLayout(controls);
    deck->addSpacing(18);
    progress_ = new Slider(stage_);
    progress_->setObjectName("progress");
    progress_->setAccessibleName("播放进度");
    progress_->setRange(0,10000);
    deck->addWidget(progress_);
    auto* times = new QHBoxLayout;
    elapsed_ = label("00:00",12,"#e3bdc5");
    duration_ = label("00:00",12,"#e3bdc5");
    times->addWidget(elapsed_); times->addStretch(); times->addWidget(duration_);
    deck->addLayout(times);
    deck->addStretch(1);
    connect(prev,&QPushButton::clicked,this,[this]{skip(-1);});
    connect(next,&QPushButton::clicked,this,[this]{skip(1);});
    connect(back,&QPushButton::clicked,this,[this]{seek(player_.getPosition()-10);});
    connect(forward,&QPushButton::clicked,this,[this]{seek(player_.getPosition()+10);});
    connect(play_,&QPushButton::clicked,this,&MainWindow::togglePlayback);
    connect(progress_,&QSlider::sliderMoved,this,[this](int v){
        elapsed_->setText(clockText(tracks_.value(current_).duration*v/10000.));
    });
    connect(progress_,&QSlider::sliderReleased,this,[this]{
        seek(tracks_.value(current_).duration*progress_->value()/10000.);
    });
    connect(add_,&QPushButton::clicked,this,[this]{
        QMenu menu(this);
        fillAddMenu(menu,current_);
        menu.exec(add_->mapToGlobal(QPoint(0,add_->height())));
    });
}

void MainWindow::setCollapsed(bool collapsed) {
    sidebar_->setVisible(!collapsed);
    collapse_->setIcon(symbol(collapsed ? Glyph::Right : Glyph::Left));
    collapse_->setToolTip(collapsed ? "展开歌曲列表" : "收起歌曲列表");
    collapse_->move(collapsed ? 0 : sidebar_->width()-10,(height()-collapse_->height())/2);
    collapse_->raise();
    settings_.setValue("collapsed",collapsed);
    QTimer::singleShot(0,this,&MainWindow::updateLabels);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    collapse_->move(collapse_->x(),(height()-collapse_->height())/2);
    QTimer::singleShot(0,this,&MainWindow::updateLabels);
}

void MainWindow::loadLibrary() {
    const auto root = QJsonDocument::fromJson(settings_.value("library").toByteArray()).object();
    lists_[all] = {};
    for (const auto& value : root["tracks"].toArray()) {
        const auto obj = value.toObject();
        Track t{obj["path"].toString(),obj["title"].toString(),obj["artist"].toString(),obj["duration"].toDouble()};
        if (t.path.isEmpty() || tracks_.contains(t.path)) continue;
        tracks_[t.path] = t;
        lists_[all].append(t.path);
    }
    const auto saved = root["lists"].toObject();
    for (auto it = saved.begin(); it != saved.end(); ++it) {
        if (it.key() == all) continue;
        auto& paths = lists_[it.key()];
        for (const auto& path : it.value().toArray())
            if (tracks_.contains(path.toString())) paths.append(path.toString());
    }
    selected_ = root["selected"].toString();
    if (!lists_.contains(selected_)) selected_ = all;
    playingList_ = root["playingList"].toString();
    if (!lists_.contains(playingList_)) playingList_ = all;
    current_ = root["current"].toString();
    if (!tracks_.contains(current_)) current_ = lists_[all].value(0);
    refreshLists();
    showTrack(current_);
}

void MainWindow::saveLibrary() {
    QJsonArray tracks;
    QJsonObject lists;
    for (const auto& path : lists_.value(all)) {
        const auto& t = tracks_.value(path);
        tracks.append(QJsonObject{{"path",path},{"title",t.title},{"artist",t.artist},{"duration",t.duration}});
    }
    for (auto it=lists_.cbegin();it!=lists_.cend();++it)
        if (it.key()!=all) lists.insert(it.key(),QJsonArray::fromStringList(it.value()));
    QJsonObject root{{"tracks",tracks},{"lists",lists},{"selected",selected_},{"current",current_},{"playingList",playingList_}};
    settings_.setValue("library",QJsonDocument(root).toJson(QJsonDocument::Compact));
    settings_.setValue("volume",volume_->value());
    settings_.sync();
    if (settings_.status() != QSettings::NoError)
        qWarning() << "Cannot save library" << settings_.fileName() << settings_.status();
}

void MainWindow::refreshLists() {
    QSignalBlocker blocker(listsView_);
    listsView_->clear();
    QStringList names = lists_.keys();
    names.removeAll(all);
    names.prepend(all);
    for (const auto& name : names) {
        auto* item = new QListWidgetItem(symbol(name == all ? Glyph::Library : Glyph::List,accent),name,listsView_);
        item->setToolTip(name + (name == all ? "" : " · 右键管理"));
        if (name == selected_) listsView_->setCurrentItem(item);
    }
    listsView_->setFixedHeight(qMin(4, int(names.size())) * 40);
    refreshTracks();
}

void MainWindow::refreshTracks() {
    const auto paths = lists_.value(selected_);
    songsView_->clear();
    empty_->setVisible(paths.isEmpty());
    songsView_->setVisible(!paths.isEmpty());
    count_->setText(QString("%1 首").arg(paths.size()));
    for (const QString& path : paths) {
        const auto t = tracks_.value(path);
        auto* item = new QListWidgetItem(t.title,songsView_);
        item->setToolTip(t.title + " · " + artistName(t) + "\n" + path + "\n右键管理歌曲");
        item->setData(Qt::UserRole,path);
        item->setData(Qt::UserRole+1,artistName(t));
        item->setData(Qt::UserRole+2,clockText(t.duration));
        item->setData(Qt::UserRole+3,current_ == path);
    }
    const int active = paths.indexOf(current_);
    if (active >= 0) songsView_->scrollToItem(songsView_->item(active));
}

void MainWindow::createList(const QString& path) {
    QString name = QInputDialog::getText(this,"新建歌单","歌单名称").trimmed();
    if (name.isEmpty()) return;
    if (lists_.contains(name)) {
        QMessageBox::information(this,"新建歌单","已有同名歌单。");
        return;
    }
    lists_[name] = path.isEmpty() ? QStringList{} : QStringList{path};
    selected_ = name;
    refreshLists();
    saveLibrary();
}

void MainWindow::playlistMenu(const QPoint& point) {
    auto* item = listsView_->itemAt(point);
    if (!item || item->text() == all) return;
    const auto name = item->text();
    QMenu menu(this);
    auto* rename = menu.addAction("重命名");
    auto* remove = menu.addAction("删除歌单");
    auto* choice = menu.exec(listsView_->viewport()->mapToGlobal(point));
    if (choice == rename) {
        const auto next = QInputDialog::getText(this,"重命名歌单","歌单名称",QLineEdit::Normal,name).trimmed();
        if (next.isEmpty() || next == name) return;
        if (lists_.contains(next)) { QMessageBox::information(this,"重命名","已有同名歌单。"); return; }
        lists_[next] = lists_.take(name);
        if (selected_ == name) selected_ = next;
        if (playingList_ == name) playingList_ = next;
    } else if (choice == remove) {
        if (QMessageBox::question(this,"删除歌单","确认删除该歌单？曲库和本地文件将保留。") != QMessageBox::Yes) return;
        lists_.remove(name);
        if (selected_ == name) selected_ = all;
        if (playingList_ == name) playingList_ = all;
    } else return;
    refreshLists();
    saveLibrary();
}

void MainWindow::fillAddMenu(QMenu& menu, const QString& path) {
    menu.addAction("＋  新建歌单",[this,path]{createList(path);});
    for (const auto& name : lists_.keys()) {
        if (name == all) continue;
        auto* action = menu.addAction(name,[this,name,path] {
            lists_[name].append(path);
            refreshTracks();
            saveLibrary();
        });
        if (lists_.value(name).contains(path)) {
            action->setText(name+"  ✓");
            action->setEnabled(false);
        }
    }
}

void MainWindow::trackMenu(const QPoint& point) {
    auto* item = songsView_->itemAt(point);
    if (!item) return;
    const auto path = item->data(Qt::UserRole).toString();
    QMenu menu(this);
    fillAddMenu(*menu.addMenu("添加到歌单"),path);
    auto* remove = menu.addAction(selected_ == all ? "从曲库移除" : "从歌单移除");
    if (menu.exec(songsView_->viewport()->mapToGlobal(point)) != remove) return;
    if (selected_ == all) {
        if (QMessageBox::question(this,"移除歌曲","将从曲库和所有歌单移除此曲，本地文件将保留。") != QMessageBox::Yes) return;
        for (auto& paths : lists_) paths.removeAll(path);
        tracks_.remove(path);
        if (path == current_) {
            player_.close();
            loaded_ = false;
            playingList_ = all;
            showTrack(lists_[all].value(0));
        }
    } else {
        lists_[selected_].removeAll(path);
        if (playingList_ == selected_ && path == current_) playingList_ = all;
    }
    refreshTracks();
    saveLibrary();
}

void MainWindow::chooseFiles() {
    if (importing_) return;
    importFiles(QFileDialog::getOpenFileNames(this,"导入音乐",{},
        "音乐文件 (*.mp3 *.flac *.wav *.ogg *.m4a *.aac *.opus *.wma *.aiff *.ape);;所有文件 (*.*)"));
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (!importing_ && event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const auto& url : event->mimeData()->urls())
        if (url.isLocalFile()) paths.append(url.toLocalFile());
    importFiles(paths);
    event->acceptProposedAction();
}

void MainWindow::importFiles(const QStringList& paths) {
    if (paths.isEmpty() || importing_) return;
    importing_ = true;
    import_->setEnabled(false);
    import_->setText("  读取中…");
    auto* job = new QFutureWatcher<QList<Track>>(this);
    connect(job,&QFutureWatcher<QList<Track>>::finished,this,[this,job,target=selected_]{
        const QString list = lists_.contains(target) ? target : all;
        importing_ = false;
        import_->setEnabled(true);
        import_->setText("  导入音乐");
        QString first;
        int failures = 0;
        for (const auto& track : job->result()) {
            const QString& path = track.path;
            if (path.isEmpty()) { ++failures; continue; }
            if (first.isEmpty()) first = path;
            if (!tracks_.contains(path)) {
                tracks_[path] = track;
                lists_[all].append(path);
            }
            if (list != all && !lists_[list].contains(path)) lists_[list].append(path);
        }
        job->deleteLater();
        if (!first.isEmpty() && !loaded_) {
            playingList_ = list;
            playTrack(first);
        }
        refreshTracks();
        saveLibrary();
        if (failures) QMessageBox::warning(this,"导入音乐",QString("有 %1 个文件无法读取音频，已跳过。").arg(failures));
    });
    job->setFuture(QtConcurrent::run([paths]{
        QList<Track> result;
        for (const auto& path : paths) result.append(readTrack(QFileInfo(path).canonicalFilePath()));
        return result;
    }));
}

void MainWindow::showTrack(const QString& path) {
    current_ = path;
    const bool present = !path.isEmpty();
    cover_->setImage(present ? readCover(path) : QImage{});
    stage_->setBackdrop(cover_->image());
    updateLabels();
    progress_->setEnabled(present && tracks_.value(path).duration > 0);
    progress_->setValue(0);
    duration_->setText(clockText(tracks_.value(path).duration));
    elapsed_->setText("00:00");
    for (auto* b : transport_) b->setEnabled(present);
    add_->setEnabled(present);
    wasPlaying_ = !(loaded_ && player_.isPlaying() && !player_.isPaused());
    tick();
}

void MainWindow::updateLabels() {
    const auto t = tracks_.value(current_);
    const auto name = current_.isEmpty() ? QString("选择一首歌") : t.title;
    const auto artist = current_.isEmpty() ? QString("点击播放或拖入本地音乐") : artistName(t);
    title_->setToolTip(name);
    artist_->setToolTip(artist);
    title_->setText(title_->fontMetrics().elidedText(name,Qt::ElideRight,title_->width()));
    artist_->setText(artist_->fontMetrics().elidedText(artist,Qt::ElideRight,artist_->width()));
}

void MainWindow::playTrack(const QString& path) {
    if (path.isEmpty()) return;
    loaded_ = player_.open(path.toUtf8().toStdString());
    if (loaded_) {
        tracks_[path].duration = player_.getDuration();
        player_.play();
    }
    showTrack(path);
    refreshTracks();
    if (!loaded_) QMessageBox::warning(this,"无法播放","请检查音频文件和声音输出设备。\n" + path);
}

void MainWindow::togglePlayback() {
    if (current_.isEmpty()) { chooseFiles(); return; }
    if (!loaded_) { playTrack(current_); return; }
    if (player_.isPaused()) player_.play();
    else if (player_.isPlaying()) player_.pause();
    else { player_.seek(0); player_.play(); }
    tick();
}

void MainWindow::skip(int direction) {
    const auto queue = lists_.value(playingList_);
    const int n = int(queue.size());
    if (n) playTrack(queue.at((queue.indexOf(current_)+direction+n)%n));
}

void MainWindow::seek(double position) {
    if (current_.isEmpty()) return;
    if (!loaded_ || !player_.isPlaying()) {
        playTrack(current_);
        if (!loaded_) return;
        player_.pause();
    }
    player_.seek(position);
    tick();
}

void MainWindow::tick() {
    const bool running = loaded_ && player_.isPlaying();
    const bool playing = running && !player_.isPaused();
    if (wasPlaying_ && loaded_ && !running && !progress_->isSliderDown()) {
        const auto queue = lists_.value(playingList_);
        const auto index = queue.indexOf(current_);
        if (index >= 0 && index+1 < queue.size()) {
            playTrack(queue.at(index+1));
            return;
        }
    }
    if (wasPlaying_ != playing) {
        wasPlaying_ = playing;
        const QString hint = playing ? "暂停 (空格)" : "播放 (空格)";
        play_->setToolTip(hint);
        play_->setAccessibleName(hint);
        play_->setIcon(symbol(playing ? Glyph::Pause : Glyph::Play,QColor("#460c1a")));
        status_->setText(playing ? "正在播放" : loaded_ ? (running ? "已暂停" : "播放结束") : "等待播放");
    }
    headphones_->sample(playing ? player_.levels() : MusicPlayer::Levels{});
    if (loaded_ && !progress_->isSliderDown()) {
        double total = player_.getDuration();
        double pos = player_.getPosition();
        if (total > 0) {
            pos = running ? std::min(pos,total) : total;
            progress_->setValue(qRound(pos*10000./total));
        }
        elapsed_->setText(clockText(pos));
    }
}

void MainWindow::recognize() {
    const auto path = current_;
    const bool resume = loaded_ && player_.isPlaying() && !player_.isPaused();
    if (resume) { player_.pause(); tick(); }
    const double length = tracks_.value(current_).duration;
    const double start = std::min(std::max(0.,length-10.),loaded_ ? player_.getPosition() : length*.3);
    Recognition dialog(path,start,this);
    if (dialog.exec() == QDialog::Accepted && tracks_.contains(path)) {
        tracks_[path].title = dialog.title;
        tracks_[path].artist = dialog.artist;
        updateLabels();
        refreshTracks();
        saveLibrary();
    }
    if (resume && current_ == path) { player_.play(); tick(); }
}
