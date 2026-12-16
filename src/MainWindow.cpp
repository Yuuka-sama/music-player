#include "MainWindow.h"
#include "PlayerArt.h"
#include "Recognition.h"
#include "SongList.h"

#include <QButtonGroup>
#include <QCollator>
#include <QDragEnterEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QImageReader>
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
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QtConcurrentRun>
#include <algorithm>
#include <climits>
#include <cmath>

namespace {
const QString all = "全部歌曲";
const QString unknownAlbum = "未知专辑";
const QString unknownAuthor = "未知作者";
const QColor accent("#ff8294");
constexpr int coverShare = 54;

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

// Use the gap beside the cover and the right margin for the outer waveform.
// Both sides have 38 px of clearance. Leave at least 8 px at full amplitude.
class HeadphoneRow final : public QHBoxLayout {
public:
    void setGeometry(const QRect& rect) override {
        const int extra = std::min(30, qRound(rect.width() * .15));
        QHBoxLayout::setGeometry(rect.adjusted(-extra,0,extra,0));
    }
};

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

// Share the same easing for wheel input over the list and over its scroll bar.
class SmoothScrollBar final : public QScrollBar {
public:
    explicit SmoothScrollBar(QListWidget* list) : QScrollBar(Qt::Vertical,list) {
        list->viewport()->installEventFilter(this);
        timer_.setTimerType(Qt::PreciseTimer);
        timer_.setInterval(8);
        connect(&timer_,&QTimer::timeout,this,[this]{
            // Time-based easing keeps the same response at different frame rates.
            const double remaining = std::exp(-elapsed_.restart() / 42.0);
            position_ = target_ + (position_ - target_) * remaining;
            if (std::abs(position_ - target_) < 0.5) {
                position_ = target_;
                timer_.stop();
            }
            setValue(qRound(position_));
        });
        connect(this,&QScrollBar::valueChanged,this,[this](int value){
            if (value != qRound(position_)) timer_.stop();
        });
        connect(this,&QScrollBar::sliderPressed,&timer_,&QTimer::stop);
        connect(this,&QScrollBar::actionTriggered,&timer_,&QTimer::stop);
        connect(this,&QScrollBar::rangeChanged,&timer_,&QTimer::stop);
        connect(list->model(),&QAbstractItemModel::modelAboutToBeReset,&timer_,&QTimer::stop);
    }

protected:
    bool eventFilter(QObject* watched,QEvent* event) override {
        // Qt may route pixel-only events to the horizontal bar when angleDelta is zero.
        if (event->type() == QEvent::Wheel) {
            auto* wheel = static_cast<QWheelEvent*>(event);
            if (wheel->pixelDelta().y() != 0) {
                wheelEvent(wheel);
                return true;
            }
        }
        return QScrollBar::eventFilter(watched,event);
    }

    void wheelEvent(QWheelEvent* event) override {
        constexpr double pixelsPerNotch = 28.0;
        if (event->pixelDelta().y() != 0) {
            // Touchpads already supply continuous pixel movement and inertia.
            timer_.stop();
            setValue(value() - event->pixelDelta().y());
        } else if (event->angleDelta().y() != 0) {
            const double delta = -event->angleDelta().y() * pixelsPerNotch / 120.0;
            if (!timer_.isActive() || (target_ - position_) * delta < 0) {
                position_ = target_ = value();
                elapsed_.start();
            }
            target_ = std::clamp(target_ + delta, double(minimum()), double(maximum()));
            if (target_ == position_) timer_.stop();
            else if (!timer_.isActive()) timer_.start();
        } else {
            event->ignore();
            return;
        }
        event->accept();
    }

private:
    QTimer timer_;
    QElapsedTimer elapsed_;
    double position_ = 0, target_ = 0;
};

void drawThumbnail(QPainter* p, const QRect& box, const QIcon& icon, const QIcon& placeholder) {
    p->save();
    QPainterPath mask;
    mask.addRoundedRect(box,6,6);
    if (icon.isNull()) {
        p->setPen(QPen(QColor("#b67b89"),1,Qt::DashLine));
        p->setBrush(QColor("#3d1b27"));
        p->drawPath(mask);
        placeholder.paint(p,box.adjusted(9,9,-9,-9));
    } else {
        p->setRenderHint(QPainter::SmoothPixmapTransform);
        p->setClipPath(mask,Qt::IntersectClip);
        icon.paint(p,box);
    }
    p->restore();
}

class GroupRow : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
        return idx.data(Qt::UserRole).isValid() ? QSize(120,54) : QStyledItemDelegate::sizeHint(opt,idx);
    }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
        if (!idx.data(Qt::UserRole).isValid()) {
            QStyledItemDelegate::paint(p,opt,idx);
            return;
        }
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QRect r = opt.rect.adjusted(0,1,0,-1);
        const bool selected = opt.state & QStyle::State_Selected;
        if (selected || (opt.state & QStyle::State_MouseOver)) {
            p->setPen(Qt::NoPen);
            p->setBrush(selected ? QColor("#52202c") : QColor("#391822"));
            p->drawRoundedRect(r,8,8);
        }
        const QRect box(r.left()+8,r.top()+7,38,38);
        static const QIcon disc = symbol(Glyph::Album,accent);
        drawThumbnail(p,box,qvariant_cast<QIcon>(idx.data(Qt::DecorationRole)),disc);
        QFont font = opt.font;
        font.setPixelSize(14);
        p->setFont(font);
        p->setPen(selected ? accent : QColor("#fff1f3"));
        p->drawText(r.adjusted(56,5,-8,-25),Qt::AlignVCenter,
                    QFontMetrics(font).elidedText(idx.data().toString(),Qt::ElideRight,r.width()-64));
        font.setPixelSize(11);
        p->setFont(font);
        p->setPen(QColor("#c09ba4"));
        p->drawText(r.adjusted(56,26,-8,-5),Qt::AlignVCenter,idx.data(Qt::UserRole).toString());
        p->restore();
    }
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
        auto* list = static_cast<SongList*>(parent());
        if (list->selectionMode() == QAbstractItemView::MultiSelection) {
            const bool checked = opt.state & QStyle::State_Selected;
            const QRect box(r.left()+10,r.center().y()-7,14,14);
            p->setPen(QPen(checked ? accent : dim,1.4));
            p->setBrush(checked ? accent : Qt::transparent);
            p->drawRoundedRect(box,4,4);
            if (checked) {
                p->setPen(QPen(QColor("#390f1c"),1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                p->drawPolyline(QPolygon{box.topLeft()+QPoint(3,7),box.topLeft()+QPoint(6,10),
                                         box.topLeft()+QPoint(11,4)});
            }
        } else if (list->reorderEnabled() && (opt.state & QStyle::State_MouseOver)) {
            p->setPen(QPen(accent,2.5,Qt::SolidLine,Qt::RoundCap));
            for (int x : {15,21})
                for (int y : {-5,0,5}) p->drawPoint(r.left()+x,r.center().y()+y);
        } else if (active) symbol(Glyph::Wave,accent).paint(p,r.left()+10,r.center().y()-8,16,16);
        else text(QRect(r.left()+4,r.top(),28,r.height()),QString::number(idx.row()+1),12,dim,Qt::AlignCenter);
        static const QIcon note = symbol(Glyph::Music,accent);
        const QRect box(r.left()+33,r.top()+9,38,38);
        drawThumbnail(p,box,list->thumbnail(idx.data(Qt::UserRole).toString()),note);
        text(r.adjusted(80,6,-9,-28),idx.data().toString(),14,active ? accent : QColor("#fff3f5"));
        text(r.adjusted(80,29,-51,-5),idx.data(Qt::UserRole+1).toString(),12,dim);
        text(r.adjusted(r.width()-51,29,-9,-5),idx.data(Qt::UserRole+2).toString(),11,dim,Qt::AlignRight);
        p->restore();
    }
};

