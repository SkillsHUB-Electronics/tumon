#include "effects.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace tumon {

namespace {

constexpr uint8_t kBlackY = 16;
constexpr uint8_t kWhiteY = 235;
constexpr uint8_t kNeutral = 128;

uint8_t Byte(int value) { return static_cast<uint8_t>(std::clamp(value, 0, 255)); }

// A place along one side of the source: the two pixels around it and how far it is towards the second (of 256).
struct Spot {
    int first = 0;
    int second = 0;
    int weight = 0;
};

Spot SpotAt(double fraction, int size) {
    const double at = std::clamp(fraction * size - 0.5, 0.0, static_cast<double>(size - 1));
    Spot s;
    s.first = static_cast<int>(at);
    s.second = std::min(size - 1, s.first + 1);
    s.weight = static_cast<int>((at - s.first) * 256.0);
    return s;
}

}  // namespace

bool ApplyEffects(const uint8_t* src, int width, int height, int srcStride, const Effects& e, uint8_t* dst) {
    if (!src || !dst || src == dst || width < 2 || height < 2 || (width & 1) || srcStride < width * 2) return false;
    const int rotate = ((e.rotate % 360) + 360) % 360;
    if (rotate % 90 != 0) return false;
    const bool quarter = rotate == 90 || rotate == 270;

    // The turned picture, fitted into width x height.
    int outWidth = width, outHeight = height;
    if (quarter) {
        const double scale = std::min(static_cast<double>(width) / height, static_cast<double>(height) / width);
        outWidth = std::max(2, static_cast<int>(height * scale) & ~1);
        outHeight = std::max(2, static_cast<int>(width * scale));
    }
    const int left = ((width - outWidth) / 2) & ~1;
    const int top = (height - outHeight) / 2;

    // Where each column and each row of the output comes from. Zoom and pan are in the picture as seen, then mirror
    // and flip, then the turn back to the source.
    const double zoom = std::clamp(e.zoom, 100, 300) / 100.0;
    const double startX = (1.0 - 1.0 / zoom) * (std::clamp(e.panX, -100, 100) + 100) / 200.0;
    const double startY = (1.0 - 1.0 / zoom) * (std::clamp(e.panY, -100, 100) + 100) / 200.0;
    // Without a quarter turn a column gives the source x and a row the source y; with one, the other way round.
    std::vector<Spot> columns(outWidth), rows(outHeight);
    for (int x = 0; x < outWidth; ++x) {
        double u = startX + (x + 0.5) / outWidth / zoom;
        if (e.mirror) u = 1.0 - u;
        if (rotate == 90) columns[x] = SpotAt(1.0 - u, height);       // source y
        else if (rotate == 270) columns[x] = SpotAt(u, height);       // source y
        else columns[x] = SpotAt(rotate == 180 ? 1.0 - u : u, width);  // source x
    }
    for (int y = 0; y < outHeight; ++y) {
        double v = startY + (y + 0.5) / outHeight / zoom;
        if (e.flip) v = 1.0 - v;
        if (rotate == 90) rows[y] = SpotAt(v, width);                   // source x
        else if (rotate == 270) rows[y] = SpotAt(1.0 - v, width);       // source x
        else rows[y] = SpotAt(rotate == 180 ? 1.0 - v : v, height);     // source y
    }

    // Colour, as tables.
    uint8_t luma[256];
    const double contrast = 1.0 + std::clamp(e.contrast, -100, 100) / 100.0;
    const double brightness = std::clamp(e.brightness, -100, 100) * 0.8;
    for (int i = 0; i < 256; ++i) {
        double value = i;
        if (e.lowLight) value = 16.0 + 219.0 * std::pow(std::clamp((value - 16.0) / 219.0, 0.0, 1.0), 0.65);
        value = (value - 128.0) * contrast + 128.0 + brightness;
        luma[i] = Byte(static_cast<int>(std::lround(value)));
    }
    const int warm = std::clamp(e.warmth, -100, 100) / 4;  // red up and blue down, or the other way

    for (int y = 0; y < height; ++y) {
        uint8_t* out = dst + static_cast<size_t>(y) * width * 2;
        const int row = y - top;
        for (int x = 0; x < width; x += 2) {
            const int column = x - left;
            if (row < 0 || row >= outHeight || column < 0 || column >= outWidth) {
                out[x * 2] = out[x * 2 + 2] = kBlackY;
                out[x * 2 + 1] = out[x * 2 + 3] = kNeutral;
                continue;
            }
            for (int side = 0; side < 2; ++side) {
                const Spot& a = columns[std::min(column + side, outWidth - 1)];
                const Spot& b = rows[row];
                const Spot& sx = quarter ? b : a;
                const Spot& sy = quarter ? a : b;
                const uint8_t* upper = src + static_cast<size_t>(sy.first) * srcStride;
                const uint8_t* lower = src + static_cast<size_t>(sy.second) * srcStride;
                const int high = upper[sx.first * 2] * (256 - sx.weight) + upper[sx.second * 2] * sx.weight;
                const int low = lower[sx.first * 2] * (256 - sx.weight) + lower[sx.second * 2] * sx.weight;
                out[(x + side) * 2] = luma[(high * (256 - sy.weight) + low * sy.weight + 32768) >> 16];
                if (side == 0) {  // colour is stored once for each pair of pixels
                    const uint8_t* line = sy.weight < 128 ? upper : lower;
                    const int pair = (sx.weight < 128 ? sx.first : sx.second) & ~1;
                    out[x * 2 + 1] = Byte(line[pair * 2 + 1] - warm);  // blue difference
                    out[x * 2 + 3] = Byte(line[pair * 2 + 3] + warm);  // red difference
                }
            }
        }
    }
    return true;
}

