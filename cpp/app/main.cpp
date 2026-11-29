// Tumon: the app. Choose a camera, press Start, and Tumon Camera shows it to TeamTalk and other apps.
//
// One window made of standard Windows controls (so screen readers understand it): a header, the source and the main
// button, three tabs (Video, Settings, About) and the status. Also a notification-area icon and the feeder engine on
// its own thread. Options: --tray starts hidden in the notification area.
#include <windows.h>

#include <commctrl.h>
#include <shellapi.h>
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
#include "../src/source/yuy2_scaler.h"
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

constexpr int kPages = 3;
constexpr int kPageIds[kPages] = {IDD_PAGE_VIDEO, IDD_PAGE_SETTINGS, IDD_PAGE_ABOUT};

struct App {
    HWND pages[kPages] = {};
    int tab = 0;
    HFONT titleFont = nullptr;
    HFONT buttonFont = nullptr;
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
    // No picture: plain system colours, so it stays readable in high contrast.
    RECT area = item.rcItem;
    FillRect(item.hDC, &area, GetSysColorBrush(COLOR_WINDOW));
    FrameRect(item.hDC, &area, GetSysColorBrush(COLOR_GRAYTEXT));
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, GetSysColor(COLOR_WINDOWTEXT));
    const HFONT font = reinterpret_cast<HFONT>(SendMessageW(g_app.window, WM_GETFONT, 0, 0));
    const HGDIOBJ old = font ? SelectObject(item.hDC, font) : nullptr;
    const std::wstring text = PreviewText();
    RECT measure{0, 0, width - 16, 0};
    DrawTextW(item.hDC, text.c_str(), -1, &measure, DT_WORDBREAK | DT_CENTER | DT_CALCRECT);
    RECT place{8, (height - measure.bottom) / 2, width - 8, height};
    DrawTextW(item.hDC, text.c_str(), -1, &place, DT_WORDBREAK | DT_CENTER);
    if (old) SelectObject(item.hDC, old);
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

void ShowStateWord() {
    SetItemText(IDC_STATUS_LABEL, (std::wstring(g_app.text->statusLabel) + L" " + StateWord()).c_str());
}

// Shows a message in the status box and has screen readers say it.
void SayStatus(const std::wstring& message) {
    ShowStateWord();
    SetItemText(IDC_STATUS, message.c_str());
    Announce(g_app.window, message);
}

void ShowStatus(bool announce) {
    const std::wstring status = DescribeStatus();
    ShowStateWord();
    SetItemText(IDC_STATUS, status.c_str());
    TrayTip(status);
    if (announce) Announce(g_app.window, status);
}

// The button on the Video page is there only when the network camera is the chosen source.
void UpdateNetworkButtons() {
    const int index = ComboBox_GetCurSel(Item(IDC_CAMERA));
    const bool network = index >= 0 && static_cast<size_t>(index) < g_app.sources.size() &&
                         g_app.sources[index].kind == tumon::SourceKind::Network;
    ShowWindow(Item(IDC_VIDEO_NETWORK), network ? SW_SHOW : SW_HIDE);
    const int supported = tumon::RtspSource::Supported() ? SW_SHOW : SW_HIDE;
    ShowWindow(Item(IDC_NETWORK), supported);
    ShowWindow(Item(IDC_GROUP_NETWORK), supported);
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
    for (int i = 0; i < kPages; ++i) ShowWindow(g_app.pages[i], i == tab ? SW_SHOWNA : SW_HIDE);
    UpdatePreview();
}

