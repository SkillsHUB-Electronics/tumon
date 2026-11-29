// Checks for the picture effects, and how long they take on this PC.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/feeder/effects.h"

using tumon::Effects;

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

// A picture of four flat quarters, told apart by brightness: top left 40, top right 80, bottom left 120, bottom right 160.
std::vector<uint8_t> Quarters(int w, int h) {
    std::vector<uint8_t> f(static_cast<size_t>(w) * h * 2);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t* p = f.data() + (static_cast<size_t>(y) * w + x) * 2;
            p[0] = static_cast<uint8_t>(40 + (x >= w / 2 ? 40 : 0) + (y >= h / 2 ? 80 : 0));
            p[1] = 128;
        }
    }
    return f;
}

constexpr int W = 320, H = 240;

int Luma(const std::vector<uint8_t>& f, int x, int y) { return f[(static_cast<size_t>(y) * W + x) * 2]; }

// The four quarters of the result, read well inside each.
bool Reads(const std::vector<uint8_t>& f, int tl, int tr, int bl, int br) {
    return Luma(f, W * 3 / 8, H / 4) == tl && Luma(f, W * 5 / 8, H / 4) == tr && Luma(f, W * 3 / 8, H * 3 / 4) == bl &&
           Luma(f, W * 5 / 8, H * 3 / 4) == br;
}

std::vector<uint8_t> Apply(const std::vector<uint8_t>& in, const Effects& e) {
    std::vector<uint8_t> out(in.size(), 7);
    Check(tumon::ApplyEffects(in.data(), W, H, W * 2, e, out.data()), "applies");
    return out;
}

}  // namespace

int main() {
    const auto picture = Quarters(W, H);
    Effects e;
    Check(!e.Any(), "nothing chosen");
    Check(Apply(picture, e) == picture, "no effect leaves the picture as it is");

    e.mirror = true;
    Check(e.Any() && Reads(Apply(picture, e), 80, 40, 160, 120), "mirror");
    e = {};
    e.flip = true;
    Check(Reads(Apply(picture, e), 120, 160, 40, 80), "flip");
    e = {};
    e.rotate = 180;
    Check(Reads(Apply(picture, e), 160, 120, 80, 40), "half turn");
    e.rotate = 90;  // clockwise: the bottom left comes to the top left
    {
        const auto out = Apply(picture, e);
        Check(Reads(out, 120, 40, 160, 80), "quarter turn right");
        Check(Luma(out, 2, H / 2) == 16 && Luma(out, W - 3, H / 2) == 16, "black at the sides");
    }
    e.rotate = 270;
    Check(Reads(Apply(picture, e), 80, 160, 40, 120), "quarter turn left");

    e = {};
    e.zoom = 200;
    e.panX = -100;
    e.panY = -100;
    Check(Luma(Apply(picture, e), W - 8, H - 8) == 40, "zoomed into the top left");
    e.panX = 100;
    e.panY = 100;
    Check(Luma(Apply(picture, e), 8, 8) == 160, "zoomed into the bottom right");

    e = {};
    e.brightness = 50;
    Check(Luma(Apply(picture, e), 10, 10) == 80, "brighter");
    e = {};
    e.contrast = -100;
    Check(Luma(Apply(picture, e), 10, 10) == 128, "no contrast is grey");
    e = {};
    e.lowLight = true;
    Check(Luma(Apply(picture, e), 10, 10) > 40, "dark parts lifted");
    e = {};
    e.warmth = 100;
    {
        const auto out = Apply(picture, e);
        Check(out[1] == 103 && out[3] == 153, "warmer: less blue, more red");
    }

    // A label darkens a box at the bottom and puts white where the mask covers.
    {
        auto f = Quarters(W, H);
        std::vector<uint8_t> mask(40 * 10, 0);
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 20; ++x) mask[y * 40 + x] = 255;  // the left half is "text"
        Check(tumon::DrawLabel(f.data(), W, H, W * 2, mask.data(), 40, 10, false), "label");
        const int h = H / 14, w = h * 4, margin = 4;
        Check(Luma(f, margin + 4, H - margin - h / 2) == 235, "text is white");
        Check(Luma(f, margin + w - 6, H - margin - h / 2) < 70, "the box is darker");
        Check(Luma(f, W / 2, H / 4) != 235 && Luma(f, 10, 10) == 40, "the rest is untouched");
    }

    // BGRA to YUY2: white, black and red.
    {
        const uint8_t bgra[3][8] = {{255, 255, 255, 255, 255, 255, 255, 255}, {0, 0, 0, 255, 0, 0, 0, 255},
                                    {0, 0, 255, 255, 0, 0, 255, 255}};
        uint8_t out[4];
        tumon::BgraToYuy2(bgra[0], 2, 1, 8, out);
        Check(out[0] == 235 && out[1] == 128 && out[3] == 128, "white");
        tumon::BgraToYuy2(bgra[1], 2, 1, 8, out);
        Check(out[0] == 16 && out[1] == 128, "black");
        tumon::BgraToYuy2(bgra[2], 2, 1, 8, out);
        Check(out[0] == 82 && out[1] == 90 && out[3] == 240, "red");
    }

    Check(!tumon::ApplyEffects(picture.data(), W, H, W, Effects{}, nullptr), "bad arguments");

    // Time for one 1280x720 picture, printed so that it can be looked at; 30 a second leave 33 ms each.
    {
        const auto large = Quarters(1280, 720);
        std::vector<uint8_t> out(large.size());
        Effects all;
        all.mirror = true;
        all.zoom = 150;
        all.brightness = 10;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 30; ++i) tumon::ApplyEffects(large.data(), 1280, 720, 2560, all, out.data());
        const double each = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 30;
        std::printf("effects: %.1f ms for one 1280x720 picture\n", each);
    }

    if (g_failures) return 1;
    std::printf("effects: ok\n");
    return 0;
}
