// Fits a captured screen or window picture into a fixed-size canvas: scaled to fit without changing its shape, the
// rest black. Shrinking averages every source pixel, so thin text strokes do not disappear; enlarging is bilinear.
// No Windows headers, so it can be unit-tested anywhere.
#pragma once

#include <cstdint>

namespace tumon {

// `src` is B G R X rows `srcStride` bytes apart. `dst` holds dstWidth * dstHeight * 4 bytes (alpha set to 255).
// Returns false for bad arguments (nothing written).
bool FitBgra(const uint8_t* src, int srcWidth, int srcHeight, int srcStride, uint8_t* dst, int dstWidth, int dstHeight);

}  // namespace tumon
