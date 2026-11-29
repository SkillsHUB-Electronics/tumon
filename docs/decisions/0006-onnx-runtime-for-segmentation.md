# 0006: Run person segmentation with a bundled ONNX Runtime

Status: Accepted (2026-11-29, maintainer's choice)

## Context

Background blur and virtual backgrounds need a small model that finds the person in each picture
([research](../research/segmentation-2026-11-29.md)). Windows has its own engine, but it is older on older Windows 11
builds and did not load the model file as published. Tumon supports Windows 11 from build 22000.

## Decision

- **Runtime:** ship Microsoft's **ONNX Runtime** (MIT), version pinned, as `onnxruntime.dll` beside the app. It is taken
  from the official NuGet package `Microsoft.ML.OnnxRuntime` 1.32.0, whose SHA-256 is checked, and is used from the
  app only (never from the camera DLL that Windows services load).
- **Model:** MediaPipe Selfie Segmentation, landscape (Apache 2.0), on the processor with two threads.
- **Telemetry must be off.** Official builds have it **on** by default and send events to Microsoft. Tumon sets
  `ORT_DISABLE_TELEMETRY=1` before the runtime starts and also calls `DisableTelemetryEvents`; the DLL is loaded only
  when a background effect is first used. A release must be checked for network connections with an effect running.
  `PRIVACY.md` says what is bundled and that its telemetry is switched off.

## Checked

With the app (local test camera, blur running, over 40 s): the only TCP connection of the process was to the test
camera on 127.0.0.1, it had no UDP endpoint, and `onnxruntime.dll` was loaded from the program's folder. One
observation on one PC; repeat before each release.

## Consequences

- The same behaviour on every supported Windows 11 build is expected (only build 26300 has been tried).
- The installer grows by about 5 MB (the DLL is 19.6 MB, 4.8 MB with strong compression).
- One more component to update, and its licence and third-party notices to ship.
- The DLL must be loaded from the program's folder: Windows has its own, older `onnxruntime.dll` in System32.

## Rejected

- **Windows' built-in engine:** nothing to ship, but older Windows 11 builds may not run the model.
- **The new Windows ML:** needs Windows 11 24H2.
