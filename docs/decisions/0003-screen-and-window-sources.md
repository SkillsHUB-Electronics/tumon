# 0003: Screens and windows are video sources, captured with Windows.Graphics.Capture

- Status: Accepted (the maintainer chose to build screen sharing first, 2026-11-29)
- Date: 2026-11-29

## Context

The maintainer wants Tumon Camera to show not only a camera but also a screen, a running application (browser,
presentation) and, later, an RTSP camera. TeamTalk should need no change: whatever the source is, it keeps seeing one
camera. Screen pictures can contain private things, and many users rely on a screen reader.

## Decision

- A **source** is a camera, a screen or a window. All of them end up as YUY2 pictures in the existing frame channel;
  the camera DLL does not change.
- Screens and windows are captured with **Windows.Graphics.Capture** (C++/WinRT from the Windows SDK, no third-party
  library). The picture is fitted into 1280x720 without changing its shape.
- Privacy rules:
  - A screen or window is **never shared by itself**: *Start sending when Tumon opens* applies to cameras only.
  - Changing the source to or from a screen or window while sending **stops sending**, so moving through the list
    with the keyboard cannot share things one after another.
  - A closed window **ends the sharing**; its reused window handle is never captured.
  - A chosen window is **not remembered** (titles can hold private things). A chosen screen is.
  - Windows' own capture border stays visible.
  - While a whole screen is shared, Tumon's window is excluded from capture.

## Consequences

- No new dependency, and Windows.Graphics.Capture exists on every Windows version Tumon supports.
- Video that Windows protects (some streaming services) appears black. Minimized windows do not change.
- No sound: Tumon carries pictures only.
- Small text may be unreadable after TeamTalk scales and compresses the video.
- **RTSP cameras are not covered.** They need a separate decision (library, licence, storing passwords, network use).
