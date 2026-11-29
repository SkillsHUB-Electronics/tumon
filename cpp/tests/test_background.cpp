// Checks for the background effects' picture work, and how long it takes on this PC.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/feeder/background.h"

using tumon::kMaskHeight;
using tumon::kMaskWidth;

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

std::vector<uint8_t> Solid(int w, int h, uint8_t y, uint8_t u, uint8_t v) {
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 2);
    for (size_t i = 0; i < out.size(); i += 4) {
        out[i] = out[i + 2] = y;
        out[i + 1] = u;
        out[i + 3] = v;
    }
    return out;
}

constexpr int W = 640, H = 360;

int Luma(const std::vector<uint8_t>& f, int x, int y) { return f[(static_cast<size_t>(y) * W + x) * 2]; }

// A mask with the person in the left half.
std::vector<float> LeftHalf() {
    std::vector<float> mask(static_cast<size_t>(kMaskWidth) * kMaskHeight, 0.0f);
    for (int y = 0; y < kMaskHeight; ++y)
        for (int x = 0; x < kMaskWidth / 2; ++x) mask[y * kMaskWidth + x] = 1.0f;
    return mask;
}

}  // namespace

int main() {
    // The model's input: planes of red, green and blue from 0 to 1.
    {
        const auto red = Solid(W, H, 82, 90, 240);
        std::vector<float> planes(3 * kMaskWidth * kMaskHeight);
        Check(tumon::PictureToModel(red.data(), W, H, W * 2, planes.data()), "input made");
        const int at = 100 * kMaskWidth + 100, n = kMaskWidth * kMaskHeight;
        Check(planes[at] > 0.97f && planes[n + at] < 0.03f && planes[2 * n + at] < 0.03f, "red is red");
    }
    // The mask is steadied, but a large change comes through quickly.
    {
        std::vector<float> kept;
        float value = 1.0f;
        tumon::SteadyMask(&kept, &value, 1);
        Check(kept[0] == 1.0f, "first mask as it is");
        value = 0.9f;
        tumon::SteadyMask(&kept, &value, 1);
        Check(kept[0] > 0.93f && kept[0] < 0.97f, "a small change comes gradually");
        value = 0.0f;
        tumon::SteadyMask(&kept, &value, 1);
        Check(kept[0] == 0.0f, "a large change at once");
    }

    // Person from the picture, the rest from the background.
    const auto mask = LeftHalf();
    {
        const auto picture = Solid(W, H, 200, 128, 128);
        const auto behind = Solid(320, 320, 40, 100, 150);  // another shape: it covers, cut at top and bottom
        std::vector<uint8_t> out(picture.size());
        Check(tumon::OverBackground(picture.data(), W, H, W * 2, mask.data(), behind.data(), 320, 320, out.data()), "composed");
        Check(Luma(out, 100, 180) == 200, "the person stays");
        Check(Luma(out, 500, 180) == 40 && out[(180 * W + 500) * 2 + 1] == 100, "the background is replaced, with colour");
    }

    // Blur leaves the person out: a bright person must not light up the dark background beside them.
    {
        auto picture = Solid(W, H, 20, 128, 128);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W / 2; ++x) picture[(static_cast<size_t>(y) * W + x) * 2] = 220;
        std::vector<uint8_t> with(picture.size()), without(picture.size());
        Check(tumon::BlurPicture(picture.data(), W, H, W * 2, mask.data(), true, with.data()), "blurred");
        Check(tumon::BlurPicture(picture.data(), W, H, W * 2, nullptr, true, without.data()), "blurred whole");
        Check(Luma(with, W / 2 + 8, H / 2) < 40, "no smear of the person into the background");
        Check(Luma(without, W / 2 + 8, H / 2) > 60, "blurring everything does mix them");
    }
    // Strong blur removes more detail than slight blur.
    {
        auto stripes = Solid(W, H, 20, 128, 128);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if ((x / 12) % 2) stripes[(static_cast<size_t>(y) * W + x) * 2] = 220;
        auto spread = [&](bool strong) {
            std::vector<uint8_t> out(stripes.size());
            tumon::BlurPicture(stripes.data(), W, H, W * 2, nullptr, strong, out.data());
            int least = 255, most = 0;
            for (int x = 100; x < 500; ++x) {
                least = std::min(least, Luma(out, x, 180));
                most = std::max(most, Luma(out, x, 180));
            }
            return most - least;
        };
        const int slight = spread(false), strong = spread(true);
        std::printf("stripes left: slight %d, strong %d\n", slight, strong);
        Check(strong < slight && strong < 20 && slight < 200, "slight and strong");
    }
    {
        std::vector<uint8_t> out(Solid(W, H, 0, 0, 0));
        Check(!tumon::BlurPicture(out.data(), W, H, W * 2, nullptr, true, out.data()), "not onto itself");
        Check(!tumon::OverBackground(out.data(), W, H, W, mask.data(), out.data(), W, H, nullptr), "bad arguments");
    }

    // Time for one 1280x720 picture; 30 a second leave 33 ms each.
    {
        const auto large = Solid(1280, 720, 100, 128, 128);
        std::vector<uint8_t> blurred(large.size()), out(large.size());
        std::vector<float> planes(3 * kMaskWidth * kMaskHeight);
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 30; ++i) {
            tumon::PictureToModel(large.data(), 1280, 720, 2560, planes.data());
            tumon::BlurPicture(large.data(), 1280, 720, 2560, mask.data(), true, blurred.data());
            tumon::OverBackground(large.data(), 1280, 720, 2560, mask.data(), blurred.data(), 1280, 720, out.data());
        }
        const double each = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 30;
        std::printf("background: %.1f ms for one 1280x720 picture, without the model\n", each);
    }

    if (g_failures) return 1;
    std::printf("background: ok\n");
    return 0;
}
