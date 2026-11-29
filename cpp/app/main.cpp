// Tumon: the app. Choose a camera, press Start, and Tumon Camera shows it to TeamTalk and other apps.
//
// One window made of standard Windows controls (so screen readers understand it): a header, the tabs (Video, Guide,
// Settings, About), the source and the main button, the chosen tab's page and the status. Also a notification-area icon and the feeder engine on
// its own thread. Options: --tray starts hidden in the notification area.
#include <windows.h>

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <ole2.h>  // the UI Automation headers need COM, which WIN32_LEAN_AND_MEAN leaves out
#include <UIAutomation.h>

#include <mfapi.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../src/feeder/camera_feeder.h"
#include "../src/feeder/rtsp_source.h"
#include "../src/feeder/rtsp_url.h"
#include "../src/feeder/screen_capture.h"
#include "../src/source/idle_loader.h"
#include "../src/source/yuy2_scaler.h"
#include "paint.h"
#include "resource.h"
#include "settings.h"
#include "strings.h"

#pragma comment(lib, "comctl32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "uiautomationcore")
#pragma comment(lib, "oleaut32")

namespace {

constexpr UINT WM_APP_STATUS = WM_APP + 1;  // lParam: FeederStatus* (owned by the receiver)
constexpr UINT WM_APP_TRAY = WM_APP + 2;
constexpr UINT WM_APP_PREVIEW = WM_APP + 3;         // a new preview picture is ready
constexpr UINT WM_APP_PREVIEW_UPDATE = WM_APP + 4;  // the window was shown, hidden or minimized
constexpr UINT WM_APP_RESTYLE = WM_APP + 5;         // the screen scale changed
constexpr UINT kTrayId = 1;
constexpr wchar_t kInstanceMutex[] = L"Local\\TumonApp";

UINT g_showMessage = 0;     // a second start asks the first one to show its window
UINT g_taskbarCreated = 0;  // the taskbar restarted: add the icon again

// One entry of the source list.
struct Source {
    tumon::SourceKind kind = tumon::SourceKind::Camera;
    std::wstring label;   // shown in the list
    std::wstring device;  // screens: the device name to remember
    HMONITOR monitor = nullptr;
    HWND window = nullptr;
};

namespace paint = tumon::paint;

constexpr int kPages = 4;
constexpr int kSettingsTab = 2;
constexpr int kPageIds[kPages] = {IDD_PAGE_VIDEO, IDD_PAGE_GUIDE, IDD_PAGE_SETTINGS, IDD_PAGE_ABOUT};
constexpr wchar_t kTabGlyphs[kPages] = {paint::kGlyphVideo, paint::kGlyphGuide, paint::kGlyphSettings, paint::kGlyphInfo};

// Where the cards are, in dialog units (see tumon.rc).
constexpr RECT kHeaderArea{0, 0, 460, 32};
constexpr RECT kSourceCard{8, 57, 452, 100};
constexpr RECT kStatusCard{8, 258, 452, 290};
constexpr int kPageLeft = 8;
constexpr int kPageTop = 104;
// The design size (see tumon.rc). A larger window gives the extra room to the preview and the text boxes.
constexpr SIZE kDesign{460, 294};
constexpr SIZE kPageDesign{444, 150};

// How a control follows the window's size: the share of the extra width and height that moves it (x, y) and that
// stretches it (w, h). `area` is its place at the design size, in dialog units.
struct Anchor {
    int id;
    RECT area;  // left, top, right, bottom
    float x, w, y, h;
};

constexpr Anchor kMainAnchors[] = {
    {IDC_STATUS_LABEL, {28, 269, 110, 278}, 0, 0, 1, 0},
};

constexpr Anchor kPageAnchors[] = {
    // Video
    {IDC_SHOWPREVIEW, {344, 5, 436, 16}, 1, 0, 0, 0},
    {IDC_PREVIEW, {6, 19, 438, 144}, 0, 1, 0, 1},
    // Guide
    {IDC_TIPS_LABEL, {268, 7, 434, 25}, 0, 1, 0, 0},
    {IDC_TIPS, {268, 27, 434, 121}, 0, 1, 0, 1},
    {IDC_TROUBLE, {268, 125, 434, 141}, 0, 1, 1, 0},
    // Settings
    {IDC_EXIT, {10, 124, 100, 141}, 0, 0, 1, 0},
    // About: the three buttons share the extra width
    {IDC_ABOUT, {10, 18, 438, 120}, 0, 1, 0, 1},
    {IDC_RELEASES, {10, 125, 148, 142}, 0, 1.0f / 3, 1, 0},
    {IDC_PRIVACY, {155, 125, 293, 142}, 1.0f / 3, 1.0f / 3, 1, 0},
    {IDC_NOTICES, {300, 125, 438, 142}, 2.0f / 3, 1.0f / 3, 1, 0},
};

struct App {
    HWND pages[kPages] = {};
    int tab = 0;
    paint::Fonts fonts;
    HBRUSH cardBrush = nullptr;
    HBRUSH fieldBrush = nullptr;
    std::vector<uint8_t> art;  // the idle artwork, BGRA
    // The artwork already scaled to the preview's size: scaling it again on every repaint is slow in a large window.
    HBITMAP scaledArt = nullptr;
    SIZE scaledSize{};
    COLORREF scaledBack = 0;
    int artWidth = 0;
    int artHeight = 0;
    HICON headerIcon = nullptr;
    std::vector<Source> sources;
    tumon::SourceKind sendingKind = tumon::SourceKind::Camera;
    HWND window = nullptr;
    tumon::Settings settings;
    const tumon::Strings* text = &tumon::kEnglish;
    tumon::CameraFeeder feeder;
    tumon::FeederState shownState = tumon::FeederState::Stopped;
    tumon::FeederStatus lastStatus;
    bool installed = true;
    bool sending = false;
    bool startHidden = false;
};

App g_app;

// The newest preview picture, shared between the feeder thread (writes) and the window (draws).
struct Preview {
    std::mutex lock;
    std::vector<uint8_t> bgra;
    int width = 0;  // size of the preview control in pixels
    int height = 0;
    bool has = false;      // bgra holds a picture
    bool wanted = false;   // preview turned on and visible
    bool pending = false;  // a WM_APP_PREVIEW is on its way
    ULONGLONG lastTick = 0;
};

Preview g_preview;

// A control of the main window or of one of its pages.
HWND Item(int id) {
    if (HWND item = GetDlgItem(g_app.window, id)) return item;
    for (HWND page : g_app.pages) {
        if (HWND item = page ? GetDlgItem(page, id) : nullptr) return item;
    }
    return nullptr;
}

void SetItemText(int id, const wchar_t* text) { SetWindowTextW(Item(id), text); }

int Dpi() { return static_cast<int>(GetDpiForWindow(g_app.window)); }
int Px(int value) { return MulDiv(value, Dpi(), 96); }

// A rectangle given in dialog units, in pixels of the main window (or of a page, which uses the same font).
RECT Units(RECT area) {
    MapDialogRect(g_app.window, &area);
    return area;
}

// How much bigger than the design size the window's inside is now, in pixels.
SIZE Extra() {
    RECT client{};
    GetClientRect(g_app.window, &client);
    const RECT design = Units(RECT{0, 0, kDesign.cx, kDesign.cy});
    return SIZE{client.right > design.right ? client.right - design.right : 0,
                client.bottom > design.bottom ? client.bottom - design.bottom : 0};
}

// A card of the main window, grown with the window. `down` moves it with the bottom edge instead of keeping it.
RECT Grown(RECT units, bool down) {
    RECT area = Units(units);
    const SIZE extra = Extra();
    area.right += extra.cx;
    if (down) OffsetRect(&area, 0, extra.cy);
    return area;
}

void Place(const Anchor& anchor, SIZE extra) {
    const HWND item = Item(anchor.id);
    if (!item) return;
    const RECT at = Units(anchor.area);
    SetWindowPos(item, nullptr, at.left + static_cast<int>(anchor.x * extra.cx), at.top + static_cast<int>(anchor.y * extra.cy),
                 at.right - at.left + static_cast<int>(anchor.w * extra.cx),
                 at.bottom - at.top + static_cast<int>(anchor.h * extra.cy), SWP_NOZORDER | SWP_NOACTIVATE);
}

// The preview is looked at only when its tab is the open one and the window can be seen.
bool PreviewWanted() {
    return g_app.sending && g_app.settings.showPreview && g_app.tab == 0 && IsWindowVisible(g_app.window) &&
           !IsIconic(g_app.window);
}

// Feeder thread: shrink the picture to the control's size, at most about 15 times a second.
void OnPicture(HWND window, const uint8_t* yuy2, int width, int height, int stride) {
    std::lock_guard<std::mutex> hold(g_preview.lock);
    const ULONGLONG now = GetTickCount64();
    if (!g_preview.wanted || g_preview.width <= 0 || g_preview.height <= 0 || now - g_preview.lastTick < 60) return;
    g_preview.lastTick = now;
    g_preview.bgra.resize(static_cast<size_t>(g_preview.width) * g_preview.height * 4);
    if (!tumon::FitYuy2ToBgra(yuy2, width, height, stride, g_preview.bgra.data(), g_preview.width, g_preview.height)) return;
    g_preview.has = true;
    if (!g_preview.pending) g_preview.pending = PostMessageW(window, WM_APP_PREVIEW, 0, 0) != FALSE;
}

const tumon::Strings* ChooseLanguage(const std::wstring& setting) {
    if (setting == L"id") return &tumon::kIndonesian;
    if (setting == L"en") return &tumon::kEnglish;
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_INDONESIAN ? &tumon::kIndonesian : &tumon::kEnglish;
}

// Screen readers do not announce a changed text box by themselves: raise a UI Automation notification.
void Announce(HWND window, const std::wstring& message) {
    IRawElementProviderSimple* provider = nullptr;
    if (FAILED(UiaHostProviderFromHwnd(window, &provider)) || !provider) return;
    BSTR text = SysAllocString(message.c_str());
    BSTR id = SysAllocString(L"TumonStatus");
    UiaRaiseNotificationEvent(provider, NotificationKind_ActionCompleted, NotificationProcessing_ImportantMostRecent, text, id);
    SysFreeString(text);
    SysFreeString(id);
    provider->Release();
}

std::wstring DescribeStatus() {
    const tumon::Strings& t = *g_app.text;
    if (!g_app.installed) return t.statusNotInstalled;
    const tumon::FeederStatus& s = g_app.lastStatus;
    wchar_t buffer[600];
    const bool camera = g_app.sendingKind == tumon::SourceKind::Camera;
    const bool network = g_app.sendingKind == tumon::SourceKind::Network;
    switch (g_app.sending ? s.state : tumon::FeederState::Stopped) {
        case tumon::FeederState::Waiting:
            // A network camera that is wanted (preview or a viewer) but has no picture yet is connecting.
            if (network && PreviewWanted()) return t.statusConnecting;
            return camera || network ? t.statusWaiting : t.statusWaitingScreen;
        case tumon::FeederState::Streaming: {
            if (s.minimized) return t.statusMinimized;
            if (s.consumers <= 0) {  // on only for the preview
                swprintf_s(buffer, t.statusPreviewOnly, s.camera.c_str(), s.width, s.height);
                return buffer;
            }
            swprintf_s(buffer, t.statusStreaming, s.camera.c_str(), s.width, s.height);
            std::wstring out = buffer;
            if (s.picturesPerSecond > 0) {
                swprintf_s(buffer, t.statusRate, s.picturesPerSecond);
                out += buffer;
            }
            return out;
        }
        case tumon::FeederState::CameraProblem:
            if (network) return t.statusNetworkProblem;
            swprintf_s(buffer, camera ? t.statusProblem : t.statusCaptureProblem, static_cast<unsigned>(s.error));
            return buffer;
        case tumon::FeederState::CameraMissing: return camera ? t.statusMissing : t.statusWindowGone;
        case tumon::FeederState::AlreadyRunning: return t.statusAlreadyRunning;
        case tumon::FeederState::Stopped: break;
    }
    if (ComboBox_GetCount(Item(IDC_CAMERA)) == 0) return t.statusNoCamera;
    return t.statusStopped;
}

// The Tumon icon at the size Windows wants for small (tray, title bar) or large (Alt+Tab) use.
HICON AppIcon(bool large) {
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_TUMON), IMAGE_ICON,
                                         GetSystemMetrics(large ? SM_CXICON : SM_CXSMICON),
                                         GetSystemMetrics(large ? SM_CYICON : SM_CYSMICON), LR_SHARED));
}

