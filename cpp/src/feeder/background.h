// Background effects on YUY2: preparing the segmentation model's input, steadying its mask, blurring, and putting a
// person over another background. No Windows headers, so it can be unit-tested anywhere. Widths must be even.
#pragma once

#include <cstdint>
#include <vector>

namespace tumon {

inline constexpr int kMaskWidth = 256;
inline constexpr int kMaskHeight = 144;

// The picture as the model wants it: kMaskWidth x kMaskHeight, three planes (red, green, blue) of values 0 to 1.
bool PictureToModel(const uint8_t* yuy2, int width, int height, int stride, float* planes);

// Steadies the mask between pictures (it flickers at the edges). `kept` holds the result and is the input of the next
// call; where the new value is very different it is taken almost at once, so that movement is not trailed.
void SteadyMask(std::vector<float>* kept, const float* current, int count);

// Writes a blurred copy of the picture into dst (stride width * 2). With `person` (a kMaskWidth x kMaskHeight mask, 1
// where the person is), the person's pixels are left out of the blur so that they do not smear into the background.
bool BlurPicture(const uint8_t* yuy2, int width, int height, int stride, const float* person, bool strong, uint8_t* dst);

// How much of each picture pixel is the person, 0 to 255 (width x height values), from the model's mask, with the
// edge fitted to the edges in the picture.
bool PersonAlpha(const uint8_t* picture, int width, int height, int stride, const float* person,
                 std::vector<uint8_t>* alpha);

// The person from `picture` over `background` (any size, packed; cropped to the picture's shape). dst has stride
// width * 2 and is not `picture`.
bool OverBackground(const uint8_t* picture, int width, int height, int stride, const float* person,
                    const uint8_t* background, int backgroundWidth, int backgroundHeight, uint8_t* dst);

}  // namespace tumon
