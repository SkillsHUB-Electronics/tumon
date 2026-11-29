#include "theme.h"

#include <windows.h>

#include <QApplication>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOption>

#include "text_scale.h"

namespace tumon::ui {

namespace {

const Theme kLight{"#eef3fa", "#ffffff", "#d5e0ef", "#0b1f4b", "#5b667a", "#f2f7fe", "#ffffff", "#e2e4e9",
                   "#b8e2ff", "#2f86ea", "#1565d0", false};
const Theme kDark{"#14181e", "#1d232b", "#333d49", "#e6ebf2", "#9aa5b4", "#27303b", "#252c35", "#2a313b",
                  "#1f3a5c", "#1f6fd8", "#6fb1ff", true};

const Theme* g_theme = &kLight;

// Fusion, with a check box that can be seen on both the light and the dark cards.
class Style : public QProxyStyle {
public:
    Style() : QProxyStyle(QStyleFactory::create("Fusion")) {}

    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget) const override {
        if (element != PE_IndicatorCheckBox) {
            QProxyStyle::drawPrimitive(element, option, painter, widget);
            return;
        }
        const bool checked = option->state & State_On;
        const QRectF box = QRectF(option->rect).adjusted(1, 1, -1, -1);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(checked ? kAccent : g_theme->muted, 1.2));
        painter->setBrush(checked ? kAccent : g_theme->field);
        painter->drawRoundedRect(box, 3, 3);
        if (checked) {
            painter->setPen(QPen(Qt::white, 2));
            const QPointF points[3] = {{box.left() + box.width() * 0.22, box.top() + box.height() * 0.52},
                                       {box.left() + box.width() * 0.42, box.top() + box.height() * 0.72},
                                       {box.left() + box.width() * 0.78, box.top() + box.height() * 0.30}};
            painter->drawPolyline(points, 3);
        }
        if (option->state & State_HasFocus) {
            painter->setPen(QPen(g_theme->text, 1, Qt::DotLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(QRectF(option->rect).adjusted(0, 0, -1, -1));
        }
        painter->restore();
    }
};

const char* kSheet = R"(
    QWidget#page, QDialog { background: %page; }
    QFrame#card { background: %card; border: 1px solid %border; border-radius: 10px; }
    QLabel { background: transparent; }
    QLabel#title { font-weight: 700; }
    QLabel#heading { font-weight: 600; }
    QLabel#muted { color: %muted; }
    QLabel#number { background: %accent; color: white; border-radius: %numberradius; font-weight: 600; }
    QTabBar::tab { background: transparent; border: 2px solid transparent; border-radius: 8px; padding: 6px 20px;
                   margin-right: 6px; font-weight: 600; color: %text; }
    QTabBar::tab:hover { background: %hover; }
    QTabBar::tab:selected { background: %accent; color: white; }
    QTabBar::tab:focus { border: 2px dotted %text; }
    QPushButton { background: %field; border: 1px solid %border; border-radius: 8px; padding: 7px 14px; color: %text; }
    QPushButton:hover { background: %hover; }
    QPushButton:focus { border: 2px solid %focus; }
    QPushButton:disabled { background: %disabled; color: %muted; }
    QPushButton#primary { background: %accent; color: white; border: 2px solid %accent; font-weight: 600; }
    QPushButton#primary:hover { background: #0d5bc4; }
    QPushButton#primary:focus { border: 2px solid %text; }
    QPushButton#primary:disabled { background: %disabled; color: %muted; border-color: %disabled; }
    QComboBox, QLineEdit { background: %field; border: 1px solid %border; border-radius: 8px; padding: 6px 10px; color: %text; }
    QComboBox:focus, QLineEdit:focus { border: 2px solid %focus; }
    QComboBox::drop-down { border: none; width: 28px; }
    QComboBox::down-arrow { image: url(:/art/chevron.png); width: 12px; height: 8px; }
    QPlainTextEdit { background: transparent; border: 1px solid transparent; color: %text; }
    QPlainTextEdit:focus { border: 1px solid %focus; }
    QRadioButton#segment { background: %field; border: 1px solid %border; border-radius: 8px; padding: 7px 16px; spacing: 0; }
    QRadioButton#segment::indicator { width: 0px; height: 0px; border: none; image: none; }
    QRadioButton#segment:hover { background: %hover; }
    QRadioButton#segment:checked { background: %accent; color: white; font-weight: 600; }
    QRadioButton#segment:focus { border: 2px solid %text; }
)";

// Font sizes, following Windows' text size setting. They are written as style sheet rules because a font set on the
// application alone does not reach widgets that a style sheet draws.
QString FontSizes(const QApplication& app, double scale) {
    static const double base = app.font().pointSizeF();  // before this program changes anything
    auto points = [scale](double size) { return QString::number(size * scale, 'f', 1) + "pt"; };
    return QString("QWidget { font-size: %1; } QLabel#title { font-size: %2; } QLabel#heading { font-size: %3; }"
                   " QPushButton#primary { font-size: %4; }")
        .arg(points(base), points(18), points(11), points(13));
}

}  // namespace