// ------------------------------------------------------------------------------------------ tray icon

NOTIFYICONDATAW TrayData() {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = g_app.window;
    data.uID = kTrayId;
    return data;
}

void TrayAdd() {
    NOTIFYICONDATAW data = TrayData();
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = WM_APP_TRAY;
    data.hIcon = AppIcon(false);
    wcscpy_s(data.szTip, L"Tumon");
    Shell_NotifyIconW(NIM_ADD, &data);
    data.uVersion = NOTIFYICON_VERSION_4;  // keyboard users get NIN_KEYSELECT and WM_CONTEXTMENU
    Shell_NotifyIconW(NIM_SETVERSION, &data);
}

void TrayTip(const std::wstring& tip) {
    NOTIFYICONDATAW data = TrayData();
    data.uFlags = NIF_TIP | NIF_SHOWTIP;
    wcsncpy_s(data.szTip, (L"Tumon: " + tip).c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayBalloon(const wchar_t* title, const wchar_t* body) {
    NOTIFYICONDATAW data = TrayData();
    data.uFlags = NIF_INFO;
    wcsncpy_s(data.szInfoTitle, title, _TRUNCATE);
    wcsncpy_s(data.szInfo, body, _TRUNCATE);
    data.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayRemove() {
    NOTIFYICONDATAW data = TrayData();
    Shell_NotifyIconW(NIM_DELETE, &data);
}

// ------------------------------------------------------------------------------------------ preview

// What the preview area says when there is no picture; also its accessible name.
std::wstring PreviewText() {
    const tumon::Strings& t = *g_app.text;
    if (!g_app.settings.showPreview) return t.previewOff;
    if (!g_app.sending) return t.previewStopped;
    if (g_app.lastStatus.state != tumon::FeederState::Streaming) return t.previewWaiting;
    wchar_t buffer[600];
    swprintf_s(buffer, t.previewShowing, g_app.lastStatus.camera.c_str());
    return buffer;
}

// Decides whether the camera is wanted for the preview and refreshes the preview area.
void UpdatePreview() {
    const HWND window = g_app.window;
    const bool wanted = PreviewWanted();
    const HWND picture = Item(IDC_PREVIEW);
    if (!window || !picture) return;
    {
        RECT area{};
        GetClientRect(picture, &area);
        std::lock_guard<std::mutex> hold(g_preview.lock);
        g_preview.width = area.right;
        g_preview.height = area.bottom;
        g_preview.wanted = wanted;
        // Never leave an old picture up once the camera is closed.
        if (!wanted || g_app.lastStatus.state != tumon::FeederState::Streaming) g_preview.has = false;
    }
    g_app.feeder.SetPreview(wanted);

    const std::wstring text = PreviewText();
    wchar_t current[600] = L"";
    GetWindowTextW(picture, current, 600);
    if (text != current) SetWindowTextW(picture, text.c_str());
    InvalidateRect(picture, nullptr, FALSE);
}

// The idle artwork at the preview's size, scaled once and then copied.
void DrawArt(HDC dc, int width, int height) {
    const HDC memory = CreateCompatibleDC(dc);
    const bool stale = !g_app.scaledArt || g_app.scaledSize.cx != width || g_app.scaledSize.cy != height ||
                       g_app.scaledBack != paint::theme.card;
    if (stale) {
        if (g_app.scaledArt) DeleteObject(g_app.scaledArt);
        g_app.scaledArt = CreateCompatibleBitmap(dc, width, height);
        g_app.scaledSize = SIZE{width, height};
        g_app.scaledBack = paint::theme.card;
    }
    const HGDIOBJ old = SelectObject(memory, g_app.scaledArt);
    if (stale) {
        const RECT area{0, 0, width, height};
        paint::Fill(memory, area, paint::theme.card);
        paint::Cover(memory, area, g_app.art.data(), g_app.artWidth, g_app.artHeight, Px(8));
    }
    BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteDC(memory);
}

void DrawPreview(const DRAWITEMSTRUCT& item) {
    const int width = item.rcItem.right - item.rcItem.left;
    const int height = item.rcItem.bottom - item.rcItem.top;
    {
        std::lock_guard<std::mutex> hold(g_preview.lock);
        if (g_preview.has && width == g_preview.width && height == g_preview.height) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(info.bmiHeader);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;  // top row first
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            SetDIBitsToDevice(item.hDC, 0, 0, width, height, 0, 0, 0, height, g_preview.bgra.data(), &info, DIB_RGB_COLORS);
            return;
        }
    }
    const std::wstring text = PreviewText();
    const HFONT font = reinterpret_cast<HFONT>(SendMessageW(g_app.window, WM_GETFONT, 0, 0));
    RECT area = item.rcItem;
    RECT measure{0, 0, width - Px(48), 0};
    const HGDIOBJ old = SelectObject(item.hDC, font);
    DrawTextW(item.hDC, text.c_str(), -1, &measure, DT_WORDBREAK | DT_CENTER | DT_CALCRECT);
    SelectObject(item.hDC, old);

    if (paint::HighContrast() || g_app.art.empty()) {
        // Plain system colours, so it stays readable.
        FillRect(item.hDC, &area, GetSysColorBrush(COLOR_WINDOW));
        FrameRect(item.hDC, &area, GetSysColorBrush(COLOR_GRAYTEXT));
        RECT place{Px(8), (height - measure.bottom) / 2, width - Px(8), height};
        paint::Text(item.hDC, text.c_str(), place, font, GetSysColor(COLOR_WINDOWTEXT), DT_WORDBREAK | DT_CENTER);
        return;
    }
    // The camera's idle artwork, with what is going on written near the bottom.
    DrawArt(item.hDC, width, height);
    RECT pill{(width - measure.right) / 2 - Px(14), height - measure.bottom - Px(22), (width + measure.right) / 2 + Px(14),
              height - Px(8)};
    paint::Rounded(item.hDC, pill, Px(12), paint::theme.card, paint::theme.border);
    RECT place{pill.left + Px(14), pill.top + Px(7), pill.right - Px(14), pill.bottom};
    paint::Text(item.hDC, text.c_str(), place, font, paint::theme.text, DT_WORDBREAK | DT_CENTER);
}

// ------------------------------------------------------------------------------------------ window

// One or two words for the state, shown after "Status:" (never colour alone).
const wchar_t* StateWord() {
    const tumon::Strings& t = *g_app.text;
    if (!g_app.installed) return t.stateProblem;
    if (!g_app.sending) return t.stateStopped;
    switch (g_app.lastStatus.state) {
        case tumon::FeederState::Waiting: return t.stateReady;
        case tumon::FeederState::Streaming: return g_app.lastStatus.consumers > 0 ? t.stateSending : t.statePreview;
        case tumon::FeederState::Stopped: return t.stateStopped;
        default: return t.stateProblem;
    }
}

// The dot only repeats what the word next to it says.
COLORREF StateColor() {
    const wchar_t* word = StateWord();
    const tumon::Strings& t = *g_app.text;
    if (word == t.stateSending) return RGB(0x1F, 0x9D, 0x55);
    if (word == t.stateReady || word == t.statePreview) return RGB(0xD9, 0x8A, 0x0B);
    if (word == t.stateProblem) return RGB(0xD1, 0x34, 0x38);
    return RGB(0x9A, 0xA4, 0xB4);
}

void ShowStateWord() {
    const std::wstring text = std::wstring(g_app.text->statusLabel) + L" " + StateWord();
    wchar_t current[128] = L"";
    GetWindowTextW(Item(IDC_STATUS_LABEL), current, 128);
    if (text != current) SetItemText(IDC_STATUS_LABEL, text.c_str());
    RECT card = Grown(kStatusCard, true);
    card.right = Units(RECT{0, 0, 26, 0}).right;
    InvalidateRect(g_app.window, &card, TRUE);
}

// Puts the status text in the middle of its card, whether it takes one line or two.
void CenterStatus() {
    const HWND box = Item(IDC_STATUS);
    const HDC dc = GetDC(box);
    const HGDIOBJ old = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(box, WM_GETFONT, 0, 0)));
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, old);
    ReleaseDC(box, dc);
    RECT column = Units(RECT{114, 0, 446, 0});
    column.right += Extra().cx;
    const RECT card = Grown(kStatusCard, true);
    SetWindowPos(box, nullptr, column.left, card.top, column.right - column.left, metrics.tmHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    const int lines = static_cast<int>(SendMessageW(box, EM_GETLINECOUNT, 0, 0));
    const int height = (lines >= 2 ? 2 : 1) * metrics.tmHeight;
    SetWindowPos(box, nullptr, column.left, (card.top + card.bottom - height) / 2, column.right - column.left, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(g_app.window, &card, TRUE);
}

// Shows a message in the status box and has screen readers say it.
void SayStatus(const std::wstring& message) {
    ShowStateWord();
    SetItemText(IDC_STATUS, message.c_str());
    CenterStatus();
    Announce(g_app.window, message);
}

void ShowStatus(bool announce) {
    const std::wstring status = DescribeStatus();
    ShowStateWord();
    SetItemText(IDC_STATUS, status.c_str());
    CenterStatus();
    TrayTip(status);
    if (announce) Announce(g_app.window, status);
}

// The source card: the list with the network camera's button under it, both of one width and height, and Refresh and
// Start as tall as the two together. Worked out from the list's real height, which Windows decides.
void LayoutSource() {
    const HWND combo = Item(IDC_CAMERA);
    SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Px(24));
    RECT list{};
    GetWindowRect(combo, &list);
    const int height = list.bottom - list.top;
    const int gap = Px(5);
    const int total = height * 2 + gap;
    const RECT card = Units(kSourceCard);
    const int top = (card.top + card.bottom - total) / 2;
    auto move = [](HWND item, const RECT& column, int y, int h) {
        SetWindowPos(item, nullptr, column.left, y, column.right - column.left, h, SWP_NOZORDER | SWP_NOACTIVATE);
    };
    const LONG wider = Extra().cx;  // the list takes the extra width; Refresh and Start move right
    RECT middle = Units(RECT{76, 0, 290, 0});
    middle.right += wider;
    RECT refresh = Units(RECT{296, 0, 374, 0});
    RECT start = Units(RECT{380, 0, 446, 0});
    OffsetRect(&refresh, wider, 0);
    OffsetRect(&start, wider, 0);
    SetWindowPos(combo, nullptr, middle.left, top, middle.right - middle.left, Px(300), SWP_NOZORDER | SWP_NOACTIVATE);
    move(Item(IDC_VIDEO_NETWORK), middle, top + height + gap, height);
    move(Item(IDC_REFRESH), refresh, top, total);
    move(Item(IDC_STARTSTOP), start, top, total);
}

