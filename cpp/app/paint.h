// The look of the app: cards, buttons, tabs and icons, painted with GDI and GDI+.
//
// Only the looks are changed. Every control stays a standard Windows control, so the keyboard and screen readers work
// as before. With high contrast on, nothing here is used for colours: Windows draws the controls itself.
#pragma once

#include <windows.h>

#include <commctrl.h>

#include <cstdint>

namespace tumon::paint {

// The colours of the chosen theme. SetDark switches between the two sets.
struct Theme {
    COLORREF page;        // behind the cards
    COLORREF card;        // cards and the header
    COLORREF border;      // card and button outline
    COLORREF shadow;      // under the cards
    COLORREF text;
    COLORREF muted;
    COLORREF accent;      // white text on it is above 4.5:1
    COLORREF accentSoft;  // a pressed button
    COLORREF accentText;  // icons in the accent colour on a card
    COLORREF hover;
    COLORREF field;       // lists and boxes
    COLORREF disabled;    // fill of a button that cannot be used
    bool dark;
};

extern Theme theme;
void SetDark(bool dark);
constexpr COLORREF kWhite = RGB(0xFF, 0xFF, 0xFF);

// Segoe Fluent Icons (part of Windows 11); each was checked by drawing it.
constexpr wchar_t kGlyphVideo = 0xE714;
constexpr wchar_t kGlyphSettings = 0xE713;
constexpr wchar_t kGlyphInfo = 0xE946;
constexpr wchar_t kGlyphRefresh = 0xE72C;
constexpr wchar_t kGlyphPlay = 0xE768;
constexpr wchar_t kGlyphStop = 0xE71A;
constexpr wchar_t kGlyphGuide = 0xE82D;
constexpr wchar_t kGlyphCamera = 0xE722;
constexpr wchar_t kGlyphMonitor = 0xE7F4;
constexpr wchar_t kGlyphPower = 0xE7E8;

struct Fonts {
    HFONT title = nullptr;   // the app's name
    HFONT bold = nullptr;    // headings
    HFONT button = nullptr;  // the main button
    HFONT icon = nullptr;
    HFONT iconLarge = nullptr;
    HFONT iconHuge = nullptr;  // beside the source list
};

bool Startup();
void Shutdown();
bool HighContrast();

// (Re)creates the fonts from the dialog's font and the screen scale.
void CreateFonts(Fonts& fonts, HFONT base, int dpi);

void Fill(HDC dc, const RECT& area, COLORREF color);
void Rounded(HDC dc, const RECT& area, int radius, COLORREF fill, COLORREF border);
void Card(HDC dc, const RECT& area, int dpi);
void Wave(HDC dc, const RECT& area);  // the decoration at the right of the header
void Dot(HDC dc, int x, int y, int radius, COLORREF color);
void NumberCircle(HDC dc, const RECT& area, int number, HFONT font);
void Text(HDC dc, const wchar_t* text, RECT area, HFONT font, COLORREF color, UINT format);
void Glyph(HDC dc, wchar_t glyph, const RECT& area, HFONT font, COLORREF color);

// A push button, painted from NM_CUSTOMDRAW. `glyph` 0 means text only.
LRESULT Button(const NMCUSTOMDRAW& draw, wchar_t glyph, bool primary, const Fonts& fonts, int dpi);

// The whole tab control: each tab with its icon, the chosen one filled.
void Tabs(HWND tabs, HDC dc, const wchar_t* glyphs, const Fonts& fonts, int dpi);

// A check box painted from NM_CUSTOMDRAW. Used in the dark theme, where Windows would write dark text.
LRESULT CheckBox(const NMCUSTOMDRAW& draw, int dpi);

// One choice of a row of radio buttons, painted as part of a segmented control.
LRESULT Segment(const NMCUSTOMDRAW& draw, const Fonts& fonts, int dpi);

// Draws a top-down BGRA picture so that it covers `area` (cropped, never stretched), with rounded corners.
void Cover(HDC dc, const RECT& area, const uint8_t* bgra, int width, int height, int radius);

}  // namespace tumon::paint
