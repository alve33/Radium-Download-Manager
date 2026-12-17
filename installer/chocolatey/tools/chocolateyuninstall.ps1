$ErrorActionPreference = 'Stop'

$packageName = $env:ChocolateyPackageName
$uninstalled = $false
[array]$key = Get-UninstallRegistryKey -SoftwareName 'Radium Download Manager*'

if ($key.Count -eq 1) {
  $key | ForEach-Object {
    $file = "$($_.UninstallString)"
    if ($file) {
      $file = $file.Trim('"')
      $silentArgs = '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART'
      Uninstall-ChocolateyPackage -PackageName $packageName -FileType 'exe' -SilentArgs $silentArgs -File $file
      $uninstalled = $true
    }
  }
}

if (-not $uninstalled) {
  Write-Warning "Radium Download Manager uninstaller key was not found."
}