// Puts everything in its place for the window's size.
void Relayout() {
    const SIZE extra = Extra();
    RECT tabs = Units(RECT{8, 35, 452, 54});
    SetWindowPos(Item(IDC_TABS), nullptr, tabs.left, tabs.top, tabs.right - tabs.left + extra.cx, tabs.bottom - tabs.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    LayoutSource();
    const RECT page = Units(RECT{0, 0, kPageDesign.cx, kPageDesign.cy});
    for (HWND handle : g_app.pages) {
        SetWindowPos(handle, nullptr, 0, 0, page.right + extra.cx, page.bottom + extra.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    for (const Anchor& anchor : kMainAnchors) Place(anchor, extra);
    for (const Anchor& anchor : kPageAnchors) Place(anchor, extra);
    CenterStatus();
    RedrawWindow(g_app.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    UpdatePreview();
}

// The network camera's button is always there, and usable only when that camera is the chosen source.
void UpdateNetworkButtons() {
    const int index = ComboBox_GetCurSel(Item(IDC_CAMERA));
    const bool network = index >= 0 && static_cast<size_t>(index) < g_app.sources.size() &&
                         g_app.sources[index].kind == tumon::SourceKind::Network;
    const HWND button = Item(IDC_VIDEO_NETWORK);
    // A disabled button must not keep the keyboard focus.
    if (!network && GetFocus() == button) SetFocus(Item(IDC_CAMERA));
    ShowWindow(button, tumon::RtspSource::Supported() ? SW_SHOW : SW_HIDE);
    EnableWindow(button, network);
    InvalidateRect(button, nullptr, TRUE);
}

void UpdateButtons() {
    SetItemText(IDC_STARTSTOP, g_app.sending ? g_app.text->stop : g_app.text->start);
    const bool canStart = g_app.installed && ComboBox_GetCount(Item(IDC_CAMERA)) > 0;
    EnableWindow(Item(IDC_STARTSTOP), g_app.sending || canStart);
    InvalidateRect(Item(IDC_STARTSTOP), nullptr, TRUE);
}

void ShowTab(int tab) {
    if (tab < 0 || tab >= kPages) return;
    // Never leave the keyboard focus on a page that is about to be hidden.
    const HWND focus = GetFocus();
    if (focus && tab != g_app.tab && IsChild(g_app.pages[g_app.tab], focus)) {
        SendMessageW(g_app.window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(Item(IDC_TABS)), TRUE);
    }
    g_app.tab = tab;
    TabCtrl_SetCurSel(Item(IDC_TABS), tab);
    // Swap the pages without drawing in between (the old one gone, the new one not yet there), then draw once.
    constexpr UINT kQuiet = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
    SetWindowPos(g_app.pages[tab], nullptr, 0, 0, 0, 0, kQuiet | SWP_SHOWWINDOW);
    for (int i = 0; i < kPages; ++i) {
        if (i != tab) SetWindowPos(g_app.pages[i], nullptr, 0, 0, 0, 0, kQuiet | SWP_HIDEWINDOW);
    }
    RECT area{};
    GetWindowRect(g_app.pages[tab], &area);
    MapWindowPoints(HWND_DESKTOP, g_app.window, reinterpret_cast<POINT*>(&area), 2);
    RedrawWindow(g_app.window, &area, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    InvalidateRect(Item(IDC_TABS), nullptr, FALSE);
    UpdatePreview();
}

// Fonts, icon and tab size. Called again when the window moves to a screen with another scale.
void ApplyHeaderStyle() {
    const HWND window = g_app.window;
    const HFONT base = reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0));
    paint::CreateFonts(g_app.fonts, base, Dpi());
    SendMessageW(Item(IDC_TITLE), WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fonts.title), TRUE);
    for (int id : {IDC_CAMERA_LABEL, IDC_STATUS_LABEL, IDC_PREVIEW_LABEL, IDC_GROUP_GENERAL, IDC_GROUP_BACKGROUND,
                   IDC_ABOUT_LABEL, IDC_TIPS_LABEL, IDC_STEP_LABEL1, IDC_STEP_LABEL1 + 1, IDC_STEP_LABEL1 + 2,
                   IDC_STEP_LABEL1 + 3}) {
        SendMessageW(Item(id), WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fonts.bold), TRUE);
    }

    const HWND tabs = Item(IDC_TABS);
    const RECT tab = Units(RECT{0, 0, 80, 18});
    TabCtrl_SetItemSize(tabs, tab.right, tab.bottom);
    InvalidateRect(tabs, nullptr, TRUE);

    const int size = Px(32);
    const HICON icon = static_cast<HICON>(
        LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_TUMON), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
    if (icon) {
        SendMessageW(Item(IDC_HEADER_ICON), STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);
        if (g_app.headerIcon) DestroyIcon(g_app.headerIcon);
        g_app.headerIcon = icon;
    }
}

// The header's decoration, at its right end.
RECT WaveArea() {
    RECT client{};
    GetClientRect(g_app.window, &client);
    RECT wave = Units(kHeaderArea);
    wave.right = client.right;
    wave.top = wave.bottom / 5;
    return wave;
}

// Paints what lies behind the controls of the main window.
void PaintMain(HDC dc) {
    RECT client{};
    GetClientRect(g_app.window, &client);
    if (paint::HighContrast()) {
        FillRect(dc, &client, GetSysColorBrush(COLOR_3DFACE));
        return;
    }
    paint::Fill(dc, client, paint::theme.page);
    RECT header = Units(kHeaderArea);
    header.right = client.right;
    paint::Fill(dc, header, paint::theme.card);
    paint::Wave(dc, WaveArea());
    const RECT source = Grown(kSourceCard, false);
    paint::Card(dc, source, Dpi());
    paint::Glyph(dc, paint::kGlyphCamera, Units(RECT{10, 61, 72, 84}), g_app.fonts.iconHuge, paint::theme.accentText);
    const RECT status = Grown(kStatusCard, true);
    paint::Card(dc, status, Dpi());
    const RECT dot = Units(RECT{19, 274, 0, 0});
    paint::Dot(dc, dot.left, dot.top + Extra().cy, Px(6), StateColor());
}

// The cards behind the controls of one page.
void PaintPage(HWND page, HDC dc) {
    RECT client{};
    GetClientRect(page, &client);
    if (paint::HighContrast()) {
        FillRect(dc, &client, GetSysColorBrush(COLOR_3DFACE));
        return;
    }
    paint::Fill(dc, client, paint::theme.page);
    RECT card = client;
    card.bottom -= Px(3);
    paint::Card(dc, card, Dpi());
    if (page == g_app.pages[0]) {
        paint::Glyph(dc, paint::kGlyphMonitor, Units(RECT{5, 3, 21, 18}), g_app.fonts.icon, paint::theme.accentText);
    } else if (page == g_app.pages[1]) {
        for (int i = 0; i < 4; ++i) {
            const RECT at = Units(RECT{10, 7 + i * 35, 26, 23 + i * 35});
            paint::NumberCircle(dc, at, i + 1, g_app.fonts.bold);
        }
        RECT line = Units(RECT{257, 8, 258, 141});
        line.right = line.left + Px(1);
        line.bottom += Extra().cy;
        paint::Fill(dc, line, paint::theme.border);
    } else if (page == g_app.pages[kSettingsTab]) {
        RECT line = Units(RECT{10, 41, 434, 42});
        line.bottom = line.top + Px(1);
        line.right += Extra().cx;
        paint::Fill(dc, line, paint::theme.border);
    }
}

// The card's colour behind text and check boxes; lists and their drop-down use the field colour.
HBRUSH ControlColor(HDC dc, HWND control, UINT message) {
    if (paint::HighContrast()) return nullptr;
    const int id = control ? GetDlgCtrlID(control) : 0;
    const bool field = message == WM_CTLCOLORLISTBOX;
    SetBkColor(dc, field ? paint::theme.field : paint::theme.card);
    SetTextColor(dc, id == IDC_SUBTITLE || id == IDC_CLOSE_NOTE ? paint::theme.muted : paint::theme.text);
    return field ? g_app.fieldBrush : g_app.cardBrush;
}

bool WindowsUsesDarkApps() {
    DWORD light = 1;
    DWORD size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                 RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

void DarkTitleBar(HWND window) {
    const BOOL dark = paint::theme.dark && !paint::HighContrast();
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
}

// Lists and scroll bars have no documented dark setting: these are the theme names Windows' own programs use. If a
// later Windows drops them, those parts only look light again.
void DarkControl(HWND control, const wchar_t* darkTheme) {
    SetWindowTheme(control, paint::theme.dark && !paint::HighContrast() ? darkTheme : nullptr, nullptr);
}

// Reads the chosen theme and paints everything again.
void ApplyTheme() {
    const std::wstring& choice = g_app.settings.theme;
    paint::SetDark(choice == L"dark" || (choice == L"system" && WindowsUsesDarkApps()));
    if (g_app.cardBrush) DeleteObject(g_app.cardBrush);
    if (g_app.fieldBrush) DeleteObject(g_app.fieldBrush);
    g_app.cardBrush = CreateSolidBrush(paint::theme.card);
    g_app.fieldBrush = CreateSolidBrush(paint::theme.field);
    DarkTitleBar(g_app.window);
    for (int id : {IDC_CAMERA, IDC_LANG}) DarkControl(Item(id), L"DarkMode_CFD");
    for (int id : {IDC_STATUS, IDC_ABOUT, IDC_TIPS}) DarkControl(Item(id), L"DarkMode_Explorer");
    RedrawWindow(g_app.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

// The buttons the app paints itself, and their icons.
LRESULT PaintButton(const NMCUSTOMDRAW& draw) {
    switch (draw.hdr.idFrom) {
        case IDC_STARTSTOP:
            return paint::Button(draw, g_app.sending ? paint::kGlyphStop : paint::kGlyphPlay, true, g_app.fonts, Dpi());
        case IDC_REFRESH: return paint::Button(draw, paint::kGlyphRefresh, false, g_app.fonts, Dpi());
        case IDC_VIDEO_NETWORK: return paint::Button(draw, paint::kGlyphSettings, false, g_app.fonts, Dpi());
        case IDC_EXIT: return paint::Button(draw, paint::kGlyphPower, false, g_app.fonts, Dpi());
        case IDC_TROUBLE:
        case IDC_RELEASES:
        case IDC_PRIVACY:
        case IDC_NOTICES: return paint::Button(draw, 0, false, g_app.fonts, Dpi());
        case IDC_THEME_LIGHT:
        case IDC_THEME_DARK:
        case IDC_THEME_SYSTEM: return paint::Segment(draw, g_app.fonts, Dpi());
        case IDC_SHOWPREVIEW:
        case IDC_AUTOSTART:
        case IDC_RUNATLOGIN: return paint::theme.dark ? paint::CheckBox(draw, Dpi()) : CDRF_DODEFAULT;
    }
    return CDRF_DODEFAULT;
}

LRESULT CALLBACK TabsProc(HWND tabs, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
    switch (message) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            const HDC dc = BeginPaint(tabs, &ps);
            paint::Tabs(tabs, dc, kTabGlyphs, g_app.fonts, Dpi());
            EndPaint(tabs, &ps);
            return 0;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_UPDATEUISTATE:
            InvalidateRect(tabs, nullptr, FALSE);
            break;
    }
    return DefSubclassProc(tabs, message, wParam, lParam);
}

void ApplyTexts() {
    const tumon::Strings& t = *g_app.text;
    SetItemText(IDC_TITLE, L"Tumon");
    SetItemText(IDC_SUBTITLE, t.subtitle);
    SetItemText(IDC_CAMERA_LABEL, t.cameraLabel);
    SetItemText(IDC_REFRESH, t.refresh);
    SetItemText(IDC_EXIT, t.exitButton);

    const HWND tabs = Item(IDC_TABS);
    const wchar_t* names[kPages] = {t.tabVideo, t.tabGuide, t.tabSettings, t.tabAbout};
    for (int i = 0; i < kPages; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t*>(names[i]);
        if (i < TabCtrl_GetItemCount(tabs)) TabCtrl_SetItem(tabs, i, &item);
        else TabCtrl_InsertItem(tabs, i, &item);
    }
    InvalidateRect(tabs, nullptr, TRUE);

    SetItemText(IDC_PREVIEW_LABEL, t.previewLabel);
    SetItemText(IDC_SHOWPREVIEW, t.showPreview);
    for (int i = 0; i < 4; ++i) {
        wchar_t step[40];
        swprintf_s(step, t.stepLabel, i + 1);
        SetItemText(IDC_STEP_LABEL1 + i, step);
        SetItemText(IDC_STEP1 + i, t.steps[i]);
    }
    SetItemText(IDC_TIPS_LABEL, t.tipsLabel);
    SetItemText(IDC_TIPS, t.tips);
    SetItemText(IDC_TROUBLE, t.troubleButton);
    SetItemText(IDC_THEME_LABEL, t.themeLabel);
    SetItemText(IDC_THEME_LIGHT, t.themeLight);
    SetItemText(IDC_THEME_DARK, t.themeDark);
    SetItemText(IDC_THEME_SYSTEM, t.themeSystem);
    SetItemText(IDC_VIDEO_NETWORK, t.networkButton);

    SetItemText(IDC_GROUP_GENERAL, t.groupGeneral);
    SetItemText(IDC_LANG_LABEL, t.languageLabel);
    SetItemText(IDC_GROUP_BACKGROUND, t.groupBackground);
    SetItemText(IDC_AUTOSTART, t.autoStart);
    SetItemText(IDC_RUNATLOGIN, t.runAtLogin);
    SetItemText(IDC_CLOSE_NOTE, t.closeNote);

    wchar_t version[600];
    swprintf_s(version, t.aboutText, TUMON_VERSION_STRING);
    std::wstring about = version;
    if (tumon::RtspSource::Supported()) about += std::wstring(L"\r\n") + t.aboutFfmpeg;
    about += std::wstring(L"\r\n\r\n") + t.aboutKeys;
    SetItemText(IDC_ABOUT_LABEL, t.aboutLabel);
    SetItemText(IDC_ABOUT, about.c_str());
    SetItemText(IDC_RELEASES, t.releasesButton);
    SetItemText(IDC_PRIVACY, t.privacyButton);
    SetItemText(IDC_NOTICES, t.noticesButton);

    HWND language = Item(IDC_LANG);
    ComboBox_ResetContent(language);
    ComboBox_AddString(language, t.languageAuto);
    ComboBox_AddString(language, L"English");
    ComboBox_AddString(language, L"Bahasa Indonesia");
    ComboBox_SetCurSel(language, g_app.settings.language == L"en" ? 1 : g_app.settings.language == L"id" ? 2 : 0);
    UpdateNetworkButtons();
    UpdateButtons();
    ShowStatus(false);
    UpdatePreview();
}

// The chosen entry of the source list, or nullptr.
const Source* SelectedSource() {
    HWND combo = Item(IDC_CAMERA);
    const int index = ComboBox_GetCurSel(combo);
    if (index < 0 || static_cast<size_t>(index) >= g_app.sources.size()) return nullptr;
    return &g_app.sources[index];
}

void RememberSource(const Source& source) {
    if (source.kind == tumon::SourceKind::Window) return;  // windows are not remembered
    g_app.settings.useNetwork = source.kind == tumon::SourceKind::Network;
    if (source.kind == tumon::SourceKind::Network) {
        // nothing else to remember: the address is set in its own dialog
    } else if (source.kind == tumon::SourceKind::Camera) {
        g_app.settings.camera = source.label;
        g_app.settings.screen.clear();
    } else {
        g_app.settings.screen = source.device;
    }
    tumon::SaveSettings(g_app.settings);
}

// Cameras first, then screens, then the windows that are open now.
void RefreshSources() {
    g_app.installed = tumon::IsTumonCameraInstalled();
    const tumon::Strings& t = *g_app.text;
    const Source* current = SelectedSource();
    const HWND keepWindow = current ? current->window : nullptr;

    std::vector<Source> sources;
    int selected = -1;
    for (const std::wstring& name : tumon::ListSourceCameras()) {
        if (!g_app.settings.useNetwork && g_app.settings.screen.empty() && name == g_app.settings.camera) {
            selected = static_cast<int>(sources.size());
        }
        sources.push_back({tumon::SourceKind::Camera, name, L"", nullptr, nullptr});
    }
    // Keep showing a saved camera that is unplugged right now: the feeder waits for it.
    if (selected < 0 && !g_app.settings.useNetwork && g_app.settings.screen.empty() && !g_app.settings.camera.empty()) {
        selected = static_cast<int>(sources.size());
        sources.push_back({tumon::SourceKind::Camera, g_app.settings.camera, L"", nullptr, nullptr});
    }
    if (tumon::RtspSource::Supported()) {
        if (g_app.settings.useNetwork) selected = static_cast<int>(sources.size());
        sources.push_back({tumon::SourceKind::Network, t.sourceNetwork, L"", nullptr, nullptr});
    }
    int number = 0;
    for (const tumon::ScreenInfo& screen : tumon::ListScreens()) {
        wchar_t label[100];
        swprintf_s(label, screen.primary ? t.sourceMainScreen : t.sourceScreen, ++number, screen.width, screen.height);
        if (!g_app.settings.useNetwork && screen.device == g_app.settings.screen) selected = static_cast<int>(sources.size());
        sources.push_back({tumon::SourceKind::Screen, label, screen.device, screen.monitor, nullptr});
    }
    for (const tumon::WindowInfo& window : tumon::ListWindows()) {
        wchar_t label[300];
        _snwprintf_s(label, _TRUNCATE, t.sourceWindow, window.title.c_str());
        if (window.window == keepWindow) selected = static_cast<int>(sources.size());
        sources.push_back({tumon::SourceKind::Window, label, L"", nullptr, window.window});
    }

    HWND combo = Item(IDC_CAMERA);
    ComboBox_ResetContent(combo);
    for (const Source& source : sources) ComboBox_AddString(combo, source.label.c_str());
    if (selected < 0 && !sources.empty()) selected = 0;
    ComboBox_SetCurSel(combo, selected);
    g_app.sources = std::move(sources);
    UpdateNetworkButtons();
    UpdateButtons();
    ShowStatus(false);
}

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return std::string();
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring ItemText(HWND dialog, int id) {
    const HWND item = GetDlgItem(dialog, id);
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(item)) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(item, text.data(), static_cast<int>(text.size()))));
    return text;
}

