#include "bgra_fit.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace tumon {

bool FitBgra(const uint8_t* src, int srcWidth, int srcHeight, int srcStride, uint8_t* dst, int dstWidth, int dstHeight) {
    if (!src || !dst || srcWidth <= 0 || srcHeight <= 0 || dstWidth <= 0 || dstHeight <= 0 || srcStride < srcWidth * 4) return false;

    const double scale = std::min(static_cast<double>(dstWidth) / srcWidth, static_cast<double>(dstHeight) / srcHeight);
    const int width = std::clamp(static_cast<int>(std::lround(srcWidth * scale)), 1, dstWidth);
    const int height = std::clamp(static_cast<int>(std::lround(srcHeight * scale)), 1, dstHeight);
    const int left = (dstWidth - width) / 2;
    const int top = (dstHeight - height) / 2;

    // Black everywhere first.
    for (size_t i = 0; i < static_cast<size_t>(dstWidth) * dstHeight; ++i) {
        dst[i * 4 + 0] = dst[i * 4 + 1] = dst[i * 4 + 2] = 0;
        dst[i * 4 + 3] = 255;
    }

    const bool shrinking = width < srcWidth || height < srcHeight;
    // For shrinking: which source columns each destination column covers.
    std::vector<int> edges(static_cast<size_t>(width) + 1);
    for (int x = 0; x <= width; ++x) edges[x] = static_cast<int>(static_cast<long long>(x) * srcWidth / width);

    for (int y = 0; y < height; ++y) {
        uint8_t* out = dst + (static_cast<size_t>(top + y) * dstWidth + left) * 4;
        if (shrinking) {
            const int y0 = static_cast<int>(static_cast<long long>(y) * srcHeight / height);
            const int y1 = std::max(y0 + 1, static_cast<int>(static_cast<long long>(y + 1) * srcHeight / height));
            for (int x = 0; x < width; ++x, out += 4) {
                const int x0 = edges[x];
                const int x1 = std::max(x0 + 1, edges[x + 1]);
                unsigned sum[3] = {0, 0, 0};
                for (int sy = y0; sy < y1; ++sy) {
                    const uint8_t* p = src + static_cast<size_t>(sy) * srcStride + static_cast<size_t>(x0) * 4;
                    for (int sx = x0; sx < x1; ++sx, p += 4) {
                        sum[0] += p[0];
                        sum[1] += p[1];
                        sum[2] += p[2];
                    }
                }
                const unsigned count = static_cast<unsigned>((x1 - x0) * (y1 - y0));
                for (int c = 0; c < 3; ++c) out[c] = static_cast<uint8_t>((sum[c] + count / 2) / count);
            }
        } else {
            const double sy = std::clamp((y + 0.5) * srcHeight / height - 0.5, 0.0, srcHeight - 1.0);
            const int y0 = static_cast<int>(sy);
            const int y1 = std::min(y0 + 1, srcHeight - 1);
            const double fy = sy - y0;
            for (int x = 0; x < width; ++x, out += 4) {
                const double sx = std::clamp((x + 0.5) * srcWidth / width - 0.5, 0.0, srcWidth - 1.0);
                const int x0 = static_cast<int>(sx);
                const int x1 = std::min(x0 + 1, srcWidth - 1);
                const double fx = sx - x0;
                const uint8_t* a = src + static_cast<size_t>(y0) * srcStride;
                const uint8_t* b = src + static_cast<size_t>(y1) * srcStride;
                for (int c = 0; c < 3; ++c) {
                    const double upper = a[x0 * 4 + c] * (1 - fx) + a[x1 * 4 + c] * fx;
                    const double lower = b[x0 * 4 + c] * (1 - fx) + b[x1 * 4 + c] * fx;
                    out[c] = static_cast<uint8_t>(upper * (1 - fy) + lower * fy + 0.5);
                }
            }
        }
    }
    return true;
}

}  // namespace tumon
