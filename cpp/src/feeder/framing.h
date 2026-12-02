// Turns where a face is in the picture into one short piece of advice (docs/decisions/0007). No Windows headers, so it
// can be unit-tested anywhere.
#pragma once

#include <cstdint>

namespace tumon {

struct FaceBox {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

// In the order they are said: only the first that applies. Left, right, up and down are the person's own.
enum class FramingHint { Dark, NoFace, MoveLeft, MoveRight, MoveUp, MoveDown, Closer, Back, Good, Unavailable };
constexpr int kFramingHints = 10;

struct Framing {
    FramingHint hint = FramingHint::NoFace;
    int faces = 0;  // how many were found; the advice is about the largest
};

// First guesses, to be tuned with real use.
constexpr int kDarkLuma = 40;          // average brightness (16 is black) below which the picture is "very dark"
constexpr double kMiddle = 1.0 / 6.0;  // the face's centre may be this far from the middle, of the picture's size
constexpr double kSmallest = 0.20;     // face height, of the picture's height
constexpr double kLargest = 0.50;

// `faces` are in the picture as others see it (width x height), which is taken to be upright. `mirrored`: that picture
// is a mirror image of what is in front of the camera.
Framing JudgeFraming(const FaceBox* faces, int count, int width, int height, int averageLuma, bool mirrored);

// Decides what is worth saying while the person is moving: a new answer that has stayed the same for a moment, and not
// too often. Times are in milliseconds.
class HintTracker {
public:
    static constexpr uint64_t kHold = 1500;
    static constexpr uint64_t kGap = 3000;

    // True if `framing` should be said now.
    bool Offer(const Framing& framing, uint64_t now);
    // It was said (asked for): do not repeat it.
    void Said(const Framing& framing, uint64_t now);
    void Reset() { *this = HintTracker(); }

private:
    Framing candidate_;
    uint64_t since_ = 0;
    bool waiting_ = false;  // candidate_ is set
    Framing said_;
    uint64_t saidAt_ = 0;
    bool spoken_ = false;  // said_ is set
};

}  // namespace tumon
