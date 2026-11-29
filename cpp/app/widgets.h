// The parts of the window that paint themselves: the header and the preview, and icons from Windows' icon font.
#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QScrollArea>
#include <QWidget>

namespace tumon::ui {

// Segoe Fluent Icons (part of Windows 11); each was checked by drawing it.
inline constexpr char16_t kGlyphVideo = 0xE714;
inline constexpr char16_t kGlyphSettings = 0xE713;
inline constexpr char16_t kGlyphInfo = 0xE946;
inline constexpr char16_t kGlyphRefresh = 0xE72C;
inline constexpr char16_t kGlyphPlay = 0xE768;
inline constexpr char16_t kGlyphStop = 0xE71A;
inline constexpr char16_t kGlyphGuide = 0xE82D;
inline constexpr char16_t kGlyphCamera = 0xE722;
inline constexpr char16_t kGlyphMonitor = 0xE7F4;
inline constexpr char16_t kGlyphPower = 0xE7E8;
inline constexpr char16_t kGlyphEffects = 0xE790;
inline constexpr char16_t kGlyphPause = 0xE769;

// An icon in `normal`, and in `chosen` for the selected tab.
QIcon Glyph(char16_t code, const QColor& normal, const QColor& chosen);

// Text that can be reached with Tab and read. While it has the keyboard focus it has a dotted outline, in every theme
// and in high contrast.
class ReadableLabel : public QLabel {
public:
    ReadableLabel();

protected:
    void paintEvent(QPaintEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
};

// Holds the window's contents, for large text on a small screen. Scroll bars appear only when the window is smaller
// than the contents can be (QScrollArea by itself scrolls as soon as they are below their preferred size).
class FitScroll : public QScrollArea {
public:
    explicit FitScroll(QWidget* contents);

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void Fit();
};

class Header : public QWidget {
public:
    Header();
    QLabel* title() const { return title_; }
    QLabel* subtitle() const { return subtitle_; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QLabel* title_;
    QLabel* subtitle_;
};

// The picture being sent; without one, the camera's idle artwork with what is going on written under it. The caption
// is also the accessible name.
class Preview : public QWidget {
public:
    Preview();
    void SetPicture(const QImage& picture);
    void SetCaption(const QString& caption);
    // Presentation mode, while there is no live picture: marks where the small camera will be. corner and size as in
    // feeder/pip.h.
    void SetGuide(bool show, const QString& label, int corner, int size);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QImage art_;
    QImage live_;
    QString caption_;
    bool guide_ = false;
    QString guideLabel_;
    int guideCorner_ = 3;
    int guideSize_ = 1;
};

}  // namespace tumon::ui
