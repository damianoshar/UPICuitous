# Device, plugin and profiling pass

This record covers the three passes that the headless self-test does not: a
real audio device, the VST3 build in a validator, and a long-session
profiling run. The real-window visual verdict and the human plugin-host
session were accepted by the user on 2026-12-23 (build `62d937e`, app/VST3
0.38.0; see `real-window-visual-pass.md` and `p3-acceptance.md`); everything
below runs headlessly.

Environment: Windows 11, Visual Studio 18 2026 (MSVC 14.52), JUCE 8.0.16,
Realtek(R) Audio through Windows Audio.

## 1. Audio device

The host opens the platform's default output for 1.5 s and counts the device
callbacks:

```powershell
& UPICuitous/build-pinned/UPICuitous_artefacts/Release/UPICuitous.exe --device-check
# device: Windows Audio / Ηχεία (Realtek(R) Audio) rate 48000 block 480
#         blocks 150 frames 72000
```

The lab renders a one-beat note through the shared renderer and plays it
through `PlaybackEngine` for one second:

```powershell
& UPICuitous/build-pinned/CompositionLab_artefacts/Release/CompositionLab.exe --device-check
# device: played 1.00s of 1.00s
```

Both exits are 0. A machine without an output device prints
`device: unavailable (...)` and still exits 0, so the check is safe in CI.

**Result: pass** (Windows Audio, 48 kHz, 480-sample blocks, 150 callbacks in
1.5 s; the lab advanced exactly 1.00 s). Device switching and live input remain
a human pass in the app's settings overlay.

## 2. VST3 plugin

The plugin is a separate CMake project under `Plugin/`. It reuses the pinned
JUCE fetch when `../JUCE` is absent:

```powershell
cmake -S Plugin -B Builds/Plugin -G "Visual Studio 18 2026" -A x64
cmake --build Builds/Plugin --config Release --target UPICuitousPlugin --parallel 4
```

The `UPICuitousPlugin` target builds the shared code; the bundle comes from
`UPICuitousPlugin_VST3`:

```powershell
cmake --build Builds/Plugin --config Release --target UPICuitousPlugin_VST3 --parallel 4
```

Artefact: `Builds/Plugin/UPICuitousPlugin_artefacts/Release/VST3/UPICuitous.vst3`.

The industry validator is pinned and hash-checked by
`scripts/fetch_pluginval.ps1` (v1.0.4), then run at strictness 5:

```powershell
.\scripts\fetch_pluginval.ps1
& Tools/pluginval/pluginval.exe --validate `
    Builds/Plugin/UPICuitousPlugin_artefacts/Release/VST3/UPICuitous.vst3 `
    --strictness-level 5
```

The validator checks the bus layout, parameter automation, editor creation and
state save/restore in-process. The development smoke test drives the wrapper
without a host:

```powershell
cmake --build Builds/Plugin --config Release --target UPICuitousPluginSmokeTest --parallel 4
& Builds/Plugin/UPICuitousPluginSmokeTest_artefacts/Release/UPICuitousPluginSmokeTest.exe
```

**Human host verdict (2026-12-23, build `62d937e`, VST3 0.38.0, observer:
Damianos): pass.** The user loaded the installed plugin in their DAW host
(host application name not recorded in the sign-off note) and accepted the
editor, transport follow on/off, state save/reopen, multiple instances and
the audible L1/L2 checks. The host name is the one detail still worth
adding if the record is ever published as a named-host P record.

**Result: pass.** pluginval reports `SUCCESS` at strictness 5 (stereo in/out,
bus layouts listed and restored), and the smoke test passes all 38 checks
(editor/no-editor audio, MIDI, state round-trip, latency, two processors).

## 3. Long-session profiling

`CompositionLab --profiling-check` builds a 4,096-event, 240-beat piece,
renders it at 8 kHz, exports MIDI/MusicXML, saves and reloads the document,
modulates twenty times, condenses and basins-reduces, and records twenty
history snapshots:

```powershell
& UPICuitous/build-pinned/CompositionLab_artefacts/Release/CompositionLab.exe --profiling-check
# profiling: generator 10.9 ms, render 90.9 ms (963859 frames), midi 4.2 ms,
# musicxml 17.1 ms, save/load 143.0 ms, modulate x20 120.6 ms,
# reduce 24.3 ms, history x20 10.7 ms, peak working set 42.4 MB
```

The peak covers the whole process (JUCE, the engine, the 4,096 events and all
transient copies); the 120-second render is streamed by the offline renderer,
not buffered as a second copy. This is a short-session benchmark rather than a
multi-hour soak; repeating the check and the app's own export loop is the
user-driven long-session item.

**Result: pass** (all operations succeeded; timings above).