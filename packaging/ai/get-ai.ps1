<#
Gets what the background effects need: Microsoft's ONNX Runtime (MIT) from nuget.org and the person segmentation model
(MediaPipe Selfie Segmentation, landscape, Apache 2.0, as converted to ONNX on huggingface.co). Both are pinned and
checked against the SHA-256 recorded here. Nothing is installed and no account is needed. The runtime package is
about 184 MB because it holds every platform.

  .\packaging\ai\get-ai.ps1 -Destination "$env:USERPROFILE\deps\tumon-ai"
  cmake -S cpp -B <build> -DTUMON_AI_DIR=<Destination>

Keep the destination outside the repository and outside synced folders.
#>
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference = 'Stop'

$download = Join-Path $Destination 'download'
New-Item -ItemType Directory -Force $download | Out-Null

function Get-Pinned($Url, $Name, $Sha256) {
    $file = Join-Path $download $Name
    if (-not (Test-Path $file)) {
        & "$env:SystemRoot\System32\curl.exe" -sSL --fail -o $file $Url
        if ($LASTEXITCODE -ne 0) { throw "download failed: $Name" }
    }
    $have = (Get-FileHash $file -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($have -ne $Sha256) { throw "checksum mismatch for $Name`: expected $Sha256, got $have" }
    $file
}

$package = Get-Pinned 'https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.32.0/microsoft.ml.onnxruntime.1.32.0.nupkg' `
    'microsoft.ml.onnxruntime.1.32.0.nupkg' 'a9150bc2992cbbb6722070da9910e1ffa989a8bfc67bdd5bb8e745ca755641db'
$model = Get-Pinned 'https://huggingface.co/onnx-community/mediapipe_selfie_segmentation_landscape/resolve/main/onnx/model.onnx' `
    'selfie_segmentation_landscape.onnx' '7a0adcfdb1715d3b0ff0f61486d8a181c33f4a208343a5abfccbc6540e872d24'

# Only what is built with and shipped: the headers, the Windows x64 library and the notices.
$wanted = @{
    'runtimes/win-x64/native/onnxruntime.dll' = 'bin/onnxruntime.dll'
    'LICENSE'                                 = 'licenses/ONNXRuntime-LICENSE.txt'
    'ThirdPartyNotices.txt'                   = 'licenses/ONNXRuntime-ThirdPartyNotices.txt'
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($package)
try {
    foreach ($entry in $zip.Entries) {
        $to = $wanted[$entry.FullName]
        if (-not $to -and $entry.FullName -match '^build/native/include/([A-Za-z0-9_]+\.(h|inc))$') { $to = "include/$($Matches[1])" }
        if (-not $to) { continue }
        $target = Join-Path $Destination $to
        New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target, $true)
    }
}
finally { $zip.Dispose() }
Copy-Item $model (Join-Path $Destination 'bin/selfie_segmentation_landscape.onnx') -Force

foreach ($needed in 'bin/onnxruntime.dll', 'bin/selfie_segmentation_landscape.onnx', 'include/onnxruntime_cxx_api.h',
        'licenses/ONNXRuntime-LICENSE.txt', 'licenses/ONNXRuntime-ThirdPartyNotices.txt') {
    if (-not (Test-Path (Join-Path $Destination $needed))) { throw "missing after unpacking: $needed" }
}
"Background effects: runtime and model are in $Destination"
