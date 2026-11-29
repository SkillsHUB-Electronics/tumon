#include "widgets.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLayout>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

#include "../src/feeder/pip.h"
#include "theme.h"

namespace tumon::ui {

QIcon Glyph(char16_t code, const QColor& normal, const QColor& chosen) {
    QIcon icon;
    const struct {
        QColor color;
        QIcon::State state;
    } states[] = {{normal, QIcon::Off}, {chosen, QIcon::On}};
    for (const auto& s : states) {
        QPixmap map(64, 64);
        map.fill(Qt::transparent);
        QPainter p(&map);
        p.setRenderHint(QPainter::TextAntialiasing);
        QFont font("Segoe Fluent Icons");
        font.setPixelSize(54);
        p.setFont(font);
        p.setPen(s.color);
        p.drawText(map.rect(), Qt::AlignCenter, QString(QChar(code)));
        p.end();
        icon.addPixmap(map, QIcon::Normal, s.state);
    }
    return icon;
}

ReadableLabel::ReadableLabel() {
    setWordWrap(true);
    setTextFormat(Qt::PlainText);
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    setFocusPolicy(Qt::TabFocus);  // after the line above, which would also take focus from a mouse click
    setContentsMargins(4, 2, 4, 2);  // room for the outline
}

void ReadableLabel::paintEvent(QPaintEvent* event) {
    QLabel::paintEvent(event);
    if (!hasFocus()) return;
    QPainter p(this);
    p.setPen(QPen(palette().color(QPalette::WindowText), 2, Qt::DotLine));
    p.drawRect(rect().adjusted(1, 1, -1, -1));
}

void ReadableLabel::focusInEvent(QFocusEvent* event) {
    QLabel::focusInEvent(event);
    update();
}

void ReadableLabel::focusOutEvent(QFocusEvent* event) {
    QLabel::focusOutEvent(event);
    update();
}

FitScroll::FitScroll(QWidget* contents) {
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::NoFocus);  // not a Tab stop; it follows the focused control by itself
    setWidget(contents);
    contents->installEventFilter(this);
}

void FitScroll::Fit() {
    QWidget* contents = widget();
    if (!contents || !contents->layout()) return;
    const QSize least = contents->minimumSizeHint();
    const int width = qMax(viewport()->width(), least.width());
    int height = least.height();
    if (contents->layout()->hasHeightForWidth()) height = qMax(height, contents->layout()->minimumHeightForWidth(width));
    contents->resize(width, qMax(viewport()->height(), height));
}

void FitScroll::resizeEvent(QResizeEvent* event) {
    QScrollArea::resizeEvent(event);
    Fit();
}

bool FitScroll::eventFilter(QObject* watched, QEvent* event) {
    const bool result = QScrollArea::eventFilter(watched, event);
    if (watched == widget() && event->type() == QEvent::LayoutRequest) Fit();
    return result;
}

Header::Header() : title_(new QLabel("Tumon")), subtitle_(new QLabel) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(16, 12, 16, 12);  // 68 high with the logo
    row->setSpacing(10);
    auto* logo = new QLabel;
    QPixmap picture = QPixmap(":/art/logo.png").scaled(88, 88, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    picture.setDevicePixelRatio(2);
    logo->setPixmap(picture);
    auto* texts = new QVBoxLayout;
    texts->setSpacing(0);
    title_->setObjectName("title");
    subtitle_->setObjectName("muted");
    texts->addWidget(title_);
    texts->addWidget(subtitle_);
    row->addWidget(logo);
    row->addLayout(texts);
    row->addStretch(1);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void Header::paintEvent(QPaintEvent*) {
    if (HighContrast()) return;
    const Theme& theme = CurrentTheme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), theme.card);
    const qreal right = width(), bottom = height(), wide = height() * 4.2, left = right - wide;
    const struct {
        qreal rise;
        QColor color;
    } swells[] = {{0.30, theme.waveSoft}, {0.62, theme.waveStrong}};
    for (const auto& s : swells) {
        QPainterPath path(QPointF(left, bottom));
        path.cubicTo(left + wide * 0.45, bottom, left + wide * 0.6, bottom * s.rise, right, bottom * (s.rise - 0.12));
        path.lineTo(right, bottom);
        p.fillPath(path, s.color);
    }
}

