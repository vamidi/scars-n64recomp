# Applies the project's Nintendo Switch patch to the RT64 checkout.
#
# RT64 is fetched (not committed), so the Switch-specific edits live here as a
# patch that this script applies once. The patch covers:
#   - RT64's SDL2 lookup (devkitPro's config package hard-codes /opt/devkitpro)
#   - the host-native file_to_c tool import
#   - Switch thread API branches
#   - the RGBA8 VI swapchain format
#   - ImGui display-size handling without an SDL window
#   - nativefiledialog-extended: project-supplied stub
#   - plume: VI surface creation, volk ICD loading, present-wait quirks
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools/prepare_switch_rt64.ps1
#   ... -Rt64 D:\path\to\rt64        (default: thirdparty/rt64)
#
# Re-running is a no-op once the marker file exists. Delete
# <rt64>/.scars-switch or re-fetch RT64 to start over.

param(
    [string]$Rt64 = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($Rt64)) {
    $Rt64 = Join-Path $root "thirdparty\rt64"
}
if (-not (Test-Path (Join-Path $Rt64 "CMakeLists.txt"))) {
    throw "RT64 was not found at $Rt64. Run tools/fetch_rt64.ps1 first."
}
if (-not (Test-Path (Join-Path $Rt64 "src\contrib\plume\plume_vulkan.cpp"))) {
    throw "$Rt64 does not look like an RT64 checkout (plume is missing)."
}

$marker = Join-Path $Rt64 ".scars-switch"
if (Test-Path $marker) {
    Write-Host "RT64 at $Rt64 is already prepared for Switch"
    exit 0
}

# A tree prepared by hand (or by an earlier run that was interrupted before the
# marker was written) is detected by one of the patch's distinctive lines.
$plumeVulkan = Get-Content (Join-Path $Rt64 "src\contrib\plume\plume_vulkan.cpp") -Raw
if ($plumeVulkan -match "vkCreateViSurfaceNN") {
    Set-Content -Path $marker -Value "scars switch patch already present"
    Write-Host "RT64 at $Rt64 already contains the Switch patch"
    exit 0
}

$patch = Join-Path $root "patches\rt64\switch-rt64.patch"
if (-not (Test-Path $patch)) {
    throw "Missing patch: $patch"
}

Write-Host "Applying $patch to $Rt64"
Push-Location $Rt64
try {
    git apply --check -p1 $patch
    if ($LASTEXITCODE -ne 0) {
        throw "The Switch patch does not apply to this RT64 tree. Re-fetch the pinned revision (see docs/SWITCH.md)."
    }
    git apply -p1 $patch
    if ($LASTEXITCODE -ne 0) {
        throw "git apply failed with exit code $LASTEXITCODE"
    }
} finally {
    Pop-Location
}

$commit = "unknown"
Push-Location $Rt64
try {
    $commit = (git rev-parse HEAD 2>$null)
} finally {
    Pop-Location
}
Set-Content -Path $marker -Value "scars switch patch applied to RT64 $commit"
Write-Host "RT64 prepared for Switch ($commit)"
