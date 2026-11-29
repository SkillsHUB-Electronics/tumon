#include "screen_capture.h"

#include <unknwn.h>  // before the C++/WinRT headers, for classic COM interfaces

#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <wrl/client.h>

#include <algorithm>

#include "../source/frame_generator.h"
#include "bgra_fit.h"

#pragma comment(lib, "d3d11")
#pragma comment(lib, "dwmapi")
#pragma comment(lib, "windowsapp")

using Microsoft::WRL::ComPtr;
namespace wgc = winrt::Windows::Graphics::Capture;
namespace wgd = winrt::Windows::Graphics::DirectX;

namespace tumon {

namespace {

BOOL CALLBACK AddScreen(HMONITOR monitor, HDC, LPRECT, LPARAM param) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        ScreenInfo screen;
        screen.monitor = monitor;
        screen.device = info.szDevice;
        screen.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
        if (EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {  // real pixels, whatever the DPI setting
            screen.width = static_cast<int>(mode.dmPelsWidth);
            screen.height = static_cast<int>(mode.dmPelsHeight);
        } else {
            screen.width = info.rcMonitor.right - info.rcMonitor.left;
            screen.height = info.rcMonitor.bottom - info.rcMonitor.top;
        }
        reinterpret_cast<std::vector<ScreenInfo>*>(param)->push_back(screen);
    }
    return TRUE;
}

BOOL CALLBACK AddWindow(HWND window, LPARAM param) {
    if (!IsWindowVisible(window) || window == GetShellWindow()) return TRUE;
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (style & WS_EX_TOOLWINDOW) return TRUE;
    if (GetWindow(window, GW_OWNER) && !(style & WS_EX_APPWINDOW)) return TRUE;
    DWORD cloaked = 0;  // windows on other virtual desktops or hidden store apps
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId()) return TRUE;
    wchar_t title[256];
    if (GetWindowTextW(window, title, 256) <= 0) return TRUE;
    reinterpret_cast<std::vector<WindowInfo>*>(param)->push_back({window, title});
    return TRUE;
}

}  // namespace

std::vector<ScreenInfo> ListScreens() {
    std::vector<ScreenInfo> screens;
    EnumDisplayMonitors(nullptr, nullptr, AddScreen, reinterpret_cast<LPARAM>(&screens));
    std::stable_partition(screens.begin(), screens.end(), [](const ScreenInfo& s) { return s.primary; });
    return screens;
}

std::vector<WindowInfo> ListWindows() {
    std::vector<WindowInfo> windows;
    EnumWindows(AddWindow, reinterpret_cast<LPARAM>(&windows));
    return windows;
}

struct ScreenCapture::State {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> staging;
    UINT stagingWidth = 0;
    UINT stagingHeight = 0;
    wgd::Direct3D11::IDirect3DDevice winrtDevice{nullptr};
    wgc::GraphicsCaptureItem item{nullptr};
    wgc::Direct3D11CaptureFramePool pool{nullptr};
    wgc::GraphicsCaptureSession session{nullptr};
    winrt::Windows::Graphics::SizeInt32 size{};
    HWND window = nullptr;
    FrameGenerator converter;
    std::vector<uint8_t> yuy2;
};

ScreenCapture::ScreenCapture() = default;
ScreenCapture::~ScreenCapture() { Close(); }
bool ScreenCapture::IsOpen() const { return state_ != nullptr; }
const std::vector<uint8_t>& ScreenCapture::Picture() const {
    static const std::vector<uint8_t> none;
    return state_ ? state_->yuy2 : none;
}
bool ScreenCapture::Minimized() const { return state_ && state_->window && IsIconic(state_->window); }

