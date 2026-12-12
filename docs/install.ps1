#Requires -Version 5.1
param(
    [string]$InstallDir = (Join-Path $env:LOCALAPPDATA 'Programs\wtime'),
    [switch]$NoPathUpdate
)

$ErrorActionPreference = 'Stop'
if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT -or
    -not [Environment]::Is64BitOperatingSystem) {
    throw 'This installer requires 64-bit Windows.'
}

$installRoot = [IO.Path]::GetFullPath($InstallDir)
$binDir = Join-Path $installRoot 'bin'
$exePath = Join-Path $binDir 'wtime.exe'
$licensePath = Join-Path $installRoot 'LICENSE'
$markerPath = Join-Path $installRoot '.wtime-direct-install'
$signature = 'wtime-direct-install-v1'
$managed = (Test-Path -LiteralPath $markerPath) -and
    (Get-Content -Raw -LiteralPath $markerPath).Trim() -eq $signature
if (-not $managed -and ((Test-Path -LiteralPath $exePath) -or
    (Test-Path -LiteralPath $licensePath) -or (Test-Path -LiteralPath $markerPath))) {
    throw "The destination contains an unmanaged installation: $installRoot"
}

[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor
    [Net.SecurityProtocolType]::Tls12
$release = Invoke-RestMethod -Uri 'https://api.github.com/repos/binbard/wtime/releases/latest' -Headers @{
    'User-Agent' = 'wtime-installer'
}
if ($release.tag_name -notmatch '^v(\d+\.\d+\.\d+)$') {
    throw 'The latest release has an unsupported version format.'
}
$version = $Matches[1]
$package = "wtime-$version-windows-x64-MSVC"
$url = "https://github.com/binbard/wtime/releases/download/v$version/$package.zip"
$archivePath = [IO.Path]::GetTempFileName()
$checksumPath = [IO.Path]::GetTempFileName()
$archive = $null
try {
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $archivePath
    Invoke-WebRequest -UseBasicParsing -Uri "$url.sha256" -OutFile $checksumPath
    $expected = ((Get-Content -Raw -LiteralPath $checksumPath).Trim() -split '\s+')[0]
    $actual = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash
    if ($expected -notmatch '^[a-fA-F0-9]{64}$' -or $actual -ne $expected) {
        throw 'The release checksum does not match. Nothing was installed.'
    }

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($archivePath)
    $exeEntry = $archive.GetEntry("$package/bin/wtime.exe")
    $licenseEntry = $archive.GetEntry("$package/share/wtime/LICENSE")
    if ($null -eq $exeEntry -or $null -eq $licenseEntry) {
        throw 'The release archive is missing the executable or license.'
    }
    New-Item -ItemType Directory -Path $binDir -Force | Out-Null
    [IO.Compression.ZipFileExtensions]::ExtractToFile($exeEntry, $exePath, $true)
    [IO.Compression.ZipFileExtensions]::ExtractToFile($licenseEntry, $licensePath, $true)
    [IO.File]::WriteAllText($markerPath, $signature, [Text.UTF8Encoding]::new($false))
} finally {
    if ($null -ne $archive) { $archive.Dispose() }
    Remove-Item -LiteralPath $archivePath, $checksumPath -Force -ErrorAction SilentlyContinue
}

if (-not $NoPathUpdate) {
    $userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
    $present = @($userPath -split ';' | Where-Object { $_.Trim().Trim('"').TrimEnd('\') -ieq $binDir })
    if ($present.Count -eq 0) {
        $newPath = if ([string]::IsNullOrEmpty($userPath)) { $binDir } else { "$userPath;$binDir" }
        [Environment]::SetEnvironmentVariable('Path', $newPath, 'User')
    }
    $present = @($env:Path -split ';' | Where-Object { $_.Trim().Trim('"').TrimEnd('\') -ieq $binDir })
    if ($present.Count -eq 0) { $env:Path = "$binDir;$env:Path" }
}
Write-Host "Installed wtime $version to $exePath"
if (-not $NoPathUpdate) { Write-Host 'Open a new terminal and run: wtime --version' }
