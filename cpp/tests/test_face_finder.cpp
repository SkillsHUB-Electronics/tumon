// The Windows face detector can be called and finds nothing in an even picture. How well it finds real faces cannot be
// tested here. Where Windows has no detector (some server editions) there is nothing to check.
#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "../src/feeder/face_finder.h"

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    if (!tumon::FaceFinder::Supported()) {
        std::printf("face_finder: skipped, no face detector on this PC\n");
        CoUninitialize();
        return 0;
    }
    int failures = 0;
    {
        constexpr int W = 1280, H = 720;
        std::vector<uint8_t> picture(static_cast<size_t>(W) * H * 2, 128);
        tumon::FaceFinder finder;
        std::vector<tumon::FaceBox> faces;
        int luma = 0;
        if (!finder.Find(picture.data(), W, H, W * 2, &faces, &luma)) ++failures;
        if (!faces.empty() || luma != 128) ++failures;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 10; ++i) finder.Find(picture.data(), W, H, W * 2, &faces, &luma);
        const auto took = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
        std::printf("face_finder: %.1f ms for an even 1280x720 picture\n", took.count() / 10000.0);
        if (finder.Find(picture.data(), 8, 8, 16, &faces, &luma)) ++failures;  // too small
    }
    CoUninitialize();
    if (failures) {
        std::printf("FAIL: face_finder (%d)\n", failures);
        return 1;
    }
    std::printf("face_finder: ok\n");
    return 0;
}
