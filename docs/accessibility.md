# Accessibility

TeamTalk is widely used by blind and low-vision people, so Tumon's interface is held to these
requirements from the first version. They are acceptance criteria, not polish.

## Requirements

1. **Everything works with the keyboard alone.** Logical Tab order, no keyboard traps, visible focus,
   shortcuts for start/stop and for choosing the source, listed in the app.
2. **Every control has an accessible name and role** (UI Automation), including sliders (with value
   and unit), toggles (with state) and the device list.
3. **Status is announced, not only shown.** Source connected or lost, camera started or stopped, and
   errors use accessible live regions or notifications, not colour or an icon alone.
4. **No information by colour alone**; contrast of at least 4.5:1 in light and dark themes; respects
   Windows high-contrast mode and text scaling up to 200%.
5. **A live preview is optional.** The app must be fully usable without looking at the preview;
   anything the preview tells you (is the camera on, is anyone in frame) is also available as text.
6. **Plain messages.** Errors say what happened and what to do, in English and Bahasa Indonesia, with a
   button to the relevant Windows setting where one exists (same approach as Tapis's microphone help).
7. **Installer and uninstaller** are keyboard- and screen-reader-operable.

## How to test

Follow [the screen-reader test walk](testing-screen-readers.md).

- Narrator (built in): walk through every screen with the keyboard only.
- NVDA (free) as a second reader; JAWS when a licensed machine is available.
- Windows high-contrast themes and 200% text scaling.
- Accessibility Insights for Windows to inspect the UI Automation tree.
- Ask blind TeamTalk users to try each milestone build; their reports outrank feature requests.

## Checked so far (0.5.1, one PC)

- Tab order on all five pages has no trap; every focusable control has a name and a role in UI Automation.
- Arrow keys in the radio groups; focus outlines in the light theme; text contrast of both themes (computed).
- Large text at 200 %, simulated with the environment variable `TUMON_TEXT_SCALE=200` (the Windows setting itself
  was not changed, so following a change while running is not yet tried).
- **Not yet checked:** what Narrator, NVDA or JAWS actually say, status announcements, high-contrast themes, the
  network camera dialog, the tray menu and the installer.

Checked after 0.7.0 (one PC, UI Automation only, nothing heard): the tree of all six tabs; status messages that were
shown without being announced, and two incomplete names, were fixed. The maintainer then tried the build with Narrator, following a
short list (Tab and tabs, Start, changing the source while sending, high contrast), and reported that it works well.
Which steps were done was not recorded; NVDA, JAWS, the full walk and a daily screen-reader user are still to come.

## Known risks

- Qt's accessibility support is good but custom-drawn widgets (spectrum-style plots, sliders) need
  explicit accessible names and values. Tapis's custom widgets must be checked before reuse.
