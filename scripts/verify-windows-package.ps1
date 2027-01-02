# Run in PowerShell 7 on Windows. The package is never launched.
[CmdletBinding(DefaultParameterSetName='Signed')]
param(
    [Parameter(Mandatory)] [string] $Archive,
    [string] $Checksums,
    [Parameter(Mandatory, ParameterSetName='Signed')] [string] $SignerSha256,
    [Parameter(Mandatory, ParameterSetName='Development')] [switch] $UnsignedDevelopment
)
$ErrorActionPreference = 'Stop'
if (!$IsWindows) { throw 'Windows PowerShell 7 is required to verify Authenticode.' }
$path = (Get-Item -LiteralPath $Archive).FullName
if (!$Checksums) { $Checksums = Join-Path (Split-Path $path) 'SHA256SUMS.txt' }
if (!$UnsignedDevelopment) {
    $pin = $SignerSha256 -replace '[: ]', ''
    if ($pin -notmatch '\A[0-9a-f]{64}\z') { throw 'Invalid certificate SHA-256 fingerprint.' }
}

$lines = @(Get-Content -LiteralPath $Checksums | Where-Object { $_ -match '(^|\s)\*?UPICuitous-Windows\.zip$' })
if ($lines.Count -ne 1 -or $lines[0] -cnotmatch '^([a-fA-F0-9]{64}) [ *]UPICuitous-Windows\.zip$') {
    throw 'Expected one UPICuitous-Windows.zip checksum.'
}
$expected = $Matches[1]
$files = @('UPICuitous.exe', 'UPICuitous.vst3/Contents/x86_64-win/UPICuitous.vst3',
           'UPICuitous.vst3/Contents/Resources/moduleinfo.json')
$temp = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
$stream = $zip = $null
try {
    $stream = [IO.File]::OpenRead($path)
    if ((Get-FileHash -InputStream $stream -Algorithm SHA256).Hash -ne $expected) {
        throw 'Archive checksum mismatch.'
    }
    $stream.Position = 0
    $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Read)
    $seen = @{}
    foreach ($entry in $zip.Entries) {
        $name = $entry.FullName.Replace('\', '/')
        if ($seen.ContainsKey($name)) { throw "Duplicate entry $name" }
        $seen[$name] = $true
        if ($name.EndsWith('/') -and $entry.Length -eq 0 -and
            ($files | Where-Object { $_.StartsWith($name, [StringComparison]::Ordinal) })) { continue }
        if ($name -cnotin $files -or $entry.Length -le 0 -or $entry.Length -gt 512MB) {
            throw "Unexpected or invalid entry $name"
        }
    }
    foreach ($name in $files) {
        if (!$seen.ContainsKey($name)) { throw "Missing $name" }
    }
    foreach ($entry in $zip.Entries) {
        if (!$entry.Length) { continue }
        # Only the three allowlisted leaf names are written to the temporary directory.
        $file = Join-Path $temp.FullName ([IO.Path]::GetFileName($entry.FullName))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $file)
        if ($file.EndsWith('.json')) {
            $info = Get-Content -Raw -LiteralPath $file | ConvertFrom-Json
            if ($info.Name -ne 'UPICuitous' -or !$info.Classes) { throw 'Invalid VST3 module metadata.' }
            continue
        }
        $signature = Get-AuthenticodeSignature -LiteralPath $file
        if ($UnsignedDevelopment) {
            if ($signature.Status -ne 'NotSigned') { throw "Expected unsigned development binary $($entry.Name)" }
        } elseif ($signature.Status -ne 'Valid' -or !$signature.TimeStamperCertificate -or
                  $signature.SignerCertificate.GetCertHashString('SHA256') -ne $pin) {
            throw "Missing or unexpected timestamped signature for $($entry.Name)"
        }
        Write-Output "$($entry.Name) - $($signature.Status)"
    }
    Write-Output "Verified package structure and SHA-256 $expected"
} finally {
    if ($zip) { $zip.Dispose() }
    if ($stream) { $stream.Dispose() }
    Remove-Item -LiteralPath $temp.FullName -Recurse -Force
}
