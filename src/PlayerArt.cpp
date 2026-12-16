#include "PlayerArt.h"

#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <QGuiApplication>
#include <qt_windows.h>
#include <dwmapi.h>

bool applyTitleBarTheme(QWidget& window) {
    if (QGuiApplication::platformName() != "windows") return false;
    const HWND hwnd = reinterpret_cast<HWND>(window.winId());
    // The bundled MinGW headers predate the Windows 11 DWM attribute names.
    constexpr DWORD darkMode = 20, borderColor = 34, captionColor = 35, textColor = 36;
    const BOOL dark = TRUE;
    const COLORREF background = RGB(36,13,22), foreground = RGB(255,241,243);
    DwmSetWindowAttribute(hwnd,darkMode,&dark,sizeof(dark));
    const auto caption = DwmSetWindowAttribute(hwnd,captionColor,&background,sizeof(background));
    const auto border = DwmSetWindowAttribute(hwnd,borderColor,&background,sizeof(background));
    const auto text = DwmSetWindowAttribute(hwnd,textColor,&foreground,sizeof(foreground));
    return SUCCEEDED(caption) && SUCCEEDED(border) && SUCCEEDED(text);
}
#endif

QIcon symbol(Glyph glyph, QColor color, qreal rotation) {
    QPixmap pixmap(96, 96);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(4, 4);
    if (rotation) {
        p.translate(12,12);
        p.rotate(rotation);
        p.translate(-12,-12);
    }
    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&](double x, double y, double a, double b) { p.drawLine(QLineF(x,y,a,b)); };
    auto triangle = [&] {
        p.setBrush(color);
        p.drawPolygon(QPolygonF{{7,4.8},{18.5,12},{7,19.2}});
    };
    switch (glyph) {
    case Glyph::Wave:
        p.setPen(QPen(color, 2.6, Qt::SolidLine, Qt::RoundCap));
        line(3,10,3,14); line(7.5,6,7.5,18); line(12,2,12,22);
        line(16.5,8,16.5,16); line(21,5,21,19);
        break;
    case Glyph::Plus: line(5,12,19,12); line(12,5,12,19); break;
    case Glyph::Library:
        line(4,4,4,20); line(9,4,9,20); line(14,5,20,19); break;
    case Glyph::Album:
        p.drawEllipse(QPointF(12,12),9.5,9.5);
        p.drawEllipse(QPointF(12,12),2.5,2.5);
        p.drawArc(QRectF(5.5,5.5,13,13),100*16,65*16);
        break;
    case Glyph::Author:
        p.drawEllipse(QPointF(12,7),4,4);
        p.drawArc(QRectF(4,14,16,13),0,180*16);
        break;
    case Glyph::List:
    case Glyph::Add:
        line(3,5,20,5); line(3,11,14,11); line(3,17,10,17);
        if (glyph == Glyph::Add) { line(13,17,21,17); line(17,13,17,21); }
        else { line(19,10,19,18); p.setBrush(color); p.drawEllipse(QPointF(16.5,18.5),2.5,2); }
        break;
    case Glyph::Music:
        p.setBrush(color);
        line(9,17,9,6); line(9,6,20,3.5); line(20,3.5,20,15);
        p.drawEllipse(QPointF(6,17.5),3,2.5); p.drawEllipse(QPointF(17,15),3,2.5); break;
    case Glyph::Mic:
        p.drawRoundedRect(QRectF(8.5,2,7,13),3.5,3.5);
        p.drawArc(QRectF(5,4,14,14),180*16,180*16);
        line(12,18,12,22); line(9,22,15,22); break;
    case Glyph::Prev:
    case Glyph::Next:
        if (glyph == Glyph::Prev) { p.translate(24,0); p.scale(-1,1); }
        line(19,5,19,19); p.translate(-2,0); triangle(); break;
    case Glyph::Back:
    case Glyph::Forward: {
        p.save();
        if (glyph == Glyph::Forward) { p.translate(24,0); p.scale(-1,1); }
        p.drawArc(QRectF(3,4,18,18),145*16, -298*16);
        line(4.5,3,4.5,8.3); line(4.5,8.3,9.5,8.3);
        p.restore();
        QFont font("Segoe UI");
        font.setPixelSize(8); font.setBold(true); p.setFont(font);
        p.drawText(QRectF(4,5,16,16),Qt::AlignCenter,"10"); break;
    }
    case Glyph::Play: triangle(); break;
    case Glyph::Pause:
        p.setBrush(color); p.setPen(Qt::NoPen);
        for (int x : {5,14}) p.drawRoundedRect(QRectF(x,4,5,16),1.4,1.4);
        break;
    case Glyph::Left:
    case Glyph::Right:
        if (glyph == Glyph::Left) { p.translate(24,0); p.scale(-1,1); }
        line(9,6,15,12); line(15,12,9,18); break;
    case Glyph::Volume:
    case Glyph::Mute:
        p.drawPolygon(QPolygonF{{2,9},{6,9},{11,5},{11,19},{6,15},{2,15}});
        if (glyph == Glyph::Volume) {
            for (int r : {5,9}) p.drawArc(QRectF(11-r,12-r,2*r,2*r),-45*16,90*16);
        } else { line(16,10,21,15); line(16,15,21,10); }
        break;
    case Glyph::More:
        p.setBrush(color); for (int x : {5,12,19}) p.drawEllipse(QPointF(x,12),0.7,0.7);
        break;
    }
    p.end();
    QIcon icon(pixmap);
    icon.addPixmap(pixmap, QIcon::Active);
    return icon;
}

