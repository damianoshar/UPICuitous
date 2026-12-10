# Capture a native window from the real desktop (not the offscreen
# --screenshot path) at several sizes and restore it afterwards.
#
#   .\scripts\capture-windows.ps1 -ProcessName UPICuitous `
#       -Prefix host -Sizes 1440x900,1280x800,1024x700
#
# PrintWindow renders the window even when another window overlaps it; if a
# compositor refuses the full-content flag, the script falls back to a screen
# copy while the window is in front.

param(
    [Parameter(Mandatory = $true)][string] $ProcessName,
    [Parameter(Mandatory = $true)][string] $Prefix,
    [string] $OutputDir = "docs/screenshots",
    [string[]] $Sizes = @("1440x900", "1280x800", "1024x700")
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$outDir = Join-Path $root $OutputDir
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

Add-Type -AssemblyName System.Drawing

Add-Type @"
using System;
using System.Drawing;
using System.Runtime.InteropServices;

public static class WindowCaptureNative
{
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }

    [DllImport("user32.dll")]
    public static extern bool GetWindowRect(IntPtr hwnd, out RECT rect);

    [DllImport("user32.dll")]
    public static extern bool MoveWindow(IntPtr hwnd, int x, int y, int w, int h, bool repaint);

    [DllImport("user32.dll")]
    public static extern bool ShowWindow(IntPtr hwnd, int command);

    [DllImport("user32.dll")]
    public static extern bool SetForegroundWindow(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);

    [DllImport("user32.dll")]
    public static extern uint GetDpiForWindow(IntPtr hwnd);
}
"@

function Capture-Window([IntPtr] $hwnd, [int] $width, [int] $height, [string] $path)
{
    [WindowCaptureNative]::ShowWindow($hwnd, 9) | Out-Null   # SW_RESTORE
    [WindowCaptureNative]::SetForegroundWindow($hwnd) | Out-Null
    [WindowCaptureNative]::MoveWindow($hwnd, 0, 0, $width, $height, $true) | Out-Null
    Start-Sleep -Milliseconds 900

    $rect = New-Object WindowCaptureNative+RECT
    [WindowCaptureNative]::GetWindowRect($hwnd, [ref] $rect) | Out-Null
    $actualWidth = [Math]::Max(1, $rect.Right - $rect.Left)
    $actualHeight = [Math]::Max(1, $rect.Bottom - $rect.Top)

    $bitmap = New-Object System.Drawing.Bitmap($actualWidth, $actualHeight)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $hdc = $graphics.GetHdc()
    $printed = [WindowCaptureNative]::PrintWindow($hwnd, $hdc, 2)  # PW_RENDERFULLCONTENT
    $graphics.ReleaseHdc($hdc)

    if (-not $printed) {
        $graphics.CopyFromScreen($rect.Left, $rect.Top, 0, 0,
                                 (New-Object System.Drawing.Size($actualWidth, $actualHeight)))
    }
    $graphics.Dispose()

    $bitmap.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()

    [pscustomobject]@{
        Path = $path
        Requested = "${width}x${height}"
        Actual = "${actualWidth}x${actualHeight}"
        Dpi = [WindowCaptureNative]::GetDpiForWindow($hwnd)
        Printed = [bool] $printed
    }
}

$processes = @(Get-Process -Name $ProcessName -ErrorAction SilentlyContinue |
    Where-Object { $_.MainWindowHandle -ne [IntPtr]::Zero })
if ($processes.Count -eq 0) {
    Write-Error "No visible window for process '$ProcessName'."
    exit 1
}
$process = $processes[0]
$hwnd = $process.MainWindowHandle

$original = New-Object WindowCaptureNative+RECT
[WindowCaptureNative]::GetWindowRect($hwnd, [ref] $original) | Out-Null

"window: $($process.MainWindowTitle) ($($original.Right - $original.Left)x$($original.Bottom - $original.Top))"

foreach ($size in $Sizes) {
    $parts = $size.Split("x")
    $width = [int] $parts[0]
    $height = [int] $parts[1]
    $path = Join-Path $outDir ("window-" + $Prefix + "-" + $size + ".png")
    $result = Capture-Window $hwnd $width $height $path
    "captured $($result.Path) requested $($result.Requested) actual $($result.Actual) dpi $($result.Dpi) printwindow=$($result.Printed)"
}

[WindowCaptureNative]::MoveWindow(
    $hwnd, $original.Left, $original.Top,
    $original.Right - $original.Left, $original.Bottom - $original.Top, $true) | Out-Null
"restored original window bounds"