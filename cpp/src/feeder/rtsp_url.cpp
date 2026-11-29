#include "rtsp_url.h"

namespace tumon {

namespace {

std::string Encode(const std::string& text) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
        if (plain) {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
    return out;
}

}  // namespace

bool ComposeRtspUrl(const std::string& address, const std::string& user, const std::string& password, std::string* url) {
    static const char kScheme[] = "rtsp://";
    const size_t scheme = sizeof(kScheme) - 1;
    if (address.size() <= scheme) return false;
    for (size_t i = 0; i < scheme; ++i) {
        const char c = address[i];
        if (((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c) != kScheme[i]) return false;
    }
    for (const unsigned char c : address) {
        if (c <= 0x20 || c == 0x7F) return false;
    }
    const size_t path = address.find('/', scheme);
    const std::string host = address.substr(scheme, path == std::string::npos ? std::string::npos : path - scheme);
    if (host.empty() || host[0] == ':' || host.find('@') != std::string::npos) return false;

    std::string credentials;
    if (!user.empty()) {
        credentials = Encode(user);
        if (!password.empty()) credentials += ':' + Encode(password);
        credentials += '@';
    }
    *url = kScheme + credentials + address.substr(scheme);
    return true;
}

}  // namespace tumon
