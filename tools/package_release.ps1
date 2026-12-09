# Packs a Release build into dist\BeatTracker-<version>-win-x64.zip.
# Build first:  cmake --build build --config Release
param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build')
)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$version = (Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern 'project\(BeatTracker VERSION ([0-9.]+)').Matches[0].Groups[1].Value
$app = Join-Path $BuildDir 'BeatTracker_artefacts\Release'
foreach ($file in 'BeatTracker.exe', 'onnxruntime.dll', 'onnxruntime_providers_shared.dll', 'models\beat_this.onnx', 'models\beat_this_small.onnx') {
    if (-not (Test-Path (Join-Path $app $file))) { throw "Missing $file in $app. Build the Release configuration first." }
}

$name = "BeatTracker-$version-win-x64"
$dist = Join-Path $root 'dist'
$stage = Join-Path $dist $name
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force (Join-Path $stage 'models') | Out-Null

Copy-Item (Join-Path $app 'BeatTracker.exe'), (Join-Path $app 'onnxruntime.dll'), (Join-Path $app 'onnxruntime_providers_shared.dll') $stage
Copy-Item (Join-Path $app 'models\*.onnx') (Join-Path $stage 'models')
Copy-Item (Join-Path $root 'LICENSE'), (Join-Path $root 'README.md'), (Join-Path $root 'THIRD_PARTY_NOTICES.md') $stage
Copy-Item (Join-Path $root 'licenses') $stage -Recurse

$zip = Join-Path $dist "$name.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal
Get-Item $zip | Select-Object FullName, Length
