// Picture effects on YUY2: mirror, flip, rotate, zoom, colour, and a name label. No Windows headers, so it can be
// unit-tested anywhere. All widths must be even.
#pragma once

#include <cstdint>

namespace tumon {

struct Effects {
    bool mirror = false;  // left and right swapped, in the picture as others see it
    bool flip = false;    // upside down
    int rotate = 0;       // degrees clockwise: 0, 90, 180 or 270
    int zoom = 100;       // percent, 100 to 300
    int panX = 0;         // -100 (left) to 100 (right), only matters when zoomed
    int panY = 0;         // -100 (up) to 100 (down)
    int brightness = 0;   // -100 to 100
    int contrast = 0;     // -100 to 100
    int warmth = 0;       // -100 (cooler) to 100 (warmer)
    bool lowLight = false;  // lifts the dark parts

    bool Any() const {
        return mirror || flip || rotate != 0 || zoom != 100 || brightness != 0 || contrast != 0 || warmth != 0 || lowLight;
    }
};

// Writes src with the effects applied into dst (width x height, stride width * 2; not src). A quarter turn is fitted
// into the same size with black at the sides. Returns false (and writes nothing) for bad arguments.
bool ApplyEffects(const uint8_t* src, int width, int height, int srcStride, const Effects& effects, uint8_t* dst);

// Draws white text on a darkened box at the bottom of the picture, on the left or the right. `mask` is the text as
// coverage values (0 to 255), maskWidth x maskHeight; it is scaled to a fourteenth of the picture's height.
bool DrawLabel(uint8_t* picture, int width, int height, int stride, const uint8_t* mask, int maskWidth, int maskHeight,
               bool right);

// Converts a BGRA picture (as drawn by the app) to YUY2 (BT.601, limited range), stride width * 2.
bool BgraToYuy2(const uint8_t* bgra, int width, int height, int bgraStride, uint8_t* yuy2);

}  // namespace tumon
