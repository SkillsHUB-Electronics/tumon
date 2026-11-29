// Asks GitHub for the newest Tumon release. Only used when the user asked for it (a setting that is off by default, or
// the "Check now" button). The request carries no information about the user or the PC beyond what any web request
// shows; nothing is downloaded or installed.
#pragma once

#include <string>

#include "version_compare.h"

namespace tumon {

// Blocks for up to some seconds: call it away from the window's thread. False when the answer could not be had.
// Pre-releases and drafts are not reported (GitHub's "latest release").
bool FetchLatestVersion(Version* latest);

// The release's page. Built from the numbers alone, never from an address in the answer.
std::wstring ReleasePage(const Version& version);

}  // namespace tumon