INT_PTR CALLBACK NetworkDialog(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    const tumon::Strings& t = *g_app.text;
    switch (message) {
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
            if (!paint::theme.dark || paint::HighContrast()) break;
            return reinterpret_cast<INT_PTR>(ControlColor(reinterpret_cast<HDC>(wParam), reinterpret_cast<HWND>(lParam),
                                                          message == WM_CTLCOLOREDIT ? WM_CTLCOLORLISTBOX : message));
        case WM_NOTIFY: {
            const NMHDR& header = *reinterpret_cast<const NMHDR*>(lParam);
            if (header.code != NM_CUSTOMDRAW || !paint::theme.dark) break;
            SetWindowLongPtrW(window, DWLP_MSGRESULT,
                              paint::Button(*reinterpret_cast<const NMCUSTOMDRAW*>(lParam), 0, header.idFrom == IDOK,
                                            g_app.fonts, Dpi()));
            return TRUE;
        }
        case WM_INITDIALOG:
            DarkTitleBar(window);
            SetWindowTextW(window, t.networkTitle);
            SetDlgItemTextW(window, IDC_NET_ADDRESS_LABEL, t.networkAddress);
            SetDlgItemTextW(window, IDC_NET_USER_LABEL, t.networkUser);
            SetDlgItemTextW(window, IDC_NET_PASSWORD_LABEL, t.networkPassword);
            SetDlgItemTextW(window, IDC_NET_NOTE, t.networkNote);
            SetDlgItemTextW(window, IDCANCEL, t.cancel);
            SetDlgItemTextW(window, IDC_NET_ADDRESS, g_app.settings.networkAddress.c_str());
            SetDlgItemTextW(window, IDC_NET_USER, g_app.settings.networkUser.c_str());
            SetDlgItemTextW(window, IDC_NET_PASSWORD, g_app.settings.networkPassword.c_str());
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK) {
                const std::wstring address = ItemText(window, IDC_NET_ADDRESS);
                std::string url;
                if (!address.empty() && !tumon::ComposeRtspUrl(Utf8(address), "", "", &url)) {
                    MessageBoxW(window, t.networkBadAddress, t.networkTitle, MB_ICONWARNING);
                    SetFocus(GetDlgItem(window, IDC_NET_ADDRESS));
                    return TRUE;
                }
                g_app.settings.networkAddress = address;
                g_app.settings.networkUser = ItemText(window, IDC_NET_USER);
                g_app.settings.networkPassword = ItemText(window, IDC_NET_PASSWORD);
                tumon::SaveSettings(g_app.settings);
                EndDialog(window, IDOK);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL) {
                EndDialog(window, IDCANCEL);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

bool EditNetworkCamera() {
    return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_NETWORK), g_app.window, NetworkDialog, 0) == IDOK;
}

