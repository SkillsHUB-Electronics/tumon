// Builds the address of a network camera from what the user typed. No Windows or FFmpeg headers, so it can be
// unit-tested anywhere.
#pragma once

#include <string>

namespace tumon {

// `address` is "rtsp://host[:port]/path" without a user name or password; they are given separately (UTF-8) and are
// percent-encoded into `url`. Returns false (and leaves `url` alone) if the address is not acceptable: another scheme,
// no host, credentials inside the address, spaces or control characters.
bool ComposeRtspUrl(const std::string& address, const std::string& user, const std::string& password, std::string* url);

}  // namespace tumon
