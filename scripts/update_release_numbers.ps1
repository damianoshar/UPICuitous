<#
    UPICuitous - the release numbers (M32).

    The README quotes four numbers: the version, the number of the headless
    checks, the number of the plugin's smoke checks and the size of the
    selftest's own file set. The landing page carries the version too.
    Every one of them was a snapshot that was written by hand, so the
    documents drifted away from the tree - the README said 730 checks ten
    releases ago, the progress log said 1,618, and the front page still
    offered v0.29.0 for download.

    This script writes those numbers from the tree itself, so they cannot
    drift again:

      the version        the .jucer (the source of truth)
      the checks         the selftest's own log - the evidence of a run
      the smoke checks   the plugin smoke test's own output
      the file set       the files in Source/

    It rewrites the README, the public landing page (docs/index.html) and,
    optionally, the progress log in the docs repository; with -Check it only
    reports the drift and changes nothing - which is what the CI job runs.

    Usage:
        .\scripts\update_release_numbers.ps1
        .\scripts\update_release_numbers.ps1 -Check
        .\scripts\update_release_numbers.ps1 -Progress ..\UPICuitous-docs\PROGRESS.md
        .\scripts\update_release_numbers.ps1 -SelftestLog C:\temp\upic_selftest.txt
#>
[CmdletBinding()]
param(
    [string] $Readme = "",
    [string] $LandingPage = "",
    [string] $Progress = "",
    [string] $SelftestLog = "",
    [string] $SmokeLog = "",
    [switch] $Check
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

function Die ($message) {
    Write-Host "FAILED: $message" -ForegroundColor Red
    exit 1
}

# The documents are UTF-8 and one of them carries a byte order mark. The
# files are read and written as bytes, so the mark, the accents and the
# line endings survive the rewrite on every PowerShell (Windows PowerShell
# and pwsh read a file without a mark as the system's code page, which
# would mangle the text).
function Read-Utf8 ($path) {
    return [System.Text.Encoding]::UTF8.GetString([System.IO.File]::ReadAllBytes($path))
}

function Write-Utf8 ($path, $text) {
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllBytes($path, $utf8.GetBytes($text))
}

# --------------------------------------------------------------- the facts ---

# the version: the .jucer is the source of truth for it
$jucerPath = Join-Path $root "UPICuitous.jucer"
if (-not (Test-Path $jucerPath)) { Die "the .jucer is missing ($jucerPath)" }
$jucer = Read-Utf8 $jucerPath
$versionMatch = [regex]::Match($jucer, 'version="([0-9]+\.[0-9]+\.[0-9]+)"')
if (-not $versionMatch.Success) { Die "the .jucer carries no version" }
$version = $versionMatch.Groups[1].Value

# the selftest's own file set
$sourceDir = Join-Path $root "Source"
$checkFiles   = @(Get-ChildItem $sourceDir -Filter "SelfTest*.cpp").Count
$checkHeaders = @(Get-ChildItem $sourceDir -Filter "SelfTest*.h").Count
if ($checkFiles -eq 0) { Die "no SelfTest*.cpp in $sourceDir" }

# the checks themselves: the selftest's log is the evidence of a run
if (-not $SelftestLog) {
    # JUCE writes the log into the temp directory, but where that is depends
    # on the platform (and on the platform's own naming), so the known
    # places are tried in turn.
    $candidates = @(
        (Join-Path $env:TEMP "upic_selftest.txt"),
        (Join-Path $env:TEMP "UPICuitous\upic_selftest.txt")
    )
    if ($env:LOCALAPPDATA) { $candidates += (Join-Path $env:LOCALAPPDATA "Temp\upic_selftest.txt") }
    foreach ($c in $candidates) {
        if (Test-Path $c) { $SelftestLog = $c; break }
    }
}
$checks = 0
if (Test-Path $SelftestLog) {
    $logLines = Get-Content $SelftestLog
    $checks = ($logLines | Select-String -Pattern "^(PASS|FAIL)").Count
    $fails  = ($logLines | Select-String -Pattern "^FAIL").Count
    if ($fails -gt 0) { Die "the selftest log holds $fails FAIL line(s) - the numbers would be a lie" }
    if ($checks -eq 0) { Die "the selftest log holds no check line" }
}
else {
    Write-Host "no selftest log at $SelftestLog - the check count is not known" -ForegroundColor Yellow
    if ($Check) { Die "no selftest log - the check count cannot be verified" }
}

# the counts are written the way the documents write them: 4,305 and not
# 4305 (the culture is pinned, so the separator does not depend on the
# machine the script runs on)
$checksText = $checks.ToString("N0", [System.Globalization.CultureInfo]::InvariantCulture)

# the plugin's smoke checks
$smoke = 0
if ($SmokeLog -and (Test-Path $SmokeLog)) {
    $smokeLines = Get-Content $SmokeLog
    $smoke = ($smokeLines | Select-String -Pattern "^(PASS|FAIL)").Count
    $smokeFails = ($smokeLines | Select-String -Pattern "^FAIL").Count
    if ($smokeFails -gt 0) { Die "the smoke test log holds $smokeFails FAIL line(s)" }
}
else {
    Write-Host "no smoke test log - the smoke check count is not known" -ForegroundColor Yellow
    if ($Check) { Die "no smoke test log - the smoke check count cannot be verified" }
}

# ----------------------------------------------------------------- the edit ---

# Every number is replaced through a pattern that has to match: a pattern
# that does not match is a failure, not a silent no-op - otherwise the check
# would pass on a README that no longer has the sentence at all.
$drift = @()

function Set-Number ([string] $text, [string] $pattern, [string] $replacement, [string] $what) {
    $m = [regex]::Match($text, $pattern)
    if (-not $m.Success) { Die "$what is not where it should be (the pattern '$pattern' does not match)" }
    $new = [regex]::Replace($text, $pattern, $replacement)
    if ($new -ne $text) {
        $script:drift += $what
    }
    return $new
}

function Set-Block ([string] $text, [string] $pattern, [scriptblock] $build, [string] $what) {
    $m = [regex]::Match($text, $pattern, [System.Text.RegularExpressions.RegexOptions]::Singleline)
    if (-not $m.Success) { Die "$what is not where it should be (the pattern '$pattern' does not match)" }
    $evaluator = [System.Text.RegularExpressions.MatchEvaluator] { param($hit) & $build $hit }
    $new = [regex]::Replace($text, $pattern, $evaluator, [System.Text.RegularExpressions.RegexOptions]::Singleline)
    if ($new -ne $text) {
        $script:drift += $what
    }
    return $new
}

# ------------------------------------------------------------------ README ---

if (-not $Readme) { $Readme = Join-Path $root "README.md" }
if (-not (Test-Path $Readme)) { Die "the README is missing ($Readme)" }

$readmeText = Read-Utf8 $Readme
$text = $readmeText

if ($checks -gt 0) {
    # the capture keeps the whitespace between "runs" and the number, so a
    # line break in the middle of the sentence survives the rewrite
    $text = Set-Number $text '(runs\s+)[\d,]+(?=\s+headless checks)' ('${1}' + $checksText) "the number of the headless checks"
}
if ($smoke -gt 0) {
    $text = Set-Number $text '(runs the\s+)[\d]+(?=-check plugin smoke test)' ('${1}' + $smoke) "the number of the smoke checks"
}

# the file map's selftest entry: the areas stay as they are, the counts are
# the tree's own
$areasBuilder = {
    param($hit)
    # the file's own line ending: the block must not mix the two
    $eol = if ($readmeText.Contains("`r`n")) { "`r`n" } else { "`n" }
    # the area list is read out of the block, so the script works on the
    # block it wrote itself as well as on the one it finds first
    $block = $hit.Value
    $areas = $null
    if ($block -match '(?s)by area \((.*?)\)') { $areas = $matches[1] }
    elseif ($block -match '(?s)in the areas\s+(.*?)\s*$') { $areas = $matches[1] }
    if (-not $areas) { Die "the selftest's file map has no area list" }    $areas = ($areas -replace '\s+', ' ').Trim()
    # the area list is wrapped, but never in the middle of a separator: a
    # line that ends with "/" continues the list on the next line
    $lines = @()
    $line = ""
    foreach ($token in ($areas -split ' ')) {
        $candidate = if ($line -eq "") { $token } else { "$line $token" }
        if ($candidate.Length -gt 54 -and $line -ne "") {
            $slash = $line.LastIndexOf("/")
            if ($slash -ge 0) {
                $head = $line.Substring(0, $slash + 1).TrimEnd()
                $tail = $line.Substring($slash + 1).Trim()
                $lines += $head
                $line = if ($tail -eq "") { $token } else { "$tail $token" }
            } else {
                $lines += $line
                $line = $token
            }
        } else {
            $line = $candidate
        }
    }
    if ($line -ne "") { $lines += $line }
    $block = @()
    $block += "  SelfTest.*         the headless checks (--selftest): the runner"
    $block += "                     (SelfTest.cpp / .h) and the checks by area - $checkFiles check"
    $block += "                     files (SelfTest*.cpp) and $checkHeaders headers, in the areas"
    foreach ($l in $lines) { $block += ("                     " + $l) }
    return ($block -join $eol)
}
$text = Set-Block $text '(?s)  SelfTest\.\*.*?(?=\r?\n  AllocCounter\.h)' $areasBuilder "the selftest's file map"

$text = Set-Number $text 'The main build\. v[0-9]+\.[0-9]+\.[0-9]+' "The main build. v$version" "the version in the layout table"
$text = Set-Number $text '-Version [0-9]+\.[0-9]+\.[0-9]+' "-Version $version" "the version in the build commands"

if ($text -ne $readmeText) {
    if ($Check) {
        Write-Host "the README's numbers have drifted:" -ForegroundColor Yellow
        foreach ($d in $drift) { Write-Host "  - $d" -ForegroundColor Yellow }
    } else {
        Write-Utf8 $Readme $text
        Write-Host "the README's numbers are written ($($drift -join ', '))" -ForegroundColor Green
    }
} else {
    Write-Host "the README's numbers are correct" -ForegroundColor Green
}
# ---------------------------------------------------------- the landing page ---

# The public landing page (docs/index.html, served by GitHub Pages) carries
# the version too - in the tag, in the download links and in the note at the
# bottom.  It pointed at v0.29.0 for ten releases, so the links on the
# project's front page downloaded an old build.
if (-not $LandingPage) { $LandingPage = Join-Path $root "docs\index.html" }
if (Test-Path $LandingPage) {
    $pageText = Read-Utf8 $LandingPage
    $newPage = $pageText
    $newPage = Set-Number $newPage '(?<=Version )\d+\.\d+\.\d+' $version "the version in the landing page's tag"
    $newPage = Set-Number $newPage '(?<=UPICuitous )\d+\.\d+\.\d+' $version "the version in the landing page's text"
    # the "v" versions are the release links - a JUCE version (if the page
    # ever carries one) is left alone
    $newPage = Set-Number $newPage '(?<!JUCE )v\d+\.\d+\.\d+' ("v" + $version) "the version in the landing page's links"
    if ($newPage -ne $pageText) {
        if ($Check) {
            Write-Host "the landing page's numbers have drifted" -ForegroundColor Yellow
        } else {
            Write-Utf8 $LandingPage $newPage
            Write-Host "the landing page's numbers are written" -ForegroundColor Green
        }
    } else {
        Write-Host "the landing page's numbers are correct" -ForegroundColor Green
    }
}

# --------------------------------------------------------------- the log ---

if ($Progress) {
    if (-not (Test-Path $Progress)) { Die "the progress log is missing ($Progress)" }
    $progressText = Read-Utf8 $Progress
    $newProgress = $progressText
    if ($checks -gt 0) {
        $newProgress = Set-Number $newProgress '\*\*[\d,]+ checks, ALL PASSED\*\*' "**$checksText checks, ALL PASSED**" "the check count in the progress log"
        $newProgress = Set-Number $newProgress 'the app is [0-9]+\.[0-9]+\.[0-9]+ and the selftest runs [\d,]+ checks' "the app is $version and the selftest runs $checksText checks" "the version in the progress log"
    }
    if ($smoke -gt 0) {
        $newProgress = Set-Number $newProgress '[\d]+/[\d]+ smoke checks' "$smoke/$smoke smoke checks" "the smoke check count in the progress log"
    }
    if ($newProgress -ne $progressText) {
        if ($Check) {
            Write-Host "the progress log's numbers have drifted" -ForegroundColor Yellow
        } else {
            Write-Utf8 $Progress $newProgress
            Write-Host "the progress log's numbers are written" -ForegroundColor Green
        }
    } else {
        Write-Host "the progress log's numbers are correct" -ForegroundColor Green
    }
}

if ($Check -and $drift.Count -gt 0) {
    Write-Host ""
    Write-Host "the documents and the tree disagree - run scripts\update_release_numbers.ps1" -ForegroundColor Red
    exit 1
}