void StopSending() {
    g_app.feeder.Stop();
    SetWindowDisplayAffinity(g_app.window, WDA_NONE);
    g_app.sending = false;
    g_app.lastStatus = tumon::FeederStatus{};
    g_app.shownState = tumon::FeederState::Stopped;
    UpdateButtons();
    ShowStatus(true);
    UpdatePreview();
}

void StartSending() {
    const Source* source = SelectedSource();
    if (!source || !g_app.installed) {
        ShowStatus(true);
        return;
    }
    const Source chosen = *source;  // the dialog below runs a message loop, which may rebuild the list
    RememberSource(chosen);
    source = &chosen;

    tumon::FeederOptions options;
    if (source->kind == tumon::SourceKind::Network) {
        if (g_app.settings.networkAddress.empty() && (!EditNetworkCamera() || g_app.settings.networkAddress.empty())) return;
        if (!tumon::ComposeRtspUrl(Utf8(g_app.settings.networkAddress), Utf8(g_app.settings.networkUser),
                                   Utf8(g_app.settings.networkPassword), &options.url)) {
            ShowStatus(true);
            return;
        }
    }
    options.kind = source->kind;
    options.camera = source->label;
    options.monitor = source->monitor;
    options.window = source->window;
    g_app.sendingKind = source->kind;
    // While a whole screen is shared, leave Tumon's own window out of the picture (it would show itself endlessly).
    SetWindowDisplayAffinity(g_app.window, source->kind == tumon::SourceKind::Screen ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
    g_app.sending = true;
    g_app.lastStatus = tumon::FeederStatus{};
    g_app.lastStatus.state = tumon::FeederState::Waiting;
    g_app.shownState = tumon::FeederState::Stopped;

    const HWND window = g_app.window;
    options.onPicture = [window](const uint8_t* yuy2, int width, int height, int stride) {
        OnPicture(window, yuy2, width, height, stride);
    };
    g_app.feeder.Start(options, [window](const tumon::FeederStatus& status) {
        auto copy = std::make_unique<tumon::FeederStatus>(status);
        if (PostMessageW(window, WM_APP_STATUS, 0, reinterpret_cast<LPARAM>(copy.get()))) copy.release();
    });
    UpdateButtons();
    ShowStatus(true);
    UpdatePreview();
}

// The user chose another source, in the window or in the tray menu.
void SourceChosen() {
    UpdateNetworkButtons();
    if (!SelectedSource()) return;
    const Source source = *SelectedSource();
    RememberSource(source);
    if (!g_app.sending) return;
    // Camera to camera switches at once. Anything involving a screen or window stops first: arrowing through the list
    // must never share things one after another. A network camera needs Start too: arrowing past it must not open a
    // connection.
    if (source.kind == tumon::SourceKind::Camera && g_app.sendingKind == tumon::SourceKind::Camera) {
        StartSending();
    } else {
        StopSending();
        SayStatus(g_app.text->statusSourceChanged);
    }
}

void NetworkSettings() {
    // A change takes effect at once if the network camera is being sent.
    if (EditNetworkCamera() && g_app.sending && g_app.sendingKind == tumon::SourceKind::Network) {
        if (g_app.settings.networkAddress.empty()) StopSending();
        else StartSending();
    }
}

void OpenWeb(const wchar_t* address) { ShellExecuteW(g_app.window, L"open", address, nullptr, nullptr, SW_SHOWNORMAL); }

void ShowMainWindow() {
    ShowWindow(g_app.window, SW_SHOW);
    ShowWindow(g_app.window, SW_RESTORE);
    SetForegroundWindow(g_app.window);
}

void HideToTray() {
    ShowWindow(g_app.window, SW_HIDE);
    if (!g_app.settings.trayHintShown) {
        TrayBalloon(g_app.text->stillRunningTitle, g_app.text->stillRunningText);
        g_app.settings.trayHintShown = true;
        tumon::SaveSettings(g_app.settings);
    }
}

// A window title as menu text: "&" is shown as itself and long titles are cut.
std::wstring MenuLabel(const std::wstring& label) {
    std::wstring out;
    for (size_t i = 0; i < label.size() && i < 60; ++i) {
        out += label[i];
        if (label[i] == L'&') out += L'&';
    }
    if (label.size() > 60) out += L"...";
    return out;
}

void TrayMenu(int x, int y) {
    // Screens and windows come and go: show what is there now. Not while the network dialog or another one is open.
    if (IsWindowEnabled(g_app.window) && !g_app.sending) RefreshSources();

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, IDM_TRAY_OPEN, g_app.text->trayOpen);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_STARTSTOP, g_app.sending ? g_app.text->stop : g_app.text->start);

    // Choosing here follows the same rules as the list: a screen or window is not shared until Start is chosen.
    HMENU sources = CreatePopupMenu();
    const int current = ComboBox_GetCurSel(Item(IDC_CAMERA));
    const int count = static_cast<int>(g_app.sources.size());
    for (int i = 0; i < count && i <= IDM_TRAY_SOURCE_LAST - IDM_TRAY_SOURCE_FIRST; ++i) {
        AppendMenuW(sources, MF_STRING, IDM_TRAY_SOURCE_FIRST + i, MenuLabel(g_app.sources[i].label).c_str());
        if (i == current) {
            CheckMenuRadioItem(sources, IDM_TRAY_SOURCE_FIRST, IDM_TRAY_SOURCE_FIRST + i, IDM_TRAY_SOURCE_FIRST + i,
                               MF_BYCOMMAND);
        }
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sources), g_app.text->traySource);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_SETTINGS, g_app.text->traySettings);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, g_app.text->trayExit);
    SetMenuDefaultItem(menu, IDM_TRAY_OPEN, FALSE);
    SetForegroundWindow(g_app.window);  // so the menu closes when focus moves away
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, x, y, 0, g_app.window, nullptr);
    DestroyMenu(menu);
}

