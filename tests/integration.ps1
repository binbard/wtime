#Requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Wtime,
    [Parameter(Mandatory)][string]$Probe,
    [Parameter(Mandatory)][ValidateSet('help', 'version', 'usage', 'missing', 'exit', 'arguments', 'streams', 'metrics', 'compact', 'identity')][string]$Case,
    [Parameter(Mandatory)][string]$Version
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$Wtime = (Resolve-Path -LiteralPath $Wtime).Path
$Probe = (Resolve-Path -LiteralPath $Probe).Path

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Invoke-Wtime([string[]]$Arguments, [switch]$KeepInputOpen) {
    $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = $Wtime
    $startInfo.UseShellExecute = $false
    $startInfo.RedirectStandardInput = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $startInfo.StandardInputEncoding = [System.Text.UTF8Encoding]::new($false)
    $startInfo.StandardOutputEncoding = [System.Text.UTF8Encoding]::new($false)
    $startInfo.StandardErrorEncoding = [System.Text.UTF8Encoding]::new($false)
    foreach ($argument in $Arguments) { $startInfo.ArgumentList.Add($argument) }
    $process = [System.Diagnostics.Process]::new()
    $process.StartInfo = $startInfo
    $inputStream = $null
    try {
        [void]$process.Start()
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $inputStream = $process.StandardInput.BaseStream
        if (-not $KeepInputOpen) { $inputStream.Close() }
        if (-not $process.WaitForExit(30000)) {
            $process.Kill($true)
            throw 'Command timed out'
        }
        return [pscustomobject]@{
            Code = $process.ExitCode
            Out = $stdout.GetAwaiter().GetResult()
            Err = $stderr.GetAwaiter().GetResult()
        }
    } finally {
        if ($inputStream) { $inputStream.Dispose() }
        $process.Dispose()
    }
}

function Get-Metric([string]$Text, [string]$Label) {
    $match = [regex]::Match($Text, '(?m)^  ' + [regex]::Escape($Label) + ':\s+([0-9.]+)')
    Assert-True $match.Success "Missing metric: $Label`n$Text"
    return [double]::Parse($match.Groups[1].Value, [System.Globalization.CultureInfo]::InvariantCulture)
}

function Get-HeaderPid([string]$Text, [string]$Path) {
    $pattern = '(?im)^' + [regex]::Escape([System.IO.Path]::GetFullPath($Path)) + ' \(PID ([1-9][0-9]*)\):\r?$'
    $match = [regex]::Match($Text, $pattern)
    Assert-True $match.Success "Missing executable path/PID header: $Text"
    return [int]$match.Groups[1].Value
}

