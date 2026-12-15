<#
    UPICuitous - the dependency-boundary check (refactoring wave R8.1).

    The refactoring plan adapts the review's "enforce the dependency rules
    with CMake targets" to a source-level check in the gate first
    (docs/plans/refactoring-plan.md, section 2): the Windows gate builds
    through MSBuild on a Projucer-generated project, not through the root
    CMake file, so a CMake-only restructuring would not be verified here.

    What is checked:

      B1  the layout engines include no JUCE header
      B2  the layout engines include no app header outside the engine group
      B3  the Projucer project (.jucer) lists every source file on disk
      B4  the plugin's two CMake targets carry the same, complete source list
      B5  the generated Visual Studio project lists every source file on disk
      B6  the Android build compiles every source file on disk
      B7  no production translation unit calls a *ForTest accessor
      B8  the two surfaces read the shared token set (P7)

    B3 and B5 catch the silent omission: a new .cpp that the Projucer does
    not know about is not compiled by the app project, so the gate would pass
    without ever building it. B4 catches the same omission in the plugin,
    where a new engine would otherwise be missing from the VST3.

    B6 is the same omission in the generated Android project - the list that
    actually drifted (KI-014: it held 27 of the 90 .cpp files for four days,
    and the Android link failed with 21 undefined symbols). The list the
    Android build uses is the generated file's list after the sync with the
    .jucer (scripts/fix_android.ps1 -SyncSources does the sync, and
    scripts/android_sources.ps1 knows how), because the committed snapshot of
    a generated file is allowed to lag - the build never uses a lagging list.

    B7 keeps the test hooks out of production behaviour: a .cpp translation
    unit must not call a *ForTest accessor. The hooks stay in the headers for
    the suites in Source/SelfTests/; the offscreen screenshot harness in
    Main.cpp is the one sanctioned caller, because it is documentation
    tooling and the doors it uses are the only public way to load a piece and
    move the playhead without a message loop. Header bodies are not scanned: a
    hook that delegates to another hook is the seam itself, not production
    behaviour.

    The check is a source-level check on purpose: it runs in a second, it
    needs no build, and it works on a tree that does not compile yet.

    Usage:
        .\scripts\check-boundaries.ps1             # the checker's tests, then the tree
        .\scripts\check-boundaries.ps1 -SelfTest   # the checker's tests only
        .\scripts\check-boundaries.ps1 -Quiet      # only the summary lines
        .\scripts\check-boundaries.ps1 -Summary    # also write "N rules, M violations" to stdout
