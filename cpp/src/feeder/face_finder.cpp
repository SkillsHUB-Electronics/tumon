#include "face_finder.h"

#include <unknwn.h>  // before the C++/WinRT headers, for classic COM interfaces

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.FaceAnalysis.h>
#include <winrt/Windows.Storage.Streams.h>

#pragma comment(lib, "windowsapp")

namespace wfa = winrt::Windows::Media::FaceAnalysis;
namespace wgi = winrt::Windows::Graphics::Imaging;
namespace wss = winrt::Windows::Storage::Streams;

namespace tumon {

struct FaceFinder::State {
    wfa::FaceDetector detector{nullptr};
};

FaceFinder::FaceFinder() : state_(std::make_unique<State>()) {}
FaceFinder::~FaceFinder() = default;

bool FaceFinder::Supported() {
    try {
        return wfa::FaceDetector::IsSupported();
    } catch (const winrt::hresult_error&) {
        return false;
    }
}

bool FaceFinder::Find(const uint8_t* yuy2, int width, int height, int stride, std::vector<FaceBox>* faces,
                      int* averageLuma) {
    if (!yuy2 || !faces || !averageLuma || width < 32 || height < 32 || stride < width * 2) return false;
    faces->clear();
    // Made smaller to at most 640 wide: quicker, and enough to find a face that fills a fifth of the picture.
    const int factor = (width + 639) / 640;
    const int w = width / factor;
    const int h = height / factor;
    if (w < 16 || h < 16) return false;
    try {
        if (!state_->detector) {
            if (!Supported()) return false;
            state_->detector = wfa::FaceDetector::CreateAsync().get();
        }
        const uint32_t bytes = static_cast<uint32_t>(w) * h;
        wss::Buffer buffer(bytes);
        buffer.Length(bytes);
        uint8_t* grey = buffer.data();
        uint64_t sum = 0;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int total = 0;
                for (int dy = 0; dy < factor; ++dy) {
                    const uint8_t* line = yuy2 + static_cast<size_t>(y * factor + dy) * stride;
                    for (int dx = 0; dx < factor; ++dx) total += line[(x * factor + dx) * 2];
                }
                const uint8_t value = static_cast<uint8_t>(total / (factor * factor));
                grey[static_cast<size_t>(y) * w + x] = value;
                sum += value;
            }
        }
        *averageLuma = static_cast<int>(sum / bytes);
        const auto bitmap = wgi::SoftwareBitmap::CreateCopyFromBuffer(buffer, wgi::BitmapPixelFormat::Gray8, w, h);
        for (const auto& face : state_->detector.DetectFacesAsync(bitmap).get()) {
            const auto box = face.FaceBox();
            faces->push_back({static_cast<int>(box.X) * factor, static_cast<int>(box.Y) * factor,
                              static_cast<int>(box.Width) * factor, static_cast<int>(box.Height) * factor});
        }
        return true;
    } catch (const winrt::hresult_error&) {
        return false;
    }
}

}  // namespace tumon
