# Applies the project's PC-side RT64 fix to the fetched checkout.
#
# RT64 is fetched (not committed), so fixes that cannot be expressed through its
# public configuration live here as patches applied to thirdparty/rt64.
#
# The patch guards two out-of-range accesses in RT64's frame-interpolation path,
# which crash with an ACCESS_VIOLATION once interpolation is enabled
# (SCARS_FPS above the game rate):
#
#   - ProjectionProcessor::processScene dereferences prevTransformIndex into the
#     previous workload's transforms after that workload may have been recycled
#     with fewer transforms.
#   - GameFrame::matchScene sizes the scene map from the scene's first workload
#     but indexes it with transform indices from every projection in the scene.
#     A scene that spans workloads with different transform counts indexes past
#     the vector.
#
# Both guards skip interpolation for the affected projection instead.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools/patch_rt64.ps1
#   ... -Rt64 D:\path\to\rt64          (default: thirdparty/rt64)
#
# Re-running is a no-op once both guards are present.

param(
    [string]$Rt64 = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($Rt64)) {
    $Rt64 = Join-Path $root "thirdparty\rt64"
}
$projFile = Join-Path $Rt64 "src\render\rt64_projection_processor.cpp"
$frameFile = Join-Path $Rt64 "src\hle\rt64_game_frame.cpp"
if (-not (Test-Path $projFile) -or -not (Test-Path $frameFile)) {
    throw "RT64 was not found at $Rt64. Run tools/fetch_rt64.ps1 first."
}

$hasProjectionGuard = (Get-Content $projFile -Raw) -match "interpolation skipped, prevTransformIndex"
$hasFrameGuard = (Get-Content $frameFile -Raw) -match "A scene can span workloads with different transform counts"
if ($hasProjectionGuard -and $hasFrameGuard) {
    Write-Host "RT64 at $Rt64 already has the interpolation bounds guard"
    exit 0
}
if ($hasProjectionGuard -or $hasFrameGuard) {
    throw "RT64 at $Rt64 has only part of the interpolation bounds guard. Re-fetch the pinned revision and re-run this script."
}

$patch = Join-Path $root "patches\rt64\interpolation-bounds-guard.patch"
if (-not (Test-Path $patch)) {
    throw "Missing patch: $patch"
}

Push-Location $Rt64
try {
    git apply --check -p1 $patch
    if ($LASTEXITCODE -ne 0) {
        throw "The interpolation guard does not apply to this RT64 tree. Re-fetch the pinned revision."
    }
    git apply -p1 $patch
    if ($LASTEXITCODE -ne 0) {
        throw "git apply failed with exit code $LASTEXITCODE"
    }
}
finally {
    Pop-Location
}
Write-Host "Applied the RT64 interpolation bounds guard to $Rt64"