// The pages only pass their controls' messages on to the main window.
INT_PTR CALLBACK PageDialog(HWND page, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_INITDIALOG:
            return FALSE;
        case WM_COMMAND:
        case WM_DRAWITEM:
            SendMessageW(GetParent(page), message, wParam, lParam);
            return TRUE;
        case WM_NOTIFY:
            SetWindowLongPtrW(page, DWLP_MSGRESULT, SendMessageW(GetParent(page), message, wParam, lParam));
            return TRUE;
        case WM_ERASEBKGND:
            PaintPage(page, reinterpret_cast<HDC>(wParam));
            SetWindowLongPtrW(page, DWLP_MSGRESULT, 1);
            return TRUE;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return reinterpret_cast<INT_PTR>(
                ControlColor(reinterpret_cast<HDC>(wParam), reinterpret_cast<HWND>(lParam), message));
    }
    return FALSE;
}

// Creates the pages and puts them after the source row and before the status in the Tab key order.
void CreatePages(HWND window) {
    HWND after = GetDlgItem(window, IDC_STARTSTOP);  // the last of the source row
    for (int i = 0; i < kPages; ++i) {
        const HWND page = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kPageIds[i]), window, PageDialog, 0);
        RECT at{kPageLeft, kPageTop, 0, 0};
        MapDialogRect(window, &at);
        SetWindowPos(page, after, at.left, at.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        g_app.pages[i] = page;
        after = page;
    }
}

