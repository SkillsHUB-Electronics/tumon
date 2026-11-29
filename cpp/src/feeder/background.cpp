#include "background.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tumon {

namespace {

bool Good(const uint8_t* picture, int width, int height, int stride) {
    return picture && width >= 16 && height >= 16 && !(width & 1) && stride >= width * 2;
}

float Unit(int value) { return std::clamp(value, 0, 255) / 255.0f; }

// Mean over a square of 2 * radius + 1 (smaller at the borders), by running sums: the cost does not grow with radius.
void BoxMean(std::vector<float>* plane, std::vector<float>* work, int w, int h, int radius) {
    work->resize(plane->size());
    for (int y = 0; y < h; ++y) {
        const float* in = plane->data() + static_cast<size_t>(y) * w;
        float* out = work->data() + static_cast<size_t>(y) * w;
        float sum = 0;
        for (int x = 0; x < std::min(radius, w); ++x) sum += in[x];
        for (int x = 0; x < w; ++x) {
            if (x + radius < w) sum += in[x + radius];
            if (x - radius - 1 >= 0) sum -= in[x - radius - 1];
            out[x] = sum / (std::min(w - 1, x + radius) - std::max(0, x - radius) + 1);
        }
    }
    std::vector<float> sum(w, 0.0f);
    for (int y = 0; y < std::min(radius, h); ++y) {
        for (int x = 0; x < w; ++x) sum[x] += (*work)[static_cast<size_t>(y) * w + x];
    }
    for (int y = 0; y < h; ++y) {
        if (y + radius < h) {
            for (int x = 0; x < w; ++x) sum[x] += (*work)[static_cast<size_t>(y + radius) * w + x];
        }
        if (y - radius - 1 >= 0) {
            for (int x = 0; x < w; ++x) sum[x] -= (*work)[static_cast<size_t>(y - radius - 1) * w + x];
        }
        const float count = static_cast<float>(std::min(h - 1, y + radius) - std::max(0, y - radius) + 1);
        for (int x = 0; x < w; ++x) (*plane)[static_cast<size_t>(y) * w + x] = sum[x] / count;
    }
}

// How much of each picture pixel is the person (0 to 255), with the edge moved onto the edges seen in the picture.
// The model's mask is coarse (256 x 144); a guided filter (He, Sun and Tang) explains it locally as a straight function
// of the picture's brightness and colour, so that it follows hair and shoulders. Worked out on a small copy.
void RefineMask(const uint8_t* picture, int width, int height, int stride, const float* person, std::vector<uint8_t>* alpha) {
    const int w = std::min(width, 384), h = std::max(8, static_cast<int>(static_cast<int64_t>(w) * height / width));
    const int radius = std::max(2, w / 64);
    const float flat = 0.0008f;  // how much colour must vary before the mask follows it
    const size_t n = static_cast<size_t>(w) * h;
    // guide (3), mask, guide x mask (3), guide x guide (6)
    std::vector<float> plane[13], work;
    for (auto& p : plane) p.resize(n);
    for (int y = 0; y < h; ++y) {
        const int sy = static_cast<int>((2 * y + 1) * static_cast<int64_t>(height) / (2 * h));
        const uint8_t* line = picture + static_cast<size_t>(sy) * stride;
        const double my = std::clamp((y + 0.5) * kMaskHeight / h - 0.5, 0.0, kMaskHeight - 1.001);
        for (int x = 0; x < w; ++x) {
            const int sx = static_cast<int>((2 * x + 1) * static_cast<int64_t>(width) / (2 * w));
            const double mx = std::clamp((x + 0.5) * kMaskWidth / w - 0.5, 0.0, kMaskWidth - 1.001);
            const int mi = static_cast<int>(mx), mj = static_cast<int>(my);
            const float fx = static_cast<float>(mx - mi), fy = static_cast<float>(my - mj);
            const float* m = person + mj * kMaskWidth + mi;
            const float value = (m[0] * (1 - fx) + m[1] * fx) * (1 - fy) + (m[kMaskWidth] * (1 - fx) + m[kMaskWidth + 1] * fx) * fy;
            const float g[3] = {line[sx * 2] / 255.0f, line[(sx & ~1) * 2 + 1] / 255.0f, line[(sx & ~1) * 2 + 3] / 255.0f};
            const size_t i = static_cast<size_t>(y) * w + x;
            for (int c = 0; c < 3; ++c) {
                plane[c][i] = g[c];
                plane[4 + c][i] = g[c] * value;
            }
            plane[3][i] = value;
            plane[7][i] = g[0] * g[0];
            plane[8][i] = g[0] * g[1];
            plane[9][i] = g[0] * g[2];
            plane[10][i] = g[1] * g[1];
            plane[11][i] = g[1] * g[2];
            plane[12][i] = g[2] * g[2];
        }
    }
    for (auto& p : plane) BoxMean(&p, &work, w, h, radius);
    // Where the whole square is background or person there is no edge to find: those pixels are filled at once.
    std::vector<uint8_t> sure(n);
    for (size_t i = 0; i < n; ++i) sure[i] = plane[3][i] < 0.02f ? 1 : plane[3][i] > 0.98f ? 2 : 0;

    // For each square: mask = a . guide + b, from the covariances (a symmetric 3 x 3 system).
    std::vector<float> a[3], b(n);
    for (auto& p : a) p.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const float g0 = plane[0][i], g1 = plane[1][i], g2 = plane[2][i], m = plane[3][i];
        const float s00 = plane[7][i] - g0 * g0 + flat, s01 = plane[8][i] - g0 * g1, s02 = plane[9][i] - g0 * g2;
        const float s11 = plane[10][i] - g1 * g1 + flat, s12 = plane[11][i] - g1 * g2, s22 = plane[12][i] - g2 * g2 + flat;
        const float c0 = plane[4][i] - g0 * m, c1 = plane[5][i] - g1 * m, c2 = plane[6][i] - g2 * m;
        const float i00 = s11 * s22 - s12 * s12, i01 = s02 * s12 - s01 * s22, i02 = s01 * s12 - s02 * s11;
        const float det = s00 * i00 + s01 * i01 + s02 * i02;
        const float scale = det > 1e-12f ? 1.0f / det : 0.0f;
        const float a0 = scale * (i00 * c0 + i01 * c1 + i02 * c2);
        const float a1 = scale * (i01 * c0 + (s00 * s22 - s02 * s02) * c1 + (s01 * s02 - s00 * s12) * c2);
        const float a2 = scale * (i02 * c0 + (s01 * s02 - s00 * s12) * c1 + (s00 * s11 - s01 * s01) * c2);
        a[0][i] = a0;
        a[1][i] = a1;
        a[2][i] = a2;
        b[i] = m - a0 * g0 - a1 * g1 - a2 * g2;
    }
    for (auto& p : a) BoxMean(&p, &work, w, h, radius);
    BoxMean(&b, &work, w, h, radius);

