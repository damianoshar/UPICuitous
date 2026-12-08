<#
    The Android source list - the .jucer is the source of truth.

    Builds/Android/app/CMakeLists.txt is Projucer-generated, so it carries a
    snapshot of the project's file list from the day it was written. The
    snapshot goes stale as soon as a file is added to Source/ and the project
    is not resaved - and a stale snapshot is a broken build: the Android
    link then misses every symbol the new file defines. That is what broke
    the Android job on 2026-11-26 (KI-014: the committed list held 27 of the
    repository's 90 .cpp files).

    So the list is not read out of the generated file - it is derived from
    UPICuitous.jucer, and this module is the one place that knows how:

        Get-UpicJucerSourceEntries    the project's Source/ files, in order
        Get-UpicAndroidSourceEntries  the generated file's compile units
        Get-UpicAndroidHeaderEntries  the generated file's HEADER_FILE_ONLY list
        Sync-UpicAndroidSourceList    the generated file with the list rebuilt

    scripts/fix_android.ps1 writes the rebuilt list into the generated file
    (the repair, and the -SyncSources switch the CI runs before the build),
    and scripts/check-boundaries.ps1 asks the question the build asks (the
    B6 rule).

    The generated file's shape (the Projucer's Android exporter writes it):
    the app's own files are listed as compile units in the add_library block,
    and the ones that are not compiled (the headers) are listed again in the
    set_source_files_properties block with HEADER_FILE_ONLY TRUE.
#>

# The app's files are written with this prefix in the generated file (the
# file sits in Builds/Android/app, the sources in Source/).
$script:upicAppSourcePrefix = '"../../../Source/'

function Get-UpicJucerSourceEntries([string] $jucerText) {
    # The project's Source/ files, in the order the Projucer lists them.
    # Every entry says whether it is compiled - the .jucer marks the
    # translation units with compile="1" and the headers with compile="0".
    $out = @()
    if ([string]::IsNullOrWhiteSpace($jucerText)) { return $out }
    $x = $null
    try { [xml] $x = $jucerText }
    catch { return $out }
    foreach ($node in $x.SelectNodes("//FILE")) {
        $f = $node.GetAttribute("file") -replace '\\', '/'
        if ($f -like "Source/*") {
            $out += [pscustomobject]@{
                Name    = [IO.Path]::GetFileName($f)
                # the path under Source/, so a file in a subdirectory (the
                # selftests live in Source/SelfTests) keeps its directory
                Path    = $f.Substring("Source/".Length)
                # only an explicit compile="0" means "not compiled" - the
                # Projucer writes compile="1" for a translation unit
                Compile = ($node.GetAttribute("compile") -ne "0")
            }
        }
    }
    return $out
}

function Get-UpicCMakeLines([string] $cmakeText) {
    if ([string]::IsNullOrEmpty($cmakeText)) { return @() }
    return @($cmakeText -split "`r?`n")
}

function Get-UpicCompileUnitRange([string[]] $lines) {
    # The add_library block: the compile units live in it.
    $start = -1
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match '^\s*add_library\(\s*\$\{BINARY_NAME\}') { $start = $i; break }
    }
    if ($start -lt 0) { return @() }
    for ($i = $start + 1; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match '^\)\s*$') { return @($start, $i) }
    }
    return @()
}

function Get-UpicHeaderPropertyRange([string[]] $lines) {
    # The set_source_files_properties block: the files that are listed but
    # not compiled are marked HEADER_FILE_ONLY TRUE in it.
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -notmatch '^\s*set_source_files_properties\(') { continue }
        for ($j = $i + 1; $j -lt $lines.Count; $j++) {
            if ($lines[$j] -match 'PROPERTIES HEADER_FILE_ONLY TRUE\)') { return @($i, $j) }
            if ($lines[$j] -match '^\)\s*$') { break }
        }
    }
    return @()
}

function Get-UpicAppSourceLines([string[]] $lines, [int[]] $range) {
    # The app's own entries inside a block, with their line indices.
    $out = @()
    if ($range.Count -eq 0) { return $out }
    for ($i = $range[0]; $i -le $range[1]; $i++) {
        if ($lines[$i] -match '^\s*"\.\./\.\./\.\./Source/([^"]+)"\s*$') { $out += $i }
    }
    return $out
}

