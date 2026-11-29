// Finds the person in a picture with a small model run by ONNX Runtime (docs/decisions/0006). The runtime is loaded
// only when first needed, from this program's folder, with its telemetry switched off. One thread at a time.
#pragma once

#include <memory>
#include <string>

namespace tumon {

class Segmenter {
public:
    Segmenter();
    ~Segmenter();
    Segmenter(const Segmenter&) = delete;
    Segmenter& operator=(const Segmenter&) = delete;

    // True if this build has background effects at all.
    static bool Supported();

    // Loads onnxruntime.dll and the model from `folder` (full path). False if that is not possible.
    bool Load(const std::wstring& folder);
    bool Loaded() const;
    // input: PictureToModel's planes. mask: kMaskWidth x kMaskHeight values, 1 where the person is.
    bool Run(float* input, float* mask);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace tumon