    // The soft step: pushed to "background" a little earlier than to "person", so that no rim of the old background
    // stays around the person.
    uint8_t step[1025];
    for (int i = 0; i <= 1024; ++i) {
        const float t = std::clamp((i / 1024.0f - 0.32f) / 0.40f, 0.0f, 1.0f);
        step[i] = static_cast<uint8_t>(t * t * (3 - 2 * t) * 255 + 0.5f);
    }

    // Enlarge a and b to the picture and apply them to every pixel (whole numbers, for speed).
    std::vector<int> A[3], B(n);
    for (int c = 0; c < 3; ++c) {
        A[c].resize(n);
        for (size_t i = 0; i < n; ++i) A[c][i] = static_cast<int>(std::clamp(a[c][i], -8.0f, 8.0f) * 1024.0f / 255.0f * 256.0f);
    }
    for (size_t i = 0; i < n; ++i) B[i] = static_cast<int>(std::clamp(b[i], -64.0f, 64.0f) * 1024.0f * 256.0f);
    std::vector<int> at(width), part(width), mixed(static_cast<size_t>(w) * 4);
    for (int x = 0; x < width; ++x) {
        const double p = std::clamp((x + 0.5) * w / width - 0.5, 0.0, w - 1.0);
        at[x] = std::min(w - 2, static_cast<int>(p));
        part[x] = static_cast<int>((p - at[x]) * 64);
    }
    alpha->resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        const double p = std::clamp((y + 0.5) * h / height - 0.5, 0.0, h - 1.0);
        const int row = std::min(h - 2, static_cast<int>(p));
        const int down = static_cast<int>((p - row) * 64);
        const size_t upper = static_cast<size_t>(row) * w, lower = upper + w;
        for (int x = 0; x < w; ++x) {  // blend the two rows once
            for (int c = 0; c < 3; ++c) {
                mixed[x * 4 + c] = (A[c][upper + x] * (64 - down) + A[c][lower + x] * down) / 64;
            }
            mixed[x * 4 + 3] = (B[upper + x] * (64 - down) + B[lower + x] * down) / 64;  // fits: |B| < 2^25
        }
        const uint8_t* line = picture + static_cast<size_t>(y) * stride;
        uint8_t* out = alpha->data() + static_cast<size_t>(y) * width;
        const uint8_t* nearest = sure.data() + (down < 32 ? upper : lower);
        for (int x = 0; x < width; ++x) {
            const int f = part[x];
            const uint8_t known = nearest[at[x] + (f >= 32)];
            if (known) {
                out[x] = known == 2 ? 255 : 0;
                continue;
            }
            const int* left = mixed.data() + at[x] * 4;
            auto blend = [&](int c) { return (left[c] * (64 - f) + left[c + 4] * f) >> 6; };
            const int sum = blend(0) * line[x * 2] + blend(1) * line[(x & ~1) * 2 + 1] + blend(2) * line[(x & ~1) * 2 + 3] +
                            blend(3);
            out[x] = step[std::clamp(sum >> 8, 0, 1024)];
        }
    }
}

}  // namespace

