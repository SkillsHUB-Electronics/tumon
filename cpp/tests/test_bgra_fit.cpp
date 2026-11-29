// Checks for fitting a captured picture into the output canvas.
#include <cstdint>
#include <cstdio>
#include <vector>

#include "../src/feeder/bgra_fit.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

std::vector<uint8_t> Solid(int h, int stride, uint8_t value) { return std::vector<uint8_t>(static_cast<size_t>(stride) * h, value); }

int At(const std::vector<uint8_t>& f, int w, int x, int y) { return f[(static_cast<size_t>(y) * w + x) * 4]; }

}  // namespace

int main() {
    // A wide picture in a 4:3 canvas: black bars above and below, nothing written past the canvas.
    {
        const auto src = Solid(100, 320 * 4, 200);
        std::vector<uint8_t> dst(160 * 120 * 4 + 32, 0xA5);
        Check(tumon::FitBgra(src.data(), 320, 100, 320 * 4, dst.data(), 160, 120), "fit succeeds");
        Check(At(dst, 160, 80, 60) == 200, "picture in the middle");
        Check(At(dst, 160, 80, 5) == 0 && At(dst, 160, 80, 115) == 0, "black bars");
        Check(At(dst, 160, 0, 60) == 200 && At(dst, 160, 159, 60) == 200, "full width used");
        Check(dst[160 * 120 * 4] == 0xA5, "nothing past the canvas");
    }
    // Rows with padding (stride larger than the width) are honoured.
    {
        const int stride = 8 * 4 + 16;
        auto src = Solid(8, stride, 255);  // padding bytes are 255 too, so fill the pixels with 40
        for (int y = 0; y < 8; ++y) {
            for (int i = 0; i < 8 * 4; ++i) src[static_cast<size_t>(y) * stride + i] = 40;
        }
        std::vector<uint8_t> dst(4 * 4 * 4);
        Check(tumon::FitBgra(src.data(), 8, 8, stride, dst.data(), 4, 4), "padded fit succeeds");
        Check(At(dst, 4, 0, 0) == 40 && At(dst, 4, 3, 3) == 40, "padding is not read as picture");
    }
    // Shrinking averages: one-pixel black and white lines become grey instead of vanishing.
    {
        std::vector<uint8_t> src(16 * 16 * 4);
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                for (int c = 0; c < 4; ++c) src[(static_cast<size_t>(y) * 16 + x) * 4 + c] = (x % 2) ? 255 : 0;
            }
        }
        std::vector<uint8_t> dst(8 * 8 * 4);
        Check(tumon::FitBgra(src.data(), 16, 16, 16 * 4, dst.data(), 8, 8), "shrink succeeds");
        const int v = At(dst, 8, 3, 3);
        Check(v >= 120 && v <= 135, "thin lines average to grey");
    }
    // Enlarging works and keeps the colour.
    {
        const auto src = Solid(10, 40, 90);
        std::vector<uint8_t> dst(100 * 100 * 4);
        Check(tumon::FitBgra(src.data(), 10, 10, 40, dst.data(), 100, 100), "enlarge succeeds");
        Check(At(dst, 100, 0, 0) == 90 && At(dst, 100, 99, 99) == 90, "enlarged colour");
    }
    {
        std::vector<uint8_t> dst(16);
        Check(!tumon::FitBgra(nullptr, 2, 2, 8, dst.data(), 2, 2), "null source refused");
        Check(!tumon::FitBgra(dst.data(), 2, 2, 4, dst.data(), 2, 2), "too small stride refused");
        Check(!tumon::FitBgra(dst.data(), 0, 2, 8, dst.data(), 2, 2), "empty source refused");
    }
    if (g_failures == 0) std::printf("All fit checks passed.\n");
    return g_failures == 0 ? 0 : 1;
}
