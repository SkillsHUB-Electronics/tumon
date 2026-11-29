#include "widgets.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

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

Header::Header() : title_(new QLabel("Tumon")), subtitle_(new QLabel) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(16, 10, 16, 10);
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
    setMinimumHeight(68);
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
    const QRectF pill((width() - text.width()) / 2 - 16, contrast ? (height() - text.height()) / 2 - 7 : height() - text.height() - 22,
                      text.width() + 32, text.height() + 14);
    if (!contrast) {
        p.setPen(CurrentTheme().border);
        p.setBrush(CurrentTheme().card);
        p.drawRoundedRect(pill, 14, 14);
    }
    p.setPen(palette().color(QPalette::Text));
    p.drawText(pill, Qt::AlignCenter | Qt::TextWordWrap, caption_);
}

}  // namespace tumon::ui