#>
[CmdletBinding()]
param(
    [switch] $SelfTest,
    [switch] $Quiet,
    [switch] $Summary
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

# the Android source list: the .jucer is the source of truth, the generated
# CMakeLists carries a snapshot of it
. (Join-Path $PSScriptRoot "android_sources.ps1")

# ------------------------------------------------------------------ rules ---

# B1 + B2: the JUCE-free groups. The geometry stays pure, the domain's
# numeric core stays pure, and so does the arc - the model's central type.
# The codec (Source/ArcCodec.h) is the edge where the JUCE value types
# live, and it is deliberately not in a group.
$juceFreeGroups = @(
    @{
        Name    = "the layout engines"
        Message = "B1/B2 the layout engines stay JUCE-free and know only each other"
        Files   = @(
            "Source/LayoutRect.h",
            "Source/UiMetrics.h",
            "Source/CardLayoutEngine.h",
            "Source/CardLayoutEngine.cpp",
            "Source/BottomLayoutEngine.h",
            "Source/BottomLayoutEngine.cpp",
            "Source/OverlayLayoutEngine.h",
            "Source/OverlayLayoutEngine.cpp"
        )
        # The only project headers the group may include - each other and
        # the shared design-unit table.
        Allowed = @(
            "LayoutRect.h",
            "UiMetrics.h",
            "OverlayCard.h",
            "CardLayoutEngine.h",
            "BottomLayoutEngine.h",
            "OverlayLayoutEngine.h"
        )
    },
    @{
        Name    = "the domain's numeric core"
        Message = "B1/B2 the domain's numeric core stays JUCE-free and knows only the domain"
        Files   = @(
            "Source/UpicConstants.h",
            "Source/PieceLimits.h",
            "Source/UpicMath.h",
            "Source/Ids.h"
        )
        Allowed = @(
            "UpicConstants.h",
            "PieceLimits.h",
            "UpicMath.h"
        )
    },
    @{
        Name    = "the arc"
        Message = "B1/B2 the arc stays JUCE-free and knows only the domain"
        Files   = @(
            "Source/Arc.h"
        )
        # The domain's headers the arc may use - the units, the validation
        # and the lookups. The codec (Source/ArcCodec.h) is the edge, and it
        # is not in the group: it is where the JUCE value types live.
        Allowed = @(
            "UpicConstants.h",
            "PieceLimits.h",
            "UpicMath.h",
            # The arc carries a plain-data provenance record when the Guerrero
            # engine generated it. GuerreroImport.h is JUCE-free (std types
            # only) and is the host/engine data contract, not a shell header.
            "GuerreroImport.h"
        )
    },
    @{
        Name    = "the arc's geometry"
        Message = "B1/B2 the arc's geometry stays JUCE-free and knows only the arc and the domain"
        Files   = @(
            "Source/ArcGeometry.h"
        )
        # The arc it moves, and the domain's headers. The geometry does not
        # know the codec, the shell or anything else.
        Allowed = @(
            "Arc.h",
            "UpicConstants.h",
            "PieceLimits.h",
            "UpicMath.h"
        )
    },
    @{
        Name    = "the page"
        Message = "B1/B2 the page asks for no JUCE header of its own and knows only the domain"
        Files   = @(
            "Source/Page.h"
        )
        # The domain's headers the page holds: the arc it draws, the zone
        # and the group it owns, the four frequency spaces, the material
        # banks and the units. The codecs (Source/PageCodec.h and
        # Source/ArcCodec.h) are the edge, and they are not in the group:
        # they are where the JUCE value types live.
        #
        # The JUCE the page still sees comes from the types it holds (the
        # group's name and colour), not from its own code. That is the
        # next step of the wave.
        Allowed = @(
            "Arc.h",
            "ArcGeometry.h",
            "ArcGroup.h",
            "Envelope.h",
            "FreqSpace.h",
            "Ids.h",
            "PieceLimits.h",
            "Sieve.h",
            "UpicConstants.h",
            "UpicTheme.h",
            "Waveform.h"
        )
    }
)

# B4: the sources the plugin needs from Source/ - the shell's own translation
# units and the engines. A new engine or a new MainComponent*.cpp has to be
# added to the plugin's CMake list in the same commit. The selftests are the
# plugin's business, not the plugin's.
$pluginSourcePattern = '^(?!SelfTest)(MainComponent.*|.*Engine)\.cpp$'

# B8: the two surfaces read the shared token set (P7).
#
# The stabilization branch brought two surfaces with the application: the
# Guerrero workbench and the composition laboratory. They were built with
# their own metrics, so they looked like a different program. P7 puts them
# on the shared table: the rows, the gaps, the paddings and the action
# widths are named in Source/UiMetrics.h, and the two surfaces name them
# from there instead of keeping their own numbers.
#
# The rule is a source-level check on purpose. The workbench only compiles
# with the engine and the laboratory is a separate front-end, so neither of
# them is in the app's build on a machine without the engine. The check
# still runs everywhere, and it is the check that says the two surfaces are
# on the same table.
$surfaceRoleRule = @{
    Name = "the shared token set"
    Surfaces = @(
        @{
            File = "Source/GuerreroWorkbench.cpp"
            Roles = @(
                "workbenchPanelMargin", "workbenchPanelPadX", "workbenchPanelPadY",
                "workbenchContentPad", "workbenchHeaderRow", "workbenchTabRow",
                "workbenchStatusBlock", "workbenchStatusLine", "workbenchActionRow",
                "workbenchEditorRow", "workbenchCompactRow", "workbenchSummaryRow",
                "workbenchLabelRow", "workbenchTabWidth", "workbenchCloseButtonWidth",
                "workbenchActionWidthMin", "workbenchActionWidthMax",
                "workbenchDocumentActionWidth", "workbenchProjectionActionWidth"
            )
        },
        @{
            File = "CompositionLab/CompositionLabComponent.cpp"
            Roles = @(
                "labShellMargin", "labSidePanelWidth", "labTitleRow", "labCommandRow",
                "labPlayheadRow", "labLayerRow", "labSourceRow", "labActionRow",
                "labActionWidthMin", "labActionWidthMax", "labTakeSampleWidth",
                "labDumpWidth", "labUndoPouredWidth", "labPreviewWidth",
                "labRemoveSegmentWidth"
            )
        }
    )
}

# ---------------------------------------------------------------- helpers ---

function Get-Includes([string] $text) {
    # every #include in the file, with the line it sits on
    $out = @()
    $rx = [regex] '(?m)^[ \t]*#[ \t]*include[ \t]*([<"])([^>"]+)[>"]'
    foreach ($m in $rx.Matches($text)) {
        $line = 1 + ([regex]::Matches($text.Substring(0, $m.Index), "`n")).Count
        $out += [pscustomobject]@{
            Quote = $m.Groups[1].Value
            Path  = $m.Groups[2].Value
            Line  = $line
        }
    }
    return $out
}

function Test-JuceInclude([string] $path) {
    # is this a JUCE header? JuceHeader.h, a juce_*.h module header, or a
    # path into the JUCE tree
    if ($path -eq "JuceHeader.h") { return $true }
    if ($path -match 'JuceLibraryCode') { return $true }
    if ($path -match '(^|[\\/])JUCE[\\/]') { return $true }
    if ($path -match '(^|[\\/])juce_[^\\/]*\.h$') { return $true }
    return $false
}

function Find-IncludeViolations([string[]] $files, [hashtable] $contents, $rule) {
    # the include rules: no JUCE header, and no project header from outside
    # the allowed group
    $violations = @()
    foreach ($rel in $files) {
        if (-not $contents.ContainsKey($rel)) {
            $violations += "$($rule.Name): $rel is in the rule's file list but is not in the tree"
            continue
        }
        foreach ($inc in @(Get-Includes $contents[$rel])) {
            $isJuce = Test-JuceInclude $inc.Path
            if ($isJuce -and $rule.ForbidJuce) {
                $violations += "$($rule.Name): $rel($($inc.Line)) includes the JUCE header '$($inc.Path)'"
                continue
            }
            if ($inc.Quote -eq '"' -and -not $isJuce) {
                $leaf = [IO.Path]::GetFileName($inc.Path)
                # An empty allowed list is a list: it forbids every project
                # header, so the check must not be skipped by it.
                if ($rule.ContainsKey('AllowedProject') -and ($rule.AllowedProject -notcontains $leaf)) {
                    $violations += "$($rule.Name): $rel($($inc.Line)) includes '$($inc.Path)', which is outside the boundary"
                }
            }
        }
    }
    return $violations
}

function Get-SourceCppFiles([string] $repoRoot) {
    $out = @()
    $dir = Join-Path $repoRoot "Source"
    if (-not (Test-Path $dir)) { return $out }
    # Recurse: the selftests live in Source/SelfTests. The .vs directory is
    # an editor cache, not part of the tree.
    foreach ($f in (Get-ChildItem $dir -Recurse -File -Filter "*.cpp" |
                    Where-Object { $_.FullName -notmatch '[\\/]\.' } |
                    Sort-Object FullName)) {
        $rel = $f.FullName.Substring($dir.Length + 1) -replace '\\', '/'
        $out += "Source/" + $rel
    }
    return $out
}

function Get-JucerSourceFilesFromText([string] $text) {
    $out = @()
    try {
        [xml] $x = $text
        foreach ($node in $x.SelectNodes("//FILE")) {
            $f = $node.GetAttribute("file")
            if ($f -like "Source/*") { $out += ($f -replace '\\', '/') }
        }
    }
    catch { }
    return @($out | Sort-Object -Unique)
}

function Get-JucerSourceFiles([string] $repoRoot) {
    $jucer = Join-Path $repoRoot "UPICuitous.jucer"
    if (-not (Test-Path $jucer)) { return @() }
    return @(Get-JucerSourceFilesFromText ([IO.File]::ReadAllText($jucer, [Text.Encoding]::UTF8)))
}

function Get-CMakeTargetSourcesFromText([string] $text, [string] $target) {
    $out = @()
    # the source list runs over several lines, so the block is matched with
    # the singleline flag
    $rx = [regex] "(?s)target_sources\(\s*$target\s+PRIVATE\s*(.*?)\)"
    $m = $rx.Match($text)
    if (-not $m.Success) { return $out }
    foreach ($mm in [regex]::Matches($m.Groups[1].Value, 'Source/([A-Za-z0-9_]+\.cpp)')) {
        $out += $mm.Groups[1].Value
    }
    return @($out | Sort-Object -Unique)
}

function Get-CMakeTargetSources([string] $repoRoot, [string] $target) {
    $cm = Join-Path $repoRoot "Plugin\CMakeLists.txt"
    if (-not (Test-Path $cm)) { return @() }
    $text = [IO.File]::ReadAllText($cm, [Text.Encoding]::UTF8)
    return @(Get-CMakeTargetSourcesFromText $text $target)
}

function Get-VisualStudioSourceFilesFromText([string] $text) {
    $out = @()
    # The generated project may put a source in a subdirectory
    # (Source\SelfTests\SelfTest.cpp); the manifest compares leaf names.
    foreach ($m in [regex]::Matches($text,
             'ClCompile Include="\.\.[\\/]\.\.[\\/]Source[\\/]([^"]+\.cpp)"')) {
        $leaf = [IO.Path]::GetFileName(($m.Groups[1].Value -replace '\\', '/'))
        $out += $leaf
    }
    return @($out | Sort-Object -Unique)
}

function Get-VisualStudioSourceFiles([string] $repoRoot) {
    # The Projucer-generated Visual Studio projects are not in the repository
    # (Builds/VisualStudio2026 is in .gitignore), so this check only runs
    # where they have been generated.
    $out = @()
    $dir = Join-Path $repoRoot "Builds\VisualStudio2026"
    if (-not (Test-Path $dir)) { return $out }
    foreach ($p in (Get-ChildItem $dir -File -Filter "*.vcxproj")) {
        $out += @(Get-VisualStudioSourceFilesFromText ([IO.File]::ReadAllText($p.FullName, [Text.Encoding]::UTF8)))
    }
    return @($out | Sort-Object -Unique)
}

function Get-TreeManifest([string] $repoRoot) {
    # the Android project: the generated CMakeLists carries a snapshot of the
    # project's file list, and the build uses the list after the sync with
    # the .jucer (scripts/fix_android.ps1 -SyncSources does the sync)
    $jucerPath = Join-Path $repoRoot "UPICuitous.jucer"
    $jucerText = ""
    if (Test-Path $jucerPath) {
        $jucerText = [IO.File]::ReadAllText($jucerPath, [Text.Encoding]::UTF8)
    }
    $jucerEntries = @(Get-UpicJucerSourceEntries $jucerText)

    $androidText = ""
    $androidPath = Join-Path $repoRoot "Builds\Android\app\CMakeLists.txt"
    if (Test-Path $androidPath) {
        $androidText = [IO.File]::ReadAllText($androidPath, [Text.Encoding]::UTF8)
    }
    $androidReadable = $false
    $androidSources = @()
    if ($androidText -ne "") {
        $androidReadable = Test-UpicAndroidSourceList $androidText
        if ($androidReadable) {
            $synced = Sync-UpicAndroidSourceList $androidText $jucerEntries
            # the manifest compares leaf names; a test source may sit in a
            # subdirectory (Source/SelfTests/...)
            $androidSources = @(Get-UpicAndroidSourceEntries $synced |
                                Where-Object { $_ -like '*.cpp' } |
                                ForEach-Object { [IO.Path]::GetFileName(($_ -replace '\\', '/')) })
        }
    }

    return @{
        SourceCpp       = @(Get-SourceCppFiles $repoRoot)
        JucerFiles      = @(Get-JucerSourceFiles $repoRoot)
        PluginTargets   = @{
            "UPICuitousPlugin"          = @(Get-CMakeTargetSources $repoRoot "UPICuitousPlugin")
            "UPICuitousPluginSmokeTest" = @(Get-CMakeTargetSources $repoRoot "UPICuitousPluginSmokeTest")
        }
        VisualStudio    = @(Get-VisualStudioSourceFiles $repoRoot)
        AndroidPresent  = ($androidText -ne "")
        AndroidReadable = $androidReadable
        AndroidSources  = $androidSources
    }
}

function Find-ManifestViolations($manifest) {
    $violations = @()
    $names = @($manifest.SourceCpp | ForEach-Object { [IO.Path]::GetFileName($_) })

    # B3: the Projucer project must know every source file
    $jucerNames = @($manifest.JucerFiles | ForEach-Object { [IO.Path]::GetFileName($_) })
    foreach ($n in $names) {
        if ($jucerNames -notcontains $n) {
            $violations += "B3 the Projucer project lists every source file: Source/$n is not in UPICuitous.jucer"
        }
    }

    # B4: the plugin's two targets carry the same, complete source list
    $required = @($names | Where-Object { $_ -match $pluginSourcePattern })
    $plugin = $manifest.PluginTargets["UPICuitousPlugin"]
    $smoke  = $manifest.PluginTargets["UPICuitousPluginSmokeTest"]
    foreach ($n in $required) {
        if ($plugin -notcontains $n) {
            $violations += "B4 the plugin's source list is complete: Source/$n is not in the UPICuitousPlugin target"
        }
        if ($smoke -notcontains $n) {
            $violations += "B4 the plugin's source list is complete: Source/$n is not in the UPICuitousPluginSmokeTest target"
        }
    }
    foreach ($n in @($plugin | Where-Object { $smoke -notcontains $_ })) {
        $violations += "B4 the plugin's two targets agree: Source/$n is only in the UPICuitousPlugin target"
    }
    foreach ($n in @($smoke | Where-Object { $plugin -notcontains $_ })) {
        $violations += "B4 the plugin's two targets agree: Source/$n is only in the UPICuitousPluginSmokeTest target"
    }

    # B5: the generated Visual Studio project must know every source file
    if ($manifest.VisualStudio.Count -gt 0) {
        foreach ($n in $names) {
            if ($manifest.VisualStudio -notcontains $n) {
                $violations += "B5 the generated Visual Studio project lists every source file: Source/$n is not in the project"
            }
        }
    }

    # B6: the Android build must compile every source file. The list it uses
    # is the generated file's list after the sync with the .jucer, because
    # the committed snapshot of a generated file is allowed to lag - the
    # build never uses a lagging list.
    if ($manifest.AndroidPresent) {
        if (-not $manifest.AndroidReadable) {
            $violations += "B6 the Android build compiles every source file: the generated CMakeLists has no add_library block, so its source list cannot be read"
        }
        foreach ($n in $names) {
            if ($manifest.AndroidSources -notcontains $n) {
                $violations += "B6 the Android build compiles every source file: Source/$n is not in the Android build"
            }
        }
        foreach ($n in @($manifest.AndroidSources | Where-Object { $names -notcontains $_ })) {
            $violations += "B6 the Android build compiles every source file: the Android build lists Source/$n, which is not on disk"
        }
    }
    return $violations
}

function Find-SurfaceRoleViolations([hashtable] $contents) {
    # B8: the two surfaces read the shared token set. Every role each
    # surface needs is declared in the shared table, and the surface names
    # it from there; the caption-tooltip rule is the same one the shell
    # runs.
    $violations = @()
    $metrics = $contents["Source/UiMetrics.h"]
    if ($metrics -eq $null) {
        $violations += "B8 the shared token set: Source/UiMetrics.h is not in the tree"
        return $violations
    }

    foreach ($surface in $surfaceRoleRule.Surfaces) {
        $text = $contents[$surface.File]
        if ($text -eq $null) {
            $violations += "B8 the shared token set: $($surface.File) is not in the tree"
            continue
        }
        foreach ($role in $surface.Roles) {
            if ($metrics -notmatch ("constexpr\s+int\s+" + [regex]::Escape($role) + "\s*=")) {
                $violations += "B8 the shared token set: the role '$role' is not declared in Source/UiMetrics.h"
            }
            if ($text -notmatch ("\b" + [regex]::Escape($role) + "\b")) {
                $violations += "B8 the shared token set: $($surface.File) does not name the role '$role'"
            }
        }
        if ($text -notmatch "UpicCaptionTooltips\.h") {
            $violations += "B8 the shared token set: $($surface.File) does not run the shared caption-tooltip rule"
        }
    }
    return $violations
}

function Find-TestHookCallViolations([hashtable] $contents, [string[]] $allowed) {
    # B7: production behaviour must not reach a test hook. A call is a member
    # access by a receiver ('.' or '->') to a name ending in ForTest; a
    # definition (Class::name) and an inline declaration are not calls. The
    # offscreen screenshot harness in Main.cpp is the one sanctioned entry
    # point: it is documentation tooling, and the doors it uses are the only
    # public way to load a piece and move the playhead off the message loop.
    $violations = @()
    $rx = [regex] '(?:\.|->)\s*(\w+ForTest)\s*\('
    foreach ($rel in ($contents.Keys | Sort-Object)) {
        if ($allowed -contains $rel) { continue }
        $lineNo = 0
        foreach ($line in ($contents[$rel] -split "`n")) {
            $lineNo++
            # a hook named in a line comment is not a call; block comments and
            # string literals are left alone (the rule is about the code)
            $code = ($line -split '//', 2)[0]
            $m = $rx.Match($code)
            if ($m.Success) {
                $violations += "B7 no production translation unit calls a *ForTest accessor: $rel($lineNo) calls $($m.Groups[1].Value)()"
            }
        }
    }
    return $violations
}

# -------------------------------------------------------------- self-test ---
# The checker's own contract: every rule must fire on a tree that breaks it,
# and must stay quiet on a tree that does not. The gate runs these before it
# trusts the checker.

function Invoke-SelfTest {
    $results = @()

    $rule = @{
        Name           = "the test rule"
        ForbidJuce     = $true
        AllowedProject = @("LayoutRect.h", "CardLayoutEngine.h")
    }

    $clean = @{ "Source/TestEngine.h" = "#pragma once`n#include `"LayoutRect.h`"`n#include <vector>`n" }
    $v = @(Find-IncludeViolations @("Source/TestEngine.h") $clean $rule)
    $results += @{ Name = "a clean engine file has no violation"; Ok = ($v.Count -eq 0) }

    $juce = @{ "Source/TestEngine.h" = "#include <JuceHeader.h>`n" }
    $v = @(Find-IncludeViolations @("Source/TestEngine.h") $juce $rule)
    $results += @{ Name = "the JUCE umbrella header is a violation"; Ok = ($v.Count -eq 1) }

    $juceQuoted = @{ "Source/TestEngine.h" = "#include `"JuceHeader.h`"`n" }
    $v = @(Find-IncludeViolations @("Source/TestEngine.h") $juceQuoted $rule)
    $results += @{ Name = "the JUCE umbrella header is a violation when quoted"; Ok = ($v.Count -eq 1) }

    $module = @{ "Source/TestEngine.h" = "#include <juce_gui_basics/juce_Button.h>`n" }
    $v = @(Find-IncludeViolations @("Source/TestEngine.h") $module $rule)
    $results += @{ Name = "a JUCE module header is a violation"; Ok = ($v.Count -eq 1) }

    $shell = @{ "Source/TestEngine.h" = "#include `"MainComponent.h`"`n" }
    $v = @(Find-IncludeViolations @("Source/TestEngine.h") $shell $rule)
    $results += @{ Name = "a shell header is outside the boundary"; Ok = ($v.Count -eq 1) }

    $sibling = @{ "Source/TestEngine.h" = "#include `"CardLayoutEngine.h`"`n" }
    $v = @(Find-IncludeViolations @("Source/TestEngine.h") $sibling $rule)
    $results += @{ Name = "a header inside the boundary is allowed"; Ok = ($v.Count -eq 0) }

    $standard = @{ "Source/TestEngine.h" = "#include <cmath>`n#include <algorithm>`n" }
    $v = @(Find-IncludeViolations @("Source/TestEngine.h") $standard $rule)
    $results += @{ Name = "the standard library is allowed"; Ok = ($v.Count -eq 0) }

    # a group that may include no project header at all
    $leafRule = @{
        Name           = "the leaf rule"
        ForbidJuce     = $true
        AllowedProject = @()
    }
    $leaf = @{ "Source/TestLeaf.h" = "#include `"Arc.h`"`n" }
    $v = @(Find-IncludeViolations @("Source/TestLeaf.h") $leaf $leafRule)
    $results += @{ Name = "a group that allows no project header forbids them all"; Ok = ($v.Count -eq 1) }

    $leaf = @{ "Source/TestLeaf.h" = "#include <cstdint>`n#include <string>`n" }
    $v = @(Find-IncludeViolations @("Source/TestLeaf.h") $leaf $leafRule)
    $results += @{ Name = "a group that allows no project header may use the standard library"; Ok = ($v.Count -eq 0) }

    $v = @(Find-IncludeViolations @("Source/TestEngine.h") @{} $rule)
    $results += @{ Name = "a rule file that is not in the tree is a violation"; Ok = ($v.Count -eq 1) }

    # the manifest rules
    $manifest = @{
        SourceCpp      = @("Source/MainComponent.cpp", "Source/CardLayoutEngine.cpp")
        JucerFiles     = @("Source/MainComponent.cpp", "Source/CardLayoutEngine.cpp")
        PluginTargets  = @{
            "UPICuitousPlugin"          = @("MainComponent.cpp", "CardLayoutEngine.cpp")
            "UPICuitousPluginSmokeTest" = @("MainComponent.cpp", "CardLayoutEngine.cpp")
        }
        VisualStudio   = @("MainComponent.cpp", "CardLayoutEngine.cpp")
        AndroidPresent = $true
        AndroidReadable = $true
        AndroidSources = @("MainComponent.cpp", "CardLayoutEngine.cpp")
    }
    $v = @(Find-ManifestViolations $manifest)
    $results += @{ Name = "a complete manifest has no violation"; Ok = ($v.Count -eq 0) }

    $broken = $manifest.Clone()
    $broken.JucerFiles = @("Source/MainComponent.cpp")
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a source file missing from the .jucer is a violation"
                   Ok = (($v -join " | ") -match "not in UPICuitous\.jucer") }

    $broken = $manifest.Clone()
    $broken.PluginTargets = @{
        "UPICuitousPlugin"          = @("MainComponent.cpp")
        "UPICuitousPluginSmokeTest" = @("MainComponent.cpp", "CardLayoutEngine.cpp")
    }
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a source file missing from the plugin is a violation"
                   Ok = (($v -join " | ") -match "not in the UPICuitousPlugin target") }
    $results += @{ Name = "the plugin's two targets drifting apart is a violation"
                   Ok = (($v -join " | ") -match "only in the UPICuitousPluginSmokeTest target") }

    $broken = $manifest.Clone()
    $broken.VisualStudio = @("MainComponent.cpp")
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a source file missing from the Visual Studio project is a violation"
                   Ok = (($v -join " | ") -match "not in the project") }

    $broken = $manifest.Clone()
    $broken.VisualStudio = @()
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a tree without a generated Visual Studio project is skipped"
                   Ok = ($v.Count -eq 0) }

    # the Android rules: the list the build uses has to be the whole tree
    $broken = $manifest.Clone()
    $broken.AndroidSources = @("MainComponent.cpp")
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a source file missing from the Android build is a violation"
                   Ok = (($v -join " | ") -match "not in the Android build") }

    $broken = $manifest.Clone()
    $broken.AndroidSources = @("MainComponent.cpp", "CardLayoutEngine.cpp", "Ghost.cpp")
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a source file in the Android build that is not on disk is a violation"
                   Ok = (($v -join " | ") -match "which is not on disk") }

    $broken = $manifest.Clone()
    $broken.AndroidReadable = $false
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a generated Android CMake without a source list is a violation"
                   Ok = (($v -join " | ") -match "no add_library block") }

    $broken = $manifest.Clone()
    $broken.AndroidPresent = $false
    $v = @(Find-ManifestViolations $broken)
    $results += @{ Name = "a tree without a generated Android project is skipped"
                   Ok = ($v.Count -eq 0) }

    # the manifest readers: the check has to read the real manifests, not
    # just the rule engine
    $jucerText = @'