bool PictureToModel(const uint8_t* yuy2, int width, int height, int stride, float* planes) {
    if (!Good(yuy2, width, height, stride) || !planes) return false;
    constexpr int count = kMaskWidth * kMaskHeight;
    for (int y = 0; y < kMaskHeight; ++y) {
        // two samples down and two across for each model pixel, so that fine patterns do not alias badly
        const int rows[2] = {static_cast<int>((y * 4 + 1) * static_cast<int64_t>(height) / (kMaskHeight * 4)),
                             static_cast<int>((y * 4 + 3) * static_cast<int64_t>(height) / (kMaskHeight * 4))};
        for (int x = 0; x < kMaskWidth; ++x) {
            const int columns[2] = {static_cast<int>((x * 4 + 1) * static_cast<int64_t>(width) / (kMaskWidth * 4)),
                                    static_cast<int>((x * 4 + 3) * static_cast<int64_t>(width) / (kMaskWidth * 4))};
            int luma = 0, blue = 0, red = 0;
            for (int row : rows) {
                const uint8_t* line = yuy2 + static_cast<size_t>(row) * stride;
                for (int column : columns) {
                    luma += line[column * 2];
                    blue += line[(column & ~1) * 2 + 1];
                    red += line[(column & ~1) * 2 + 3];
                }
            }
            const int c = 298 * (luma / 4 - 16), d = blue / 4 - 128, e = red / 4 - 128;
            const int at = y * kMaskWidth + x;
            planes[at] = Unit((c + 409 * e + 128) >> 8);
            planes[count + at] = Unit((c - 100 * d - 208 * e + 128) >> 8);
            planes[2 * count + at] = Unit((c + 516 * d + 128) >> 8);
        }
    }
    return true;
}

