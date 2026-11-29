#include "segmenter.h"

#ifdef TUMON_WITH_BACKGROUND

#include <windows.h>

// The runtime is not linked: it is loaded by hand (below), so that nothing of it runs before telemetry is off, and so
// that Windows' own, older onnxruntime.dll in System32 is never taken by mistake.
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>

#include <cstdlib>

#include "background.h"

namespace tumon {

namespace {

constexpr wchar_t kModel[] = L"selfie_segmentation_landscape.onnx";

// Once for the program. The library stays loaded.
bool StartRuntime(const std::wstring& folder) {
    static bool started = false;
    if (started) return true;
    // ONNX Runtime's official builds send telemetry unless told otherwise, before it starts.
    SetEnvironmentVariableW(L"ORT_DISABLE_TELEMETRY", L"1");
    _wputenv_s(L"ORT_DISABLE_TELEMETRY", L"1");
    const std::wstring path = folder + L"\\onnxruntime.dll";
    HMODULE library = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return false;
    using GetBase = const OrtApiBase*(ORT_API_CALL*)();
    auto base = reinterpret_cast<GetBase>(GetProcAddress(library, "OrtGetApiBase"));
    const OrtApi* api = base ? base()->GetApi(ORT_API_VERSION) : nullptr;
    if (!api) return false;
    Ort::InitApi(api);
    started = true;
    return true;
}

}  // namespace

struct Segmenter::State {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "tumon"};
    Ort::Session session{nullptr};
};

Segmenter::Segmenter() = default;
Segmenter::~Segmenter() = default;

bool Segmenter::Supported() { return true; }

bool Segmenter::Loaded() const { return state_ != nullptr; }

bool Segmenter::Load(const std::wstring& folder) {
    if (state_) return true;
    if (!StartRuntime(folder)) return false;
    try {
        auto state = std::make_unique<State>();
        state->env.DisableTelemetryEvents();
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(2);  // leave the other cores to the program being used
        options.SetInterOpNumThreads(1);
        options.SetGraphOptimizationLevel(ORT_ENABLE_ALL);
        options.AddConfigEntry("session.intra_op.allow_spinning", "0");  // do not keep a core busy between pictures
        const std::wstring model = folder + L"\\" + kModel;
        state->session = Ort::Session(state->env, model.c_str(), options);
        state_ = std::move(state);
        return true;
    } catch (const Ort::Exception&) {
        return false;
    }
}

bool Segmenter::Run(float* input, float* mask) {
    if (!state_) return false;
    try {
        const int64_t inShape[] = {1, 3, kMaskHeight, kMaskWidth}, outShape[] = {1, 1, kMaskHeight, kMaskWidth};
        auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        auto in = Ort::Value::CreateTensor<float>(memory, input, 3 * kMaskWidth * kMaskHeight, inShape, 4);
        auto out = Ort::Value::CreateTensor<float>(memory, mask, kMaskWidth * kMaskHeight, outShape, 4);
        const char* inNames[] = {"pixel_values"};
        const char* outNames[] = {"alphas"};
        state_->session.Run(Ort::RunOptions{nullptr}, inNames, &in, 1, outNames, &out, 1);
        return true;
    } catch (const Ort::Exception&) {
        return false;
    }
}

}  // namespace tumon

#else  // built without ONNX Runtime

namespace tumon {

struct Segmenter::State {};
Segmenter::Segmenter() = default;
Segmenter::~Segmenter() = default;
bool Segmenter::Supported() { return false; }
bool Segmenter::Loaded() const { return false; }
bool Segmenter::Load(const std::wstring&) { return false; }
bool Segmenter::Run(float*, float*) { return false; }

}  // namespace tumon

#endif
