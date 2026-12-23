<#
    Install the built VST3 into the system VST3 folder.

    "C:\Program Files\VstPlugIns" needs administrator rights, so the copy
    runs elevated (UAC prompt). The script verifies the result: the
    installed binary's SHA-256 must match the build output, and the
    FileVersion, ProductVersion and moduleinfo Version must all read the
    expected version (the .jucer's version unless -Version is given).

    Usage:
        .\scripts\install_plugin.ps1                  # install (UAC prompt)
        .\scripts\install_plugin.ps1 -CheckOnly       # verify the built VST3 only
        .\scripts\install_plugin.ps1 -Version 1.18.0  # check a specific version
#>
[CmdletBinding()]
param(
    [string] $Version = "",
    [switch] $CheckOnly
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$src = Join-Path $root "Builds\Plugin\UPICuitousPlugin_artefacts\Release\VST3\UPICuitous.vst3"
$dst = "C:\Program Files\VstPlugIns\UPICuitous.vst3"

if (-not (Test-Path $src)) {
    Write-Host "The plugin was not built: $src is missing." -ForegroundColor Red
    Write-Host "Run .\scripts\build.ps1 first." -ForegroundColor Yellow
    exit 1
}

# The .jucer is the source of truth for the project version.
function Get-ProjectVersion {
    $jucer = Join-Path $root "UPICuitous.jucer"
    if (-not (Test-Path $jucer)) { return "" }
    $raw = Get-Content -Path $jucer -Raw
    $m = [regex]::Match($raw, '<JUCERPROJECT\b[^>]*\bversion="([^"]+)"')
    if ($m.Success) { return $m.Groups[1].Value }
    return ""
}

$expectedVersion = if ($Version) { $Version } else { Get-ProjectVersion }
if (-not $expectedVersion) {
    Write-Host "No expected version: pass -Version or put version= in UPICuitous.jucer." -ForegroundColor Red
    exit 1
}

# The VST3 is a bundle: the binary with the version resource is inside.
function Get-PluginBinary([string] $bundle) {
    $inner = Get-ChildItem -LiteralPath (Join-Path $bundle "Contents") -Recurse -File `
                  -Filter "*.vst3" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($inner) { return $inner.FullName }
    return $bundle
}

# Every "Version" in moduleinfo.json (the plugin and each class) is checked.
function Get-ModuleInfoVersions([string] $bundle) {
    $mi = Join-Path $bundle "Contents\Resources\moduleinfo.json"
    if (-not (Test-Path $mi)) { return @() }
    $raw = Get-Content -Path $mi -Raw
    $versions = @()
    foreach ($m in [regex]::Matches($raw, '"Version"\s*:\s*"([^"]+)"')) {
        $versions += $m.Groups[1].Value
    }
    return $versions
}

# FileVersion, ProductVersion and moduleinfo must all agree with the
# expected version - the DAW reads these to decide whether it has the new
# plugin, and a stale copy shows the old number.
function Test-VersionTrio([string] $bin, [string] $bundle, [string] $expected) {
    $ok = $true
    $info = (Get-Item -LiteralPath $bin).VersionInfo
    $fileVer = if ($info.FileVersion) { $info.FileVersion.Trim() } else { "" }
    $prodVer = if ($info.ProductVersion) { $info.ProductVersion.Trim() } else { "" }
    $moduleVersions = @(Get-ModuleInfoVersions $bundle)
    Write-Host "  Expected version: $expected"
    Write-Host "  FileVersion:      $fileVer"
    Write-Host "  ProductVersion:   $prodVer"
    Write-Host "  moduleinfo:       $($moduleVersions -join ', ')"
    if ($fileVer -ne $expected) {
        Write-Host "  FileVersion does not match $expected." -ForegroundColor Yellow
        $ok = $false
    }
    if ($prodVer -ne $expected) {
        Write-Host "  ProductVersion does not match $expected." -ForegroundColor Yellow
        $ok = $false
    }
    if ($moduleVersions.Count -eq 0) {
        Write-Host "  moduleinfo.json is missing or has no Version." -ForegroundColor Yellow
        $ok = $false
    }
    else {
        foreach ($v in $moduleVersions) {
            if ($v -ne $expected) {
                Write-Host "  moduleinfo Version '$v' does not match $expected." -ForegroundColor Yellow
                $ok = $false
                break
            }
        }
    }
    return $ok
}

$srcBin = Get-PluginBinary $src
$srcHash = (Get-FileHash -Path $srcBin -Algorithm SHA256).Hash

# -CheckOnly runs without elevation, so the build can be verified headlessly.
if ($CheckOnly) {
    Write-Host "Checking the built VST3 (not installing): $src" -ForegroundColor Cyan
    if (-not (Test-Path -LiteralPath $srcBin -PathType Leaf)) {
        Write-Host "The plugin binary is missing: $srcBin" -ForegroundColor Red
        exit 1
    }
    Write-Host "  SHA-256: $srcHash" -ForegroundColor Green
    if (-not (Test-VersionTrio $srcBin $src $expectedVersion)) {
        Write-Host "The built plugin's version does not match $expectedVersion." -ForegroundColor Red
        exit 1
    }
    Write-Host "Built plugin verified ($expectedVersion, not installed)." -ForegroundColor Green
    exit 0
}

# Refuse to install a build whose own version resource is wrong.
if (-not (Test-VersionTrio $srcBin $src $expectedVersion)) {
    Write-Host "The built plugin's version does not match $expectedVersion - not installing." -ForegroundColor Red
    exit 1
}

# The copy needs admin rights -> run it elevated and wait for it.
#
# SECURITY (S-08): the paths are NOT interpolated into the elevated script.
# A repository path containing a quote could otherwise break out of the
# string literal and run extra commands with administrator rights. Each path
# is base64-encoded here and decoded inside the elevated script instead, so
# the script text can never be influenced by the path.
$srcB64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($src))
$dstB64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($dst))

$script = @"
`$ErrorActionPreference = 'Stop'
`$Src = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('$srcB64'))
`$Dst = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('$dstB64'))
if (Test-Path -LiteralPath `$Dst) { Remove-Item -LiteralPath `$Dst -Recurse -Force }
Copy-Item -LiteralPath `$Src -Destination `$Dst -Recurse -Force
"@

$bytes = [Text.Encoding]::Unicode.GetBytes($script)
$encoded = [Convert]::ToBase64String($bytes)

Write-Host "Installing to $dst (UAC prompt)..." -ForegroundColor Cyan
try {
    $proc = Start-Process powershell -Verb RunAs -ArgumentList @(
        "-NoProfile", "-ExecutionPolicy", "Bypass", "-EncodedCommand", $encoded
    ) -Wait -PassThru -ErrorAction Stop
}
catch {
    # the UAC prompt was declined - nothing was changed
    Write-Host "The elevation was declined - the install was cancelled." -ForegroundColor Yellow
    Write-Host "The plugin in $dst was not touched." -ForegroundColor Yellow
    exit 1
}

if ($proc.ExitCode -ne 0) {
    Write-Host "The elevated install failed (exit $($proc.ExitCode))." -ForegroundColor Red
    exit 1
}

if (-not (Test-Path $dst)) {
    Write-Host "The install did not produce $dst." -ForegroundColor Red
    exit 1
}

$dstBin = Get-PluginBinary $dst
$dstHash = (Get-FileHash -Path $dstBin -Algorithm SHA256).Hash
if ($srcHash -ne $dstHash) {
    Write-Host "SHA-256 mismatch!" -ForegroundColor Red
    Write-Host "  build:     $srcBin`n            $srcHash"
    Write-Host "  installed: $dstBin`n            $dstHash"
    exit 1
}
Write-Host "  SHA-256 matches: $srcHash" -ForegroundColor Green

if (-not (Test-VersionTrio $dstBin $dst $expectedVersion)) {
    Write-Host "The installed plugin's version does not match $expectedVersion." -ForegroundColor Red
    exit 1
}

Write-Host "Installed." -ForegroundColor Green
Write-Host "Restart the DAW (it caches the plugin list), then check the plugin's version." -ForegroundColor Cyan