QString artistName(const Track& t) {
    return t.artist.isEmpty() ? t.credits.value(0, unknownAuthor) : t.artist;
}

QString trackInfo(const Track& t) {
    return t.album.isEmpty() ? artistName(t) : artistName(t) + "  ·  " + t.album;
}

auto albumPosition(const Track& track) {
    return std::make_pair(std::max(1,track.disc), track.number > 0 ? track.number : INT_MAX);
}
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
        QWidget#browseTabs { background:#381720; border-radius:10px; }
        QPushButton[browse="true"] { color:#d6acb6; border-radius:7px; font-size:13px; }
        QPushButton[browse="true"]:checked { color:#fff2f3; background:#823449; font-weight:600; }
        QPushButton[selectionAction="true"] { color:#ff9bab; font-size:12px; border-radius:6px; padding:0 4px; }
        QPushButton#sortArtist, QPushButton#sortAlbum { background:#411b28; padding:0 7px; }
        QPushButton#sortArtist:hover, QPushButton#sortAlbum:hover { background:#622638; }
        QPushButton[selectionAction="true"]:disabled { color:#89626a; }
        QLineEdit#groupFilter { padding:4px 9px; color:#ffe4ea; border:1px solid #582435; font-size:13px; }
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
    sidebar_ = new QWidget(root);
    stage_ = new Stage(root);
    setupSidebar();
    setupStage();
    collapse_ = button(root,Glyph::Left,"收起歌曲列表",16,20);
    collapse_->setObjectName("collapse");
    collapse_->setFixedHeight(54);
    sidebarMotion_ = new QVariantAnimation(this);
    sidebarMotion_->setObjectName("sidebarMotion");
    sidebarMotion_->setDuration(500);
    sidebarMotion_->setEasingCurve(QEasingCurve::InOutSine);
    sidebarMotion_->setStartValue(0.);
    sidebarMotion_->setEndValue(1.);
    connect(sidebarMotion_,&QVariantAnimation::valueChanged,this,&MainWindow::layoutPlayer);
    connect(collapse_,&QPushButton::clicked,this,[this]{setCollapsed(!collapsed_);});
    setCollapsed(settings_.value("collapsed",false).toBool());
    loadLibrary();

    auto* timer = new QTimer(this);
    connect(timer,&QTimer::timeout,this,&MainWindow::tick);
    timer->start(30);
    new QShortcut(QKeySequence(Qt::Key_Space),this,[this]{togglePlayback();});
    new QShortcut(QKeySequence(Qt::Key_Left),this,[this]{seek(player_.getPosition()-10);});
    new QShortcut(QKeySequence(Qt::Key_Right),this,[this]{seek(player_.getPosition()+10);});
    new QShortcut(QKeySequence::Open,this,[this]{chooseFiles();});
    new QShortcut(QKeySequence::SelectAll,this,[this]{
        if (filter_->hasFocus()) filter_->selectAll();
        else if (songsView_->isVisible()) selectSongs(true);
    });
    new QShortcut(QKeySequence(Qt::Key_Escape),this,[this]{
        songsView_->cancelDrag();
        selectSongs(false);
    });
}

MainWindow::~MainWindow() { saveLibrary(); }

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
#ifdef Q_OS_WIN
    applyTitleBarTheme(*this);
#endif
}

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
    col->addSpacing(6);
    auto* tabs = new QWidget(sidebar_);
    tabs->setObjectName("browseTabs");
    auto* row = new QHBoxLayout(tabs);
    row->setContentsMargins(3,3,3,3);
    row->setSpacing(2);
    tabs_ = new QButtonGroup(this);
    auto addTab = [&](View view, const QString& text, const QString& name) {
        auto* b = new QPushButton(text,tabs);
        b->setObjectName(name);
        b->setProperty("browse", true);
        b->setCheckable(true);
        b->setFixedHeight(30);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        tabs_->addButton(b, int(view));
        row->addWidget(b,1);
    };
    addTab(View::Playlists,"歌单","byPlaylist");
    addTab(View::Albums,"专辑","byAlbum");
    addTab(View::Authors,"作者","byAuthor");
    col->addWidget(tabs);
    playlistHeader_ = new QWidget(sidebar_);
    auto* header = new QHBoxLayout(playlistHeader_);
    header->setContentsMargins(0,0,0,0);
    header->addSpacing(7);
    header->addWidget(label("我的歌单",13,"#c79da7",true));
    header->addStretch();
    auto* create = button(sidebar_,Glyph::Plus,"新建歌单",19,28);
    create->setObjectName("createList");
    header->addWidget(create);
    col->addWidget(playlistHeader_);
    auto selectionButton = [this](const QString& name,const QString& title) {
        auto* b = new QPushButton(title,sidebar_);
        b->setObjectName(name);
        b->setProperty("selectionAction",true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(24);
        return b;
    };
    auto* searchRow = new QHBoxLayout;
    searchRow->setSpacing(5);
    filter_ = new QLineEdit(sidebar_);
    filter_->setObjectName("groupFilter");
    filter_->setFixedHeight(30);
    filter_->setClearButtonEnabled(true);
    filter_->setFocusPolicy(Qt::ClickFocus);
    searchRow->addWidget(filter_,1);
    allAlbums_ = selectionButton("selectAlbums","全选专辑");
    allAlbums_->setToolTip("选中当前搜索结果中的全部专辑和歌曲");
    searchRow->addWidget(allAlbums_);
    col->addLayout(searchRow);
    listsView_ = new QListWidget(sidebar_);
    listsView_->setObjectName("playlists");
    listsView_->setItemDelegate(new GroupRow(listsView_));
    listsView_->setIconSize({19,19});
    col->addWidget(listsView_);
    col->addSpacing(6);
    auto* rule = new QWidget;
    rule->setFixedHeight(1); rule->setStyleSheet("background:#48202d;");
    col->addWidget(rule);
    col->addSpacing(6);
    auto* line = new QHBoxLayout;
    line->setSpacing(3);
    line->addSpacing(7);
    songsHeading_ = label("歌曲列表",13,"#c79da7",true);
    line->addWidget(songsHeading_);
    count_ = label("",12,"#ba909c");
    line->addWidget(count_);
    line->addStretch();
    sortArtist_ = selectionButton("sortArtist","按歌手");
    sortAlbum_ = selectionButton("sortAlbum","按专辑");
    sortArtist_->setToolTip("按歌手名升序排列，保留同一歌手的歌曲顺序");
    sortAlbum_->setToolTip("按专辑名、碟号和曲号升序排列");
    line->addWidget(sortArtist_);
    line->addWidget(sortAlbum_);
    addSelected_ = selectionButton("addSelection","加入歌单");
    addSelected_->setToolTip("将所选歌曲添加到新建或已有歌单");
    line->addWidget(addSelected_);
    allSongs_ = selectionButton("selectSongs","全选");
    line->addWidget(allSongs_);
    col->addLayout(line);
    songsView_ = new SongList(sidebar_);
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
    for (auto* list : QList<QListWidget*>{listsView_,songsView_}) {
        list->setVerticalScrollBar(new SmoothScrollBar(list));
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setFocusPolicy(Qt::NoFocus);
        list->viewport()->setCursor(Qt::PointingHandCursor);
    }
    connect(import_,&QPushButton::clicked,this,&MainWindow::chooseFiles);
    connect(create,&QPushButton::clicked,this,[this]{createList();});
    connect(sortArtist_,&QPushButton::clicked,this,[this]{sortPlaylist(SortBy::Artist);});
    connect(sortAlbum_,&QPushButton::clicked,this,[this]{sortPlaylist(SortBy::Album);});
    connect(songsView_->model(),&QAbstractItemModel::rowsMoved,this,
            [this](const QModelIndex&,int from,int last,const QModelIndex&,int before){
        if (!customPlaylist() || last != from) return;
        lists_[selected_].move(from,before > from ? before-1 : before);
        saveLibrary();
    });
    connect(tabs_,&QButtonGroup::idClicked,this,[this](int id){selectView(View(id));});
    connect(filter_,&QLineEdit::textChanged,this,&MainWindow::refreshLists);
    connect(filter_,&QLineEdit::returnPressed,filter_,&QLineEdit::clearFocus);
    connect(listsView_,&QListWidget::itemClicked,filter_,&QLineEdit::clearFocus);
    connect(listsView_->verticalScrollBar(),&QScrollBar::valueChanged,this,&MainWindow::loadVisibleCovers);
    connect(allAlbums_,&QPushButton::clicked,this,[this]{
        setAlbumSelection(listsView_->selectionMode() != QAbstractItemView::MultiSelection);
    });
    connect(allSongs_,&QPushButton::clicked,this,[this]{
        selectSongs(songsView_->selectionMode() != QAbstractItemView::MultiSelection);
    });
    connect(addSelected_,&QPushButton::clicked,this,[this]{
        QMenu menu(this);
        fillAddMenu(menu,selectedSongs());
        menu.exec(addSelected_->mapToGlobal(QPoint(0,addSelected_->height())));
    });
    connect(songsView_,&QListWidget::itemSelectionChanged,this,&MainWindow::updateSelection);
    connect(listsView_,&QListWidget::itemSelectionChanged,this,[this]{
        if (listsView_->selectionMode() != QAbstractItemView::MultiSelection) return;
        // Keep manual exceptions when another album is added or removed.
        QSet<QString> unchecked;
        for (int i=0; i<songsView_->count(); ++i) {
            auto* song = songsView_->item(i);
            if (!song->isSelected()) unchecked.insert(song->data(Qt::UserRole).toString());
        }
        refreshTracks();
        if (!unchecked.isEmpty()) {
            QSignalBlocker blocker(songsView_);
            for (int i=0; i<songsView_->count(); ++i) {
                auto* song = songsView_->item(i);
                if (unchecked.contains(song->data(Qt::UserRole).toString())) song->setSelected(false);
            }
            updateSelection();
        }
    });
    connect(listsView_,&QListWidget::currentTextChanged,this,[this](const QString& name){
        if (listsView_->selectionMode() == QAbstractItemView::MultiSelection) return;
        if (!groups(view_).contains(name)) return;
        selection() = name;
        refreshTracks();
    });
    connect(songsView_,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){
        filter_->clearFocus();
        if (songsView_->selectionMode() == QAbstractItemView::MultiSelection) return;
        playingView_ = view_;
        playingList_ = selection();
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
    connect(cover_->importButton(),&QPushButton::clicked,this,&MainWindow::importCover);
    body->addWidget(cover_,coverShare);
    auto* deck = new QVBoxLayout;
    body->addLayout(deck,100-coverShare);
    deck->setSpacing(0);
    deck->addStretch(1);
    headphones_ = new Headphones(stage_);
    headphones_->setObjectName("headphones");
    headphones_->setMinimumHeight(155);
    headphones_->setMaximumHeight(416);
    auto* headphoneRow = new HeadphoneRow;
    headphoneRow->addWidget(headphones_);
    // With one stretch above and below, 26/28 is 1.30 times the old 5/7.
    deck->addLayout(headphoneRow,26);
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
        fillAddMenu(menu,{current_});
        menu.exec(add_->mapToGlobal(QPoint(0,add_->height())));
    });
}

void MainWindow::setCollapsed(bool collapsed) {
    collapsed_ = collapsed;
    const QString hint = collapsed ? "展开歌曲列表" : "收起歌曲列表";
    collapse_->setToolTip(hint);
    collapse_->setAccessibleName(hint);
    if (!isVisible()) {
        // Restore the saved position before the first frame.
        sidebarMotion_->setCurrentTime(collapsed ? sidebarMotion_->duration() : 0);
        layoutPlayer();
        return;
    }
    settings_.setValue("collapsed",collapsed);
    // Reversing a running timeline keeps its current position.
    sidebarMotion_->setDirection(collapsed ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
    if (sidebarMotion_->state()==QAbstractAnimation::Stopped) sidebarMotion_->start();
}

void MainWindow::layoutPlayer() {
    const qreal progress = sidebarMotion_->currentValue().toReal();
    const int travel = sidebar_->width();
    const int edge = qRound(travel*(1.-progress));
    const auto area = centralWidget()->rect();
    const bool opening = sidebar_->isHidden() && edge>0;
    sidebar_->setGeometry(edge-travel,0,travel,area.height());
    sidebar_->setVisible(edge>0);
    stage_->setGeometry(area.adjusted(edge,0,0,0));
    collapse_->move(std::max(0,edge-collapse_->width()/2),(area.height()-collapse_->height())/2);
    collapse_->setIcon(symbol(Glyph::Left,QColor("#ffedef"),180.*progress));
    const int coverTravel = qRound(travel*coverShare/100.);
    cover_->setWidthTransition(progress,coverTravel);
    headphones_->setWidthTransition(progress,travel-coverTravel);
    if (opening) QTimer::singleShot(0,this,&MainWindow::loadVisibleCovers);
    updateLabels();
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    layoutPlayer();
    QTimer::singleShot(0,this,&MainWindow::updateLabels);
}

const MainWindow::Groups& MainWindow::groups(View view) const {
    if (view == View::Albums) return albums_;
    if (view == View::Authors) return authors_;
    return lists_;
}

QString& MainWindow::selection() {
    if (view_ == View::Albums) return selectedAlbum_;
    if (view_ == View::Authors) return selectedAuthor_;
    return selected_;
}

void MainWindow::selectView(View view) {
    view_ = view;
    tabs_->button(int(view))->setChecked(true);
    playlistHeader_->setVisible(view == View::Playlists);
    filter_->setVisible(view != View::Playlists);
    allAlbums_->setVisible(view == View::Albums);
    QSignalBlocker blocker(filter_);
    filter_->clear();
    refreshLists();
}

void MainWindow::rebuildCategories() {
    ++coverGeneration_;
    thumbnails_.clear();
    songsView_->clearThumbnails();
    albums_.clear();
    authors_.clear();
    // Only "All songs" is newest first. Keep first-import order for other views.
    QMap<int,QStringList> batches;
    for (const auto& path : lists_.value(all)) batches[tracks_[path].importBatch].append(path);
    for (const auto& batch : batches) {
        for (const auto& path : batch) {
            const auto& t = tracks_[path];
            albums_[t.album.isEmpty() ? unknownAlbum : t.album].append(path);
            auto authors = t.authors();
            if (authors.isEmpty()) authors.append(unknownAuthor);
            for (const auto& name : authors) authors_[name].append(path);
        }
    }
    // Keep import order for tracks with identical or missing track numbers.
    const auto order = [this](const QString& path) {
        const auto& track = tracks_.constFind(path).value();
        return albumPosition(track);
    };
    for (auto it = albums_.begin(); it != albums_.end(); ++it) {
        if (it.key() == unknownAlbum) continue;
        auto& paths = it.value();
        std::stable_sort(paths.begin(),paths.end(),[&](const QString& a, const QString& b) {
            return order(a) < order(b);
        });
    }
    // A metadata update can move the playing track to another group.
    const auto& queues = groups(playingView_);
    if (!current_.isEmpty() && !queues.value(playingList_).contains(current_)) {
        if (playingView_ == View::Playlists) {
            playingList_ = all;
            return;
        }
        for (auto it = queues.cbegin(); it != queues.cend(); ++it) {
            if (it.value().contains(current_)) { playingList_ = it.key(); break; }
        }
    }
}

void MainWindow::scanLegacyTracks() {
    if (unscanned_.isEmpty()) return;
    auto* job = new QFutureWatcher<QList<Track>>(this);
    connect(job,&QFutureWatcher<QList<Track>>::finished,this,[this,job]{
        for (const auto& scanned : job->result()) {
            if (!unscanned_.remove(scanned.path) || !tracks_.contains(scanned.path)) continue;
            auto& t = tracks_[scanned.path];
            // Preserve titles and artists previously saved by recognition.
            t.mergeTags(scanned);
        }
        job->deleteLater();
        rebuildCategories();
        refreshLists();
        updateLabels();
        saveLibrary();
    });
    job->setFuture(QtConcurrent::run([paths=unscanned_]{
        QList<Track> result;
        for (const auto& path : paths) {
            auto track = readTrack(path);
            if (!track.path.isEmpty()) result.append(track);
        }
        return result;
    }));
}

void MainWindow::loadLibrary() {
    const auto root = QJsonDocument::fromJson(settings_.value("library").toByteArray()).object();
    lists_[all] = {};
    for (const auto& value : root["tracks"].toArray()) {
        const auto obj = value.toObject();
        Track t{obj["path"].toString(),obj["title"].toString(),obj["artist"].toString(),obj["duration"].toDouble()};
        if (t.path.isEmpty() || tracks_.contains(t.path)) continue;
        t.album = obj["album"].toString();
        t.credits = obj["credits"].toVariant().toStringList();
        t.disc = obj["disc"].toInt();
        t.number = obj["number"].toInt();
        t.importBatch = obj["batch"].toInt();
        if (!obj.contains("album") || obj["pending"].toBool() || t.needsTagRepair())
            unscanned_.insert(t.path);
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
    selectedAlbum_ = root["selectedAlbum"].toString();
    selectedAuthor_ = root["selectedAuthor"].toString();
    auto readView = [](const QJsonValue& value) {
        const int id = value.toInt();
        return id == int(View::Albums) || id == int(View::Authors) ? View(id) : View::Playlists;
    };
    playingView_ = readView(root["playingView"]);
    playingList_ = root["playingList"].toString();
    if (playingView_ == View::Playlists && !lists_.contains(playingList_)) playingList_ = all;
    current_ = root["current"].toString();
    if (!tracks_.contains(current_)) current_ = lists_[all].value(0);
    rebuildCategories();
    selectView(readView(root["view"]));
    showTrack(current_);
    scanLegacyTracks();
}

void MainWindow::saveLibrary() {
    QJsonArray tracks;
    QJsonObject lists;
    for (const auto& path : lists_.value(all)) {
        const auto& t = tracks_.value(path);
        QJsonObject obj{{"path",path},{"title",t.title},{"artist",t.artist},{"duration",t.duration},
                        {"album",t.album},{"credits",QJsonArray::fromStringList(t.credits)},
                        {"disc",t.disc},{"number",t.number},{"batch",t.importBatch}};
        if (unscanned_.contains(path)) obj["pending"] = true;
        tracks.append(obj);
    }
    for (auto it=lists_.cbegin();it!=lists_.cend();++it)
        if (it.key()!=all) lists.insert(it.key(),QJsonArray::fromStringList(it.value()));
    QJsonObject root{{"tracks",tracks},{"lists",lists},{"selected",selected_},{"current",current_},{"playingList",playingList_}};
    root["view"] = int(view_);
    root["playingView"] = int(playingView_);
    root["selectedAlbum"] = selectedAlbum_;
    root["selectedAuthor"] = selectedAuthor_;
    settings_.setValue("library",QJsonDocument(root).toJson(QJsonDocument::Compact));
    settings_.setValue("volume",volume_->value());
    settings_.sync();
    if (settings_.status() != QSettings::NoError)
        qWarning() << "Cannot save library" << settings_.fileName() << settings_.status();
}

void MainWindow::loadVisibleCovers() {
    if (loadingCover_ || view_ != View::Albums || !listsView_->isVisible() || listsView_->signalsBlocked()) return;
    const int first = std::max(0,listsView_->indexAt(QPoint(5,1)).row());
    for (int row=first; row<listsView_->count() && row<first+5; ++row) {
        const QString album = listsView_->item(row)->text();
        if (thumbnails_.contains(album)) continue;
        const auto paths = albums_.value(album);
        // Untagged files can belong to unrelated records. Don't use one as the cover for all.
        if (paths.isEmpty() || (album == unknownAlbum && paths.size() > 1)) continue;
        loadingCover_ = true;
        auto* job = new QFutureWatcher<QImage>(this);
        connect(job,&QFutureWatcher<QImage>::finished,this,[this,job,album,generation=coverGeneration_]{
            loadingCover_ = false;
            if (generation == coverGeneration_) {
                const auto thumb = job->result();
                thumbnails_.insert(album,thumb);
                if (view_ == View::Albums && !thumb.isNull()) {
                    for (auto* item : listsView_->findItems(album,Qt::MatchExactly))
                        item->setIcon(QIcon(QPixmap::fromImage(thumb)));
                }
            }
            job->deleteLater();
            loadVisibleCovers();
        });
        job->setFuture(QtConcurrent::run([paths]{
            for (const auto& path : paths) {
                const auto art = readCover(path);
                if (art.isNull()) continue;
                return coverThumbnail(art);
            }
            return QImage{};
        }));
        break;
    }
}

void MainWindow::refreshLists() {
    QSignalBlocker blocker(listsView_);
    listsView_->setSelectionMode(QAbstractItemView::SingleSelection);
    allAlbums_->setText("全选专辑");
    listsView_->clear();
    const auto& source = groups(view_);
    QStringList names = source.keys();
    const bool playlists = view_ == View::Playlists;
    const bool albums = view_ == View::Albums;
    if (playlists) {
        names.removeAll(all);
        names.prepend(all);
    } else {
        filter_->setPlaceholderText((albums ? QString("搜索专辑 · 共 %1 张") : QString("搜索作者 · 共 %1 位")).arg(names.size()));
        const auto& unknown = albums ? unknownAlbum : unknownAuthor;
        if (names.removeAll(unknown)) names.append(unknown);
        names = names.filter(filter_->text().trimmed(),Qt::CaseInsensitive);
    }
    auto& selected = selection();
    if (!names.isEmpty() && !names.contains(selected)) {
        selected = names.first();
        for (const auto& name : names)
            if (source.value(name).contains(current_)) { selected = name; break; }
    }
    const auto groupIcon = symbol(playlists ? Glyph::List : Glyph::Author,accent);
    allAlbums_->setEnabled(!names.isEmpty());
    const int rowHeight = playlists && names.size() >= 6 ? 34 : 40;
    for (const auto& name : names) {
        const bool library = playlists && name == all;
        auto* item = new QListWidgetItem(name,listsView_);
        if (albums) {
            item->setData(Qt::UserRole,QString("%1 首").arg(source.value(name).size()));
            const auto image = thumbnails_.value(name);
            if (!image.isNull()) item->setIcon(QIcon(QPixmap::fromImage(image)));
        } else {
            item->setSizeHint(QSize(120,rowHeight));
            item->setIcon(library ? symbol(Glyph::Library,accent) : groupIcon);
        }
        item->setToolTip(name + QString(" · %1 首").arg(source.value(name).size()) +
                         (playlists && !library ? " · 右键管理" : ""));
        if (name == selected) listsView_->setCurrentItem(item);
    }
    // Reserve room for "All songs" plus five custom playlists.
    const int rows = playlists ? 6 : albums ? 3 : 4;
    listsView_->setFixedHeight(qMin(rows, int(names.size())) * (albums ? 54 : rowHeight));
    if (listsView_->currentItem()) listsView_->scrollToItem(listsView_->currentItem());
    if (albums) QTimer::singleShot(0,this,&MainWindow::loadVisibleCovers);
    refreshTracks();
}

void MainWindow::setAlbumSelection(bool enabled) {
    filter_->clearFocus();
    QSignalBlocker blocker(listsView_);
    listsView_->setSelectionMode(enabled ? QAbstractItemView::MultiSelection : QAbstractItemView::SingleSelection);
    if (enabled) {
        listsView_->selectAll();
    } else {
        const auto previous = listsView_->findItems(selectedAlbum_,Qt::MatchExactly);
        listsView_->clearSelection();
        if (!previous.isEmpty()) listsView_->setCurrentItem(previous.first(),QItemSelectionModel::ClearAndSelect);
    }
    allAlbums_->setText(enabled ? "取消全选" : "全选专辑");
    refreshTracks();
}

void MainWindow::selectSongs(bool enabled) {
    if (!enabled && listsView_->selectionMode() == QAbstractItemView::MultiSelection) {
        setAlbumSelection(false);
        return;
    }
    if (enabled) filter_->clearFocus();
    QSignalBlocker blocker(songsView_);
    songsView_->setSelectionMode(enabled ? QAbstractItemView::MultiSelection : QAbstractItemView::NoSelection);
    if (enabled) songsView_->selectAll();
    else songsView_->clearSelection();
    updateSelection();
    songsView_->viewport()->update();
}

void MainWindow::updateSelection() {
    const bool multi = songsView_->selectionMode() == QAbstractItemView::MultiSelection;
    const int count = multi ? songsView_->selectedItems().size() : songsView_->count();
    const bool sortable = customPlaylist() && !multi;
    songsHeading_->setVisible(!sortable);
    for (auto* sort : {sortArtist_, sortAlbum_}) {
        sort->setVisible(sortable);
        sort->setEnabled(count > 1);
    }
    songsView_->setReorderEnabled(sortable && count > 1);
    songsHeading_->setText(multi ? "已选" : "歌曲列表");
    count_->setText(QString("%1 首").arg(count));
    addSelected_->setVisible(multi);
    addSelected_->setEnabled(count > 0);
    allSongs_->setEnabled(multi || count > 0);
    allSongs_->setText(multi ? "取消" : "全选");
    allSongs_->setToolTip(multi ? "退出多选 (Esc)" : "全选列表歌曲 (Ctrl+A)");
}

QStringList MainWindow::selectedSongs() const {
    QStringList paths;
    for (int i=0; i<songsView_->count(); ++i) {
        auto* item = songsView_->item(i);
        if (item->isSelected()) paths.append(item->data(Qt::UserRole).toString());
    }
    return paths;
}

bool MainWindow::customPlaylist() const {
    return view_ == View::Playlists && selected_ != all && lists_.contains(selected_);
}

void MainWindow::sortPlaylist(SortBy field) {
    if (!customPlaylist() || songsView_->selectionMode() == QAbstractItemView::MultiSelection) return;
    auto& paths = lists_[selected_];
    QCollator collator(QLocale(QLocale::Chinese,QLocale::China));
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::stable_sort(paths.begin(),paths.end(),[&](const QString& a,const QString& b){
        const auto& left = tracks_.constFind(a).value();
        const auto& right = tracks_.constFind(b).value();
        const auto& x = field == SortBy::Artist ? left.artist : left.album;
        const auto& y = field == SortBy::Artist ? right.artist : right.album;
        if (x.isEmpty() || y.isEmpty()) return !x.isEmpty();
        const int result = collator.compare(x,y);
        if (result != 0) return result < 0;
        return field == SortBy::Album && albumPosition(left) < albumPosition(right);
    });
    refreshTracks();
    songsView_->scrollToTop();
    saveLibrary();
}

void MainWindow::refreshTracks(bool followPlayback) {
    const bool multi = listsView_->selectionMode() == QAbstractItemView::MultiSelection;
    QStringList paths;
    if (multi) {
        for (int i=0; i<listsView_->count(); ++i) {
            auto* item = listsView_->item(i);
            if (item->isSelected()) paths.append(albums_.value(item->text()));
        }
    } else if (listsView_->currentItem()) paths = groups(view_).value(selection());
    QSignalBlocker blocker(songsView_);
    songsView_->clear();
    empty_->setText(multi ? "请选择专辑" : !filter_->text().isEmpty() ? "没有匹配的分类" : "还没有歌曲\n拖入音频文件即可添加");
    empty_->setVisible(paths.isEmpty());
    songsView_->setVisible(!paths.isEmpty());
    const bool custom = customPlaylist();
    for (const QString& path : paths) {
        const auto t = tracks_.value(path);
        auto* item = new QListWidgetItem(t.title,songsView_);
        item->setToolTip(t.title + " · " + trackInfo(t) + "\n" + path +
                         (custom ? "\n拖动调整顺序 · 右键管理歌曲" : "\n右键管理歌曲"));
        item->setData(Qt::UserRole,path);
        item->setData(Qt::UserRole+1,custom || multi || view_ == View::Authors ? trackInfo(t) : artistName(t));
        item->setData(Qt::UserRole+2,clockText(t.duration));
        item->setData(Qt::UserRole+3,current_ == path);
    }
    selectSongs(multi);
    const int active = paths.indexOf(current_);
    if (!followPlayback && view_ == View::Playlists && selected_ == all)
        songsView_->scrollToTop();
    else if (active >= 0)
        songsView_->scrollToItem(songsView_->item(active));
}

void MainWindow::createList(const QStringList& paths) {
    QString name = QInputDialog::getText(this,"新建歌单","歌单名称").trimmed();
    if (name.isEmpty()) return;
    if (lists_.contains(name)) {
        QMessageBox::information(this,"新建歌单","已有同名歌单。");
        return;
    }
    lists_[name] = paths;
    selected_ = name;
    selectView(View::Playlists);
    saveLibrary();
}

void MainWindow::playlistMenu(const QPoint& point) {
    if (view_ != View::Playlists) return;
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
        if (playingView_ == View::Playlists && playingList_ == name) playingList_ = next;
    } else if (choice == remove) {
        if (QMessageBox::question(this,"删除歌单","确认删除该歌单？曲库和本地文件将保留。") != QMessageBox::Yes) return;
        lists_.remove(name);
        if (selected_ == name) selected_ = all;
        if (playingView_ == View::Playlists && playingList_ == name) playingList_ = all;
    } else return;
    refreshLists();
    saveLibrary();
}

void MainWindow::fillAddMenu(QMenu& menu, const QStringList& paths) {
    menu.addAction("＋  新建歌单",[this,paths]{createList(paths);});
    for (const auto& name : lists_.keys()) {
        if (name == all) continue;
        const auto& existing = lists_[name];
        const QSet<QString> members(existing.cbegin(),existing.cend());
        const bool complete = std::all_of(paths.cbegin(),paths.cend(),
                                          [&](const QString& path){return members.contains(path);});
        auto* action = menu.addAction(name,[this,name,paths] {
            auto& destination = lists_[name];
            QSet<QString> known(destination.cbegin(),destination.cend());
            for (const auto& path : paths) {
                if (tracks_.contains(path) && !known.contains(path)) {
                    destination.append(path);
                    known.insert(path);
                }
            }
            if (songsView_->selectionMode() == QAbstractItemView::MultiSelection) selectSongs(false);
            if (view_ == View::Playlists && name == selected_) refreshTracks();
            saveLibrary();
        });
        if (complete) {
            action->setText(name+"  ✓");
            action->setEnabled(false);
        }
    }
}

void MainWindow::trackMenu(const QPoint& point) {
    auto* item = songsView_->itemAt(point);
    if (!item) return;
    const bool multi = songsView_->selectionMode() == QAbstractItemView::MultiSelection;
    const auto paths = multi ? selectedSongs() : QStringList{item->data(Qt::UserRole).toString()};
    if (paths.isEmpty()) return;
    QMenu menu(this);
    if (multi) menu.addAction(QString("已选 %1 首").arg(paths.size()))->setEnabled(false);
    fillAddMenu(*menu.addMenu("添加到歌单"),paths);
    const bool fromLibrary = view_ != View::Playlists || selected_ == all;
    auto* remove = menu.addAction(fromLibrary ? "从曲库移除" : "从歌单移除");
    if (menu.exec(songsView_->viewport()->mapToGlobal(point)) != remove) return;
    if (fromLibrary || multi) {
        const auto prompt = fromLibrary ? QString("从曲库和所有歌单移除 %1 首歌？本地文件将保留。")
                                        : QString("从当前歌单移除 %1 首歌？曲库和本地文件将保留。");
        if (QMessageBox::question(this,"移除歌曲",prompt.arg(paths.size()),QMessageBox::Yes|QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes) return;
    }
    const QSet<QString> removed(paths.cbegin(),paths.cend());
    const auto shouldRemove = [&](const QString& path){return removed.contains(path);};
    if (fromLibrary) {
        for (auto& list : lists_) list.removeIf(shouldRemove);
        for (const auto& path : paths) {
            tracks_.remove(path);
            unscanned_.remove(path);
        }
        if (removed.contains(current_)) {
            player_.close();
            loaded_ = false;
            playingView_ = View::Playlists;
            playingList_ = all;
            showTrack(lists_[all].value(0));
        }
    } else {
        lists_[selected_].removeIf(shouldRemove);
        if (playingView_ == View::Playlists && playingList_ == selected_ && removed.contains(current_)) playingList_ = all;
    }
    rebuildCategories();
    refreshLists();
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
    const auto target = view_ == View::Playlists ? selected_ : all;
    connect(job,&QFutureWatcher<QList<Track>>::finished,this,[this,job,target]{
        const QString list = lists_.contains(target) ? target : all;
        importing_ = false;
        import_->setEnabled(true);
        import_->setText("  导入音乐");
        QString first;
        QStringList added;
        auto& library = lists_[all];
        const int batch = library.isEmpty() ? 1 : tracks_.value(library.first()).importBatch + 1;
        int failures = 0;
        for (const auto& track : job->result()) {
            const QString& path = track.path;
            if (path.isEmpty()) { ++failures; continue; }
            if (first.isEmpty()) first = path;
            if (!tracks_.contains(path)) {
                tracks_[path] = track;
                tracks_[path].importBatch = batch;
                added.append(path);
            } else {
                unscanned_.remove(path);
                tracks_[path].mergeTags(track);
            }
            if (list != all && !lists_[list].contains(path)) lists_[list].append(path);
        }
        if (!added.isEmpty()) library = added + library;
        job->deleteLater();
        rebuildCategories();
        updateLabels();
        if (!first.isEmpty() && !loaded_) {
            playingView_ = View::Playlists;
            playingList_ = list;
            playTrack(first);
        }
        refreshLists();
        saveLibrary();
        if (failures) QMessageBox::warning(this,"导入音乐",QString("有 %1 个文件无法读取音频，已跳过。").arg(failures));
    });
    job->setFuture(QtConcurrent::run([paths]{
        QList<Track> result;
        for (const auto& path : paths) result.append(readTrack(QFileInfo(path).canonicalFilePath()));
        return result;
    }));
}

void MainWindow::importCover() {
    // Playback may advance while the file picker is open.
    const QString path = current_;
    if (path.isEmpty() || !cover_->image().isNull()) return;
    const auto file = QFileDialog::getOpenFileName(this,"导入封面 · " + tracks_.value(path).title,
        {}, "图片 (*.png *.jpg *.jpeg *.bmp)");
    if (file.isEmpty() || !tracks_.contains(path)) return;
    QImageReader reader(file);
    reader.setAutoTransform(true);
    auto image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(this,"导入封面","无法读取这张图片，请选择有效的 PNG、JPEG 或 BMP 图片。");
        return;
    }
    const int side = std::min(image.width(),image.height());
    if (image.width() != image.height())
        image = image.copy((image.width()-side)/2,(image.height()-side)/2,side,side);
    if (side > 1400) image = image.scaled(1400,1400,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    if (!saveTrackCover(path,image)) {
        QMessageBox::warning(this,"导入封面","封面保存失败，请检查曲库目录的写入权限和剩余空间。");
        return;
    }
    if (current_ == path) {
        cover_->setImage(image);
        stage_->setBackdrop(image);
    }
    songsView_->rememberCover(path,image);
    ++coverGeneration_;
    const auto album = tracks_.value(path).album;
    thumbnails_.remove(album.isEmpty() ? unknownAlbum : album);
    loadVisibleCovers();
}

void MainWindow::showTrack(const QString& path) {
    current_ = path;
    const bool present = !path.isEmpty();
    cover_->setImage(present ? readCover(path) : QImage{},present);
    songsView_->rememberCover(path,cover_->image());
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
    const auto artist = current_.isEmpty() ? QString("点击播放或拖入本地音乐") : trackInfo(t);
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
    // A natural track change must leave pending batch selections intact.
    if (songsView_->selectionMode() == QAbstractItemView::MultiSelection) {
        for (int i=0; i<songsView_->count(); ++i) {
            auto* item = songsView_->item(i);
            item->setData(Qt::UserRole+3,item->data(Qt::UserRole).toString()==current_);
        }
    } else refreshTracks(true);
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
    const auto queue = groups(playingView_).value(playingList_);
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
        const auto queue = groups(playingView_).value(playingList_);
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
        if (!dialog.artist.isEmpty()) tracks_[path].artist = dialog.artist;
        if (!dialog.album.isEmpty()) tracks_[path].album = dialog.album;
        rebuildCategories();
        updateLabels();
        refreshLists();
        saveLibrary();
    }
    if (resume && current_ == path) { player_.play(); tick(); }
}
