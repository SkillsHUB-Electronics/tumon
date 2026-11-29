<#
Gets Qt (qtbase, MSVC 2022 64-bit) for building the Tumon app: downloads the official archive from download.qt.io,
checks it against the SHA-1 recorded here, and unpacks it. Nothing is installed and no account is needed.

  .\packaging\qt\get-qt.ps1 -Destination "$env:USERPROFILE\deps\qt"
  cmake -S cpp -B <build> -DCMAKE_PREFIX_PATH=<Destination>\6.12.1

Keep the destination outside the repository and outside synced folders.
#>
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference = 'Stop'

$version = '6.12.1'
$sha1 = '45309adb3dc34a62dba891b620e4076233bb7f0c'
$base = 'https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6121/qt6_6121_msvc2022_64/qt.qt6.6121.win64_msvc2022_64'
$file = '6.12.1-0-202611180427qtbase-Windows-Windows_11_24H2-MSVC2022-Windows-Windows_11_24H2-X86_64.7z'

$target = Join-Path $Destination $version
if (Test-Path (Join-Path $target 'bin\Qt6Core.dll')) { "Qt $version is already in $target"; return }

$download = Join-Path $Destination 'download'
New-Item -ItemType Directory -Force $download, $target | Out-Null
$archive = Join-Path $download 'qtbase.7z'
if (-not (Test-Path $archive)) {
    & "$env:SystemRoot\System32\curl.exe" -sSL --fail -o $archive "$base/$file"
    if ($LASTEXITCODE -ne 0) { throw "download failed" }
}
$have = (Get-FileHash $archive -Algorithm SHA1).Hash.ToLowerInvariant()
if ($have -ne $sha1) { throw "checksum mismatch: expected $sha1, got $have" }
& "$env:SystemRoot\System32\tar.exe" -xf $archive -C $target
if ($LASTEXITCODE -ne 0) { throw "unpacking failed" }
"Qt $version is in $target"