<JUCERPROJECT name="UPICuitous">
  <SOURCES>
    <GROUP>
      <FILE id="a1" name="MainComponent.cpp" file="Source/MainComponent.cpp"/>
      <FILE id="a2" name="CardLayoutEngine.h" file="Source/CardLayoutEngine.h"/>
      <FILE id="a3" name="JUCE.cpp" file="JUCE/juce_core.cpp"/>
    </GROUP>
  </SOURCES>
</JUCERPROJECT>
'@
    $v = @(Get-JucerSourceFilesFromText $jucerText)
    $results += @{ Name = "the .jucer reader finds the Source entries only"
                   Ok = ($v.Count -eq 2 -and $v -contains "Source/MainComponent.cpp") }

    # the Android reader and the sync: a generated file with a stale list
    $androidText = @'
add_library( ${BINARY_NAME}

    SHARED

    "../../../Source/Old.cpp"
    "../../../Source/Old.h"
    "../../../JUCE/modules/juce_core/juce_core.cpp"
)

set_source_files_properties(
    "../../../Source/Old.h"
    "../../../JUCE/modules/juce_core/juce_core.h"
    PROPERTIES HEADER_FILE_ONLY TRUE)
'@
    $entries = @(Get-UpicJucerSourceEntries $jucerText)
    $synced = Sync-UpicAndroidSourceList $androidText $entries
    $v = @(Get-UpicAndroidSourceEntries $synced)
    $results += @{ Name = "the Android reader finds the app's compile units"
                   Ok = ($v.Count -eq 2 -and $v -contains "MainComponent.cpp" -and $v -notcontains "Old.cpp") }
    $h = @(Get-UpicAndroidHeaderEntries $synced)
    $results += @{ Name = "the Android reader finds the files that are not compiled"
                   Ok = ($h.Count -eq 1 -and $h -contains "CardLayoutEngine.h") }
    $results += @{ Name = "the sync leaves the JUCE entries alone"
                   Ok = (($synced -match 'JUCE/modules/juce_core/juce_core\.cpp') -and
                         ($synced -match 'JUCE/modules/juce_core/juce_core\.h')) }
    $results += @{ Name = "the sync is idempotent"
                   Ok = ((Sync-UpicAndroidSourceList $synced $entries) -eq $synced) }

    # a file in a subdirectory (Source/SelfTests) keeps its path in the list
    $jucerSub = @'
