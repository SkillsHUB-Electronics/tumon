// Captures a screen or one window with Windows.Graphics.Capture and gives the pictures as YUY2 of a fixed size.
// Windows draws a border around whatever is being captured, so the user can see it.
#pragma once

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tumon {

struct ScreenInfo {
    HMONITOR monitor = nullptr;
    std::wstring device;  // for example \\.\DISPLAY1; stable enough to remember the choice
    int width = 0;        // pixels
    int height = 0;
    bool primary = false;
};

struct WindowInfo {
    HWND window = nullptr;
    std::wstring title;
};

// Screens, the main one first.
std::vector<ScreenInfo> ListScreens();
// Visible application windows with a title, front-most first; windows of this process are left out.
std::vector<WindowInfo> ListWindows();

class ScreenCapture {
public:
    static constexpr int kWidth = 1280;
    static constexpr int kHeight = 720;

    ScreenCapture();
    ~ScreenCapture();
    ScreenCapture(const ScreenCapture&) = delete;
    ScreenCapture& operator=(const ScreenCapture&) = delete;

    // Exactly one of `monitor` and `window` is used (window if not null). The calling thread needs COM (MTA).
    HRESULT Open(HMONITOR monitor, HWND window);
    void Close();
    bool IsOpen() const;

    // Takes the newest captured picture, if there is one. The latest picture stays in Picture() until the next.
    // Fails when the window was closed or capture stopped working.
    HRESULT Update(bool* changed);
    // kWidth x kHeight YUY2, tightly packed. Empty until the first picture arrived.
    const std::vector<uint8_t>& Picture() const;
    // The captured window is minimized, so no new pictures arrive.
    bool Minimized() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace tumon
