// The Windows "Text size" setting (Settings, Accessibility, Text size), which Qt does not follow by itself.
#pragma once

#include <functional>

namespace tumon::ui {

// 1.0 at 100 %, up to 2.25. For testing without changing the Windows setting, the environment variable
// TUMON_TEXT_SCALE (a percentage, 100 to 225) replaces it.
double TextScale();

// Calls `changed` when the user moves the Windows setting, until the program ends. It may be called on any thread.
void WatchTextScale(std::function<void()> changed);

}  // namespace tumon::ui