void ScaledArt::setWidthTransition(qreal progress, int widthChange) {
    progress_ = progress;
    widthChange_ = widthChange;
    update();
}

qreal ScaledArt::fittedWidth(qreal limit) const {
    // Interpolate the two fitted sizes so reaching the height limit mid-slide
    // does not abruptly stop the zoom.
    const qreal initial = width() - qRound(progress_*widthChange_);
    const qreal from = std::min(initial,limit);
    const qreal to = std::min(initial+widthChange_,limit);
    return std::min(qreal(width()),from + (to-from)*progress_);
}

Cover::Cover(QWidget* parent) : ScaledArt(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(18);
    placeholder_ = new QLabel("暂无歌曲封面",this);
    placeholder_->setStyleSheet("color:#edbcc6; font-size:18px; letter-spacing:2px;");
    import_ = new QPushButton(symbol(Glyph::Plus)," 导入封面",this);
    import_->setObjectName("importCover");
    import_->setAccessibleName("导入封面");
    import_->setToolTip("选择一张图片作为这首歌的封面");
    import_->setCursor(Qt::PointingHandCursor);
    import_->setFixedSize(128,38);
    import_->setStyleSheet(R"(
        QPushButton { color:#fff1f3; background:rgba(255,174,192,32);
                      border:1px solid rgba(255,196,209,105); border-radius:19px; font-size:14px; }
        QPushButton:hover { background:#923549; }
        QPushButton:pressed { background:#742338; }
    )");
    layout->addStretch();
    layout->addWidget(placeholder_,0,Qt::AlignHCenter);
    layout->addWidget(import_,0,Qt::AlignHCenter);
    layout->addStretch();
    setImage({},false);
}

void Cover::setImage(const QImage& image, bool hasSong) {
    art_ = image;
    placeholder_->setVisible(art_.isNull());
    import_->setVisible(hasSong && art_.isNull());
    setAccessibleName(art_.isNull() ? "暂无歌曲封面" : "歌曲封面");
    update();
}

void Cover::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const qreal s = fittedWidth(height()) - 32;
    if (s <= 0) return;
    QRectF box((width()-s)/2., (height()-s)/2., s, s);
    if (art_.isNull()) {
        QPen border(QColor(255, 186, 199, 154), 1.6, Qt::DashLine, Qt::RoundCap);
        border.setDashPattern({6, 5});
        p.setPen(border);
        p.setBrush(QColor(255, 209, 216, 9));
        p.drawRoundedRect(box, 18, 18);
        return;
    }
    p.setPen(Qt::NoPen);
    for (int i = 14; i > 0; --i) {
        p.setBrush(QColor(20,0,10, 2 + (14-i)/2));
        p.drawRoundedRect(box.adjusted(-i,6-i,i,6+i),18+i,18+i);
    }
    QPainterPath mask;
    mask.addRoundedRect(box, 18, 18);
    p.setClipPath(mask);
    int crop = std::min(art_.width(), art_.height());
    p.drawImage(box, art_, QRectF((art_.width()-crop)/2., (art_.height()-crop)/2., crop, crop));
    p.setClipping(false);
    p.setBrush(Qt::NoBrush);
    p.setPen(QColor(255,228,232,42));
    p.drawPath(mask);
}

void Stage::setBackdrop(const QImage& image) {
    backdrop_ = image.isNull() ? QImage{} :
        image.scaled(900,900,Qt::KeepAspectRatioByExpanding,Qt::SmoothTransformation);
    update();
}

void Stage::paintEvent(QPaintEvent*) {
    QPainter p(this);
    QLinearGradient bg(0,0,width(),height());
    bg.setColorAt(0,"#691120"); bg.setColorAt(.56,"#4c0b18"); bg.setColorAt(1,"#290811");
    p.fillRect(rect(),bg);
    if (backdrop_.isNull()) return;
    p.setOpacity(.048);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const int side = qMax(width(),height()) * 1.25;
    p.drawImage(QRectF((width()-side)*.5,(height()-side)*.45,side,side),backdrop_);
}

void Headphones::sample(const MusicPlayer::Levels& next) {
    // Scale after normalization so loud passages keep their dynamics.
    constexpr float visualGain = 2.f;
    bool changed = false;
    auto follow = [&](float& last, float amplitude) {
        const float target = visualGain * std::min(1.f, std::sqrt(amplitude * 2.3f));
        float v = last + (target - last) * (target > last ? .72f : .22f);
        if (v < .003f * visualGain) v = 0;
        changed |= last != v;
        last = v;
    };
    for (size_t i = 0; i < levels_.left.size(); ++i) {
        follow(levels_.left[i], next.left[i]);
        follow(levels_.right[i], next.right[i]);
    }
    if (changed) update();
}

void Headphones::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal scale = fittedWidth(height()*328./252.) / 328.;
    p.translate(width()/2.,height()/2.);
    p.scale(scale,scale);
    p.translate(-164,-126);

    const QColor ivory("#ffe9e5");
    const QColor rose("#ff8797");
    // Each cup and half of the headband follow their own stereo channel.
    for (int side : {0,1}) {
        p.save();
        if (side) { p.translate(328,0); p.scale(-1,1); }
        const auto& level = side ? levels_.right : levels_.left;
        const float peak = *std::max_element(level.begin(),level.end());
        auto stroke = [&](const QColor& color, double width) {
            p.setPen(QPen(color,width,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        };
        QPainterPath arch;
        QPainterPath ripple;
        for (int i=0; i<=96; ++i) {
            const double t = i / 96.;
            const double angle = t * 1.57079633;
            const double a = level[std::min(i/3,31)] * std::sin(3.14159265*t);
            auto point = [&](double r) {
                return QPointF(164 - (105+r)*std::sin(angle), 132 - (106+r)*std::cos(angle));
            };
            if (!i) { arch.moveTo(point(0)); ripple.moveTo(point(4)); }
            else {
                arch.lineTo(point(peak * 2 * std::sin(3.14159265*t)));
                ripple.lineTo(point(4 + a * (8 + 5*std::cos(i*.67))));
            }
        }
        stroke(QColor(255,162,168,190),1.5); p.drawPath(ripple);
        stroke(ivory,3); p.drawPath(arch);
        p.translate(-peak*4,0);
        QPainterPath cup;
        cup.moveTo(78,119);
        cup.cubicTo(46,115,25,144,28,176);
        cup.cubicTo(30,209,53,231,86,226);
        cup.cubicTo(103,224,91,119,78,119);
        cup.closeSubpath();
        QPainterPath contour;
        for (int i=0; i<=124; ++i) {
            auto point = cup.pointAtPercent(i/124.);
            const auto delta = point - QPointF(61,172);
            const float k = level[(i/2)%32] * (.09 + .12 * std::pow(std::sin(i*.36),2));
            point += delta * k;
            if (i==0) contour.moveTo(point); else contour.lineTo(point);
        }
        contour.closeSubpath();
        stroke(QColor(255,176,181,180),1.4);
        p.setBrush(QColor(255,186,190,95));
        p.drawPath(contour);
        stroke(ivory,2.5);
        p.setBrush(QColor("#480d1b"));
        p.drawPath(cup);
        QPainterPath seam;
        seam.moveTo(68,120); seam.cubicTo(57,133,68,220,79,226);
        stroke(QColor(255,220,218,158),1.5); p.drawPath(seam);
        p.restore();
    }

    p.setPen(QPen(rose,2.5,Qt::SolidLine,Qt::RoundCap));
    for (int i=-11; i<=11; ++i) {
        const auto& level = i<0 ? levels_.left : levels_.right;
        const double n = std::abs(i);
        const double h = (1.0 + (1.-n/12.) * level[int(n)*2] * 35.);
        p.drawLine(QLineF(164+i*4.8,162-h,164+i*4.8,162+h));
    }
}