INT_PTR CALLBACK MainDialog(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == g_showMessage && g_showMessage != 0) {
        ShowMainWindow();
        return TRUE;
    }
    if (message == g_taskbarCreated && g_taskbarCreated != 0) {
        TrayAdd();
        ShowStatus(false);
        return TRUE;
    }

    switch (message) {
        case WM_INITDIALOG: {
            g_app.window = window;
            tumon::LoadIdleArt(GetModuleHandleW(nullptr), &g_app.art, &g_app.artWidth, &g_app.artHeight);
            CreatePages(window);
            SetWindowSubclass(GetDlgItem(window, IDC_TABS), TabsProc, 1, 0);
            // The app paints the tabs itself; without this Windows adds its own hover animation over them, which
            // flickers.
            SetWindowTheme(GetDlgItem(window, IDC_TABS), L"", L"");
            SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(AppIcon(false)));
            SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(AppIcon(true)));
            TrayAdd();
            Button_SetCheck(Item(IDC_AUTOSTART), g_app.settings.startSendingOnOpen ? BST_CHECKED : BST_UNCHECKED);
            Button_SetCheck(Item(IDC_RUNATLOGIN), tumon::IsRunAtLogin() ? BST_CHECKED : BST_UNCHECKED);
            Button_SetCheck(Item(IDC_SHOWPREVIEW), g_app.settings.showPreview ? BST_CHECKED : BST_UNCHECKED);
            ApplyHeaderStyle();
            CheckRadioButton(g_app.pages[kSettingsTab], IDC_THEME_LIGHT, IDC_THEME_SYSTEM,
                             g_app.settings.theme == L"dark"     ? IDC_THEME_DARK
                             : g_app.settings.theme == L"system" ? IDC_THEME_SYSTEM
                                                                 : IDC_THEME_LIGHT);
            RefreshSources();
            ApplyTexts();
            ApplyTheme();
            Relayout();
            ShowTab(0);
            // Only a camera starts by itself. A screen or window is shared only when the user presses Start.
            if (g_app.settings.startSendingOnOpen && g_app.installed && SelectedSource() &&
                (SelectedSource()->kind == tumon::SourceKind::Camera ||
                 (SelectedSource()->kind == tumon::SourceKind::Network && !g_app.settings.networkAddress.empty()))) {
                StartSending();
            }
            SetFocus(Item(IDC_CAMERA));  // the tabs come first in the Tab order, but the source is what people change
            return FALSE;
        }

        case WM_COMMAND:
            if (LOWORD(wParam) >= IDM_TRAY_SOURCE_FIRST && LOWORD(wParam) <= IDM_TRAY_SOURCE_LAST) {
                const int index = LOWORD(wParam) - IDM_TRAY_SOURCE_FIRST;
                if (static_cast<size_t>(index) < g_app.sources.size() && index != ComboBox_GetCurSel(Item(IDC_CAMERA))) {
                    ComboBox_SetCurSel(Item(IDC_CAMERA), index);
                    SourceChosen();
                }
                return TRUE;
            }
            switch (LOWORD(wParam)) {
                case IDC_STARTSTOP:
                case IDM_TRAY_STARTSTOP:
                    if (g_app.sending) StopSending();
                    else StartSending();
                    return TRUE;
                case IDC_REFRESH:
                    RefreshSources();
                    return TRUE;
                case IDC_CAMERA:
                    if (HIWORD(wParam) == CBN_SELCHANGE) SourceChosen();
                    return TRUE;
                case IDC_AUTOSTART:
                    g_app.settings.startSendingOnOpen = Button_GetCheck(Item(IDC_AUTOSTART)) == BST_CHECKED;
                    tumon::SaveSettings(g_app.settings);
                    return TRUE;
                case IDC_RUNATLOGIN: {
                    const bool wanted = Button_GetCheck(Item(IDC_RUNATLOGIN)) == BST_CHECKED;
                    tumon::SetRunAtLogin(wanted);
                    Button_SetCheck(Item(IDC_RUNATLOGIN), tumon::IsRunAtLogin() ? BST_CHECKED : BST_UNCHECKED);
                    return TRUE;
                }
                case IDC_VIDEO_NETWORK:
                    NetworkSettings();
                    return TRUE;
                case IDC_SHOWPREVIEW:
                    g_app.settings.showPreview = Button_GetCheck(Item(IDC_SHOWPREVIEW)) == BST_CHECKED;
                    tumon::SaveSettings(g_app.settings);
                    UpdatePreview();
                    return TRUE;
                case IDC_LANG:
                    if (HIWORD(wParam) == CBN_SELCHANGE) {
                        const int index = ComboBox_GetCurSel(Item(IDC_LANG));
                        g_app.settings.language = index == 1 ? L"en" : index == 2 ? L"id" : L"auto";
                        tumon::SaveSettings(g_app.settings);
                        g_app.text = ChooseLanguage(g_app.settings.language);
                        ApplyTexts();
                        if (!g_app.sending) RefreshSources();  // screen and window labels are translated
                    }
                    return TRUE;
                case IDC_THEME_LIGHT:
                case IDC_THEME_DARK:
                case IDC_THEME_SYSTEM: {
                    const std::wstring choice = LOWORD(wParam) == IDC_THEME_DARK     ? L"dark"
                                                : LOWORD(wParam) == IDC_THEME_SYSTEM ? L"system"
                                                                                     : L"light";
                    if (choice != g_app.settings.theme) {
                        g_app.settings.theme = choice;
                        tumon::SaveSettings(g_app.settings);
                        ApplyTheme();
                    }
                    return TRUE;
                }
                case IDC_RELEASES:
                    OpenWeb(L"https://github.com/SkillsHUB-Electronics/tumon/releases");
                    return TRUE;
                case IDC_PRIVACY:
                    OpenWeb(L"https://github.com/SkillsHUB-Electronics/tumon/blob/main/PRIVACY.md");
                    return TRUE;
                case IDC_NOTICES:
                    OpenWeb(L"https://github.com/SkillsHUB-Electronics/tumon/blob/main/THIRD_PARTY_NOTICES.md");
                    return TRUE;
                case IDC_TROUBLE:
                    OpenWeb(L"https://github.com/SkillsHUB-Electronics/tumon/blob/main/docs/troubleshooting.md");
                    return TRUE;
                case IDM_TRAY_OPEN:
                    ShowMainWindow();
                    return TRUE;
                case IDM_TRAY_SETTINGS:
                    ShowMainWindow();
                    ShowTab(kSettingsTab);
                    return TRUE;
                case IDC_EXIT:
                case IDM_TRAY_EXIT:
                    DestroyWindow(window);
                    return TRUE;
                case IDCANCEL:  // Escape
                    HideToTray();
                    return TRUE;
            }
            break;

        case WM_NOTIFY: {
            const NMHDR& header = *reinterpret_cast<const NMHDR*>(lParam);
            if (header.idFrom == IDC_TABS && header.code == TCN_SELCHANGE) {
                ShowTab(TabCtrl_GetCurSel(header.hwndFrom));
                return TRUE;
            }
            if (header.code == NM_CUSTOMDRAW) {
                SetWindowLongPtrW(window, DWLP_MSGRESULT, PaintButton(*reinterpret_cast<const NMCUSTOMDRAW*>(lParam)));
                return TRUE;
            }
            break;
        }

        case WM_ERASEBKGND:
            PaintMain(reinterpret_cast<HDC>(wParam));
            SetWindowLongPtrW(window, DWLP_MSGRESULT, 1);
            return TRUE;

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return reinterpret_cast<INT_PTR>(
                ControlColor(reinterpret_cast<HDC>(wParam), reinterpret_cast<HWND>(lParam), message));

        // High contrast turned on or off.
        case WM_SYSCOLORCHANGE:
            ApplyTheme();
            break;

        // Windows switched between light and dark.
        case WM_SETTINGCHANGE:
            if (lParam && g_app.settings.theme == L"system" &&
                wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
                ApplyTheme();
            }
            break;

        // The dialog manager rescales the controls itself; the header's own fonts and icon follow afterwards.
        case WM_DPICHANGED:
            PostMessageW(window, WM_APP_RESTYLE, 0, 0);
            break;

        case WM_APP_RESTYLE:
            ApplyHeaderStyle();
            Relayout();
                    UpdatePreview();
            return TRUE;

        case WM_CLOSE:
            HideToTray();
            return TRUE;

        case WM_APP_STATUS: {
            std::unique_ptr<tumon::FeederStatus> status(reinterpret_cast<tumon::FeederStatus*>(lParam));
            if (!g_app.sending) return TRUE;  // a late message from a feeder that was already stopped
            // Announce when the state changes, and when the first app starts or the last one stops using the camera.
            const bool changed = status->state != g_app.shownState || status->minimized != g_app.lastStatus.minimized ||
                                 (status->consumers > 0) != (g_app.lastStatus.consumers > 0);
            g_app.lastStatus = *status;
            g_app.shownState = status->state;
            if (status->state == tumon::FeederState::AlreadyRunning) {
                g_app.feeder.Stop();
                const std::wstring text = DescribeStatus();
                g_app.sending = false;
                UpdateButtons();
                SayStatus(text);
                UpdatePreview();
                return TRUE;
            }
            // A closed window ends the sharing: the user chooses again and presses Start.
            if (status->state == tumon::FeederState::CameraMissing && g_app.sendingKind == tumon::SourceKind::Window) {
                StopSending();
                SayStatus(g_app.text->statusWindowGone);
                return TRUE;
            }
            ShowStatus(changed);  // announce changes of state, not the picture count every two seconds
            if (changed) UpdatePreview();
            return TRUE;
        }

        case WM_APP_PREVIEW: {
            {
                std::lock_guard<std::mutex> hold(g_preview.lock);
                g_preview.pending = false;
            }
            InvalidateRect(Item(IDC_PREVIEW), nullptr, FALSE);
            return TRUE;
        }

        case WM_DRAWITEM:
            if (wParam == IDC_PREVIEW) {
                DrawPreview(*reinterpret_cast<const DRAWITEMSTRUCT*>(lParam));
                return TRUE;
            }
            break;

        // Never smaller than the design size.
        case WM_GETMINMAXINFO: {
            if (!g_app.window) break;
            RECT least = Units(RECT{0, 0, kDesign.cx, kDesign.cy});
            AdjustWindowRectExForDpi(&least, static_cast<DWORD>(GetWindowLongW(window, GWL_STYLE)), FALSE,
                                     static_cast<DWORD>(GetWindowLongW(window, GWL_EXSTYLE)), static_cast<UINT>(Dpi()));
            MINMAXINFO& limits = *reinterpret_cast<MINMAXINFO*>(lParam);
            limits.ptMinTrackSize = POINT{least.right - least.left, least.bottom - least.top};
            return TRUE;
        }

        // Shown, hidden, minimized or restored: look again once Windows has finished changing the window.
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED && g_app.pages[kPages - 1]) Relayout();
            [[fallthrough]];
        case WM_SHOWWINDOW:
            PostMessageW(window, WM_APP_PREVIEW_UPDATE, 0, 0);
            break;

        case WM_APP_PREVIEW_UPDATE:
            UpdatePreview();
            return TRUE;

        case WM_APP_TRAY:
            switch (LOWORD(lParam)) {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                    ShowMainWindow();
                    return TRUE;
                case WM_CONTEXTMENU:
                    TrayMenu(GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam));
                    return TRUE;
            }
            break;

        case WM_DESTROY:
            g_app.sending = false;
            g_app.feeder.Stop();
            TrayRemove();
            PostQuitMessage(0);
            return TRUE;
    }
    return FALSE;
}

}  // namespace

