// Loads the bundled runtime and model from the folder given and runs them once. Only built with TUMON_AI_DIR.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/feeder/background.h"
#include "../src/feeder/segmenter.h"

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    tumon::Segmenter segmenter;
    if (!tumon::Segmenter::Supported() || !segmenter.Load(argv[1])) {
        std::printf("FAIL: the runtime or the model did not load\n");
        return 1;
    }
    // A flat grey picture has no person in it.
    std::vector<float> input(3 * tumon::kMaskWidth * tumon::kMaskHeight, 0.5f);
    std::vector<float> mask(tumon::kMaskWidth * tumon::kMaskHeight, -1.0f);
    if (!segmenter.Run(input.data(), mask.data())) {
        std::printf("FAIL: the model did not run\n");
        return 1;
    }
    int person = 0;
    for (float value : mask) {
        if (value < 0.0f || value > 1.0f) {
            std::printf("FAIL: mask value out of range\n");
            return 1;
        }
        if (value > 0.5f) ++person;
    }
    if (person > static_cast<int>(mask.size()) / 10) {
        std::printf("FAIL: a flat picture was taken for a person\n");
        return 1;
    }
    std::printf("segmenter: ok\n");
    return 0;
}
