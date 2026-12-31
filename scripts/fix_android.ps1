<#
    Keep the Android project in sync with the .jucer.

    Almost everything the Android build needs is now an exporter setting in
    UPICuitous.jucer, so a Projucer resave reproduces it:

        androidMinimumSDK="24"      -> minSdkVersion
        androidTargetSDK="35"       -> compileSdk + targetSdkVersion
        androidPluginVersion="8.10.0" -> the Android Gradle plugin
        gradleVersion="8.11.1"      -> the gradle wrapper
        androidKeyStore*            -> the debug keystore (signingConfig)
        the project version         -> the manifest's versionName

    TWO things cannot be expressed: Projucer hardcodes the NDK version
    ("26.2.11394342") and writes paths into JuceLibraryCode/ (a generated
    tree that is not committed). This repo builds with NDK 28.1.13356709 and
    fetches JUCE/ at the repo root instead, so after a resave both have to be
    put back. That is what this script does - and then it verifies every value
    against the .jucer, so a drift is reported instead of silently breaking
    the APK build.

    A THIRD thing is a snapshot: the generated CMakeLists carries the
    project's file list from the day the Projucer wrote it. The snapshot goes
    stale as soon as a file is added to Source/, and a stale snapshot is a
    broken build - the Android link then misses every symbol the new file
    defines (that is what broke the Android job on 2026-11-26: the list held
    27 of the repository's 90 .cpp files). The list is therefore rebuilt from
    the .jucer, which is the source of truth (scripts/android_sources.ps1
    knows how), and -SyncSources does that and nothing else - the CI runs it
    before the Android build, so the build always compiles every source file
    the project has.

    Usage:
        .\scripts\fix_android.ps1            # fix the NDK line + the source list + verify
        .\scripts\fix_android.ps1 -Verify    # only verify, change nothing
        .\scripts\fix_android.ps1 -SyncSources  # only rebuild the source list
#>
[CmdletBinding()]
param(
    [switch] $Verify,
    [switch] $SyncSources,
    [string] $NdkVersion = "28.1.13356709"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$jucer = Join-Path $root "UPICuitous.jucer"
$android = Join-Path $root "Builds\Android"
$appGradle = Join-Path $android "app\build.gradle"
$rootGradle = Join-Path $android "build.gradle"
$wrapper = Join-Path $android "gradle\wrapper\gradle-wrapper.properties"
$manifest = Join-Path $android "app\src\main\AndroidManifest.xml"
$appCMake = Join-Path $android "app\CMakeLists.txt"

# the source list: the .jucer is the source of truth, the generated file
# carries a snapshot of it
. (Join-Path $PSScriptRoot "android_sources.ps1")

if (-not (Test-Path $jucer)) { throw "UPICuitous.jucer not found" }
if (-not (Test-Path $appGradle)) { throw "Builds/Android/app/build.gradle not found" }

# ---------------------------------------------------------------- the .jucer
[xml]$jx = Get-Content $jucer -Raw
$exporter = $jx.JUCERPROJECT.EXPORTFORMATS.ANDROIDSTUDIO
if ($null -eq $exporter) { throw "the .jucer has no ANDROIDSTUDIO exporter" }

$want = @{
    "androidMinimumSDK"    = [string] $exporter.androidMinimumSDK
    "androidTargetSDK"     = [string] $exporter.androidTargetSDK
    "androidVersionCode"   = [string] $exporter.androidVersionCode
    # NB: the Android Gradle plugin version is stored under the legacy id
    # "gradleWrapperVersion" in the .jucer (Projucer's Ids::androidPluginVersion
    # has that string value - see jucer_PresetIDs.h). The gradle *wrapper*
    # version is "gradleVersion".
    "gradleWrapperVersion"  = [string] $exporter.gradleWrapperVersion
    "gradleVersion"        = [string] $exporter.gradleVersion
}
$projectVersion = [string] $jx.JUCERPROJECT.version

# the project's Source/ files, in the order the Projucer lists them
$jucerEntries = @(Get-UpicJucerSourceEntries ([IO.File]::ReadAllText($jucer, [Text.Encoding]::UTF8)))

$problems = @()

function Get-Setting([string] $text, [string] $pattern, [string] $name) {
    $m = [regex]::Match($text, $pattern)
    if (-not $m.Success) {
        $script:problems += "$name not found in the file"
        return $null
    }
    return $m.Groups[1].Value.Trim()
}

# ------------------------------------------------------- the source list ---
# The generated CMakeLists carries the project's file list from the day the
# Projucer wrote it. The snapshot goes stale as soon as a file is added to
# Source/, and a stale snapshot is a broken build: the Android link misses
# every symbol the new file defines (KI-014 - the list held 27 of the 90
# .cpp files for four days, and 25 CI runs were red).
#
# So the list is rebuilt from the .jucer, which is the source of truth. The
# -SyncSources switch does exactly that and nothing else: the CI runs it
# before the Android build, so the build always compiles every source file
# the project has - whatever the snapshot in the repository says.
if ($SyncSources) {
    if (-not (Test-Path $appCMake)) { throw "Builds/Android/app/CMakeLists.txt not found" }
    $text = [IO.File]::ReadAllText($appCMake, [Text.Encoding]::UTF8)
    $synced = Sync-UpicAndroidSourceList $text $jucerEntries
    if ($synced -ne $text) {
        [IO.File]::WriteAllText($appCMake, $synced, (New-Object System.Text.UTF8Encoding($false)))
        $written = @(Get-UpicAndroidSourceEntries $synced)
        $cpp = @($written | Where-Object { $_ -like '*.cpp' }).Count
        Write-Host "  the Android source list now has $($written.Count) files ($cpp of them .cpp) - the .jucer's list" -ForegroundColor Cyan
    }
    else {
        Write-Host "  the Android source list is already the .jucer's list" -ForegroundColor Cyan
    }
    exit 0
}

# ------------------------------------------- the generated CMakeLists
# Projucer writes module paths and the umbrella header into JuceLibraryCode/,
# which is not committed. Point them at the fetched JUCE/ tree and create the
# two generated pieces in the CMake build directory instead.
function Repair-AndroidCmake([string] $text) {
    $prelude = @'
# UPICuitous: this file is Projucer-generated and normally points at
# JuceLibraryCode/. That generated tree is not committed; the Android build
# fetches JUCE/ at the repo root instead. Create the small unity wrappers and
# the umbrella header in the build tree so no generated JUCE copy is needed.
set(UPIC_JUCE_WRAPPER_DIR "${CMAKE_CURRENT_BINARY_DIR}/juce_wrappers")
file(MAKE_DIRECTORY "${UPIC_JUCE_WRAPPER_DIR}")
function(upic_juce_wrapper name source)
    file(WRITE "${UPIC_JUCE_WRAPPER_DIR}/${name}" "#include <${source}>\n")
endfunction()
upic_juce_wrapper(include_juce_audio_basics.cpp juce_audio_basics/juce_audio_basics.cpp)
upic_juce_wrapper(include_juce_audio_devices.cpp juce_audio_devices/juce_audio_devices.cpp)
upic_juce_wrapper(include_juce_audio_formats.cpp juce_audio_formats/juce_audio_formats.cpp)
upic_juce_wrapper(include_juce_audio_processors.cpp juce_audio_processors/juce_audio_processors.cpp)
upic_juce_wrapper(include_juce_audio_processors_headless.cpp juce_audio_processors_headless/juce_audio_processors_headless.cpp)
upic_juce_wrapper(include_juce_audio_processors_headless_ara.cpp juce_audio_processors_headless/juce_audio_processors_headless_ara.cpp)
upic_juce_wrapper(include_juce_audio_processors_headless_lv2_libs.cpp juce_audio_processors_headless/juce_audio_processors_headless_lv2_libs.cpp)
upic_juce_wrapper(include_juce_audio_utils.cpp juce_audio_utils/juce_audio_utils.cpp)
upic_juce_wrapper(include_juce_core.cpp juce_core/juce_core.cpp)
upic_juce_wrapper(include_juce_core_CompilationTime.cpp juce_core/juce_core_CompilationTime.cpp)
upic_juce_wrapper(include_juce_data_structures.cpp juce_data_structures/juce_data_structures.cpp)
upic_juce_wrapper(include_juce_dsp.cpp juce_dsp/juce_dsp.cpp)
upic_juce_wrapper(include_juce_events.cpp juce_events/juce_events.cpp)
upic_juce_wrapper(include_juce_graphics.cpp juce_graphics/juce_graphics.cpp)
upic_juce_wrapper(include_juce_graphics_Harfbuzz.cpp juce_graphics/juce_graphics_Harfbuzz.cpp)
upic_juce_wrapper(include_juce_graphics_Sheenbidi.c juce_graphics/juce_graphics_Sheenbidi.c)
upic_juce_wrapper(include_juce_gui_basics.cpp juce_gui_basics/juce_gui_basics.cpp)
upic_juce_wrapper(include_juce_gui_basics_2.cpp juce_gui_basics/juce_gui_basics_2.cpp)
upic_juce_wrapper(include_juce_gui_basics_3.cpp juce_gui_basics/juce_gui_basics_3.cpp)
upic_juce_wrapper(include_juce_gui_basics_4.cpp juce_gui_basics/juce_gui_basics_4.cpp)
upic_juce_wrapper(include_juce_gui_basics_5.cpp juce_gui_basics/juce_gui_basics_5.cpp)
upic_juce_wrapper(include_juce_gui_extra.cpp juce_gui_extra/juce_gui_extra.cpp)
upic_juce_wrapper(include_juce_osc.cpp juce_osc/juce_osc.cpp)

set(UPIC_JUCE_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/juce_include")
file(MAKE_DIRECTORY "${UPIC_JUCE_INCLUDE_DIR}")
file(WRITE "${UPIC_JUCE_INCLUDE_DIR}/JuceHeader.h" [=[
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_osc/juce_osc.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_events/juce_events.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_dsp/juce_dsp.h>
#if ! DONT_SET_USING_JUCE_NAMESPACE
using namespace juce;
#endif
]=])
'@

    if ($text -notmatch 'UPIC_JUCE_WRAPPER_DIR') {
        $needle = 'project(juce_jni_project)'
        $lineEnd = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
        $text = $text.Replace($needle, $needle + $lineEnd + $lineEnd + $prelude)
    }

    # The osc module is not in the Projucer module list by default, so it is
    # added here. Both replacements are guarded: the script must be safe to
    # run twice (a second run must not stack a second copy of the define).
    if ($text -notmatch 'JUCE_MODULE_AVAILABLE_juce_osc=1') {
        $text = $text.Replace('JUCE_MODULE_AVAILABLE_juce_gui_extra=1]]', 'JUCE_MODULE_AVAILABLE_juce_gui_extra=1]] [[-DJUCE_MODULE_AVAILABLE_juce_osc=1]]')
    }
    if ($text -notmatch 'include_juce_osc\.cpp"') {
        $text = $text.Replace('"${UPIC_JUCE_WRAPPER_DIR}/include_juce_gui_extra.cpp"', '"${UPIC_JUCE_WRAPPER_DIR}/include_juce_gui_extra.cpp" "${UPIC_JUCE_WRAPPER_DIR}/include_juce_osc.cpp"')
    }
    # JUCE 8.0.16 moved the ARA / LV2 helpers into juce_audio_processors_headless
    # (the module juce_audio_processors now depends on). The generated file
    # still points at the old paths, so the names are corrected here.
    $text = $text.Replace('include_juce_audio_processors_ara.cpp', 'include_juce_audio_processors_headless_ara.cpp')
    $text = $text.Replace('include_juce_audio_processors_lv2_libs.cpp', 'include_juce_audio_processors_headless_lv2_libs.cpp')
    $text = $text.Replace('juce_audio_processors/juce_audio_processors_ara.cpp', 'juce_audio_processors_headless/juce_audio_processors_headless_ara.cpp')
    $text = $text.Replace('juce_audio_processors/juce_audio_processors_lv2_libs.cpp', 'juce_audio_processors_headless/juce_audio_processors_headless_lv2_libs.cpp')
    # The module sources: the generated file lists every file of every module
    # with the JuceLibraryCode/ prefix. They all point at the fetched JUCE/
    # tree instead, so the prefix is rewritten (the prefix can end in
    # /modules or continue into a module subfolder - both are covered).
    $text = $text.Replace('../../../JuceLibraryCode/modules/', '../../../JUCE/modules/')
    $text = $text.Replace('"../../../JuceLibraryCode/modules"', '"../../../JUCE/modules"')
    $text = $text.Replace('"../../../JuceLibraryCode"', '"${UPIC_JUCE_INCLUDE_DIR}"')
    $text = [regex]::Replace($text,
        '"\.\./\.\./\.\./JuceLibraryCode/(include_juce_[^"]+)"',
        '"$${UPIC_JUCE_WRAPPER_DIR}/$1"')
    $text = $text.Replace('"../../../JuceLibraryCode/JuceHeader.h"',
                          '"${UPIC_JUCE_INCLUDE_DIR}/JuceHeader.h"')
    return $text
}

# --------------------------------------------- the NDK (Projucer hardcodes it)
$appText = [IO.File]::ReadAllText($appGradle, [Text.Encoding]::UTF8)
$ndkLine = 'def ndkVersionString = "{0}"' -f $NdkVersion
if (-not $Verify) {
    $patched = [regex]::Replace($appText, 'def ndkVersionString = "[^"]+"', $ndkLine)
    if ($patched -ne $appText) {
        [IO.File]::WriteAllText($appGradle, $patched, (New-Object System.Text.UTF8Encoding($false)))
        Write-Host "  NDK version set to $NdkVersion" -ForegroundColor Cyan
    }
    $appText = $patched
}

# ------------------------------- the release signing (Projucer writes the debug key)
# SECURITY (S-02): Projucer always signs the release build type with the
# PUBLIC debug keystore. That can ship a debug-signed release APK, and anyone
# can sign an APK with the same package name and a higher version code - so a
# user of a debug-signed build would accept a malicious "update".
#
# The script therefore owns the release signing completely: it reads the
# keystore from keystore.properties (never committed) and FAILS CLOSED when
# that file is missing. A Projucer resave rewrites build.gradle, so without
# this the release build would silently fall back to the debug key again.
if (-not $Verify) {
    # 1. the keystore.properties reader (after the namespace line)
    if ($appText -notmatch 'keystorePropertiesFile') {
        $reader = @"
    def keystoreProperties = new Properties()
    def keystorePropertiesFile = file("keystore.properties")
    if (keystorePropertiesFile.exists()) {
        keystoreProperties.load(new FileInputStream(keystorePropertiesFile))
    }

"@
        $patched = [regex]::Replace($appText, '(?m)^(\s*namespace\s*=?\s*"[^"]+"\s*)$', '$1' + "`n" + $reader.TrimEnd())
    }
    else {
        $patched = $appText
    }

    # 2. the releaseSigning config (inside signingConfigs, after juceSigning)
    if ($patched -notmatch 'releaseSigning') {
        # NB: the block is inserted with the file's own line endings, and the
        # pattern accepts both - a CRLF file used to be skipped silently, and
        # the release build type then named a signing config that did not
        # exist (the Android release build failed with "unknown property
        # releaseSigning").
        $nl = if ($patched.Contains("`r`n")) { "`r`n" } else { "`n" }
        $releaseConfig = @"

        if (keystorePropertiesFile.exists()) {
            releaseSigning {
                storeFile     file(keystoreProperties.getProperty("storeFile"))
                storePassword keystoreProperties.getProperty("storePassword")
                keyAlias      keystoreProperties.getProperty("keyAlias")
                keyPassword   keystoreProperties.getProperty("keyPassword")
            }
        }
"@
        $releaseConfig = $releaseConfig -replace "`r?`n", $nl
        $patched = [regex]::Replace($patched,
            '(?s)(signingConfigs\s*\{.*?juceSigning\s*\{.*?\r?\n        \}\r?\n)',
            '$1' + $releaseConfig, 1)
    }

    # 3. the release build type signs with releaseSigning - or fails the build
    $failClosed = @"
             // SECURITY (S-02): fail closed. The debug key is public, so a
             // release APK must never be signed with it. If the release
             // keystore is missing the build stops instead of shipping a
             // debug-signed APK that a third party could impersonate.
             if (!keystorePropertiesFile.exists()) {
                 throw new GradleException(
                     "keystore.properties is missing - refusing to build a release APK.\n" +
                     "Copy keystore.properties.template to keystore.properties and fill it in, " +
                     "or build the debug flavour instead (./gradlew.bat assembleDebug).")
             }
             signingConfig = signingConfigs.releaseSigning
"@
    $patched = [regex]::Replace($patched,
        '(?s)(release\s*\{.*?jniDebuggable\s*\(?\s*false\s*\)?\s*\r?\n)(\s*)(signingConfig\s*=?\s*signingConfigs\.\w+)',
        '$1' + $failClosed + '$2')

    if ($patched -ne $appText) {
        [IO.File]::WriteAllText($appGradle, $patched, (New-Object System.Text.UTF8Encoding($false)))
        Write-Host "  the release signing now fails closed (no debug-key fallback)" -ForegroundColor Cyan
    }
    $appText = $patched
}
$ndkFound = Get-Setting $appText 'def ndkVersionString = "([^"]+)"' "the NDK version"
if ($ndkFound -ne $NdkVersion) {
    $problems += "the NDK is '$ndkFound' but this repo builds with '$NdkVersion' (run this script without -Verify to fix it)"
}

# --------------------------------------------------------------- the checks
# The Gradle syntax changed over the Projucer versions: `compileSdk 35` in the
# old one, `compileSdk(35)` in the new one - both are accepted here.
$compileSdk = Get-Setting $appText 'compileSdk\s*\(?\s*(\d+)' "compileSdk"
if ($compileSdk -ne $want["androidTargetSDK"]) {
    $problems += "compileSdk is '$compileSdk', the .jucer says androidTargetSDK=$($want['androidTargetSDK'])"
}

$minSdk = Get-Setting $appText 'minSdkVersion\s*\(?\s*(\d+)' "minSdkVersion"
if ($minSdk -ne $want["androidMinimumSDK"]) {
    $problems += "minSdkVersion is '$minSdk', the .jucer says androidMinimumSDK=$($want['androidMinimumSDK'])"
}

$targetSdk = Get-Setting $appText 'targetSdkVersion\s*\(?\s*(\d+)' "targetSdkVersion"
if ($targetSdk -ne $want["androidTargetSDK"]) {
    $problems += "targetSdkVersion is '$targetSdk', the .jucer says androidTargetSDK=$($want['androidTargetSDK'])"
}

$rootText = [IO.File]::ReadAllText($rootGradle, [Text.Encoding]::UTF8)
$agp = Get-Setting $rootText "com\.android\.tools\.build:gradle:([0-9.]+)" "the Android Gradle plugin"
if ($agp -ne $want["gradleWrapperVersion"]) {
    $problems += "the Android Gradle plugin is '$agp', the .jucer says gradleWrapperVersion=$($want['gradleWrapperVersion'])"
}

$wrapperText = [IO.File]::ReadAllText($wrapper, [Text.Encoding]::UTF8)
$gradle = Get-Setting $wrapperText 'gradle-([0-9.]+)-all\.zip' "the gradle wrapper"
if ($gradle -ne $want["gradleVersion"]) {
    $problems += "the gradle wrapper is '$gradle', the .jucer says gradleVersion=$($want['gradleVersion'])"
}

# SECURITY (S-05): the Gradle distribution is verified against its SHA-256
# before it is unpacked and run. Projucer rewrites the wrapper properties
# on a resave and drops the checksum, so the script puts it back.
$gradleSha256 = "89d4e70e4e84e2d2dfbb63e4daa53e21b25017cc70c37e4eea31ee51fb15098a"
if (-not $Verify) {
    $patched = $wrapperText
    if ($patched -match 'distributionSha256Sum=[0-9a-fA-F]{64}') {
        $patched = [regex]::Replace($patched, 'distributionSha256Sum=[0-9a-fA-F]{64}',
                                    "distributionSha256Sum=$gradleSha256")
    }
    elseif ($patched -match 'distributionUrl=') {
        $patched = [regex]::Replace($patched, '(?m)^(distributionUrl=.*)$',
                                    "`$1`ndistributionSha256Sum=$gradleSha256")
    }
    if ($patched -ne $wrapperText) {
        [IO.File]::WriteAllText($wrapper, $patched, (New-Object System.Text.UTF8Encoding($false)))
        Write-Host "  the Gradle distribution checksum restored" -ForegroundColor Cyan
    }
    $wrapperText = $patched
}
$wrapperSha = Get-Setting $wrapperText 'distributionSha256Sum=([0-9a-fA-F]{64})' "the Gradle distribution checksum"
if ($wrapperSha -ne $gradleSha256) {
    $problems += "the Gradle distribution checksum is missing or wrong - run this script without -Verify to fix it"
}

$manifestText = [IO.File]::ReadAllText($manifest, [Text.Encoding]::UTF8)
if (-not $Verify) {
    # Projucer writes both from the .jucer (the project version and
    # androidVersionCode), so a resave would put them back
    $patched = [regex]::Replace($manifestText, 'android:versionCode="[^"]+"',
                                'android:versionCode="{0}"' -f $want["androidVersionCode"])
    $patched = [regex]::Replace($patched, 'android:versionName="[^"]+"',
                                'android:versionName="{0}"' -f $projectVersion)
    # SECURITY (S-06): the app posts no notifications, so it does not need
    # POST_NOTIFICATIONS. The androidPushNotifications setting has to stay
    # on though - in JUCE 8.0.16 it is what selects the com.rmsl.juce.JuceActivity
    # activity class (and with it the JuceActivity/Receiver java sources).
    # The permission is therefore removed here, after Projucer wrote it.
    $patched = [regex]::Replace($patched,
        '(?m)^\s*<uses-permission\s+android:name="android\.permission\.POST_NOTIFICATIONS"\s*/>\s*\r?\n',
        '')
    # SECURITY (S-06): the app has no backup agent, and the piece files and
    # the recorded takes should not end up in a cloud backup. Projucer does
    # not write these, so a resave would put them back.
    if ($patched -notmatch 'android:allowBackup') {
        $patched = [regex]::Replace($patched,
            '(<application\b[^>]*?)(>)',
            '$1 android:allowBackup="false" android:fullBackupContent="false"$2',
            1)
    }
    if ($patched -ne $manifestText) {
        [IO.File]::WriteAllText($manifest, $patched, (New-Object System.Text.UTF8Encoding($false)))
        Write-Host "  the manifest version set to $projectVersion (code $($want['androidVersionCode']))" -ForegroundColor Cyan
        $manifestText = $patched
    }
}
$versionName = Get-Setting $manifestText 'android:versionName="([^"]+)"' "the manifest versionName"
if ($versionName -ne $projectVersion) {
    $problems += "the manifest versionName is '$versionName', the .jucer project version is '$projectVersion'"
}
$versionCode = Get-Setting $manifestText 'android:versionCode="([^"]+)"' "the manifest versionCode"
if ($versionCode -ne $want["androidVersionCode"]) {
    $problems += "the manifest versionCode is '$versionCode', the .jucer says androidVersionCode=$($want['androidVersionCode'])"
}

# SECURITY (S-06): only the permissions the app actually uses. The phone
# controller binds a UDP socket, so INTERNET and CHANGE_WIFI_MULTICAST_STATE
# are needed; the microphone needs RECORD_AUDIO. The media and notification
# permissions are not used (the file chooser goes through the Storage
# Access Framework, and the app sends no notifications).
$requiredPermissions = @("android.permission.INTERNET",
                          "android.permission.CHANGE_WIFI_MULTICAST_STATE",
                          "android.permission.RECORD_AUDIO")
$manifestPermissions = [regex]::Matches($manifestText, 'android\.permission\.([A-Z_]+)') |
                       ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique
foreach ($p in $requiredPermissions) {
    $short = $p -replace '^android\.permission\.', ''
    if ($manifestPermissions -notcontains $short) {
        $problems += "the manifest is missing the $p permission"
    }
}
foreach ($p in $manifestPermissions) {
    if ($requiredPermissions -notcontains "android.permission.$p") {
        $problems += "the manifest asks for the $p permission, which the app does not use"
    }
}
# SECURITY (S-06): no cloud backup of the piece files and the recorded takes
if ($manifestText -notmatch 'android:allowBackup="false"') {
    $problems += "the manifest does not set android:allowBackup=false (run this script without -Verify to fix it)"
}

# the debug keystore + the two flavours are what the tablet build needs
if ($appText -notmatch "juceSigning") { $problems += "the juceSigning config is missing" }
if ($appText -notmatch "debug_") { $problems += "the debug_ product flavour is missing" }
if ($appText -notmatch "release_") { $problems += "the release_ product flavour is missing" }
# SECURITY (S-02): the release build type must sign with the release key (or
# fail the build) - never with the public debug key, which can be imitated.
$releaseBlock = [regex]::Match($appText, '(?s)release\s*\{(.*?)\n\s{9}\}').Groups[1].Value
if ($releaseBlock -notmatch 'releaseSigning') {
    $problems += "the release build type does not use the release keystore - run this script without -Verify to fix it"
}
if ($releaseBlock -match 'signingConfigs\.juceSigning') {
    $problems += "the release build type falls back to the debug keystore - run this script without -Verify to make it fail closed"
}
# and the config it names has to exist: the release build type points at
# releaseSigning, so a signingConfigs block without it is a build error
$signingBlock = [regex]::Match($appText, '(?s)signingConfigs\s*\{(.*?)\n\s{4}\}').Groups[1].Value
if ($releaseBlock -match 'releaseSigning' -and $signingBlock -notmatch 'releaseSigning\s*\{') {
    $problems += "the release build type names releaseSigning, but the signingConfigs block does not define it (run this script without -Verify to fix it)"
}

# the generated CMakeLists carries the version too (JUCE_APP_VERSION and
# its hex form: (major << 16) + (minor << 8) + patch)
if (Test-Path $appCMake) {
    $cmText = [IO.File]::ReadAllText($appCMake, [Text.Encoding]::UTF8)
    if (-not $Verify) {
        $repaired = Repair-AndroidCmake $cmText
        if ($repaired -ne $cmText) {
            [IO.File]::WriteAllText($appCMake, $repaired, (New-Object System.Text.UTF8Encoding($false)))
            Write-Host "  the generated CMakeLists now uses the fetched JUCE tree" -ForegroundColor Cyan
            $cmText = $repaired
        }
        # and the source list: the .jucer's files, not the snapshot's
        $synced = Sync-UpicAndroidSourceList $cmText $jucerEntries
        if ($synced -ne $cmText) {
            [IO.File]::WriteAllText($appCMake, $synced, (New-Object System.Text.UTF8Encoding($false)))
            $written = @(Get-UpicAndroidSourceEntries $synced)
            $cpp = @($written | Where-Object { $_ -like '*.cpp' }).Count
            Write-Host "  the Android source list now has $($written.Count) files ($cpp of them .cpp) - the .jucer's list" -ForegroundColor Cyan
            $cmText = $synced
        }
    }
    elseif ($cmText -match '\.\./\.\./\.\./JuceLibraryCode/(modules|include_juce|JuceHeader)') {
        $problems += "the generated CMakeLists still points at JuceLibraryCode (run this script without -Verify to fix it)"
    }
    $parts = $projectVersion.Split('.')
    $value = ([int]$parts[0] -shl 16) + ([int]$parts[1] -shl 8) + [int]$parts[2]
    $hex = "0x{0:X}" -f $value   # Projucer: "0x" + toHexString, no padding
    if (-not $Verify) {
        $patched = [regex]::Replace($cmText, '-DJUCE_APP_VERSION=[^]]+\]\]', "-DJUCE_APP_VERSION=$projectVersion]]")
        $patched = [regex]::Replace($patched, '-DJUCE_APP_VERSION_HEX=[^]]+\]\]', "-DJUCE_APP_VERSION_HEX=$hex]]")
        if ($patched -ne $cmText) {
            [IO.File]::WriteAllText($appCMake, $patched, (New-Object System.Text.UTF8Encoding($false)))
            Write-Host "  the generated CMakeLists version set to $projectVersion ($hex)" -ForegroundColor Cyan
            $cmText = $patched
        }
    }
    $cmakeVersion = Get-Setting $cmText '-DJUCE_APP_VERSION=([^]]+)\]\]' "the CMakeLists version"
    if ($cmakeVersion -ne $projectVersion) {
        $problems += "the generated CMakeLists says JUCE_APP_VERSION=$cmakeVersion, the .jucer project version is '$projectVersion'"
    }
    $cmakeHex = Get-Setting $cmText '-DJUCE_APP_VERSION_HEX=([^]]+)\]\]' "the CMakeLists version hex"
    if ($cmakeHex -ne $hex) {
        $problems += "the generated CMakeLists says JUCE_APP_VERSION_HEX=$cmakeHex, the .jucer project version is '$projectVersion' ($hex)"
    }

    # the source list: the .jucer has to know every source file on disk, or
    # the Android build compiles a tree that is not the one the project says
    $diskCpp = @()
    $sourceDir = Join-Path $root "Source"
    if (Test-Path $sourceDir) {
        # Compare paths relative to Source/ so nested files and duplicate leaf names stay distinct.
        $diskCpp = @(Get-ChildItem -LiteralPath $sourceDir -Recurse -File -Filter "*.cpp" | ForEach-Object {
            $_.FullName.Substring($sourceDir.Length + 1).Replace([IO.Path]::DirectorySeparatorChar, [char]'/')
        })
    }
    $jucerCpp = @($jucerEntries | Where-Object { $_.Compile } | ForEach-Object { $_.Path })
    foreach ($n in $diskCpp) {
        if ($jucerCpp -notcontains $n) {
            $problems += "the .jucer does not list Source/$n - the Android build would not compile it"
        }
    }
    foreach ($n in $jucerCpp) {
        if ($diskCpp -notcontains $n) {
            $problems += "the .jucer lists Source/$n, but there is no such file"
        }
    }
    # the snapshot in the repository may lag - the build syncs it - but it is
    # worth saying so: a developer who opens the project without running the
    # script gets the stale list.
    $committed = @(Get-UpicAndroidSourceEntries $cmText)
    $behind = @($diskCpp | Where-Object { $committed -notcontains $_ })
    if ($behind.Count -gt 0) {
        Write-Host "  the Android source list in the repository is $($behind.Count) files behind the .jucer - the build syncs it (scripts/fix_android.ps1 -SyncSources)" -ForegroundColor Yellow
    }
}

# ---------------------------------------------------------------- the report
Write-Host ""
Write-Host "  .jucer  minSdk $($want['androidMinimumSDK']) / target+compileSdk $($want['androidTargetSDK'])" -ForegroundColor Cyan
Write-Host "  .jucer  AGP $($want['gradleWrapperVersion']) / gradle $($want['gradleVersion'])" -ForegroundColor Cyan
Write-Host "  .jucer  project version $projectVersion" -ForegroundColor Cyan
Write-Host "  build   NDK $ndkFound" -ForegroundColor Cyan

if ($problems.Count -gt 0) {
    Write-Host ""
    foreach ($p in $problems) { Write-Host "  PROBLEM: $p" -ForegroundColor Yellow }
    Write-Host ""
    Write-Host "The Android project does not match the .jucer. A Projucer resave would" -ForegroundColor Yellow
    Write-Host "change the listed values (or the script could not fix the NDK line)." -ForegroundColor Yellow
    exit 1
}

Write-Host ""
Write-Host "The Android project matches the .jucer." -ForegroundColor Green
exit 0
