# 0004: Network (RTSP) cameras through FFmpeg, built as LGPL DLLs

- Status: Accepted (the maintainer chose FFmpeg, 2026-11-29)
- Date: 2026-11-29

## Context

The maintainer wants network cameras (first test device: a TP-Link Tapo camera) as a source. Microsoft documents RTSP
support in Media Foundation but does not say it works with ordinary IP cameras. Two options were weighed: our own
small RTSP client for H.264 using Windows' decoder (no dependency, H.264 only), or FFmpeg (wider camera support
including H.265, with licence duties and a larger installer). Our recommendation was the first; the maintainer chose
FFmpeg.

## Decision

- Use FFmpeg 9.1 (`avformat`, `avcodec`, `avutil`, `swscale`), built with vcpkg from the recipe in
  [packaging/ffmpeg](../../packaging/ffmpeg/vcpkg.json): pinned baseline, features `avcodec avformat swscale network`,
  **no** `gpl`, `nonfree` or external codec libraries. The built DLLs report "LGPL version 2.1 or later".
- Linked **dynamically** under their normal names, so a user can replace them. The C runtime is inside them (custom
  triplet), so no Visual C++ redistributable is needed.
- FFmpeg runs in the **app** process only, never in the camera DLL inside the Windows service.
- The connection is RTSP over TCP; only network protocols are allowed. The camera password is stored with Windows data
  protection for the current user, and FFmpeg's logging is switched off because it can contain the address.
- Building without FFmpeg stays possible (`TUMON_FFMPEG_DIR` not set); the program then offers no network camera.
  Releases must be built with it.

## Consequences

- The installer grows by the four DLLs (about 19 MB before compression).
- **Every release that ships the DLLs must also offer their exact source**: the FFmpeg source archive, vcpkg's
  patches at the pinned baseline and our recipe, and it must keep the LGPL text and notices
  (see [releasing.md](../releasing.md)).
- FFmpeg parses data from the network, so its security updates matter: watch FFmpeg releases and move the baseline.
- H.264 and H.265 are covered by patents in some countries. This record makes no legal judgement; before selling
  Tumon, get advice.
- TLS (`rtsps://`) is not offered.
