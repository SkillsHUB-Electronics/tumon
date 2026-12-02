// Finds faces with the detector that is part of Windows (Windows.Media.FaceAnalysis, docs/decisions/0007). It finds
// *a* face, never whose; nothing is saved or sent. One thread at a time, with COM started as multithreaded.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "framing.h"

namespace tumon {

class FaceFinder {
public:
    FaceFinder();
    ~FaceFinder();
    FaceFinder(const FaceFinder&) = delete;
    FaceFinder& operator=(const FaceFinder&) = delete;

    // True if Windows can detect faces on this PC.
    static bool Supported();

    // Looks at a YUY2 picture. Gives the faces in that picture's pixels and its average brightness. False if the
    // detector cannot be used.
    bool Find(const uint8_t* yuy2, int width, int height, int stride, std::vector<FaceBox>* faces, int* averageLuma);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace tumon