switch ($Case) {
    'help' {
        $result = Invoke-Wtime @('--help')
        Assert-True ($result.Code -eq 0 -and $result.Out.Contains('Usage:') -and $result.Err -eq '') 'Invalid help output'
    }
    'version' {
        $result = Invoke-Wtime @('--version')
        Assert-True ($result.Code -eq 0 -and $result.Out.Trim() -eq "wtime $Version" -and $result.Err -eq '') 'Incorrect version'
    }
    'usage' {
        $result = Invoke-Wtime @()
        Assert-True ($result.Code -eq 127 -and $result.Out -eq '' -and $result.Err.Contains('Usage:')) 'Invalid no-command behavior'
        $result = Invoke-Wtime @('--show-output')
        Assert-True ($result.Code -eq 127 -and $result.Err.Contains('Usage:')) 'Missing command after option was accepted'
        foreach ($option in @('-v', '--verbose', '--')) {
            $result = Invoke-Wtime @($option)
            Assert-True ($result.Code -eq 127 -and $result.Err.Contains('Usage:')) "Missing command after $option was accepted"
        }
    }
    'missing' {
        $result = Invoke-Wtime @('wtime-nonexistent-command-70a296.exe')
        Assert-True ($result.Code -eq 127 -and $result.Err.Trim() -ceq "Error: Failed to run command 'wtime-nonexistent-command-70a296.exe': program not found") 'Missing command did not fail clearly'
        $missing = "missing-$([char]0x6D4B).exe"
        $result = Invoke-Wtime @('-v', $missing)
        Assert-True ($result.Code -eq 127 -and $result.Err.Trim() -ceq "Error: Failed to run command '$missing': program not found") 'Unicode command name was not preserved in error'
    }
    'exit' {
        foreach ($code in @(0, 37, 127)) {
            $result = Invoke-Wtime @($Probe, 'exit', "$code")
            Assert-True ($result.Code -eq $code) "Exit code $code not forwarded"
            Assert-True (-not $result.Err.Contains('Exit code:')) 'Default report contains verbose exit status'
            $result = Invoke-Wtime @('-v', $Probe, 'exit', "$code")
            Assert-True ($result.Code -eq $code) "Verbose exit code $code not forwarded"
            Assert-True ((Get-Metric $result.Err 'Exit code') -eq $code) 'Reported exit code mismatch'
            Assert-True (-not $result.Err.Contains('0x')) 'Exit code contains hexadecimal output'
        }
        $result = Invoke-Wtime @('--verbose', $Probe, 'exit', '0xC000013A')
        Assert-True ($result.Code -eq -1073741510 -and (Get-Metric $result.Err 'Exit code') -eq 3221225786 -and -not $result.Err.Contains('0x')) '32-bit exit status not preserved in decimal'
    }
    'arguments' {
        # A copied native helper also exercises a program path with spaces/Unicode.
        $copy = Join-Path (Split-Path $Probe) ('probe space ' + [char]0x6D4B + '-' + [guid]::NewGuid() + '.exe')
        Copy-Item -LiteralPath $Probe -Destination $copy
        try {
            $values = @('two words', '', 'quote"inside', 'trailing space\', "caf$([char]0xE9)-$([char]0x6D4B)$([char]0x8BD5)", 'a&b|c', '--help', '--version', '-v', '--verbose')
            $expected = @("$($values.Count)")
            foreach ($value in $values) {
                $expected += (($value.ToCharArray() | ForEach-Object { '{0:X4}' -f [int]$_ }) -join '')
            }
            $result = Invoke-Wtime (@('--show-output', $copy, 'arguments') + $values)
            Assert-True ($result.Code -eq 0) "Argument probe failed: $($result.Err)"
            Assert-True ($result.Out.Replace("`r`n", "`n") -ceq (($expected -join "`n") + "`n")) 'Arguments were modified'
            [void](Get-HeaderPid $result.Err $copy)
        } finally {
            Remove-Item -LiteralPath $copy
        }
    }
    'streams' {
        # Keep the parent's input pipe open. An inherited child stdin would block;
        # NUL must return EOF immediately, independently of that pipe.
        $result = Invoke-Wtime @($Probe, 'streams') -KeepInputOpen
        Assert-True ($result.Code -eq 0 -and $result.Out -eq '') 'Child input/output was not isolated'
        Assert-True (-not $result.Err.Contains('probe stderr') -and $result.Err.Contains('Elapsed:')) 'Child stderr was not suppressed or metrics are missing'
        [void](Get-HeaderPid $result.Err $Probe)
        $result = Invoke-Wtime @('--show-output', $Probe, 'streams') -KeepInputOpen
        Assert-True ($result.Code -eq 0 -and $result.Out -ceq "probe stdout`n") 'Show-output did not preserve stdout or child stdin was inherited'
        Assert-True ($result.Err.Contains('probe stderr') -and $result.Err.Contains('Elapsed:')) 'Show-output did not preserve stderr or metrics'
    }
    'metrics' {
        $scratch = Join-Path (Split-Path $Probe) ('probe-io-' + [guid]::NewGuid() + '.tmp')
        try {
            $result = Invoke-Wtime @('--verbose', $Probe, 'metrics', $scratch)
            Assert-True ($result.Code -eq 0 -and $result.Out -eq '') "Workload failed or output was not suppressed: $($result.Err)"
            $values = @{}
            foreach ($label in @('Wall time', 'User CPU', 'Kernel CPU', 'Average cores', 'Peak working set', 'Peak commit', 'Read bytes', 'Write bytes', 'Read I/O ops', 'Write I/O ops', 'Other I/O ops', 'CPU cycles', 'Exit code')) {
                $values[$label] = Get-Metric $result.Err $label
            }
            Assert-True ($values['Wall time'] -ge 0.34) 'Wall time missed workload duration'
            Assert-True (($values['User CPU'] + $values['Kernel CPU']) -gt 0) 'CPU time missing'
            Assert-True ($values['Peak working set'] -ge 32MB -and $values['Peak commit'] -ge 32MB) 'Peak memory missing after exit'
            Assert-True ($values['Read bytes'] -ge 4MB -and $values['Write bytes'] -ge 4MB) 'I/O bytes missing'
            Assert-True ($values['Read I/O ops'] -gt 0 -and $values['Write I/O ops'] -gt 0 -and $values['CPU cycles'] -gt 0) 'I/O operations or CPU cycles missing'
            $average = ($values['User CPU'] + $values['Kernel CPU']) / $values['Wall time']
            Assert-True ([Math]::Abs($values['Average cores'] - $average) -lt 0.0002) 'Incorrect average cores'
        } finally {
            if (Test-Path -LiteralPath $scratch) { Remove-Item -LiteralPath $scratch }
        }
    }
    'compact' {
        $scratch = Join-Path (Split-Path $Probe) ('probe-compact-' + [guid]::NewGuid() + '.tmp')
        try {
            $result = Invoke-Wtime @($Probe, 'metrics', $scratch)
            Assert-True ($result.Code -eq 0 -and $result.Out -eq '') "Compact workload failed: $($result.Err)"
            [void](Get-HeaderPid $result.Err $Probe)
            $labels = @([regex]::Matches($result.Err, '(?m)^  ([^:]+):') | ForEach-Object { $_.Groups[1].Value })
            Assert-True (($labels -join ',') -ceq 'Elapsed,CPU time,Avg cores,Memory,Read/Write') 'Default report has incorrect fields'
            $elapsed = Get-Metric $result.Err 'Elapsed'
            $cpu = Get-Metric $result.Err 'CPU time'
            $cores = Get-Metric $result.Err 'Avg cores'
            Assert-True ($elapsed -ge 0.34 -and $cpu -gt 0 -and [Math]::Abs($cores - $cpu / $elapsed) -lt 0.0002) 'Compact CPU accounting is incorrect'
            $kernel = [regex]::Match($result.Err, '\(([0-9]+)% kernel\)')
            Assert-True ($kernel.Success -and [int]$kernel.Groups[1].Value -le 100) 'Invalid kernel percentage'
            Assert-True ($result.Err -match 'Memory:\s+[0-9.]+ MiB' -and (Get-Metric $result.Err 'Memory') -ge 32) 'Compact memory is not peak commit'
            Assert-True ($result.Err -match 'Read/Write:\s+[0-9.]+ MiB / [0-9.]+ MiB') 'Compact I/O units are incorrect'
            $result = Invoke-Wtime @($Probe, 'exit', '0')
            Assert-True ($result.Err -match 'Read/Write:.* / 0 B' -and $result.Err -notmatch 'NaN|Infinity|0\.000 MiB') 'Zero/small counters have invalid formatting'
        } finally {
            if (Test-Path -LiteralPath $scratch) { Remove-Item -LiteralPath $scratch }
        }
    }
    'identity' {
        foreach ($prefix in @(@('--show-output', '-v'), @('--verbose', '--show-output'), @('--show-output', '--'))) {
            $result = Invoke-Wtime (@($prefix) + @($Probe, 'identity'))
            Assert-True ($result.Code -eq 0) "Identity probe failed: $($result.Err)"
            Assert-True ((Get-HeaderPid $result.Err $Probe) -eq [int]$result.Out.Trim()) 'Header PID is not the launched process PID'
        }
    }
}
Write-Output "PASS: $Case"
