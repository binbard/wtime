#Requires -Version 5.1
param(
    [string]$InstallDir = (Join-Path $env:LOCALAPPDATA 'Programs\wtime'),
    [switch]$NoPathUpdate
)

$ErrorActionPreference = 'Stop'
$installRoot = [IO.Path]::GetFullPath($InstallDir)
$binDir = Join-Path $installRoot 'bin'
$markerPath = Join-Path $installRoot '.wtime-direct-install'
if (-not (Test-Path -LiteralPath $markerPath)) {
    Write-Host "No direct wtime installation found at $installRoot"
    return
}
if ((Get-Content -Raw -LiteralPath $markerPath).Trim() -ne 'wtime-direct-install-v1') {
    throw 'The installation marker is not recognized. Nothing was removed.'
}

# Remove only files installed by install.ps1, preserving any user-added files.
foreach ($path in @((Join-Path $binDir 'wtime.exe'), (Join-Path $installRoot 'LICENSE'))) {
    if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path -Force }
}
if (-not $NoPathUpdate) {
    $userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
    $newPath = (@($userPath -split ';' | Where-Object {
        $_.Trim().Trim('"').TrimEnd('\') -ine $binDir
    }) -join ';')
    if ($newPath -cne $userPath) { [Environment]::SetEnvironmentVariable('Path', $newPath, 'User') }
    $env:Path = (@($env:Path -split ';' | Where-Object {
        $_.Trim().Trim('"').TrimEnd('\') -ine $binDir
    }) -join ';')
}
Remove-Item -LiteralPath $markerPath -Force
foreach ($directory in @($binDir, $installRoot)) {
    if ((Test-Path -LiteralPath $directory -PathType Container) -and
        @(Get-ChildItem -LiteralPath $directory -Force).Count -eq 0) {
        Remove-Item -LiteralPath $directory
    }
}
Write-Host 'Uninstalled wtime. Any additional files were preserved.'