int APIENTRY wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ LPWSTR commandLine, _In_ int) {
    g_showMessage = RegisterWindowMessageW(L"Tumon.ShowMainWindow");
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_app.startHidden = wcsstr(commandLine, L"--tray") != nullptr;

    HANDLE instanceMutex = CreateMutexW(nullptr, FALSE, kInstanceMutex);
    if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        AllowSetForegroundWindow(ASFW_ANY);
        PostMessageW(HWND_BROADCAST, g_showMessage, 0, 0);
        return 0;
    }

    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_TAB_CLASSES};
    InitCommonControlsEx(&controls);
    if (!paint::Startup() || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) || FAILED(MFStartup(MF_VERSION))) {
        MessageBoxW(nullptr, L"Tumon could not start Windows Media Foundation.", L"Tumon", MB_ICONERROR);
        return 1;
    }

    g_app.settings = tumon::LoadSettings();
    g_app.text = ChooseLanguage(g_app.settings.language);

    const HWND window = CreateDialogParamW(instance, MAKEINTRESOURCEW(IDD_MAIN), nullptr, MainDialog, 0);
    if (!window) return 1;
    if (!g_app.startHidden) ShowWindow(window, SW_SHOW);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // Ctrl+Tab changes the tab and F5 reloads the sources, wherever the focus is in the window.
        if (msg.message == WM_KEYDOWN && (msg.hwnd == window || IsChild(window, msg.hwnd))) {
            if (msg.wParam == VK_TAB && GetKeyState(VK_CONTROL) < 0) {
                ShowTab((g_app.tab + (GetKeyState(VK_SHIFT) < 0 ? kPages - 1 : 1)) % kPages);
                continue;
            }
            if (msg.wParam == VK_F5) {
                RefreshSources();
                continue;
            }
        }
        if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    MFShutdown();
    CoUninitialize();
    paint::Shutdown();
    if (instanceMutex) CloseHandle(instanceMutex);
    return 0;
}