void SteadyMask(std::vector<float>* kept, const float* current, int count) {
    if (static_cast<int>(kept->size()) != count) {
        kept->assign(current, current + count);
        return;
    }
    for (int i = 0; i < count; ++i) {
        float& value = (*kept)[i];
        const float change = current[i] - value;
        value += change * std::min(1.0f, 0.35f + std::fabs(change));
    }
}

bool BlurPicture(const uint8_t* yuy2, int width, int height, int stride, const float* person, bool strong, uint8_t* dst) {
    if (!Good(yuy2, width, height, stride) || !dst || dst == yuy2) return false;
    // Blur a small copy, then enlarge it: far cheaper than blurring the whole picture, and it looks the same.
    const int shrink = std::max(2, (strong ? width / 80 : width / 256));
    const int w = std::max(4, width / shrink), h = std::max(4, height / shrink);
    const int radius = strong ? 3 : 2, passes = strong ? 3 : 2;

    // Each small pixel: brightness and colour times a weight, and the weight (near nothing on the person).
    std::vector<float> sum(static_cast<size_t>(w) * h * 4), other(sum.size());
    for (int y = 0; y < h; ++y) {
        const int top = y * height / h, bottom = std::max(top + 1, (y + 1) * height / h);
        for (int x = 0; x < w; ++x) {
            const int left = x * width / w, right = std::max(left + 1, (x + 1) * width / w);
            int luma = 0, blue = 0, red = 0, n = 0;
            for (int sy = top; sy < bottom; sy += 2) {
                const uint8_t* line = yuy2 + static_cast<size_t>(sy) * stride;
                for (int sx = left; sx < right; sx += 2, ++n) {
                    luma += line[sx * 2];
                    blue += line[(sx & ~1) * 2 + 1];
                    red += line[(sx & ~1) * 2 + 3];
                }
            }
            float weight = 1.0f;
            if (person) {
                const int mx = (x * 2 + 1) * kMaskWidth / (w * 2), my = (y * 2 + 1) * kMaskHeight / (h * 2);
                weight = std::max(0.001f, 1.0f - person[my * kMaskWidth + mx]);
            }
            float* out = sum.data() + (static_cast<size_t>(y) * w + x) * 4;
            out[0] = weight * luma / n;
            out[1] = weight * blue / n;
            out[2] = weight * red / n;
            out[3] = weight;
        }
    }
    // Box blur, across then down.
    for (int pass = 0; pass < passes; ++pass) {
        for (int direction = 0; direction < 2; ++direction) {
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    float total[4] = {};
                    for (int k = -radius; k <= radius; ++k) {
                        const int sx = direction ? x : std::clamp(x + k, 0, w - 1);
                        const int sy = direction ? std::clamp(y + k, 0, h - 1) : y;
                        const float* in = sum.data() + (static_cast<size_t>(sy) * w + sx) * 4;
                        for (int c = 0; c < 4; ++c) total[c] += in[c];
                    }
                    for (int c = 0; c < 4; ++c) other[(static_cast<size_t>(y) * w + x) * 4 + c] = total[c] / (radius * 2 + 1);
                }
            }
            sum.swap(other);
        }
    }
    std::vector<uint8_t> small(static_cast<size_t>(w) * h * 3);
    for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
        for (int c = 0; c < 3; ++c) {
            small[i * 3 + c] = static_cast<uint8_t>(std::clamp(sum[i * 4 + c] / sum[i * 4 + 3] + 0.5f, 0.0f, 255.0f));
        }
    }

    // Enlarge, blending between the small pixels (in 1/256 steps).
    std::vector<int> at(width), part(width);
    for (int x = 0; x < width; ++x) {
        const double p = std::clamp((x + 0.5) * w / width - 0.5, 0.0, w - 1.0);
        at[x] = std::min(w - 2, static_cast<int>(p));
        part[x] = static_cast<int>((p - at[x]) * 256);
    }
    for (int y = 0; y < height; ++y) {
        const double p = std::clamp((y + 0.5) * h / height - 0.5, 0.0, h - 1.0);
        const int row = std::min(h - 2, static_cast<int>(p));
        const int down = static_cast<int>((p - row) * 256);
        const uint8_t* upper = small.data() + static_cast<size_t>(row) * w * 3;
        const uint8_t* lower = upper + static_cast<size_t>(w) * 3;
        uint8_t* out = dst + static_cast<size_t>(y) * width * 2;
        auto sample = [&](int x, int c) {
            const int a = at[x] * 3 + c;
            const int high = upper[a] * (256 - part[x]) + upper[a + 3] * part[x];
            const int low = lower[a] * (256 - part[x]) + lower[a + 3] * part[x];
            return static_cast<uint8_t>((high * (256 - down) + low * down + 32768) >> 16);
        };
        for (int x = 0; x < width; x += 2) {
            out[x * 2 + 0] = sample(x, 0);
            out[x * 2 + 1] = sample(x, 1);
            out[x * 2 + 2] = sample(x + 1, 0);
            out[x * 2 + 3] = sample(x, 2);
        }
    }
    return true;
}

