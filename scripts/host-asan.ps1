# Run the host self-test under the MSVC AddressSanitizer runtime.
#
# Build first:
#   cmake -S . -B build-asan -G "Visual Studio 18 2026" -A x64 `
#         -DUPIC_ENABLE_ASAN=ON -DUPIC_BUILD_COMPOSITION_LAB=OFF
#   cmake --build build-asan --config RelWithDebInfo --target UPICuitous
#
# The ASan runtime DLL lives beside the MSVC toolchain, not beside the exe, so
# this script prepends that directory to PATH and runs --selftest in a private
# TEMP directory. Any sanitizer report is printed and the exit code is kept.

param(
    [string]$BuildDir = "build-asan",
    [string]$Config = "RelWithDebInfo"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "$BuildDir\UPICuitous_artefacts\$Config\UPICuitous.exe"
if (-not (Test-Path -LiteralPath $exe)) {
    Write-Error "The ASan host was not found at $exe. Build the build-asan target first."
    exit 2
}

$dll = Get-ChildItem "C:\Program Files\Microsoft Visual Studio" `
    -Recurse -Filter "clang_rt.asan_dynamic-x86_64.dll" `
    -ErrorAction SilentlyContinue | Select-Object -First 1
if ($null -eq $dll) {
    Write-Error "clang_rt.asan_dynamic-x86_64.dll was not found under the Visual Studio installation."
    exit 2
}

$env:PATH = "$($dll.DirectoryName);$env:PATH"
$tempDir = Join-Path $env:TEMP "opencode\upic-asan"
New-Item -ItemType Directory -Force -Path $tempDir | Out-Null
$report = Join-Path $tempDir "upic_selftest.txt"
Remove-Item -LiteralPath $report -ErrorAction SilentlyContinue

$stdout = Join-Path $tempDir "upic-asan-stdout.txt"
$stderr = Join-Path $tempDir "upic-asan-stderr.txt"
Remove-Item -LiteralPath $stdout, $stderr -ErrorAction SilentlyContinue

# Redirect straight to files: reading two pipes synchronously can deadlock if
# the child fills the stderr buffer while the parent is still reading stdout.
$oldTemp = $env:TEMP
$oldTmp = $env:TMP
$env:TEMP = $tempDir
$env:TMP = $tempDir
$process = Start-Process -FilePath $exe -ArgumentList "--selftest" `
    -WorkingDirectory $root -RedirectStandardOutput $stdout `
    -RedirectStandardError $stderr -NoNewWindow -PassThru -Wait
$env:TEMP = $oldTemp
$env:TMP = $oldTmp

if (Test-Path -LiteralPath $report) {
    $lines = Get-Content -LiteralPath $report
    "PASS: " + (($lines | Select-String '^PASS ').Count)
    "FAIL: " + (($lines | Select-String '^FAIL ').Count)
    ($lines | Select-String '^FAIL ') | ForEach-Object { $_.Line }
}
if ((Test-Path -LiteralPath $stderr) -and (Get-Item -LiteralPath $stderr).Length -gt 0) {
    "--- stderr ---"
    Get-Content -LiteralPath $stderr | Select-Object -First 200
}
"exit=" + $process.ExitCode
exit $process.ExitCode
