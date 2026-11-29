// tumon_capture_test: checks screen and window capture on a real desktop. It makes its own window with known colours
// and captures only that window, so nothing of the user's screen is read or stored. Not part of CTest: it needs an
// interactive desktop.
#include <windows.h>
#include <objbase.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/feeder/camera_feeder.h"
#include "../src/feeder/screen_capture.h"

namespace {

LRESULT CALLBACK Paint(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_PAINT) {
        PAINTSTRUCT ps;
        const HDC dc = BeginPaint(window, &ps);
        RECT area;
        GetClientRect(window, &area);
        RECT left = area, right = area;
        left.right = right.left = area.right / 2;
        const HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
        const HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
        FillRect(dc, &left, white);
        FillRect(dc, &right, black);
        DeleteObject(white);
        DeleteObject(black);
        EndPaint(window, &ps);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void Messages(int milliseconds) {
    const ULONGLONG end = GetTickCount64() + milliseconds;
    MSG msg;
    while (GetTickCount64() < end) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

int Luma(const std::vector<uint8_t>& yuy2, int x, int y) {
    return yuy2[static_cast<size_t>(y) * tumon::ScreenCapture::kWidth * 2 + static_cast<size_t>(x) * 2];
}

int g_failures = 0;
void Check(bool ok, const char* what) {
    std::printf("  %-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) ++g_failures;
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;

    std::printf("screens: %zu, other windows: %zu\n", tumon::ListScreens().size(), tumon::ListWindows().size());
    Check(!tumon::ListScreens().empty(), "at least one screen is listed");

    WNDCLASSW cls{};
    cls.lpfnWndProc = Paint;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"TumonCaptureTest";
    RegisterClassW(&cls);
    const HWND window = CreateWindowExW(WS_EX_TOPMOST, cls.lpszClassName, L"Tumon capture test", WS_POPUP | WS_VISIBLE, 100, 100, 640, 360,
                                        nullptr, nullptr, cls.hInstance, nullptr);
    Messages(500);

    tumon::ScreenCapture capture;
    const HRESULT opened = capture.Open(nullptr, window);
    std::printf("open: 0x%08lX\n", static_cast<unsigned long>(opened));
    Check(SUCCEEDED(opened), "capture of the test window opens");
    bool got = false;
    HRESULT hr = S_OK;
    for (int i = 0; i < 100 && SUCCEEDED(hr) && !got; ++i) {
        InvalidateRect(window, nullptr, FALSE);
        Messages(30);
        hr = capture.Update(&got);
    }
    Check(got && capture.Picture().size() == 1280u * 720u * 2u, "a 1280x720 YUY2 picture arrives");
    if (got) {
        const int left = Luma(capture.Picture(), 320, 360);
        const int right = Luma(capture.Picture(), 960, 360);
        std::printf("luma left %d, right %d\n", left, right);
        Check(left > 200 && right < 50, "left half white, right half black");
    }
    // The same window through the engine the app uses, in preview mode (so no camera program is needed). Set
    // TUMON_CHANNEL_NAME to keep this apart from a running Tumon.
    {
        std::atomic<int> pictures{0};
        std::atomic<int> state{-1};
        tumon::FeederOptions options;
        options.kind = tumon::SourceKind::Window;
        options.window = window;
        options.camera = L"test window";
        options.onPicture = [&](const uint8_t* yuy2, int width, int height, int) {
            if (width == 1280 && height == 720 && yuy2[(360 * 1280 + 320) * 2] > 200) ++pictures;
        };
        tumon::CameraFeeder feeder;
        feeder.SetPreview(true);
        feeder.Start(options, [&](const tumon::FeederStatus& s) { state = static_cast<int>(s.state); });
        Messages(2000);
        const int seen = pictures;
        std::printf("pictures in about 2 seconds: %d\n", seen);
        Check(seen > 30, "the engine delivers a steady stream even though the window does not change");
        feeder.SetPreview(false);
        Messages(500);
        const int after = pictures;
        Messages(500);
        Check(pictures == after, "without preview or viewer, capture stops");
        feeder.SetPreview(true);
        Messages(1000);
        ShowWindow(window, SW_MINIMIZE);
        Messages(500);
        DestroyWindow(window);
        Messages(1500);
        Check(state == static_cast<int>(tumon::FeederState::CameraMissing), "a closed window is reported by the engine");
        feeder.Stop();
    }
    bool changed = false;
    Check(FAILED(capture.Update(&changed)), "a closed window is reported");
    capture.Close();
    Check(!capture.IsOpen(), "capture closes");

    CoUninitialize();
    std::printf(g_failures ? "RESULT: FAILURES\n" : "RESULT: window capture works.\n");
    return g_failures ? 1 : 0;
}
