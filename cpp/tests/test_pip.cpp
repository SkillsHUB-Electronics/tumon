// Checks for drawing the small camera picture into a corner (presentation mode).
#include <cstdint>
#include <cstdio>
#include <vector>

#include "../src/feeder/pip.h"

using tumon::Corner;
using tumon::InsetSize;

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
        out[i] = y;
        out[i + 1] = u;
        out[i + 2] = y;
        out[i + 3] = v;
    }
    return out;
}

int Luma(const std::vector<uint8_t>& f, int w, int x, int y) { return f[(static_cast<size_t>(y) * w + x) * 2]; }
int ColourU(const std::vector<uint8_t>& f, int w, int x, int y) { return f[(static_cast<size_t>(y) * w + (x & ~1)) * 2 + 1]; }

}  // namespace

int main() {
    constexpr int W = 1280, H = 720;
    const auto camera = Solid(640, 480, 200, 90, 160);

    // Each corner: the picture is there, with its colour; the opposite corner and the middle are untouched.
    const struct {
        Corner corner;
        bool left, top;
        const char* name;
    } corners[] = {{Corner::TopLeft, true, true, "top left"},
                   {Corner::TopRight, false, true, "top right"},
                   {Corner::BottomLeft, true, false, "bottom left"},
                   {Corner::BottomRight, false, false, "bottom right"}};
    for (const auto& c : corners) {
        auto main = Solid(W, H, 50, 128, 128);
        const auto r = tumon::PlaceInset(W, H, 640, 480, c.corner, InsetSize::Medium);
        Check(r.width == 320 && r.height == 240, "a medium inset is a quarter of the width, in the camera's shape");
        Check((r.x < W / 2) == c.left && (r.y < H / 2) == c.top, c.name);
        Check(r.x > 0 && r.y > 0 && r.x + r.width < W && r.y + r.height < H, "there is a margin to every edge");
        Check(tumon::DrawInset(main.data(), W, H, W * 2, camera.data(), 640, 480, 640 * 2, c.corner, InsetSize::Medium), "draws");
        Check(Luma(main, W, r.x + r.width / 2, r.y + r.height / 2) == 200, "camera brightness inside");
        Check(ColourU(main, W, r.x + r.width / 2, r.y + r.height / 2) == 90, "camera colour inside");
        Check(Luma(main, W, r.x - 1, r.y + r.height / 2) == 235, "a light frame beside it");
        Check(Luma(main, W, r.x + r.width / 2, r.y - 1) == 235, "a light frame above it");
        Check(Luma(main, W, W / 2, H / 2) == 50, "the middle is untouched");
        Check(Luma(main, W, c.left ? W - 2 : 1, c.top ? H - 2 : 1) == 50, "the opposite corner is untouched");
    }

    // Sizes grow, and a tall camera picture is limited to half the height.
    const int small = tumon::PlaceInset(W, H, 1280, 720, Corner::TopLeft, InsetSize::Small).width;
    const int medium = tumon::PlaceInset(W, H, 1280, 720, Corner::TopLeft, InsetSize::Medium).width;
    const int large = tumon::PlaceInset(W, H, 1280, 720, Corner::TopLeft, InsetSize::Large).width;
    Check(small == 256 && medium == 320 && large == 426, "small, medium and large");
    const auto tall = tumon::PlaceInset(W, H, 360, 640, Corner::BottomRight, InsetSize::Large);
    Check(tall.height == H / 2 && tall.width % 2 == 0 && tall.width < 210, "a tall picture keeps its shape within half the height");

    // Shrinking averages: a checkerboard of black and white pixels becomes grey, not one of them.
    {
        auto board = Solid(640, 360, 0, 128, 128);
        for (int y = 0; y < 360; ++y) {
            for (int x = 0; x < 640; ++x) board[(static_cast<size_t>(y) * 640 + x) * 2] = (x + y) % 2 ? 235 : 15;
        }
        auto main = Solid(W, H, 50, 128, 128);
        tumon::DrawInset(main.data(), W, H, W * 2, board.data(), 640, 360, 640 * 2, Corner::TopLeft, InsetSize::Medium);
        const auto r = tumon::PlaceInset(W, H, 640, 360, Corner::TopLeft, InsetSize::Medium);
        const int value = Luma(main, W, r.x + 40, r.y + 40);
        Check(value > 100 && value < 150, "averaged to grey");
    }

    // Only the person: where alpha is 0 the main picture stays, with no frame.
    {
        auto main = Solid(W, H, 50, 128, 128);
        std::vector<uint8_t> alpha(640 * 480, 0);
        for (int y = 0; y < 480; ++y)
            for (int x = 0; x < 320; ++x) alpha[static_cast<size_t>(y) * 640 + x] = 255;  // the left half is the person
        Check(tumon::DrawCutout(main.data(), W, H, W * 2, camera.data(), alpha.data(), 640, 480, 1280, Corner::BottomRight,
                                InsetSize::Medium),
              "cutout draws");
        const auto r = tumon::PlaceInset(W, H, 640, 480, Corner::BottomRight, InsetSize::Medium);
        Check(Luma(main, W, r.x + r.width / 4, H - 1) == 200, "the person, standing on the lower edge");
        Check(Luma(main, W, r.x + r.width * 3 / 4, H - 20) == 50, "the camera's background is gone");
        Check(Luma(main, W, r.x - 1, H - 20) == 50 && Luma(main, W, r.x + r.width / 4, H - r.height - 2) == 50, "no frame");
        auto top = Solid(W, H, 50, 128, 128);
        tumon::DrawCutout(top.data(), W, H, W * 2, camera.data(), alpha.data(), 640, 480, 1280, Corner::TopLeft, InsetSize::Medium);
        const auto t = tumon::PlaceInset(W, H, 640, 480, Corner::TopLeft, InsetSize::Medium);
        Check(Luma(top, W, t.x + 10, t.y + 10) == 200 && Luma(top, W, t.x + 10, 1) == 50, "in a top corner, with its margin");
    }

    // Bad arguments change nothing.
    {
        auto main = Solid(W, H, 50, 128, 128);
        const auto before = main;
        Check(!tumon::DrawInset(main.data(), W, H, W * 2, nullptr, 640, 480, 1280, Corner::TopLeft, InsetSize::Small), "no camera");
        Check(!tumon::DrawInset(main.data(), W, H, W, camera.data(), 640, 480, 1280, Corner::TopLeft, InsetSize::Small), "short stride");
        Check(!tumon::DrawInset(main.data(), W, H, W * 2, camera.data(), 641, 480, 1282, Corner::TopLeft, InsetSize::Small), "odd width");
        Check(main == before, "nothing written");
    }

    if (g_failures) return 1;
    std::printf("pip: ok\n");
    return 0;
}
