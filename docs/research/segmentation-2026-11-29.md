# Person segmentation for background effects (stage B): models, licences, runtimes

Date: 2026-11-29. Research, then a small experiment (below); nothing was added to the project. Needed for background blur,
virtual backgrounds, automatic framing and spoken hints about the face's position.

## Recommendation

1. **Model:** Google's **MediaPipe Selfie Segmentation** (Apache 2.0), the landscape variant first.
2. **Runtime:** first try the **inference engine built into Windows** (nothing added to the installer). If it cannot
   load the model or is too slow, bundle **ONNX Runtime** (MIT).
3. **Before building:** a small experiment must show that the model loads, gives a sensible mask and how long one
   picture takes. Until then none of this is promised.

## Models

| Model | Licence | Size | Input | Notes |
|---|---|---|---|---|
| MediaPipe Selfie Segmentation (Google) | Apache 2.0, stated on Google's model card | 249 KB (general), 244 KB (landscape), TFLite | 256 x 256; landscape 144 x 256 | Made for video conferencing |
| PP-HumanSeg (OpenCV Zoo) | Apache 2.0, stated in the model folder | 6.16 MB ONNX | not stated in the README | Training data not stated |

**MediaPipe model card** ([PDF](https://storage.googleapis.com/mediapipe-assets/Model%20Card%20MediaPipe%20Selfie%20Segmentation.pdf),
read): intended for augmented reality and video conferencing. Out of scope: several people at different distances,
people further than about 4 m, and any surveillance or identity recognition. Known limits: thin things such as fingers
can be missed; quality drops in poor light, with noise, fast motion or large things in front. Reported mean overlap
with the true person area about 96 %, with differences of about 1 % across regions, skin tones and gender.

**ONNX conversions** (needed by either runtime below; made by a community account, not by Google):
[landscape](https://huggingface.co/onnx-community/mediapipe_selfie_segmentation_landscape) `onnx/model.onnx`
462,338 bytes, [general](https://huggingface.co/onnx-community/mediapipe_selfie_segmentation) 462,352 bytes; both tagged
Apache 2.0 by the uploader. Google publishes the same model in TFLite
([card](https://huggingface.co/litert-community/MediaPipe-ImageSegmenter-Selfie-Square), Apache 2.0). If a conversion
is shipped, compare its output with Google's original, record its SHA-256, and keep the Apache licence and attribution
in `THIRD_PARTY_NOTICES.md`.

## Runtimes

| Runtime | Adds to the installer | Windows 11 from 22000 | Open points |
|---|---|---|---|
| Built into Windows (`Windows.AI.MachineLearning`) | nothing | expected (part of Windows) | Microsoft's [opset table](https://learn.microsoft.com/en-us/windows/ai/windows-ml/onnx-versions) is old (opsets 7 to 12 for version 2104); the [API pages](https://learn.microsoft.com/en-us/uwp/api/windows.ai.machinelearning) say newer APIs supersede it |
| ONNX Runtime, bundled | some megabytes (the 1.32.0 Python package for Windows x64, a rough guide, is 15.9 MB compressed) | likely; the [compatibility page](https://onnxruntime.ai/docs/reference/compatibility.html) names Windows 10 as tested and does not mention 11 | exact DLL size; MIT notice |
| New Windows ML (Windows App SDK) | framework package | **no**: needs 24H2 (26100) or newer | rejected for that reason ([release notes](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/release-notes/windows-app-sdk-1-8)) |

On the build PC (Windows build 26300) Windows' own `onnxruntime.dll` and `Windows.AI.MachineLearning.dll` are version
1.17, and the SDK has `winml.h`. Other Windows 11 versions have not been looked at.

## Experiment (2026-11-29, build PC only)

With the maintainer's approval the landscape ONNX model was downloaded outside the project (462,338 bytes, SHA-256
`7a0adcfdb1715d3b0ff0f61486d8a181c33f4a208343a5abfccbc6540e872d24`, equal to the one the site lists). A throw-away C++
program ran it with **Windows' built-in engine** (`Windows.AI.MachineLearning`, version 1.17, Windows build 26300).

- **As downloaded it does not run:** the file says model format ("IR") version 10 and the engine accepts at most 9.
  A copy with that one header byte changed from 10 to 9 loads and runs. The model uses opset 14.
- Input `pixel_values`, float, `[N, 3, 144, 256]`, red-green-blue planes, 0 to 1. Output `alphas`, `[N, 1, 144, 256]`.
- **Time per picture** (100 runs): processor (Intel Core Ultra 7 165H) about **2 ms**, worst 3.4 ms; graphics card about
  4.3 ms, so the processor is the better choice. Both gave the same values.
- **Quality:** on the two sample pictures of Google's model card, 92 % and 95 % overlap with the masks printed on the
  card (which were read from the rendered page, so only roughly comparable). Hair and shoulders are cut well. On a
  picture without a person (Tumon's own artwork) nothing was counted as person.

### What this does and does not show

- The model and the built-in engine work together on this PC, fast enough for 30 pictures a second.
- **Older Windows 11 builds may not run it:** their built-in engine is older, and Microsoft's table gives opsets 7 to 12
  for version 2104, while the model uses 14. To be tested on build 22000/22621, or avoid the question by bundling
  ONNX Runtime, or convert the model to an older opset.
- The sample pictures are the model makers' own and favourable. Real cameras, poor light, headphones, glasses, hands
  and movement are not tested. Nothing about smoothing the mask between pictures, or the cost of blurring, is measured.
- The one-byte change is acceptable for an experiment; a release needs a properly converted file, its SHA-256 recorded,
  and a comparison with Google's original.

## ONNX Runtime experiment (same day)

`Microsoft.ML.OnnxRuntime` 1.32.0 from nuget.org (184,391,411 bytes; SHA-512 equal to NuGet's catalog), with the
maintainer's approval. `onnxruntime.dll` is 19.6 MB, signed by Microsoft (signature valid).

- The model **as downloaded** loads (no change to the file); on the processor with 2 threads about **1.6 ms** per
  picture (worst 3.2 ms). The result equals the Windows engine's (largest difference 0.0000).
- **Telemetry is on by default** in the official builds (its `Privacy.md`): events are sent to Microsoft over HTTPS. The
  run was made with `ORT_DISABLE_TELEMETRY=1` (and `DisableTelemetryEvents`); no network endpoint belonging to the
  process was seen in about 40 seconds. This is one observation, not proof; check again with the real app.
- The ONNX Runtime pages on GitHub answered "not found" on this date; the cause is unknown.

Decision: [ADR 0006](../decisions/0006-onnx-runtime-for-segmentation.md).

## Edges (same day)

The first version enlarged the 256 x 144 mask directly; the user found the edge not neat compared with Google Meet.
The mask is now refined with a guided filter (He, Sun and Tang) whose guide is the picture's brightness and colour,
on a copy at most 384 wide: on two sample photos the rim and the steps are gone. Cost with the blur and the
composition: about 15 ms per 1280x720 picture (7 ms before). Not compared side by side with other programs. If still
not enough: a model with a larger input (the general 256 x 256 variant) or smoothing over time.

## Next

Build slight blur, strong blur and a virtual background: fetch script for the runtime and model (pinned, hashes
checked), loading on first use with telemetry off, mask smoothing between pictures, installer and notices.

## Not checked

- Windows builds other than 26300, mask quality with a real camera, processor use of the whole effect.
- Whether the model conversion equals Google's original TFLite model.
- The licences of the pictures used to train the model beyond what the card says.
