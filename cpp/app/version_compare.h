// Release tags such as "v0.5.1". No Windows or Qt headers, so it can be unit-tested anywhere.
#pragma once

#include <array>
#include <string>

namespace tumon {

using Version = std::array<int, 3>;

// Reads "X.Y.Z" or "vX.Y.Z", each number at most six digits and nothing after them. False for anything else, so a tag
// with a suffix (such as a release candidate) is never offered.
inline bool ParseVersion(const std::string& text, Version* out) {
    size_t at = !text.empty() && text[0] == 'v' ? 1 : 0;
    Version version{};
    for (int part = 0; part < 3; ++part) {
        int digits = 0, value = 0;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9' && digits < 7) {
            value = value * 10 + (text[at++] - '0');
            ++digits;
        }
        if (digits == 0 || digits > 6) return false;
        version[part] = value;
        if (part < 2) {
            if (at >= text.size() || text[at] != '.') return false;
            ++at;
        }
    }
    if (at != text.size()) return false;
    *out = version;
    return true;
}

inline bool IsNewer(const Version& candidate, const Version& current) { return candidate > current; }

inline std::string ToString(const Version& v) {
    return std::to_string(v[0]) + "." + std::to_string(v[1]) + "." + std::to_string(v[2]);
}

}  // namespace tumon