function Get-UpicAndroidSourceEntries([string] $cmakeText) {
    # The app's compile units in the generated file, in file order.
    $out = @()
    $lines = Get-UpicCMakeLines $cmakeText
    $range = Get-UpicCompileUnitRange $lines
    foreach ($i in (Get-UpicAppSourceLines $lines $range)) {
        if ($lines[$i] -match '^\s*"\.\./\.\./\.\./Source/([^"]+)"\s*$') { $out += $Matches[1] }
    }
    return $out
}

function Get-UpicAndroidHeaderEntries([string] $cmakeText) {
    # The app's files that are listed but not compiled (the headers).
    $out = @()
    $lines = Get-UpicCMakeLines $cmakeText
    $range = Get-UpicHeaderPropertyRange $lines
    foreach ($i in (Get-UpicAppSourceLines $lines $range)) {
        if ($lines[$i] -match '^\s*"\.\./\.\./\.\./Source/([^"]+)"\s*$') { $out += $Matches[1] }
    }
    return $out
}

function Test-UpicAndroidSourceList([string] $cmakeText) {
    # Can the source list be read out of this file at all? The Projucer
    # writes the compile units into the add_library block, and a file
    # without that block is a file the sync cannot work on.
    if ([string]::IsNullOrEmpty($cmakeText)) { return $false }
    $lines = Get-UpicCMakeLines $cmakeText
    return ((Get-UpicCompileUnitRange $lines).Count -gt 0)
}

function Get-UpicSourceEntryLines($entries, [string] $indent) {
    $out = @()
    foreach ($e in $entries) {
        # Path carries the subdirectory (Source/SelfTests/...); synthetic
        # entries in the checker's own tests may carry only Name.
        $path = if ($e.PSObject.Properties['Path']) { $e.Path } else { $e.Name }
        $out += ($indent + '"../../../Source/' + $path + '"')
    }
    return $out
}

function Sync-UpicAndroidSourceList([string] $cmakeText, $entries) {
    # The generated file with the app's source list rebuilt from the .jucer.
    #
    # The list is replaced, not appended to: the .jucer is the source of
    # truth, so a file that is no longer in it leaves the list, and a file
    # that is new in it joins it. The compile units and the headers keep the
    # .jucer's order, so the result is what the Projucer would have written.
    if ([string]::IsNullOrEmpty($cmakeText)) { return $cmakeText }

    $lines = Get-UpicCMakeLines $cmakeText
    $compileRange = Get-UpicCompileUnitRange $lines
    if ($compileRange.Count -eq 0) { return $cmakeText }
    $headerRange = Get-UpicHeaderPropertyRange $lines

    $compileEntries = @()
    $headerEntries = @()
    foreach ($e in $entries) {
        $compileEntries += $e
        # A file is not compiled when the project says so, or when it is a
        # header - the Projucer's rule, and the one the generated file
        # follows.
        if ((-not $e.Compile) -or ($e.Name -like '*.h')) { $headerEntries += $e }
    }

    $compileLines = Get-UpicSourceEntryLines $compileEntries "    "
    $headerLines = Get-UpicSourceEntryLines $headerEntries "    "

    $compileIndices = Get-UpicAppSourceLines $lines $compileRange
    $headerIndices = Get-UpicAppSourceLines $lines $headerRange

    $replace = @{}
    foreach ($i in $compileIndices) { $replace[$i] = "compile" }
    foreach ($i in $headerIndices) { $replace[$i] = "header" }

    $out = @()
    $doneCompile = $false
    $doneHeader = $false
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $kind = if ($replace.ContainsKey($i)) { $replace[$i] } else { "" }
        if ($kind -eq "compile") {
            if (-not $doneCompile) { $out += $compileLines; $doneCompile = $true }
            continue
        }
        if ($kind -eq "header") {
            if (-not $doneHeader) { $out += $headerLines; $doneHeader = $true }
            continue
        }
        $out += $lines[$i]
    }

    $nl = if ($cmakeText.Contains("`r`n")) { "`r`n" } else { "`n" }
    return ($out -join $nl)
}
