#include "pip.h"

#include <algorithm>
#include <cstddef>

namespace tumon {

namespace {

constexpr uint8_t kWhiteY = 235;
constexpr uint8_t kNeutral = 128;

int Even(int value) { return value & ~1; }

}  // namespace

InsetRect PlaceInset(int width, int height, int cameraWidth, int cameraHeight, Corner corner, InsetSize size) {
    InsetRect r;
    if (width < 64 || height < 64 || cameraWidth < 2 || cameraHeight < 2) return r;
    const int divisor = size == InsetSize::Small ? 5 : size == InsetSize::Large ? 3 : 4;
    r.width = Even(width / divisor);
    r.height = static_cast<int>(static_cast<int64_t>(r.width) * cameraHeight / cameraWidth);
    if (r.height > height / 2) {  // a tall camera picture: limit the height and keep the shape
        r.height = height / 2;
        r.width = Even(static_cast<int>(static_cast<int64_t>(r.height) * cameraWidth / cameraHeight));
    }
    if (r.width < 2 || r.height < 2) return InsetRect{};
    const int margin = Even(std::max(4, width / 64));
    const bool left = corner == Corner::TopLeft || corner == Corner::BottomLeft;
    const bool top = corner == Corner::TopLeft || corner == Corner::TopRight;
    r.x = Even(left ? margin : width - margin - r.width);
    r.y = top ? margin : height - margin - r.height;
    return r;
}

bool DrawInset(uint8_t* main, int width, int height, int stride, const uint8_t* camera, int cameraWidth, int cameraHeight,
               int cameraStride, Corner corner, InsetSize size) {
    if (!main || !camera || (width & 1) || (cameraWidth & 1) || stride < width * 2 || cameraStride < cameraWidth * 2) {
        return false;
    }
    const InsetRect r = PlaceInset(width, height, cameraWidth, cameraHeight, corner, size);
    if (r.width <= 0) return false;

    // The frame, a couple of pixels around the picture (inside the margin).
    const int border = Even(std::max(2, width / 480));
    for (int y = std::max(0, r.y - border); y < std::min(height, r.y + r.height + border); ++y) {
        uint8_t* row = main + static_cast<size_t>(y) * stride;
        const bool whole = y < r.y || y >= r.y + r.height;
        for (int x = std::max(0, r.x - border); x < std::min(width, r.x + r.width + border); x += 2) {
            if (!whole && x >= r.x && x < r.x + r.width) continue;
            row[x * 2 + 0] = kWhiteY;
            row[x * 2 + 1] = kNeutral;
            row[x * 2 + 2] = kWhiteY;
            row[x * 2 + 3] = kNeutral;
        }
    }

    // Each destination pixel is the average of the camera pixels it covers.
    auto span = [](int index, int from, int to, int* begin, int* end) {
        *begin = static_cast<int>(static_cast<int64_t>(index) * from / to);
        *end = std::max(*begin + 1, static_cast<int>(static_cast<int64_t>(index + 1) * from / to));
    };
    for (int y = 0; y < r.height; ++y) {
        int top, bottom;
        span(y, cameraHeight, r.height, &top, &bottom);
        uint8_t* out = main + static_cast<size_t>(r.y + y) * stride + static_cast<size_t>(r.x) * 2;
        for (int x = 0; x < r.width; x += 2) {
            int left, middle, right;
            span(x, cameraWidth, r.width, &left, &middle);
            span(x + 1, cameraWidth, r.width, &middle, &right);
            unsigned y0 = 0, n0 = 0, y1 = 0, n1 = 0, u = 0, v = 0, nc = 0;
            for (int sy = top; sy < bottom; ++sy) {
                const uint8_t* row = camera + static_cast<size_t>(sy) * cameraStride;
                for (int sx = left; sx < middle && sx < cameraWidth; ++sx, ++n0) y0 += row[sx * 2];
                for (int sx = middle; sx < right && sx < cameraWidth; ++sx, ++n1) y1 += row[sx * 2];
                for (int pair = left & ~1; pair < right && pair < cameraWidth; pair += 2, ++nc) {
                    u += row[pair * 2 + 1];
                    v += row[pair * 2 + 3];
                }
            }
            out[x * 2 + 0] = static_cast<uint8_t>(n0 ? y0 / n0 : 16);
            out[x * 2 + 1] = static_cast<uint8_t>(nc ? u / nc : kNeutral);
            out[x * 2 + 2] = static_cast<uint8_t>(n1 ? y1 / n1 : (n0 ? y0 / n0 : 16));
            out[x * 2 + 3] = static_cast<uint8_t>(nc ? v / nc : kNeutral);
        }
    }
    return true;
}

bool DrawCutout(uint8_t* main, int width, int height, int stride, const uint8_t* camera, const uint8_t* alpha,
                int cameraWidth, int cameraHeight, int cameraStride, Corner corner, InsetSize size) {
    if (!main || !camera || !alpha || (width & 1) || (cameraWidth & 1) || stride < width * 2 || cameraStride < cameraWidth * 2) {
        return false;
    }
    InsetRect r = PlaceInset(width, height, cameraWidth, cameraHeight, corner, size);
    if (r.width <= 0) return false;
    if (corner == Corner::BottomLeft || corner == Corner::BottomRight) r.y = height - r.height;

    auto begin = [](int index, int from, int to) { return static_cast<int>(static_cast<int64_t>(index) * from / to); };
    for (int y = 0; y < r.height; ++y) {
        const int top = begin(y, cameraHeight, r.height);
        const int bottom = std::max(top + 1, begin(y + 1, cameraHeight, r.height));
        uint8_t* out = main + static_cast<size_t>(r.y + y) * stride + static_cast<size_t>(r.x) * 2;
        for (int x = 0; x < r.width; x += 2) {
            const int left = begin(x, cameraWidth, r.width);
            const int right = std::max(left + 2, begin(x + 2, cameraWidth, r.width));
            const int middle = std::max(left + 1, begin(x + 1, cameraWidth, r.width));
            // averages over the camera pixels each destination pixel covers, and of how much of them is the person
            unsigned y0 = 0, a0 = 0, n0 = 0, y1 = 0, a1 = 0, n1 = 0, u = 0, v = 0, nc = 0;
            for (int sy = top; sy < bottom; ++sy) {
                const uint8_t* row = camera + static_cast<size_t>(sy) * cameraStride;
                const uint8_t* cover = alpha + static_cast<size_t>(sy) * cameraWidth;
                for (int sx = left; sx < middle && sx < cameraWidth; ++sx, ++n0) {
                    y0 += row[sx * 2];
                    a0 += cover[sx];
                }
                for (int sx = middle; sx < right && sx < cameraWidth; ++sx, ++n1) {
                    y1 += row[sx * 2];
                    a1 += cover[sx];
                }
                for (int pair = left & ~1; pair < right && pair < cameraWidth; pair += 2, ++nc) {
                    u += row[pair * 2 + 1];
                    v += row[pair * 2 + 3];
                }
            }
            if (!n0 || !nc) continue;
            const unsigned first = a0 / n0, second = n1 ? a1 / n1 : first, both = (first + second) / 2;
            auto mix = [](unsigned person, unsigned behind, unsigned amount) {
                return static_cast<uint8_t>((person * amount + behind * (255 - amount) + 127) / 255);
            };
            out[x * 2 + 0] = mix(y0 / n0, out[x * 2 + 0], first);
            out[x * 2 + 2] = mix(n1 ? y1 / n1 : y0 / n0, out[x * 2 + 2], second);
            out[x * 2 + 1] = mix(u / nc, out[x * 2 + 1], both);
            out[x * 2 + 3] = mix(v / nc, out[x * 2 + 3], both);
        }
    }
    return true;
}

}  // namespace tumon
