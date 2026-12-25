<#
    UPICuitous - long-session profiling pass (W5).

    Runs CompositionLab's headless --long-session-check: a 10-minute,
    16,000-event composition (1,200 quarter-note beats at 120 bpm) rendered
    at 8 kHz mono, three rounds of MIDI/MusicXML/handoff exports plus a
    quarter-tone MIDI export, the export loss diff, and a 60-edit undo/redo
    chain with the 40-entry DocumentHistory limit. The check prints the
    timings, undo/redo counts and peak working set; it exits non-zero if any
    phase fails.

    Usage:
      powershell -ExecutionPolicy Bypass -File scripts\long-session-profile.ps1
      powershell -ExecutionPolicy Bypass -File scripts\long-session-profile.ps1 -LogPath out\long-session.txt
#>
param(
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo')]
    [string]$Configuration = 'Release',
    [string]$Exe = '',
    [string]$LogPath = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if (-not $Exe) {
    $candidates = @(
        (Join-Path $root "build-local\CompositionLab_artefacts\$Configuration\CompositionLab.exe"),
        (Join-Path $root "build\CompositionLab_artefacts\$Configuration\CompositionLab.exe"),
        (Join-Path $root "Builds\VisualStudio2022\x64\$Configuration\App\CompositionLab.exe")
    )
    foreach ($candidate in $candidates) {
        if (Test-Path -LiteralPath $candidate) {
            $Exe = $candidate
            break
        }
    }
}

if (-not $Exe -or -not (Test-Path -LiteralPath $Exe)) {
    Write-Error "CompositionLab.exe ($Configuration) was not found. Build it or pass -Exe."
    exit 2
}

$outFile = Join-Path ([System.IO.Path]::GetTempPath()) ("upic_long_out_" + [guid]::NewGuid().ToString('N') + ".txt")
$errFile = Join-Path ([System.IO.Path]::GetTempPath()) ("upic_long_err_" + [guid]::NewGuid().ToString('N') + ".txt")
try {
    $process = Start-Process -FilePath $Exe -ArgumentList '--long-session-check' `
        -RedirectStandardOutput $outFile -RedirectStandardError $errFile `
        -PassThru -Wait -NoNewWindow
    $code = $process.ExitCode
    $output = @()
    if (Test-Path -LiteralPath $outFile) {
        $output += Get-Content -LiteralPath $outFile
    }
    if (Test-Path -LiteralPath $errFile) {
        $errorText = Get-Content -LiteralPath $errFile
        if ($errorText) { $output += $errorText }
    }
} finally {
    Remove-Item -LiteralPath $outFile, $errFile -ErrorAction SilentlyContinue
}

$output | ForEach-Object { Write-Host $_ }

if ($LogPath) {
    $output | Set-Content -LiteralPath $LogPath -Encoding UTF8
}
exit $code