<JUCERPROJECT name="UPICuitous">
  <SOURCES>
    <GROUP>
      <FILE id="a1" name="SelfTest.cpp" compile="1" resource="0" file="Source/SelfTests/SelfTest.cpp"/>
      <FILE id="a2" name="UpicModel.h" compile="0" resource="0" file="Source/UpicModel.h"/>
    </GROUP>
  </SOURCES>
</JUCERPROJECT>
'@
    $subEntries = @(Get-UpicJucerSourceEntries $jucerSub)
    $subSynced = Sync-UpicAndroidSourceList $androidText $subEntries
    $results += @{ Name = "the Android source list keeps a subdirectory path"
                   Ok = ($subSynced -match '"\.\./\.\./\.\./Source/SelfTests/SelfTest\.cpp"') }
    $v = @(Get-UpicAndroidSourceEntries $subSynced | Where-Object { $_ -like '*.cpp' })
    $results += @{ Name = "the Android reader returns the subdirectory path"
                   Ok = ($v.Count -eq 1 -and $v -contains "SelfTests/SelfTest.cpp") }

    $cmakeText = @'
target_sources(UPICuitousPlugin PRIVATE
    PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponent.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/CardLayoutEngine.cpp)

target_sources(UPICuitousPluginSmokeTest PRIVATE
    PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponent.cpp)