Preview::Preview() : art_(":/art/idle.png") {
    setMinimumSize(320, 150);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void Preview::SetPicture(const QImage& picture) {
    if (picture.isNull() && live_.isNull()) return;
    live_ = picture;
    update();
}

void Preview::SetCaption(const QString& caption) {
    if (caption == caption_) return;
    caption_ = caption;
    setAccessibleName(caption);
    update();
}

void Preview::SetGuide(bool show, const QString& label, int corner, int size) {
    guide_ = show;
    guideLabel_ = label;
    guideCorner_ = corner;
    guideSize_ = size;
    update();
}

void Preview::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath round;
    round.addRoundedRect(rect(), 8, 8);
    p.setClipPath(round);
    if (!live_.isNull()) {
        p.fillRect(rect(), Qt::black);
        const QSizeF size = QSizeF(live_.size()).scaled(this->size(), Qt::KeepAspectRatio);
        p.drawImage(QRectF(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size), live_);
        return;
    }
    const bool contrast = HighContrast();
    if (!contrast && !art_.isNull() && width() > 0 && height() > 0) {
        // Cover the area, cropping around the artwork's logo and words (centred near row 336 of 720).
        qreal sw = art_.width(), sh = sw * height() / width();
        if (sh > art_.height()) {
            sh = art_.height();
            sw = sh * width() / height();
        }
        const qreal top = qBound(0.0, art_.height() * 336.0 / 720 - sh / 2, art_.height() - sh);
        p.drawImage(QRectF(rect()), art_, QRectF((art_.width() - sw) / 2, top, sw, sh));
    }
    const QRectF space(16, 0, width() - 32, height());
    const QSizeF text = QFontMetricsF(font()).boundingRect(space, Qt::TextWordWrap | Qt::AlignHCenter, caption_).size();
    // Under the artwork, or above it when the mark for the small camera is at the bottom.
    const qreal under = guide_ && guideCorner_ >= static_cast<int>(Corner::BottomLeft) ? 10 : height() - text.height() - 22;
    const QRectF pill((width() - text.width()) / 2 - 16, contrast ? (height() - text.height()) / 2 - 7 : under,
                      text.width() + 32, text.height() + 14);
    if (!contrast) {
        p.setPen(CurrentTheme().border);
        p.setBrush(CurrentTheme().card);
        p.drawRoundedRect(pill, 14, 14);
    }
    p.setPen(palette().color(QPalette::Text));
    p.drawText(pill, Qt::AlignCenter | Qt::TextWordWrap, caption_);

    if (!guide_) return;
    // The 16:9 picture that will be sent, centred in the area, and the camera's place in it (a 16:9 camera assumed).
    QSizeF sent = QSizeF(16, 9).scaled(this->size(), Qt::KeepAspectRatio);
    const QPointF origin((width() - sent.width()) / 2, (height() - sent.height()) / 2);
    const InsetRect r = PlaceInset(1280, 720, 1280, 720, static_cast<Corner>(guideCorner_), static_cast<InsetSize>(guideSize_));
    const qreal scale = sent.width() / 1280;
    const QRectF box(origin.x() + r.x * scale, origin.y() + r.y * scale, r.width * scale, r.height * scale);
    p.setPen(QPen(Qt::white, 3));
    p.setBrush(QColor(0x15, 0x65, 0xD0, 220));
    p.drawRect(box);
    p.setPen(Qt::white);
    p.drawText(box, Qt::AlignCenter, guideLabel_);
}

}  // namespace tumon::ui