// Cuts the tab control down to the tabs themselves, so no empty frame is drawn under them.
void FitTabStrip() {
    const HWND tabs = Item(IDC_TABS);
    const int dpi = static_cast<int>(GetDpiForWindow(g_app.window));
    RECT item{};
    RECT area{};
    if (!TabCtrl_GetItemRect(tabs, 0, &item)) return;
    GetWindowRect(tabs, &area);
    SetWindowPos(tabs, nullptr, 0, 0, area.right - area.left, item.bottom + MulDiv(3, dpi, 96), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(tabs, nullptr, TRUE);
}

// The header's larger fonts and icon. Called again when the window moves to a screen with another scale.
void ApplyHeaderStyle() {
    const HWND window = g_app.window;
    const HFONT base = reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0));
    LOGFONTW font{};
    if (!base || !GetObjectW(base, sizeof(font), &font)) return;
    const HFONT oldTitle = g_app.titleFont;
    const HFONT oldButton = g_app.buttonFont;
    LOGFONTW title = font;
    title.lfHeight = MulDiv(font.lfHeight, 16, 10);
    title.lfWeight = FW_SEMIBOLD;
    g_app.titleFont = CreateFontIndirectW(&title);
    LOGFONTW button = font;
    button.lfHeight = MulDiv(font.lfHeight, 12, 10);
    button.lfWeight = FW_SEMIBOLD;
    g_app.buttonFont = CreateFontIndirectW(&button);
    SendMessageW(Item(IDC_TITLE), WM_SETFONT, reinterpret_cast<WPARAM>(g_app.titleFont), TRUE);
    SendMessageW(Item(IDC_STARTSTOP), WM_SETFONT, reinterpret_cast<WPARAM>(g_app.buttonFont), TRUE);
    if (oldTitle) DeleteObject(oldTitle);
    if (oldButton) DeleteObject(oldButton);

    const int size = MulDiv(32, static_cast<int>(GetDpiForWindow(window)), 96);
    const HICON icon = static_cast<HICON>(
        LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_TUMON), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
    if (icon) {
        SendMessageW(Item(IDC_HEADER_ICON), STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);
        if (g_app.headerIcon) DestroyIcon(g_app.headerIcon);
        g_app.headerIcon = icon;
    }
}

bool HighContrast() {
    HIGHCONTRASTW contrast{sizeof(contrast)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

// Paints the main button in the accent colour. It stays an ordinary button for the keyboard and screen readers; with
// high contrast, or when it is disabled, Windows draws it as usual.
LRESULT DrawMainButton(const NMCUSTOMDRAW& draw) {
    if (draw.dwDrawStage != CDDS_PREPAINT || HighContrast() || (draw.uItemState & CDIS_DISABLED)) return CDRF_DODEFAULT;
    const HDC dc = draw.hdc;
    RECT area = draw.rc;
    const COLORREF fill = (draw.uItemState & CDIS_SELECTED) ? RGB(0x0F, 0x4F, 0xA8)
                          : (draw.uItemState & CDIS_HOT)    ? RGB(0x0D, 0x5B, 0xC4)
                                                            : RGB(0x15, 0x65, 0xD0);  // white on it: above 4.5:1
    FillRect(dc, &area, GetSysColorBrush(COLOR_3DFACE));
    const HBRUSH brush = CreateSolidBrush(fill);
    const HGDIOBJ oldBrush = SelectObject(dc, brush);
    const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    const int round = MulDiv(8, static_cast<int>(GetDpiForWindow(g_app.window)), 96);
    RoundRect(dc, area.left, area.top, area.right + 1, area.bottom + 1, round, round);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);

    wchar_t text[64] = L"";
    GetWindowTextW(draw.hdr.hwndFrom, text, 64);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0xFF, 0xFF, 0xFF));
    const HGDIOBJ oldFont = SelectObject(dc, g_app.buttonFont);
    const bool cues = (draw.uItemState & CDIS_SHOWKEYBOARDCUES) != 0;
    DrawTextW(dc, text, -1, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (cues ? 0 : DT_HIDEPREFIX));
    SelectObject(dc, oldFont);
    if ((draw.uItemState & CDIS_FOCUS) && cues) {
        RECT focus = draw.rc;
        InflateRect(&focus, -4, -4);
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, RGB(0xFF, 0xFF, 0xFF));
        DrawFocusRect(dc, &focus);
    }
    return CDRF_SKIPDEFAULT;
}

