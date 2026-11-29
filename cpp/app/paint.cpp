#include "paint.h"

#include <objidl.h>
#include <uxtheme.h>

#include <algorithm>
#include <string>

// GDI+ headers use unqualified min and max, which NOMINMAX takes away.
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#pragma comment(lib, "gdiplus")

namespace tumon::paint {

namespace {

constexpr Theme kLight{RGB(0xEE, 0xF3, 0xFA), RGB(0xFF, 0xFF, 0xFF), RGB(0xD5, 0xE0, 0xEF), RGB(0xE1, 0xE9, 0xF5),
                       RGB(0x0B, 0x1F, 0x4B), RGB(0x5B, 0x66, 0x7A), RGB(0x15, 0x65, 0xD0), RGB(0xE3, 0xEF, 0xFD),
                       RGB(0x15, 0x65, 0xD0), RGB(0xF2, 0xF7, 0xFE), RGB(0xFF, 0xFF, 0xFF), RGB(0xE2, 0xE4, 0xE9), false};
constexpr Theme kDark{RGB(0x14, 0x18, 0x1E), RGB(0x1D, 0x23, 0x2B), RGB(0x33, 0x3D, 0x49), RGB(0x0E, 0x11, 0x16),
                      RGB(0xE6, 0xEB, 0xF2), RGB(0x9A, 0xA5, 0xB4), RGB(0x1F, 0x6F, 0xD8), RGB(0x1F, 0x33, 0x50),
                      RGB(0x6F, 0xB1, 0xFF), RGB(0x27, 0x30, 0x3B), RGB(0x25, 0x2C, 0x35), RGB(0x2A, 0x31, 0x3B), true};

ULONG_PTR g_gdiplus = 0;

Gdiplus::Color Color(COLORREF c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

void RoundPath(Gdiplus::GraphicsPath& path, const RECT& area, int radius) {
    const int d = std::max(2, radius * 2);
    const int right = area.right - 1 - d;
    const int bottom = area.bottom - 1 - d;
    path.AddArc(area.left, area.top, d, d, 180, 90);
    path.AddArc(right, area.top, d, d, 270, 90);
    path.AddArc(right, bottom, d, d, 0, 90);
    path.AddArc(area.left, bottom, d, d, 90, 90);
    path.CloseFigure();
}

int Scale(int value, int dpi) { return MulDiv(value, dpi, 96); }

// Collects the drawing of one control off screen and shows it in one step, so a repaint (for example when the pointer
// moves over it) never shows the bare background first. If no buffer can be had, it draws straight to the screen.
class Buffer {
public:
    Buffer(HDC target, const RECT& area) {
        HDC memory = nullptr;
        paint_ = BeginBufferedPaint(target, &area, BPBF_COMPATIBLEBITMAP, nullptr, &memory);
        dc_ = paint_ ? memory : target;
    }
    ~Buffer() {
        if (paint_) EndBufferedPaint(paint_, TRUE);
    }
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    HDC dc() const { return dc_; }

private:
    HPAINTBUFFER paint_ = nullptr;
    HDC dc_ = nullptr;
};

}  // namespace

Theme theme = kLight;

void SetDark(bool dark) { theme = dark ? kDark : kLight; }

bool Startup() {
    BufferedPaintInit();
    Gdiplus::GdiplusStartupInput input;
    return Gdiplus::GdiplusStartup(&g_gdiplus, &input, nullptr) == Gdiplus::Ok;
}

void Shutdown() {
    if (g_gdiplus) Gdiplus::GdiplusShutdown(g_gdiplus);
    g_gdiplus = 0;
    BufferedPaintUnInit();
}

bool HighContrast() {
    HIGHCONTRASTW contrast{sizeof(contrast)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

void CreateFonts(Fonts& fonts, HFONT base, int dpi) {
    LOGFONTW font{};
    if (!base || !GetObjectW(base, sizeof(font), &font)) return;
    const Fonts old = fonts;
    auto make = [&](int tenths, LONG weight, const wchar_t* face) {
        LOGFONTW f = font;
        f.lfHeight = MulDiv(font.lfHeight, tenths, 10);
        f.lfWeight = weight;
        if (face) {
            wcscpy_s(f.lfFaceName, face);
            f.lfCharSet = DEFAULT_CHARSET;
        }
        return CreateFontIndirectW(&f);
    };
    fonts.title = make(17, FW_BOLD, nullptr);
    fonts.bold = make(11, FW_SEMIBOLD, nullptr);
    fonts.button = make(13, FW_SEMIBOLD, nullptr);
    fonts.icon = make(13, FW_NORMAL, L"Segoe Fluent Icons");
    fonts.iconLarge = make(17, FW_NORMAL, L"Segoe Fluent Icons");
    fonts.iconHuge = make(30, FW_NORMAL, L"Segoe Fluent Icons");
    UNREFERENCED_PARAMETER(dpi);
    for (HFONT f : {old.title, old.bold, old.button, old.icon, old.iconLarge, old.iconHuge}) {
        if (f) DeleteObject(f);
    }
}

void Fill(HDC dc, const RECT& area, COLORREF color) {
    const HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &area, brush);
    DeleteObject(brush);
}

void Rounded(HDC dc, const RECT& area, int radius, COLORREF fill, COLORREF border) {
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath path;
    RoundPath(path, area, radius);
    Gdiplus::SolidBrush brush(Color(fill));
    g.FillPath(&brush, &path);
    if (border != CLR_INVALID) {
        Gdiplus::Pen pen(Color(border), 1.0f);
        g.DrawPath(&pen, &path);
    }
}

void Card(HDC dc, const RECT& area, int dpi) {
    RECT shadow = area;
    OffsetRect(&shadow, 0, Scale(2, dpi));
    Rounded(dc, shadow, Scale(10, dpi), theme.shadow, CLR_INVALID);
    Rounded(dc, area, Scale(10, dpi), theme.card, theme.border);
}

void Wave(HDC dc, const RECT& area) {
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const float right = static_cast<float>(area.right);
    const float top = static_cast<float>(area.top);
    const float bottom = static_cast<float>(area.bottom);
    const float height = bottom - top;
    const float width = height * 4.2f;
    const float left = right - width;
    auto swell = [&](float rise, COLORREF from, COLORREF to, BYTE alpha) {
        Gdiplus::GraphicsPath path;
        path.AddBezier(left, bottom, left + width * 0.45f, bottom, left + width * 0.6f, top + height * rise, right,
                       top + height * (rise - 0.12f));
        path.AddLine(right, top + height * (rise - 0.12f), right, bottom);
        path.CloseFigure();
        Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(left, bottom), Gdiplus::PointF(right, top), Color(from, alpha),
                                           Color(to, alpha));
        g.FillPath(&brush, &path);
    };
    if (theme.dark) {
        swell(0.22f, RGB(0x1D, 0x2B, 0x40), RGB(0x1F, 0x4A, 0x7A), 190);
        swell(0.55f, RGB(0x1F, 0x3A, 0x5C), RGB(0x1F, 0x6F, 0xD8), 200);
    } else {
        swell(0.22f, RGB(0xD9, 0xF0, 0xFF), RGB(0x7C, 0xCB, 0xFF), 200);
        swell(0.55f, RGB(0x9A, 0xDB, 0xFF), RGB(0x1E, 0x7B, 0xEA), 230);
    }
}

void Dot(HDC dc, int x, int y, int radius, COLORREF color) {
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush brush(Color(color));
    g.FillEllipse(&brush, x - radius, y - radius, radius * 2, radius * 2);
}

void Text(HDC dc, const wchar_t* text, RECT area, HFONT font, COLORREF color, UINT format) {
    const HGDIOBJ old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &area, format);
    SelectObject(dc, old);
}

void Glyph(HDC dc, wchar_t glyph, const RECT& area, HFONT font, COLORREF color) {
    const wchar_t text[2] = {glyph, 0};
    Text(dc, text, area, font, color, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

void NumberCircle(HDC dc, const RECT& area, int number, HFONT font) {
    const bool contrast = HighContrast();
    const int size = std::min(area.right - area.left, area.bottom - area.top);
    const int x = area.left + size / 2;
    const int y = area.top + size / 2;
    Dot(dc, x, y, size / 2, contrast ? GetSysColor(COLOR_WINDOWTEXT) : theme.accent);
    const std::wstring text = std::to_wstring(number);
    RECT box{area.left, area.top, area.left + size, area.top + size};
    Text(dc, text.c_str(), box, font, contrast ? GetSysColor(COLOR_WINDOW) : kWhite, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

LRESULT Button(const NMCUSTOMDRAW& draw, wchar_t glyph, bool primary, const Fonts& fonts, int dpi) {
    if (draw.dwDrawStage != CDDS_PREPAINT || HighContrast()) return CDRF_DODEFAULT;
    const RECT area = draw.rc;
    const Buffer buffer(draw.hdc, area);
    const HDC dc = buffer.dc();
    const bool disabled = (draw.uItemState & CDIS_DISABLED) != 0;
    const bool pressed = (draw.uItemState & CDIS_SELECTED) != 0;
    const bool hot = (draw.uItemState & CDIS_HOT) != 0;
    const bool cues = (draw.uItemState & CDIS_SHOWKEYBOARDCUES) != 0;

    Fill(dc, area, theme.card);
    COLORREF fill;
    COLORREF ink;
    if (primary) {
        fill = disabled ? theme.disabled : pressed ? RGB(0x0F, 0x4F, 0xA8) : hot ? RGB(0x0D, 0x5B, 0xC4) : theme.accent;
        ink = disabled ? theme.text : kWhite;
        Rounded(dc, area, Scale(8, dpi), fill, CLR_INVALID);
    } else {
        fill = disabled ? theme.disabled : pressed ? theme.accentSoft : hot ? theme.hover : theme.field;
        ink = disabled ? theme.muted : theme.text;
        Rounded(dc, area, Scale(8, dpi), fill, theme.border);
    }

    wchar_t text[128] = L"";
    GetWindowTextW(draw.hdr.hwndFrom, text, 128);
    const HFONT font = primary ? fonts.button
                               : reinterpret_cast<HFONT>(SendMessageW(draw.hdr.hwndFrom, WM_GETFONT, 0, 0));
    const UINT prefix = cues ? 0 : DT_HIDEPREFIX;
    RECT measure{0, 0, area.right - area.left, 0};
    const HGDIOBJ old = SelectObject(dc, font);
    DrawTextW(dc, text, -1, &measure, DT_SINGLELINE | DT_CALCRECT);
    SelectObject(dc, old);
    const int icon = glyph ? Scale(primary ? 28 : 24, dpi) : 0;
    const int left = area.left + std::max(0L, (area.right - area.left - measure.right - icon) / 2);
    if (glyph) {
        RECT box{left, area.top, left + icon - Scale(6, dpi), area.bottom};
        Glyph(dc, glyph, box, primary ? fonts.iconLarge : fonts.icon, ink);
    }
    RECT label{left + icon, area.top, area.right, area.bottom};
    Text(dc, text, label, font, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | prefix);

    if ((draw.uItemState & CDIS_FOCUS) && cues) {
        RECT focus = area;
        InflateRect(&focus, -Scale(3, dpi), -Scale(3, dpi));
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, RGB(0xFF, 0xFF, 0xFF));
        DrawFocusRect(dc, &focus);
    }
    return CDRF_SKIPDEFAULT;
}

void Tabs(HWND tabs, HDC dc, const wchar_t* glyphs, const Fonts& fonts, int dpi) {
    const bool contrast = HighContrast();
    RECT client{};
    GetClientRect(tabs, &client);
    const Buffer buffer(dc, client);
    dc = buffer.dc();
    Fill(dc, client, contrast ? GetSysColor(COLOR_3DFACE) : theme.page);
    const int chosen = TabCtrl_GetCurSel(tabs);
    const bool focused = GetFocus() == tabs;
    const bool cues = (SendMessageW(tabs, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0;
    const int count = TabCtrl_GetItemCount(tabs);
    for (int i = 0; i < count; ++i) {
        RECT area{};
        TabCtrl_GetItemRect(tabs, i, &area);
        wchar_t text[64] = L"";
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = text;
        item.cchTextMax = 64;
        TabCtrl_GetItem(tabs, i, &item);
        RECT body = area;
        InflateRect(&body, -Scale(3, dpi), -Scale(1, dpi));
        COLORREF ink = contrast ? GetSysColor(COLOR_BTNTEXT) : theme.text;
        if (i == chosen) {
            if (contrast) {
                Fill(dc, body, GetSysColor(COLOR_HIGHLIGHT));
                ink = GetSysColor(COLOR_HIGHLIGHTTEXT);
            } else {
                Rounded(dc, body, Scale(8, dpi), theme.accent, CLR_INVALID);
                ink = kWhite;
            }
        }
        const HGDIOBJ old = SelectObject(dc, fonts.bold);
        RECT measure{0, 0, body.right - body.left, 0};
        DrawTextW(dc, text, -1, &measure, DT_SINGLELINE | DT_CALCRECT);
        SelectObject(dc, old);
        const int icon = Scale(24, dpi);
        const int left = body.left + std::max(0L, (body.right - body.left - measure.right - icon) / 2);
        RECT box{left, body.top, left + icon - Scale(6, dpi), body.bottom};
        Glyph(dc, glyphs[i], box, fonts.icon, ink);
        RECT label{left + icon, body.top, body.right, body.bottom};
        Text(dc, text, label, fonts.bold, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (focused && cues && i == TabCtrl_GetCurFocus(tabs)) {
            RECT focus = body;
            InflateRect(&focus, -Scale(3, dpi), -Scale(3, dpi));
            SetTextColor(dc, RGB(0, 0, 0));
            SetBkColor(dc, kWhite);
            DrawFocusRect(dc, &focus);
        }
    }
}

LRESULT CheckBox(const NMCUSTOMDRAW& draw, int dpi) {
    if (draw.dwDrawStage != CDDS_PREPAINT || HighContrast()) return CDRF_DODEFAULT;
    const HWND button = draw.hdr.hwndFrom;
    const RECT area = draw.rc;
    const Buffer buffer(draw.hdc, area);
    const HDC dc = buffer.dc();
    const bool checked = SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool cues = (draw.uItemState & CDIS_SHOWKEYBOARDCUES) != 0;
    Fill(dc, area, theme.card);
    const int size = Scale(14, dpi);
    const int top = area.top + (area.bottom - area.top - size) / 2;
    const RECT box{area.left, top, area.left + size, top + size};
    Rounded(dc, box, Scale(3, dpi), checked ? theme.accent : theme.field, checked ? theme.accent : theme.muted);
    if (checked) {
        Gdiplus::Graphics g(dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(Color(kWhite), static_cast<float>(Scale(2, dpi)));
        const Gdiplus::PointF points[3] = {{box.left + size * 0.22f, box.top + size * 0.52f},
                                           {box.left + size * 0.43f, box.top + size * 0.72f},
                                           {box.left + size * 0.78f, box.top + size * 0.30f}};
        g.DrawLines(&pen, points, 3);
    }
    wchar_t text[200] = L"";
    GetWindowTextW(button, text, 200);
    const HFONT font = reinterpret_cast<HFONT>(SendMessageW(button, WM_GETFONT, 0, 0));
    RECT label{box.right + Scale(6, dpi), area.top, area.right, area.bottom};
    Text(dc, text, label, font, theme.text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | (cues ? 0 : DT_HIDEPREFIX));
    if ((draw.uItemState & CDIS_FOCUS) && cues) {
        RECT focus = area;
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, kWhite);
        DrawFocusRect(dc, &focus);
    }
    return CDRF_SKIPDEFAULT;
}

LRESULT Segment(const NMCUSTOMDRAW& draw, const Fonts& fonts, int dpi) {
    if (draw.dwDrawStage != CDDS_PREPAINT || HighContrast()) return CDRF_DODEFAULT;
    const HWND button = draw.hdr.hwndFrom;
    RECT area = draw.rc;
    const Buffer buffer(draw.hdc, area);
    const HDC dc = buffer.dc();
    const bool chosen = SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool hot = (draw.uItemState & CDIS_HOT) != 0;
    const bool cues = (draw.uItemState & CDIS_SHOWKEYBOARDCUES) != 0;
    Fill(dc, area, theme.card);
    Rounded(dc, area, Scale(7, dpi), chosen ? theme.accent : hot ? theme.hover : theme.field,
            chosen ? theme.accent : theme.border);
    wchar_t text[64] = L"";
    GetWindowTextW(button, text, 64);
    Text(dc, text, area, chosen ? fonts.bold : reinterpret_cast<HFONT>(SendMessageW(button, WM_GETFONT, 0, 0)),
         chosen ? kWhite : theme.text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (cues ? 0 : DT_HIDEPREFIX));
    if ((draw.uItemState & CDIS_FOCUS) && cues) {
        InflateRect(&area, -Scale(3, dpi), -Scale(3, dpi));
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, kWhite);
        DrawFocusRect(dc, &area);
    }
    return CDRF_SKIPDEFAULT;
}

void Cover(HDC dc, const RECT& area, const uint8_t* bgra, int width, int height, int radius) {
    const int w = area.right - area.left;
    const int h = area.bottom - area.top;
    if (w <= 0 || h <= 0 || width <= 0 || height <= 0) return;
    // The part of the picture with the same shape as the area, from the middle.
    int sw = width;
    int sh = MulDiv(width, h, w);
    if (sh > height) {
        sh = height;
        sw = MulDiv(height, w, h);
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -sh;  // top row first, starting at the first wanted row
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    // The artwork's logo and words are centred a little above the middle (around row 315 of 720; a little lower leaves room for the caption under them): crop around that.
    const int row = std::max(0, std::min(height - sh, MulDiv(height, 336, 720) - sh / 2));
    const uint8_t* first = bgra + static_cast<size_t>(row) * width * 4;
    const int saved = SaveDC(dc);
    const HRGN round = CreateRoundRectRgn(area.left, area.top, area.right + 1, area.bottom + 1, radius * 2, radius * 2);
    SelectClipRgn(dc, round);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, area.left, area.top, w, h, (width - sw) / 2, 0, sw, sh, first, &info, DIB_RGB_COLORS, SRCCOPY);
    RestoreDC(dc, saved);
    DeleteObject(round);
}

}  // namespace tumon::paint
