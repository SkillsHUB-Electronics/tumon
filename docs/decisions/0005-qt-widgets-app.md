# 0005: Build the app with Qt Widgets (C++)

- Status: Accepted (the maintainer chose it after trying a prototype, 2026-11-29)
- Date: 2026-11-29
- Supersedes: [0002](0002-native-win32-app.md)

## Context

The maintainer asked for a richer window: tabs that can grow, cards, light and dark themes, a resizable window and the
look of the sister project Tapis. Built on a plain Win32 dialog this meant painting and laying out everything by hand,
and the result flickered (when changing tabs in a large window, and under the pointer), each case needing its own fix.

A Qt Widgets prototype with the same engine was tried on one PC: no half-drawn frame while changing tabs maximized,
layout and theming came with the toolkit, and Windows UI Automation listed the controls with their names. The
maintainer found it clearly steadier.

## Decision

- `Tumon.exe` is a **Qt Widgets** program in C++ (`cpp/app`). The engine, the camera DLL and the tools do not use Qt.
- Qt is the official `qtbase` binary package (6.12.1), pinned and checksum-checked by
  [packaging/qt/get-qt.ps1](../../packaging/qt/get-qt.ps1), linked **dynamically** and used under the **LGPL v3**.
- Because Qt's binaries use the dynamic C runtime, the engine and the programs that link it do too, and the Visual C++
  runtime DLLs ship beside the app. The camera DLL keeps the static runtime.
- Standard Qt widgets, so keyboard and screen-reader behaviour comes from Qt. With Windows high contrast the app drops
  its colours and style sheet and uses Qt's Windows style.

## Consequences

- Layout, resizing, themes and new pages are much easier, and the window is double-buffered.
- The app's files grow by about 28 MB (Qt and the C runtime) before compression.
- **Every release that ships Qt must include its licence texts and offer its source** (see
  [releasing.md](../releasing.md)), as for FFmpeg. Qt security updates need watching.
- Accessibility now rests on Qt's UI Automation support. It must be tested with Narrator and NVDA before a release;
  that has not happened yet.
- Building the app needs Qt; without it, the DLL, tools and tests still build.
