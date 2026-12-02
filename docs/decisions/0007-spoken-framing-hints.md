# 0007: Spoken hints about the face's position, with the Windows face detector

- Status: Proposed (design approved by the maintainer and built; accepted once the checks below are done)
- Date: 2026-11-30

## Context

A blind TeamTalk user cannot see whether their face is in the picture, off to one side, too near or too far. The app's
accessibility requirement 5 says that anything the preview tells you must also be available as text
([accessibility](../accessibility.md)).

Finding the face:

| Way | For | Against |
|---|---|---|
| `Windows.Media.FaceAnalysis.FaceDetector` | Part of Windows: nothing to download, ship or license; gives a box per face | Accuracy unknown here; mostly front-facing faces |
| The person mask we already have ([0006](0006-onnx-runtime-for-segmentation.md)) | Already shipped | Finds a body shape, not a face: head position and distance would be guesses |
| Another face model | Choice of accuracy | A new download, licence and runtime work |

Measured on the build PC (build 26300): the detector reports itself supported, accepts Gray8 and NV12, and takes about
13 ms on an empty 640x360 picture. **Not measured:** how well it finds a real face, in poor light, with dark glasses or
turned away, and its time when a face is present.

## Decision

Use the Windows face detector. Nothing is saved or sent by Tumon; it looks for *a* face and never says *whose*.

**When it speaks**

- **Check my position** button (*Video* tab, Alt key and in the keyboard help): one answer, on request.
- **Keep telling me** check box, off by default: speaks only when the answer changes and has held for about 1.5 s,
  never more than once in 3 s. It falls silent while the position stays good.
- Both need *Start*. A check also works with the preview hidden: the camera is opened for it and closed again.
  *Keep telling me* never opens the camera; it speaks only while the camera is on for the preview or for an app.
- A camera that was just opened is given a second before it is judged.

**What it says** (English and Bahasa Indonesia), one thing at a time, in this order

1. The picture is very dark.
2. No face found. Face the camera.
3. Move to your left / right.
4. Move up / down, or tilt the camera.
5. Come closer. / Move back.
6. Your position is good.

With more than one face, the largest counts and the number is mentioned. Directions are **the person's own** left and
right. What is judged is what others will see (after effects, before any background), so zoom and move count. That
picture is taken to be **upright**, which is what *Turn* and *Flip* are for; it is a mirror image when exactly one of
*Mirror* and *Flip* is on, and left and right are then said the other way round. A first guess for "good": face centre in the middle third, face height 20 to 50 % of the picture. These numbers
are to be tuned with real use.

**How it is heard:** as screen-reader announcements, also shown as text. Tumon makes no sound of its own, so that the
microphone does not carry it into the call.

**Scope:** camera and network-camera sources. Not screens, windows or the small presentation camera at first.

## Consequences

- No new files, licences or installer growth.
- The judging (face box to message) is a pure function with a CTest test, including mirrored and turned pictures.
- Detection quality depends on Windows and may differ between versions; if it is poor, a bundled model is the next
  step and would need a new record.
- Seen so far (build PC, local test camera without a face): a check opened the camera, answered "no face" and closed
  it; with the preview on the same answer came once after about 1.6 s and was not repeated. An even 1280x720 picture
  took about 14 ms to look at, on the engine's thread, twice a second.
- **Tried with a real camera (2026-12-02, build PC):** the maintainer reported that it works well. No details were
  reported on single checks, so the points below stay open.
- **To verify before accepting:** a real person confirms the directions and thresholds one by one; no network
  connection is made; processor use; whether Narrator and NVDA speak the hints **while TeamTalk has the focus**. If
  they do not, a global shortcut or another way of delivery has to be designed.
- Not included: automatic framing (the app moving the picture by itself).