'@
    $v = @(Get-CMakeTargetSourcesFromText $cmakeText "UPICuitousPlugin")
    $results += @{ Name = "the CMake reader finds a target's source list across the lines"
                   Ok = ($v.Count -eq 2 -and $v -contains "CardLayoutEngine.cpp") }
    $v = @(Get-CMakeTargetSourcesFromText $cmakeText "UPICuitousPluginSmokeTest")
    $results += @{ Name = "the CMake reader tells the two targets apart"
                   Ok = ($v.Count -eq 1 -and $v -contains "MainComponent.cpp") }

    $vcxText = @'
  <ItemGroup>
    <ClCompile Include="..\..\Source\MainComponent.cpp" />
    <ClCompile Include="..\..\Source\CardLayoutEngine.cpp" />
  </ItemGroup>
'@
    $v = @(Get-VisualStudioSourceFilesFromText $vcxText)
    $results += @{ Name = "the Visual Studio reader finds the Source entries"
                   Ok = ($v.Count -eq 2 -and $v -contains "MainComponent.cpp") }

    $vcxSub = @'
  <ItemGroup>
    <ClCompile Include="..\..\Source\SelfTests\SelfTest.cpp" />
  </ItemGroup>
'@
    $v = @(Get-VisualStudioSourceFilesFromText $vcxSub)
    $results += @{ Name = "the Visual Studio reader finds a file in a subdirectory"
                   Ok = ($v.Count -eq 1 -and $v -contains "SelfTest.cpp") }

    # B7: production behaviour must not reach a test hook
    $hookClean = @{ "Source/Engine.cpp" = "void run() { mc.go(); }`n" }
    $v = @(Find-TestHookCallViolations $hookClean @())
    $results += @{ Name = "a production file with no hook call has no violation"
                   Ok = ($v.Count -eq 0) }

    $hookArrow = @{ "Source/Engine.cpp" = "mc->loadForTest (url);`n" }
    $v = @(Find-TestHookCallViolations $hookArrow @())
    $results += @{ Name = "a production file that calls a hook through -> is a violation"
                   Ok = ($v.Count -eq 1) }

    $hookMember = @{ "Source/Engine.cpp" = "if (mc.goForTest()) return;`n" }
    $v = @(Find-TestHookCallViolations $hookMember @())
    $results += @{ Name = "a production file that calls a hook through . is a violation"
                   Ok = ($v.Count -eq 1) }

    $hookAllowed = @{ "Source/Main.cpp" = "mc->loadForTest (url);`n" }
    $v = @(Find-TestHookCallViolations $hookAllowed @("Source/Main.cpp"))
    $results += @{ Name = "the sanctioned harness file may call a hook"
                   Ok = ($v.Count -eq 0) }

    $hookDef = @{ "Source/Engine.cpp" = "void Engine::runForTest (int x) { }`n" }
    $v = @(Find-TestHookCallViolations $hookDef @())
    $results += @{ Name = "a hook definition is not a call"
                   Ok = ($v.Count -eq 0) }

    $hookComment = @{ "Source/Engine.cpp" = "// mc->loadForTest (url) is called by the suite`n" }
    $v = @(Find-TestHookCallViolations $hookComment @())
    $results += @{ Name = "a hook named in a comment is not a call"
                   Ok = ($v.Count -eq 0) }

    # B8: the shared token set. The surfaces name the roles the shared
    # table declares, and they run the same caption-tooltip rule.
    $allRoles = @()
    foreach ($s in $surfaceRoleRule.Surfaces) { $allRoles += $s.Roles }

    $metricsText = ($allRoles | ForEach-Object { "constexpr int $_ = 1;" }) -join "`n"
    $surfaceText = (($allRoles -join "`n") + "`n#include `"UpicCaptionTooltips.h`"")

    $clean = @{ "Source/UiMetrics.h" = $metricsText }
    foreach ($s in $surfaceRoleRule.Surfaces) { $clean[$s.File] = $surfaceText }
    $v = @(Find-SurfaceRoleViolations $clean)
    $results += @{ Name = "a surface that names the shared roles has no violation"
                   Ok = ($v.Count -eq 0) }

    $broken = $clean.Clone()
    $broken[$surfaceRoleRule.Surfaces[0].File] = "int ownNumber = 24;"
    $v = @(Find-SurfaceRoleViolations $broken)
    $results += @{ Name = "a surface that keeps its own numbers is a violation"
                   Ok = (($v -join " | ") -match "does not name the role") }

    $broken = $clean.Clone()
    $broken["Source/UiMetrics.h"] = "constexpr int nothing = 1;"
    $v = @(Find-SurfaceRoleViolations $broken)
    $results += @{ Name = "a role the shared table does not declare is a violation"
                   Ok = (($v -join " | ") -match "is not declared in Source/UiMetrics.h") }

    $broken = $clean.Clone()
    $broken[$surfaceRoleRule.Surfaces[1].File] = ($allRoles -join "`n")
    $v = @(Find-SurfaceRoleViolations $broken)
    $results += @{ Name = "a surface that does not run the shared caption rule is a violation"
                   Ok = (($v -join " | ") -match "does not run the shared caption-tooltip rule") }

    $failed = 0
    foreach ($r in $results) {
        if ($r.Ok) { if (-not $Quiet) { Write-Host "PASS  $($r.Name)" } }
        else { Write-Host "FAIL  $($r.Name)" -ForegroundColor Red; $failed++ }
    }
    Write-Host ""
    if ($failed -eq 0) {
        Write-Host "boundary check self-test: $($results.Count)/$($results.Count)" -ForegroundColor Green
    }
    else {
        Write-Host "boundary check self-test: $failed of $($results.Count) failed" -ForegroundColor Red
    }
    return $failed
}

