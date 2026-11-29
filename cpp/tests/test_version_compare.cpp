// Checks for reading and comparing release tags (the update notice).
#include <cstdio>

#include "../app/version_compare.h"

using tumon::IsNewer;
using tumon::ParseVersion;
using tumon::Version;

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

}  // namespace

int main() {
    Version v{};
    Check(ParseVersion("v0.5.1", &v) && v == Version{0, 5, 1}, "a tag with v");
    Check(ParseVersion("12.0.345", &v) && v == Version{12, 0, 345}, "a tag without v");
    for (const char* bad : {"", "v", "v1", "v1.2", "v1.2.3.4", "v1.2.3-rc1", "1..3", "a.b.c", "v1.2.3 ", "v1234567.0.0"}) {
        Version untouched{9, 9, 9};
        Check(!ParseVersion(bad, &untouched) && untouched == Version{9, 9, 9}, bad);
    }
    Check(IsNewer({0, 5, 2}, {0, 5, 1}), "patch");
    Check(IsNewer({0, 10, 0}, {0, 9, 9}), "numbers, not text");
    Check(IsNewer({1, 0, 0}, {0, 99, 99}), "major");
    Check(!IsNewer({0, 5, 1}, {0, 5, 1}), "the same");
    Check(!IsNewer({0, 5, 0}, {0, 5, 1}), "older");
    Check(tumon::ToString({0, 5, 1}) == "0.5.1", "text again");

    if (g_failures) return 1;
    std::printf("version_compare: ok\n");
    return 0;
}
