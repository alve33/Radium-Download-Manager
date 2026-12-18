# Stage Radium MV3 Safari Web Extension bundle for Xcode safari-web-extension-converter
param(
    [string]$OutDir = "build\safari-extension"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$ExtRoot = Join-Path $RepoRoot "extension"
$Target = Join-Path $RepoRoot $OutDir

if (Test-Path $Target) { Remove-Item -Recurse -Force $Target }
New-Item -ItemType Directory -Path $Target -Force | Out-Null

foreach ($dir in @("catch-script", "css", "icons", "js")) {
    Copy-Item -Recurse -Force (Join-Path $ExtRoot $dir) (Join-Path $Target $dir)
}
Copy-Item -Force (Join-Path $ExtRoot "popup.html") (Join-Path $Target "popup.html")
Copy-Item -Force (Join-Path $ExtRoot "manifest.safari.json") (Join-Path $Target "manifest.json")

Write-Host "Staged Safari MV3 extension bundle at: $Target"
Write-Host "On macOS with Xcode installed, run:"
Write-Host "  xcrun safari-web-extension-converter `"$Target`" --app-name `"Radium Safari Companion`" --bundle-identifier org.radiumdownloadmanager.safari"
