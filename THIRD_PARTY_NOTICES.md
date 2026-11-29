# Third-party notices

What Tumon ships from others, and what it only learned from.

## Reference only (not copied)

| Project | License | How it is used |
|---|---|---|
| [VCamSample](https://github.com/smourier/VCamSample) (Simon Mourier, MIT, Copyright (c) 2024-2026 Simon Mourier) | MIT | The pattern for a Media Foundation virtual camera (activation object, `IMFMediaSourceEx`, stream, sensor profiles, allocator control, HKLM registration) that `cpp/src/source` was written against. **No source was copied**; Tumon's code is its own (plain COM, no WIL or C++/WinRT, CPU-only drawing). If code is ever adapted, it moves to the next section with this copyright notice. |

## Bundled or adapted

**Releases up to 0.2.0 bundle nothing.** From 0.3.0:

| Component | Version | License | How it is used |
|---|---|---|---|
| [FFmpeg](https://ffmpeg.org) (`avutil-61.dll`, `avcodec-63.dll`, `avformat-63.dll`, `swscale-10.dll`) | 9.1 | LGPL 2.1 or later | Reads network (RTSP) cameras. Linked dynamically; the DLLs can be replaced. Built without GPL or non-free parts from the recipe in [packaging/ffmpeg](packaging/ffmpeg/vcpkg.json). The license text is installed as `FFmpeg-LICENSE.txt`; the exact source (FFmpeg archive, build patches, recipe) is offered with each release that ships the DLLs. |

Copyright in FFmpeg belongs to its authors; Tumon is not affiliated with the FFmpeg project.

From 0.4.0 the app also ships:

| Component | Version | License | How it is used |
|---|---|---|---|
| [Qt](https://www.qt.io) (`Qt6Core.dll`, `Qt6Gui.dll`, `Qt6Widgets.dll` and the `platforms` and `styles` plugins) | 6.12.1 | LGPL v3 | The app's window. Official `qtbase` binaries, unchanged and linked dynamically, so the DLLs can be replaced. The LGPL v3 and GPL v3 texts, and Qt's list of the third-party parts inside it (`Qt-components.spdx`), are installed beside the app, and Qt's source is offered with each release that ships it. |
| Microsoft Visual C++ runtime (`msvcp140*.dll`, `vcruntime140*.dll`) | from the build tools | Microsoft's redistributable terms | Needed by Qt and the app. |

Copyright in Qt belongs to The Qt Company Ltd. and other contributors; Tumon is not affiliated with them.

## Trademarks

Iriun, OBS, SplitCam, TeamTalk, BearWare.dk, Microsoft, Windows and Media Foundation are trademarks of
their owners. They are mentioned only to describe compatibility or comparison. Tumon is not affiliated
with or endorsed by them.