HRESULT ScreenCapture::Open(HMONITOR monitor, HWND window) {
    Close();
    if (window ? !IsWindow(window) : !monitor) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    try {
        if (!wgc::GraphicsCaptureSession::IsSupported()) return E_NOTIMPL;
        auto state = std::make_unique<State>();
        state->window = window;

        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                       D3D11_SDK_VERSION, &state->device, nullptr, &state->context);
        if (FAILED(hr)) {  // no graphics card driver: the software device also works
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                   D3D11_SDK_VERSION, &state->device, nullptr, &state->context);
        }
        if (FAILED(hr)) return hr;
        ComPtr<IDXGIDevice> dxgi;
        winrt::check_hresult(state->device.As(&dxgi));
        winrt::com_ptr<::IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), inspectable.put()));
        state->winrtDevice = inspectable.as<wgd::Direct3D11::IDirect3DDevice>();

        auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        if (window) {
            winrt::check_hresult(interop->CreateForWindow(window, winrt::guid_of<wgc::IGraphicsCaptureItem>(), winrt::put_abi(state->item)));
        } else {
            winrt::check_hresult(interop->CreateForMonitor(monitor, winrt::guid_of<wgc::IGraphicsCaptureItem>(), winrt::put_abi(state->item)));
        }
        state->size = state->item.Size();
        state->pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(state->winrtDevice, wgd::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                                                                          2, state->size);
        state->session = state->pool.CreateCaptureSession(state->item);
        state->session.StartCapture();
        state_ = std::move(state);
        return S_OK;
    } catch (const winrt::hresult_error& error) {
        return error.code();
    } catch (...) {
        return E_FAIL;
    }
}

void ScreenCapture::Close() {
    if (!state_) return;
    try {
        if (state_->session) state_->session.Close();
        if (state_->pool) state_->pool.Close();
    } catch (...) {
    }
    state_.reset();
}

HRESULT ScreenCapture::Update(bool* changed) {
    *changed = false;
    if (!state_) return E_UNEXPECTED;
    State& s = *state_;
    if (s.window && !IsWindow(s.window)) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    try {
        // Only the newest picture matters.
        wgc::Direct3D11CaptureFrame frame{nullptr};
        while (auto next = s.pool.TryGetNextFrame()) frame = next;
        if (!frame) return S_OK;

        const auto content = frame.ContentSize();
        ComPtr<ID3D11Texture2D> texture;
        auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(&texture)));
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);

        if (!s.staging || s.stagingWidth != desc.Width || s.stagingHeight != desc.Height) {
            D3D11_TEXTURE2D_DESC copy = desc;
            copy.Usage = D3D11_USAGE_STAGING;
            copy.BindFlags = 0;
            copy.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            copy.MiscFlags = 0;
            s.staging.Reset();
            winrt::check_hresult(s.device->CreateTexture2D(&copy, nullptr, &s.staging));
            s.stagingWidth = desc.Width;
            s.stagingHeight = desc.Height;
        }
        s.context->CopyResource(s.staging.Get(), texture.Get());

        const int width = std::min<int>(content.Width, static_cast<int>(desc.Width));
        const int height = std::min<int>(content.Height, static_cast<int>(desc.Height));
        D3D11_MAPPED_SUBRESOURCE mapped{};
        winrt::check_hresult(s.context->Map(s.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        uint8_t* canvas = s.converter.Canvas(kWidth, kHeight);
        const bool fitted = FitBgra(static_cast<const uint8_t*>(mapped.pData), width, height, static_cast<int>(mapped.RowPitch), canvas,
                                    kWidth, kHeight);
        s.context->Unmap(s.staging.Get(), 0);
        if (fitted) {
            s.yuy2.resize(static_cast<size_t>(kWidth) * kHeight * 2);
            *changed = s.converter.WriteCanvas(PixelFormat::YUY2, s.yuy2.data(), kWidth * 2, kWidth, kHeight);
        }

        // The window was resized: give the pool the new size for the following pictures.
        if (content.Width > 0 && content.Height > 0 && (content.Width != s.size.Width || content.Height != s.size.Height)) {
            s.size = content;
            frame.Close();
            s.pool.Recreate(s.winrtDevice, wgd::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, s.size);
        }
        return S_OK;
    } catch (const winrt::hresult_error& error) {
        return error.code();
    } catch (...) {
        return E_FAIL;
    }
}

}  // namespace tumon
