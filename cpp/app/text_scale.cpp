#include "text_scale.h"

#include <windows.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <algorithm>
#include <cwchar>
#include <optional>

namespace tumon::ui {

namespace {

using winrt::Windows::UI::ViewManagement::UISettings;

// Kept for the life of the program, because the change event stops when its object goes away; never destroyed, so
// that nothing is released after COM has been shut down.
UISettings* Settings() {
    static std::optional<UISettings>* settings = []() {
        auto* holder = new std::optional<UISettings>;
        try {
            holder->emplace();
        } catch (const winrt::hresult_error&) {
        }
        return holder;
    }();
    return settings->has_value() ? &**settings : nullptr;
}

}  // namespace

double TextScale() {
    wchar_t forced[8];
    const DWORD length = GetEnvironmentVariableW(L"TUMON_TEXT_SCALE", forced, ARRAYSIZE(forced));
    double scale = 1.0;
    if (length > 0 && length < ARRAYSIZE(forced)) {
        scale = wcstol(forced, nullptr, 10) / 100.0;
    } else if (UISettings* settings = Settings()) {
        try {
            scale = settings->TextScaleFactor();
        } catch (const winrt::hresult_error&) {
        }
    }
    return std::clamp(scale, 1.0, 2.25);
}

void WatchTextScale(std::function<void()> changed) {
    if (UISettings* settings = Settings()) {
        try {
            settings->TextScaleFactorChanged([changed = std::move(changed)](auto&&, auto&&) { changed(); });
        } catch (const winrt::hresult_error&) {
        }
    }
}

}  // namespace tumon::ui