bool HighContrast() {
    HIGHCONTRASTW contrast{sizeof(contrast)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

const Theme& CurrentTheme() { return *g_theme; }

const Theme& ApplyTheme(QApplication& app, const QString& choice) {
    QStyleHints* hints = app.styleHints();
    if (HighContrast()) {
        hints->unsetColorScheme();
        const double large = TextScale();
        const QString sizes = FontSizes(app, large);  // reads the starting font before anything changes
        app.setStyleSheet(QString());
        app.setStyle(QStyleFactory::create("windowsvista"));
        app.setPalette(QPalette());
        // In high contrast the system draws everything; only larger text needs rules, and they change sizes only.
        if (large > 1.0) app.setStyleSheet(sizes);
        g_theme = &kLight;
        return *g_theme;
    }
    // Also sets the title bar. "system" follows Windows.
    if (choice == "system") {
        hints->unsetColorScheme();
    } else {
        hints->setColorScheme(choice == "dark" ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    }
    const bool dark = choice == "dark" || (choice == "system" && hints->colorScheme() == Qt::ColorScheme::Dark);
    g_theme = dark ? &kDark : &kLight;
    const Theme& c = *g_theme;

    app.setStyle(new Style);
    QPalette palette;
    palette.setColor(QPalette::Window, c.page);
    palette.setColor(QPalette::Base, c.field);
    palette.setColor(QPalette::AlternateBase, c.card);
    palette.setColor(QPalette::Button, c.field);
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}) {
        palette.setColor(role, c.text);
    }
    palette.setColor(QPalette::ToolTipBase, c.card);
    palette.setColor(QPalette::PlaceholderText, c.muted);
    palette.setColor(QPalette::Highlight, kAccent);
    palette.setColor(QPalette::HighlightedText, Qt::white);
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        palette.setColor(QPalette::Disabled, role, c.muted);
    }
    app.setPalette(palette);

    QString sheet = QString::fromLatin1(kSheet);
    const std::pair<const char*, QColor> tokens[] = {{"%page", c.page},     {"%card", c.card},   {"%border", c.border},
                                                     {"%text", c.text},     {"%muted", c.muted}, {"%hover", c.hover},
                                                     {"%field", c.field},   {"%disabled", c.disabled},
                                                     {"%accent", kAccent}};
    for (const auto& token : tokens) sheet.replace(QLatin1String(token.first), token.second.name());
    sheet.replace("%focus", c.accentText.name());  // the accent is too faint as an outline on the dark cards
    const double scale = TextScale();
    sheet.prepend(FontSizes(app, scale));
    sheet.replace("%numberradius", QString::number(qRound(13 * scale)) + "px");
    app.setStyleSheet(sheet);
    return c;
}

}  // namespace tumon::ui
