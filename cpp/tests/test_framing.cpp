// Checks for the advice about the face's position, and for when it is said.
#include <cstdio>

#include "../src/feeder/framing.h"

using tumon::FaceBox;
using tumon::Framing;
using tumon::FramingHint;
using tumon::HintTracker;
using tumon::JudgeFraming;

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

constexpr int W = 640, H = 360;

// A face of the given height (percent of the picture) with its centre at (x, y) percent.
FaceBox Face(int x, int y, int size) {
    const int h = H * size / 100;
    const int w = h * 3 / 4;
    return {W * x / 100 - w / 2, H * y / 100 - h / 2, w, h};
}

FramingHint Judge(const FaceBox& face, bool mirrored = false) {
    return JudgeFraming(&face, 1, W, H, 100, mirrored).hint;
}

}  // namespace

int main() {
    Check(Judge(Face(50, 50, 35)) == FramingHint::Good, "a face in the middle is good");
    // A camera shows the person's right on the picture's left.
    Check(Judge(Face(20, 50, 35)) == FramingHint::MoveLeft, "shown on the left: move to your left");
    Check(Judge(Face(80, 50, 35)) == FramingHint::MoveRight, "shown on the right: move to your right");
    Check(Judge(Face(20, 50, 35), true) == FramingHint::MoveRight, "mirrored, shown on the left: move to your right");
    Check(Judge(Face(80, 50, 35), true) == FramingHint::MoveLeft, "mirrored, shown on the right: move to your left");
    Check(Judge(Face(50, 80, 35)) == FramingHint::MoveUp, "low in the picture: move up");
    Check(Judge(Face(50, 20, 35)) == FramingHint::MoveDown, "high in the picture: move down");
    Check(Judge(Face(50, 80, 35), true) == FramingHint::MoveUp, "a mirror does not change up and down");
    Check(Judge(Face(50, 50, 12)) == FramingHint::Closer, "a small face: come closer");
    Check(Judge(Face(50, 50, 65)) == FramingHint::Back, "a big face: move back");
    Check(Judge(Face(20, 80, 12)) == FramingHint::MoveLeft, "left and right come first");
    Check(Judge(Face(50, 80, 12)) == FramingHint::MoveUp, "up and down come before distance");

    const FaceBox face = Face(50, 50, 35);
    Check(JudgeFraming(&face, 1, W, H, 20, false).hint == FramingHint::Dark, "dark comes first");
    Check(JudgeFraming(nullptr, 0, W, H, 100, false).hint == FramingHint::NoFace, "no face");
    Check(JudgeFraming(nullptr, 0, W, H, 20, false).hint == FramingHint::Dark, "dark, no face");
    Check(JudgeFraming(&face, 1, 0, 0, 100, false).hint == FramingHint::Unavailable, "no picture");
    const FaceBox two[2] = {Face(10, 50, 15), Face(50, 50, 35)};
    const Framing both = JudgeFraming(two, 2, W, H, 100, false);
    Check(both.hint == FramingHint::Good && both.faces == 2, "the largest of two faces counts");

    const Framing left{FramingHint::MoveLeft, 1}, good{FramingHint::Good, 1};
    HintTracker tracker;
    Check(!tracker.Offer(left, 0), "not at once");
    Check(!tracker.Offer(left, 1000), "not before it has held");
    Check(tracker.Offer(left, 1500), "said after it has held");
    Check(!tracker.Offer(left, 10000), "not said twice");
    Check(!tracker.Offer(good, 10100), "a change starts to be held");
    Check(!tracker.Offer(left, 10200) && !tracker.Offer(left, 20000), "back to what was said: silent");
    Check(!tracker.Offer(good, 20100) && tracker.Offer(good, 21600), "a held change is said");
    Check(!tracker.Offer(left, 21700) && !tracker.Offer(left, 23300), "held, but too soon after the last");
    Check(tracker.Offer(left, 24600), "said when the gap has passed");
    tracker.Reset();
    tracker.Said(good, 100);
    Check(!tracker.Offer(good, 200) && !tracker.Offer(good, 9000), "an answer that was asked for is not repeated");

    if (g_failures) return 1;
    std::printf("framing: ok\n");
    return 0;
}
