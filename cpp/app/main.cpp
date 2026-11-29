// Tumon: the app. Choose a camera, press Start, and Tumon Camera shows it to TeamTalk and other apps.
//
// A single dialog made of standard Windows controls (so screen readers understand it), a notification-area icon,
// and the feeder engine on its own thread. Options: --tray starts hidden in the notification area.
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

struct App {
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
            if (network && g_app.settings.showPreview && IsWindowVisible(g_app.window)) return t.statusConnecting;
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
    if (ComboBox_GetCount(GetDlgItem(g_app.window, IDC_CAMERA)) == 0) return t.statusNoCamera;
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
    const bool wanted = g_app.sending && g_app.settings.showPreview && IsWindowVisible(window) && !IsIconic(window);
    const HWND picture = GetDlgItem(window, IDC_PREVIEW);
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

void ShowStatus(bool announce) {
    const std::wstring status = DescribeStatus();
    SetDlgItemTextW(g_app.window, IDC_STATUS, status.c_str());
    TrayTip(status);
    if (announce) Announce(g_app.window, status);
}

void UpdateButtons() {
    SetDlgItemTextW(g_app.window, IDC_STARTSTOP, g_app.sending ? g_app.text->stop : g_app.text->start);
    const bool canStart = g_app.installed && ComboBox_GetCount(GetDlgItem(g_app.window, IDC_CAMERA)) > 0;
    EnableWindow(GetDlgItem(g_app.window, IDC_STARTSTOP), g_app.sending || canStart);
}

void ApplyTexts() {
    const tumon::Strings& t = *g_app.text;
    HWND w = g_app.window;
    SetDlgItemTextW(w, IDC_CAMERA_LABEL, t.cameraLabel);
    SetDlgItemTextW(w, IDC_REFRESH, t.refresh);
    SetDlgItemTextW(w, IDC_STATUS_LABEL, t.statusLabel);
    SetDlgItemTextW(w, IDC_AUTOSTART, t.autoStart);
    SetDlgItemTextW(w, IDC_RUNATLOGIN, t.runAtLogin);
    SetDlgItemTextW(w, IDC_HELP_LABEL, t.helpLabel);
    SetDlgItemTextW(w, IDC_HELPTEXT, t.help);
    SetDlgItemTextW(w, IDC_LANG_LABEL, t.languageLabel);
    SetDlgItemTextW(w, IDC_EXIT, t.exitButton);
    SetDlgItemTextW(w, IDC_PREVIEW_LABEL, t.previewLabel);
    SetDlgItemTextW(w, IDC_SHOWPREVIEW, t.showPreview);
    SetDlgItemTextW(w, IDC_NETWORK, t.networkButton);
    ShowWindow(GetDlgItem(w, IDC_NETWORK), tumon::RtspSource::Supported() ? SW_SHOW : SW_HIDE);

    HWND language = GetDlgItem(w, IDC_LANG);
    ComboBox_ResetContent(language);
    ComboBox_AddString(language, t.languageAuto);
    ComboBox_AddString(language, L"English");
    ComboBox_AddString(language, L"Bahasa Indonesia");
    ComboBox_SetCurSel(language, g_app.settings.language == L"en" ? 1 : g_app.settings.language == L"id" ? 2 : 0);
    UpdateButtons();
    ShowStatus(false);
    UpdatePreview();
}

// The chosen entry of the source list, or nullptr.
const Source* SelectedSource() {
    HWND combo = GetDlgItem(g_app.window, IDC_CAMERA);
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

    HWND combo = GetDlgItem(g_app.window, IDC_CAMERA);
    ComboBox_ResetContent(combo);
    for (const Source& source : sources) ComboBox_AddString(combo, source.label.c_str());
    if (selected < 0 && !sources.empty()) selected = 0;
    ComboBox_SetCurSel(combo, selected);
    g_app.sources = std::move(sources);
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

void TrayMenu(int x, int y) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, IDM_TRAY_OPEN, g_app.text->trayOpen);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_STARTSTOP, g_app.sending ? g_app.text->stop : g_app.text->start);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, g_app.text->trayExit);
    SetMenuDefaultItem(menu, IDM_TRAY_OPEN, FALSE);
    SetForegroundWindow(g_app.window);  // so the menu closes when focus moves away
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, x, y, 0, g_app.window, nullptr);
    DestroyMenu(menu);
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
            SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(AppIcon(false)));
            SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(AppIcon(true)));
            TrayAdd();
            CheckDlgButton(window, IDC_AUTOSTART, g_app.settings.startSendingOnOpen ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(window, IDC_RUNATLOGIN, tumon::IsRunAtLogin() ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(window, IDC_SHOWPREVIEW, g_app.settings.showPreview ? BST_CHECKED : BST_UNCHECKED);
            RefreshSources();
            ApplyTexts();
            // Only a camera starts by itself. A screen or window is shared only when the user presses Start.
            if (g_app.settings.startSendingOnOpen && g_app.installed && SelectedSource() &&
                (SelectedSource()->kind == tumon::SourceKind::Camera ||
                 (SelectedSource()->kind == tumon::SourceKind::Network && !g_app.settings.networkAddress.empty()))) {
                StartSending();
            }
            return TRUE;  // let the dialog set the focus on the first control
        }

        case WM_COMMAND:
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
                    if (HIWORD(wParam) == CBN_SELCHANGE && SelectedSource()) {
                        const Source source = *SelectedSource();
                        RememberSource(source);
                        if (g_app.sending) {
                            // Camera to camera switches at once. Anything involving a screen or window stops first:
                            // arrowing through the list must never share things one after another.
                            // A network camera needs Start too: arrowing past it must not open a connection.
                            if (source.kind == tumon::SourceKind::Camera && g_app.sendingKind == tumon::SourceKind::Camera) {
                                StartSending();
                            } else {
                                StopSending();
                                SetDlgItemTextW(window, IDC_STATUS, g_app.text->statusSourceChanged);
                                Announce(window, g_app.text->statusSourceChanged);
                            }
                        }
                    }
                    return TRUE;
                case IDC_AUTOSTART:
                    g_app.settings.startSendingOnOpen = IsDlgButtonChecked(window, IDC_AUTOSTART) == BST_CHECKED;
                    tumon::SaveSettings(g_app.settings);
                    return TRUE;
                case IDC_RUNATLOGIN: {
                    const bool wanted = IsDlgButtonChecked(window, IDC_RUNATLOGIN) == BST_CHECKED;
                    tumon::SetRunAtLogin(wanted);
                    CheckDlgButton(window, IDC_RUNATLOGIN, tumon::IsRunAtLogin() ? BST_CHECKED : BST_UNCHECKED);
                    return TRUE;
                }
                case IDC_NETWORK:
                    // A change takes effect at once if the network camera is being sent.
                    if (EditNetworkCamera() && g_app.sending && g_app.sendingKind == tumon::SourceKind::Network) {
                        if (g_app.settings.networkAddress.empty()) StopSending();
                        else StartSending();
                    }
                    return TRUE;
                case IDC_SHOWPREVIEW:
                    g_app.settings.showPreview = IsDlgButtonChecked(window, IDC_SHOWPREVIEW) == BST_CHECKED;
                    tumon::SaveSettings(g_app.settings);
                    UpdatePreview();
                    return TRUE;
                case IDC_LANG:
                    if (HIWORD(wParam) == CBN_SELCHANGE) {
                        const int index = ComboBox_GetCurSel(GetDlgItem(window, IDC_LANG));
                        g_app.settings.language = index == 1 ? L"en" : index == 2 ? L"id" : L"auto";
                        tumon::SaveSettings(g_app.settings);
                        g_app.text = ChooseLanguage(g_app.settings.language);
                        ApplyTexts();
                        if (!g_app.sending) RefreshSources();  // screen and window labels are translated
                    }
                    return TRUE;
                case IDM_TRAY_OPEN:
                    ShowMainWindow();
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
                SetDlgItemTextW(window, IDC_STATUS, text.c_str());
                Announce(window, text);
                UpdatePreview();
                return TRUE;
            }
            // A closed window ends the sharing: the user chooses again and presses Start.
            if (status->state == tumon::FeederState::CameraMissing && g_app.sendingKind == tumon::SourceKind::Window) {
                StopSending();
                SetDlgItemTextW(window, IDC_STATUS, g_app.text->statusWindowGone);
                Announce(window, g_app.text->statusWindowGone);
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
            InvalidateRect(GetDlgItem(window, IDC_PREVIEW), nullptr, FALSE);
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

    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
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
