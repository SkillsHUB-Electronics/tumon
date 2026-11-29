# Third-party notices

What Tumon ships from others, and what it only learned from.

## Reference only (not copied)

| Project | License | How it is used |
|---|---|---|
| [VCamSample](https://github.com/smourier/VCamSample) (Simon Mourier, MIT, Copyright (c) 2024-2026 Simon Mourier) | MIT | The pattern for a Media Foundation virtual camera (activation object, `IMFMediaSourceEx`, stream, sensor profiles, allocator control, HKLM registration) that `cpp/src/source` was written against. **No source was copied**; Tumon's code is its own (plain COM, no WIL or C++/WinRT, CPU-only drawing). If code is ever adapted, it moves to the next section with this copyright notice. |

## Bundled or adapted

**Releases up to 0.2.0 bundle nothing.** From the next release:

| Component | Version | License | How it is used |
|---|---|---|---|
| [FFmpeg](https://ffmpeg.org) (`avutil-61.dll`, `avcodec-63.dll`, `avformat-63.dll`, `swscale-10.dll`) | 9.1 | LGPL 2.1 or later | Reads network (RTSP) cameras. Linked dynamically; the DLLs can be replaced. Built without GPL or non-free parts from the recipe in [packaging/ffmpeg](packaging/ffmpeg/vcpkg.json). The license text is installed as `FFmpeg-LICENSE.txt`; the exact source (FFmpeg archive, build patches, recipe) is offered with each release that ships the DLLs. |

Copyright in FFmpeg belongs to its authors; Tumon is not affiliated with the FFmpeg project.

## Trademarks

Iriun, OBS, SplitCam, TeamTalk, BearWare.dk, Microsoft, Windows and Media Foundation are trademarks of
their owners. They are mentioned only to describe compatibility or comparison. Tumon is not affiliated
with or endorsed by them.