void ApplyTexts() {
    const tumon::Strings& t = *g_app.text;
    SetItemText(IDC_TITLE, L"Tumon");
    SetItemText(IDC_SUBTITLE, t.subtitle);
    SetItemText(IDC_CAMERA_LABEL, t.cameraLabel);
    SetItemText(IDC_REFRESH, t.refresh);
    SetItemText(IDC_EXIT, t.exitButton);

    const HWND tabs = Item(IDC_TABS);
    const wchar_t* names[kPages] = {t.tabVideo, t.tabSettings, t.tabAbout};
    // Wider tabs. Only the width: changing the padding moves the labels down and cuts them off.
    TabCtrl_SetMinTabWidth(tabs, MulDiv(80, static_cast<int>(GetDpiForWindow(g_app.window)), 96));
    for (int i = 0; i < kPages; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t*>(names[i]);
        if (i < TabCtrl_GetItemCount(tabs)) TabCtrl_SetItem(tabs, i, &item);
        else TabCtrl_InsertItem(tabs, i, &item);
    }
    FitTabStrip();

    SetItemText(IDC_PREVIEW_LABEL, t.previewLabel);
    SetItemText(IDC_SHOWPREVIEW, t.showPreview);
    SetItemText(IDC_HELP_LABEL, t.helpLabel);
    SetItemText(IDC_HELPTEXT, t.help);
    SetItemText(IDC_VIDEO_NETWORK, t.networkButton);

    SetItemText(IDC_GROUP_GENERAL, t.groupGeneral);
    SetItemText(IDC_LANG_LABEL, t.languageLabel);
    SetItemText(IDC_GROUP_BACKGROUND, t.groupBackground);
    SetItemText(IDC_AUTOSTART, t.autoStart);
    SetItemText(IDC_RUNATLOGIN, t.runAtLogin);
    SetItemText(IDC_CLOSE_NOTE, t.closeNote);
    SetItemText(IDC_GROUP_NETWORK, t.groupNetwork);
    SetItemText(IDC_NETWORK, t.networkButton);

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

INT_PTR CALLBACK NetworkDialog(HWND window, UINT message, WPARAM wParam, LPARAM) {
    const tumon::Strings& t = *g_app.text;
    switch (message) {
        case WM_INITDIALOG:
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
    }
    return FALSE;
}

// Creates the pages and puts them right after the tabs in the Tab key order.
void CreatePages(HWND window) {
    const HWND tabs = GetDlgItem(window, IDC_TABS);
    RECT strip{};
    GetWindowRect(tabs, &strip);
    MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&strip), 2);
    HWND after = tabs;
    for (int i = 0; i < kPages; ++i) {
        const HWND page = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kPageIds[i]), window, PageDialog, 0);
        RECT gap{0, 0, 0, 2};
        MapDialogRect(window, &gap);
        SetWindowPos(page, after, strip.left, strip.bottom + gap.bottom, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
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
            CreatePages(window);
            SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(AppIcon(false)));
            SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(AppIcon(true)));
            TrayAdd();
            Button_SetCheck(Item(IDC_AUTOSTART), g_app.settings.startSendingOnOpen ? BST_CHECKED : BST_UNCHECKED);
            Button_SetCheck(Item(IDC_RUNATLOGIN), tumon::IsRunAtLogin() ? BST_CHECKED : BST_UNCHECKED);
            Button_SetCheck(Item(IDC_SHOWPREVIEW), g_app.settings.showPreview ? BST_CHECKED : BST_UNCHECKED);
            RefreshSources();
            ApplyTexts();
            ApplyHeaderStyle();
            ShowTab(0);
            // Only a camera starts by itself. A screen or window is shared only when the user presses Start.
            if (g_app.settings.startSendingOnOpen && g_app.installed && SelectedSource() &&
                (SelectedSource()->kind == tumon::SourceKind::Camera ||
                 (SelectedSource()->kind == tumon::SourceKind::Network && !g_app.settings.networkAddress.empty()))) {
                StartSending();
            }
            return TRUE;  // let the dialog set the focus on the first control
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
                case IDC_NETWORK:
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
                case IDC_RELEASES:
                    OpenWeb(L"https://github.com/SkillsHUB-Electronics/tumon/releases");
                    return TRUE;
                case IDC_PRIVACY:
                    OpenWeb(L"https://github.com/SkillsHUB-Electronics/tumon/blob/main/PRIVACY.md");
                    return TRUE;
                case IDC_NOTICES:
                    OpenWeb(L"https://github.com/SkillsHUB-Electronics/tumon/blob/main/THIRD_PARTY_NOTICES.md");
                    return TRUE;
                case IDM_TRAY_OPEN:
                    ShowMainWindow();
                    return TRUE;
                case IDM_TRAY_SETTINGS:
                    ShowMainWindow();
                    ShowTab(1);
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
            if (header.idFrom == IDC_STARTSTOP && header.code == NM_CUSTOMDRAW) {
                SetWindowLongPtrW(window, DWLP_MSGRESULT, DrawMainButton(*reinterpret_cast<const NMCUSTOMDRAW*>(lParam)));
                return TRUE;
            }
            break;
        }

        // The dialog manager rescales the controls itself; the header's own fonts and icon follow afterwards.
        case WM_DPICHANGED:
            PostMessageW(window, WM_APP_RESTYLE, 0, 0);
            break;

        case WM_APP_RESTYLE:
            ApplyHeaderStyle();
            FitTabStrip();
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

        // Shown, hidden, minimized or restored: look again once Windows has finished changing the window.
        case WM_SHOWWINDOW:
        case WM_SIZE:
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
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) || FAILED(MFStartup(MF_VERSION))) {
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
    if (instanceMutex) CloseHandle(instanceMutex);
    return 0;
}
