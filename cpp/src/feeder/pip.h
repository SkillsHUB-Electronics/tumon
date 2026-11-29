// Presentation mode: draws a small camera picture into a corner of the main picture. Both are YUY2.
// No Windows headers, so it can be unit-tested anywhere.
#pragma once

#include <cstdint>

namespace tumon {

enum class Corner { TopLeft = 0, TopRight = 1, BottomLeft = 2, BottomRight = 3 };
enum class InsetSize { Small = 0, Medium = 1, Large = 2 };

struct InsetRect {
    int x = 0;  // even, as YUY2 stores colour per pair of pixels
    int y = 0;
    int width = 0;  // even
    int height = 0;
};

// Where the small picture goes in a main picture of width x height: its width is a fifth, a quarter or a third of the
// main width, its shape is the camera's (never taller than half the main picture), with a margin to the edges.
// An empty rectangle for sizes too small to hold it.
InsetRect PlaceInset(int width, int height, int cameraWidth, int cameraHeight, Corner corner, InsetSize size);

// Draws `camera` into `main` at PlaceInset(), shrunk by averaging, with a white frame around it. Returns false (and
// changes nothing) for bad arguments. Widths must be even.
bool DrawInset(uint8_t* main, int width, int height, int stride, const uint8_t* camera, int cameraWidth, int cameraHeight,
               int cameraStride, Corner corner, InsetSize size);

// Draws only the person: `alpha` (cameraWidth x cameraHeight, 0 to 255) says how much of each camera pixel to take.
// No frame and no box. In the bottom corners the picture stands on the lower edge, so that a head and shoulders do
// not float. Returns false (and changes nothing) for bad arguments.
bool DrawCutout(uint8_t* main, int width, int height, int stride, const uint8_t* camera, const uint8_t* alpha,
                int cameraWidth, int cameraHeight, int cameraStride, Corner corner, InsetSize size);

}  // namespace tumon