# The checker tests itself first: a rule that cannot be shown to fire is not
# a rule the gate can rely on.
$selfTestFailures = Invoke-SelfTest
if ($SelfTest) { exit $selfTestFailures }

$manifest = Get-TreeManifest $root
$violations = @()
foreach ($g in $juceFreeGroups) {
    $contents = @{}
    foreach ($rel in $g.Files) {
        $p = Join-Path $root ($rel -replace '/', '\')
        if (Test-Path $p) {
            $contents[$rel] = [IO.File]::ReadAllText($p, [Text.Encoding]::UTF8)
        }
    }
    $rule = @{
        Name           = $g.Message
        ForbidJuce     = $true
        AllowedProject = $g.Allowed
    }
    $violations += Find-IncludeViolations $g.Files $contents $rule
}
$violations += Find-ManifestViolations $manifest

# B7: no production translation unit calls a *ForTest accessor. The only
# allowed caller is the offscreen screenshot harness in Main.cpp.
$productionCpp = @{}
foreach ($rel in $manifest.SourceCpp) {
    if ($rel -like "Source/SelfTests/*") { continue }
    $p = Join-Path $root ($rel -replace '/', '\')
    if (Test-Path $p) {
        $productionCpp[$rel] = [IO.File]::ReadAllText($p, [Text.Encoding]::UTF8)
    }
}
$violations += Find-TestHookCallViolations $productionCpp @("Source/Main.cpp")

# B8: the two surfaces read the shared token set. The workbench and the
# composition laboratory name the roles the shared table declares, and they
# run the same caption-tooltip rule the shell runs.
$surfaceFiles = @("Source/UiMetrics.h")
foreach ($s in $surfaceRoleRule.Surfaces) { $surfaceFiles += $s.File }
$surfaceContents = @{}
foreach ($rel in $surfaceFiles) {
    $p = Join-Path $root ($rel -replace '/', '\')
    if (Test-Path $p) {
        $surfaceContents[$rel] = [IO.File]::ReadAllText($p, [Text.Encoding]::UTF8)
    }
}
$violations += Find-SurfaceRoleViolations $surfaceContents

if ($violations.Count -gt 0) {
    Write-Host "dependency-boundary violations:" -ForegroundColor Red
    foreach ($v in $violations) { Write-Host "  $v" -ForegroundColor Red }
    exit 1
}

# The rules the checker reports, in the order the report lists them. The
# summary counts the rules it actually reported, so a rule that is added
# cannot be left out of the count.
$ruleLines = @()
foreach ($g in $juceFreeGroups) {
    $n = $g.Files.Count
    $word = if ($n -eq 1) { "file" } else { "files" }
    $ruleLines += , @{ Ids = @("B1", "B2")
                       Text = "B1/B2 $($g.Name) ($n $word): no JUCE header, no header outside the group" }
}
$ruleLines += , @{ Ids = @("B3")
                   Text = "B3 the Projucer project lists all $($manifest.SourceCpp.Count) source files" }
$ruleLines += , @{ Ids = @("B4")
                   Text = "B4 the plugin's two targets carry the same $($manifest.PluginTargets['UPICuitousPlugin'].Count) source files" }
if ($manifest.VisualStudio.Count -gt 0) {
    $ruleLines += , @{ Ids = @("B5")
                       Text = "B5 the generated Visual Studio project lists all $($manifest.SourceCpp.Count) source files" }
}
else {
    $ruleLines += , @{ Ids = @("B5")
                       Text = "B5 the generated Visual Studio project: not generated here (skipped)" }
}
if ($manifest.AndroidPresent) {
    $ruleLines += , @{ Ids = @("B6")
                       Text = "B6 the Android build compiles all $($manifest.AndroidSources.Count) source files" }
}
else {
    $ruleLines += , @{ Ids = @("B6")
                       Text = "B6 the generated Android project: not here (skipped)" }
}
$ruleLines += , @{ Ids = @("B7")
                   Text = "B7 no production translation unit calls a *ForTest accessor (the screenshot harness in Main.cpp is the one entry point)" }
$ruleLines += , @{ Ids = @("B8")
                   Text = "B8 the two surfaces read the shared token set (the workbench and the composition laboratory name the shared roles)" }

foreach ($r in $ruleLines) { Write-Host "    $($r.Text)" }

$ruleCount = @($ruleLines | ForEach-Object { $_.Ids } | Sort-Object -Unique).Count
$summaryText = "$ruleCount rules, $($violations.Count) violations"
Write-Host "    dependency boundaries: $summaryText" -ForegroundColor Green
if ($Summary) { Write-Output $summaryText }
exit 0