bool DrawLabel(uint8_t* picture, int width, int height, int stride, const uint8_t* mask, int maskWidth, int maskHeight,
               bool right) {
    if (!picture || !mask || width < 64 || height < 64 || (width & 1) || stride < width * 2 || maskWidth < 1 || maskHeight < 1) {
        return false;
    }
    const int margin = std::max(4, width / 64) & ~1;
    int labelHeight = std::max(8, height / 14);
    int labelWidth = static_cast<int>(static_cast<int64_t>(maskWidth) * labelHeight / maskHeight);
    if (labelWidth > width - 2 * margin) {  // a very long name: make it smaller rather than cut it
        labelWidth = width - 2 * margin;
        labelHeight = std::max(1, static_cast<int>(static_cast<int64_t>(maskHeight) * labelWidth / maskWidth));
    }
    labelWidth = std::max(2, labelWidth & ~1);
    const int left = (right ? width - margin - labelWidth : margin) & ~1;
    const int top = std::max(0, height - margin - labelHeight);
    for (int y = 0; y < labelHeight && top + y < height; ++y) {
        uint8_t* row = picture + static_cast<size_t>(top + y) * stride;
        const uint8_t* line = mask + static_cast<size_t>(static_cast<int64_t>(y) * maskHeight / labelHeight) * maskWidth;
        for (int x = 0; x < labelWidth; x += 2) {
            uint8_t* out = row + static_cast<size_t>(left + x) * 2;
            for (int side = 0; side < 2; ++side) {
                const int cover = line[static_cast<int64_t>(x + side) * maskWidth / labelWidth];
                const int dark = kBlackY + (out[side * 2] - kBlackY) * 35 / 100;
                out[side * 2] = Byte(dark + (kWhiteY - dark) * cover / 255);
            }
            out[1] = Byte(kNeutral + (out[1] - kNeutral) * 35 / 100);
            out[3] = Byte(kNeutral + (out[3] - kNeutral) * 35 / 100);
        }
    }
    return true;
}

bool BgraToYuy2(const uint8_t* bgra, int width, int height, int bgraStride, uint8_t* yuy2) {
    if (!bgra || !yuy2 || width < 2 || height < 1 || (width & 1) || bgraStride < width * 4) return false;
    for (int y = 0; y < height; ++y) {
        const uint8_t* in = bgra + static_cast<size_t>(y) * bgraStride;
        uint8_t* out = yuy2 + static_cast<size_t>(y) * width * 2;
        for (int x = 0; x < width; x += 2, in += 8, out += 4) {
            const int b = (in[0] + in[4]) / 2, g = (in[1] + in[5]) / 2, r = (in[2] + in[6]) / 2;
            out[0] = Byte(((66 * in[2] + 129 * in[1] + 25 * in[0] + 128) >> 8) + 16);
            out[2] = Byte(((66 * in[6] + 129 * in[5] + 25 * in[4] + 128) >> 8) + 16);
            out[1] = Byte(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
            out[3] = Byte(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
        }
    }
    return true;
}

}  // namespace tumon