bool PersonAlpha(const uint8_t* picture, int width, int height, int stride, const float* person,
                 std::vector<uint8_t>* alpha) {
    if (!Good(picture, width, height, stride) || !person || !alpha) return false;
    RefineMask(picture, width, height, stride, person, alpha);
    return true;
}

bool OverBackground(const uint8_t* picture, int width, int height, int stride, const float* person,
                    const uint8_t* background, int backgroundWidth, int backgroundHeight, uint8_t* dst) {
    if (!Good(picture, width, height, stride) || !person || !background || !dst || dst == picture || backgroundWidth < 2 ||
        backgroundHeight < 1 || (backgroundWidth & 1)) {
        return false;
    }
    std::vector<uint8_t> alpha;
    RefineMask(picture, width, height, stride, person, &alpha);

    std::vector<int> from(width);
    // The background covers the picture: the same scale both ways, the overhang cut equally from both sides.
    const double scale = std::max(static_cast<double>(width) / backgroundWidth, static_cast<double>(height) / backgroundHeight);
    for (int x = 0; x < width; ++x) {
        from[x] = std::clamp(static_cast<int>((x + 0.5 - width / 2.0) / scale + backgroundWidth / 2.0), 0, backgroundWidth - 1);
    }
    for (int y = 0; y < height; ++y) {
        const int by = std::clamp(static_cast<int>((y + 0.5 - height / 2.0) / scale + backgroundHeight / 2.0), 0,
                                  backgroundHeight - 1);
        const uint8_t* back = background + static_cast<size_t>(by) * backgroundWidth * 2;
        const uint8_t* in = picture + static_cast<size_t>(y) * stride;
        const uint8_t* cover = alpha.data() + static_cast<size_t>(y) * width;
        uint8_t* out = dst + static_cast<size_t>(y) * width * 2;
        auto mix = [](int person_, int behind, int amount) {
            return static_cast<uint8_t>((person_ * amount + behind * (255 - amount) + 127) / 255);
        };
        for (int x = 0; x < width; x += 2) {
            const int left = cover[x], right = cover[x + 1], both = (left + right) / 2;
            const int bx = from[x], bx2 = from[x + 1];
            out[x * 2 + 0] = mix(in[x * 2 + 0], back[bx * 2], left);
            out[x * 2 + 2] = mix(in[x * 2 + 2], back[bx2 * 2], right);
            out[x * 2 + 1] = mix(in[x * 2 + 1], back[(bx & ~1) * 2 + 1], both);
            out[x * 2 + 3] = mix(in[x * 2 + 3], back[(bx & ~1) * 2 + 3], both);
        }
    }
    return true;
}

}  // namespace tumon
