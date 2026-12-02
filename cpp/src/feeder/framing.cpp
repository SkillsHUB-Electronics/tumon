#include "framing.h"

namespace tumon {

namespace {

bool Same(const Framing& a, const Framing& b) { return a.hint == b.hint && a.faces == b.faces; }

}  // namespace

Framing JudgeFraming(const FaceBox* faces, int count, int width, int height, int averageLuma, bool mirrored) {
    Framing out;
    out.faces = faces && count > 0 ? count : 0;
    if (width <= 0 || height <= 0) {
        out.hint = FramingHint::Unavailable;
        return out;
    }
    if (averageLuma < kDarkLuma) {
        out.hint = FramingHint::Dark;
        return out;
    }
    if (out.faces == 0) {
        out.hint = FramingHint::NoFace;
        return out;
    }
    const FaceBox* largest = faces;
    for (int i = 1; i < count; ++i) {
        if (static_cast<int64_t>(faces[i].width) * faces[i].height >
            static_cast<int64_t>(largest->width) * largest->height) {
            largest = &faces[i];
        }
    }
    const double across = (largest->x + largest->width / 2.0) / width - 0.5;  // negative: left in the picture
    const double down = (largest->y + largest->height / 2.0) / height - 0.5;
    const double size = static_cast<double>(largest->height) / height;
    if (across < -kMiddle || across > kMiddle) {
        // A camera sees the person's right on the picture's left, so someone shown on the left must move to their own
        // left. A mirror image turns that round.
        const bool shownLeft = across < 0;
        out.hint = shownLeft != mirrored ? FramingHint::MoveLeft : FramingHint::MoveRight;
    } else if (down > kMiddle) {
        out.hint = FramingHint::MoveUp;
    } else if (down < -kMiddle) {
        out.hint = FramingHint::MoveDown;
    } else if (size < kSmallest) {
        out.hint = FramingHint::Closer;
    } else if (size > kLargest) {
        out.hint = FramingHint::Back;
    } else {
        out.hint = FramingHint::Good;
    }
    return out;
}

bool HintTracker::Offer(const Framing& framing, uint64_t now) {
    if (!waiting_ || !Same(framing, candidate_)) {
        candidate_ = framing;
        since_ = now;
        waiting_ = true;
        return false;
    }
    if (now - since_ < kHold) return false;
    if (spoken_ && (Same(framing, said_) || now - saidAt_ < kGap)) return false;
    Said(framing, now);
    return true;
}

void HintTracker::Said(const Framing& framing, uint64_t now) {
    said_ = framing;
    saidAt_ = now;
    spoken_ = true;
}

}  // namespace tumon
