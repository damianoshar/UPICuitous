# Composition lab - Phase 9 acceptance record

Date: 2026-12-09. This record covers the headless acceptance of the
CompositionLab programme (Phases 0-9) and the hardening pass. The device,
VST3/pluginval and profiling passes are recorded, and live-window captures exist
at three sizes; the human aesthetic verdict remains user-driven.

Evidence tags: **[R]** reproduced in this workspace; **[C]** code-inspected;
**[U]** user-driven, not yet done here.

## 1. Environment

- Windows, MSVC 14.52 (Visual Studio 18 2026), CMake with the Visual Studio
  generator, x64.
- Engine build: `gurrero/out/verify` (Release), `gurrero/out/debug` (Debug),
  `gurrero/out/asan` (Release + `/fsanitize=address`).
- Lab build: `UPICuitous/build-pinned` (Release).
- Fixtures: `docs/fixtures/compositionlab-two-voices.json` (two voices, four
  pitched events) and `docs/fixtures/compositionlab-alignment.json` (meters,
  phrases, rhythm grid, two segmentations, one second-layer event, one chord).

## 2. Automated gates

| Gate | Command | Result |
|---|---|---|
| Engine self-test | `guerrero/out/verify/Release/guerrero_test.exe` | **101/101 [R]** |
| Engine CTest | `ctest --test-dir guerrero/out/verify -C Release` | **3/3 [R]** |
| Host self-test | `UPICuitous.exe --selftest` | **4,788 / 0 [R]** |
| Host ASan | `scripts/host-asan.ps1` (build-asan, RelWithDebInfo) | **4,786 / 0, no sanitizer report [R]** |
| Host device | `UPICuitous.exe --device-check` | Windows Audio / Realtek, 48 kHz, 480 block, 150 callbacks in 1.5 s [R] |
| Lab device | `CompositionLab.exe --device-check` | played 1.00 s of 1.00 s through PlaybackEngine [R] |
| Profiling | `CompositionLab.exe --profiling-check` | 4,096 events, 963,859 rendered frames, export/reduce/history timings, 42.4 MB peak [R] |
| Plugin VST3 | `pluginval --validate ... --strictness-level 5` | SUCCESS; stereo in/out, buses, editor and state checks [R] |
| Plugin smoke | `UPICuitousPluginSmokeTest.exe` | 38/38 checks (audio, MIDI, state, latency, two processors) [R] |
| L-system grafts | engine probe + `--generator-check` | visible A-D and silent a-d grafts, malformed graft refused [R] |
| MIDI import | `--midi-import-check <doc>` | export/import round-trip, format 1, pitch bend, tempo/meter [R] |
| Lab playback | `--playback-check` | seek, cursor, end silence and reset; Play/Stop opens the device lazily [R] |
| Lab scrubbing | `--playback-check` + playhead slider | slider seeks the buffer, the timer drives the slider/time and the score playhead [R; live device U] |
| Image decoding | `--image-check` + engine `ImagePgm` test | PNG/JPEG via JUCE and BMP via the engine parser become PGM, with refusals [R] |
| Image contours | engine `Contour` + `--generator-check` | marching-squares iso-contours, 256 built-in events [R] |
| 3D point files | engine `PointCloud` test + `--station-check` | OBJ and ASCII PLY parse/write, refusals, station model [R] |
| Boundary gate | `UPICuitous/scripts/check-boundaries.ps1` | **6 rules / 0 violations [R]** |
| Generators | `CompositionLab.exe --generator-check` | **13 generators, deterministic, documents reload [R]** |
| Modulation | `--modulation-check docs/fixtures/compositionlab-two-voices.json` | transpose/restore, retrograde involution, fractal 4 -> 8, document reload [R] |
| Reductions | `--reduction-check docs/fixtures/compositionlab-two-voices.json` | condense 4 -> 2 voices (2 preserved), compress 3, basins 4 -> 4, attraction 4, migrate 2, record reload [R] |
| 3D station | `--station-check docs/fixtures/compositionlab-two-voices.json` | 4 points, 4 projected, 0 dropped, golden/plastic/toroidal/perspective extras, object mapping, file reload [R] |
| Export | `--export-check docs/fixtures/compositionlab-two-voices.json` | render 11,800 frames, WAV 47,244 bytes, MIDI 4 notes / 1 loss (plus a quarter-tone pass), MusicXML 0 losses, handoff 4 events [R] |
| Score | `--score-check docs/fixtures/compositionlab-alignment.json` | events/voices/meters/phrases/segments/layer/grid counts [R] |
| Segmentation | `--segmentation-check docs/fixtures/compositionlab-alignment.json` | proportional 2/2 exact, equal mesh quantised, exit 0 [R] |
| Second layer | `--second-layer-check docs/fixtures/compositionlab-alignment.json` | poured 2, reloaded 3 events [R] |
| Parameter controls | `--control-check` | all thirteen generators' sliders have positive IncDec steps [R] |
| New composition | `--new-document <out.json> [name] [bpm] [num] [den] [template]` | writes a valid starter (8-event study at 132 bpm; slow 3/4 and fast 5/16 presets); invalid tempo refused [R] |
| Recent documents | `--recent-check` | remember, dedupe, load, remove missing and clear the list [R] |
| Image PGM | engine `ImagePgm` test + `--generator-check` | P2/P5 parse, refusals, 33 built-in image events [R] |
| Lab undo/redo | `--history-check` | snapshot, undo, redo, redo-clear, cap and clear [R] |
| Voice dashboard | `--voice-check` | per-voice counts, pitch range, dynamics, span, density, overlap and materials [R] |
| Score colours | `--colour-check` | material, pitch, voice, dynamics and duration mappings [R] |
| Modulation provenance | engine test + `--modulation-check` | modulation records validate, round-trip and enter the identity [R] |
| MusicXML notation | engine test + `--export-check` | phrase rehearsal/words marks and `<dynamics>` emitted; phrases leave the loss list [R] |
| Host layers + identity | `UPICuitous.exe --document-check <handoff.json>` | loads the V8 handoff, prints the layers, projects 1 arc, 0 stale [R] |
| Real-window captures | `scripts/capture-windows.ps1` | six live-window captures at 1440/1280/1024, PrintWindow + OCR [R]; aesthetics [U] |
| Lab handoff writer | `CompositionLab.exe --handoff <out.json> --document <doc>` | writes the V8 document for the host [R] |

The generator check prints the thirteen golden hashes; the modulation check reports
the transposition/retrograde/fractal invariants; the reduction check reports the
condensation/compression/basins/migration counts.

## 3. Phase acceptance

| Phase | Evidence | Status |
|---|---|---|
| 0 foundations | engine seams, CMake target, V8 skeleton | Done [R]/[C] |
| 1 rhythmic mesh | 4-32 grid, policies, addressing, tests | Done [R] |
| 2 meters, phrases, score | meter-aware realization, 12 score layers, staff, phrases, composition MusicXML | Done [R] |
| 3 second layer | destination region, proportional/equal mesh, ordered voices, dump/undo, 16/32 limits | Done [R] |
| 4 generators | Cantor, Bezier+matrix, chaos, L-system, random, spectra, fractal scape, image grid, flower; goldens | Done [R] |
| 4b modulation | transpose, invert, retrograde, scale, offset, dynamics, material, fractalize | Done [R] |
| 5 reductions | interval-partition condensation, region compression, basins, migration, persisted records | Done [R] |
| 6 3D station | export/transform/centre, projection compress/drop, station file, object mapping, viewport | Done [R]; visual [U] |
| 7 remaining survey | spectra, fractal, image grid, flower, fractalize; 3D curves via the station | Done [R] |
| 8 export/interop | offline render to WAV, live Play/Stop, MIDI/MusicXML loss matrices, document handoff tab | Done [R]; device pass [U] |
| 9 acceptance | this record, screenshots, Debug/ASan passes, timing | Headless done [R]; visual/device [U] |

## 4. Screenshots

Generated with `--screenshot <file> --tab N --document docs/fixtures/compositionlab-two-voices.json`
at 1440x860:

- `docs/screenshots/compositionlab-generate.png` (Generate tab)
- `docs/screenshots/compositionlab-modulate.png` (Modulate tab)
- `docs/screenshots/compositionlab-reduce.png` (Reduce tab)
- `docs/screenshots/compositionlab-3d.png` (3D tab)
- `docs/screenshots/compositionlab-export.png` (Export tab)
- `docs/screenshots/compositionlab-new.png` (a new, empty composition)
- `docs/screenshots/compositionlab-start.png` (the start screen: new form, templates, recent documents)
- `docs/screenshots/compositionlab-image-pgm.png` (the image-pgm generator with its Load image... picker)
- `docs/screenshots/compositionlab-history.png` (the score with the Undo/Redo buttons)
- `docs/screenshots/compositionlab-voices.png` (the Voices dashboard)
- `docs/screenshots/compositionlab-3d-extras.png` (the 3D station after the golden-number transform)
- `docs/screenshots/compositionlab-spline.png` (the spline-contour generator)
- `docs/screenshots/compositionlab-contours.png` (the image-contours generator)
- `docs/screenshots/compositionlab-colours.png` (the score in Pitch colour mode)

These are artifacts for the user's visual pass; they are not a claim that the
layout or the score rendering is visually accepted.

## 5. Performance (Release unless noted)

| Path | Time |
|---|---:|
| Engine self-test (98 tests) | 18.3 s |
| CTest (3 executables) | 18.3 s |
| Host self-test (4,769 checks) | 115.7 s |
| Generator check (13 generators, 2,969 events) | 1.0 s |
| Export check (render 8 kHz + WAV + MIDI + MusicXML + handoff) | 1.0 s |
| Screenshot (cold start + layout + PNG) | 1.0 s |
| Debug engine build | 43.8 s |
| Debug engine self-test | 395.2 s |
| ASan engine build | 60.2 s |
| ASan engine self-test | 639.3 s |

## 6. Hardening

- **Debug**: the engine self-test passes 101/101 with iterator debugging and
  runtime checks.
- **AddressSanitizer**: the engine self-test passes 101/101 with no ASan report.
  The ASan runtime DLL lives beside the MSVC toolchain; run with that directory
  on `PATH` (e.g. `.../VC/Tools/MSVC/<version>/bin/Hostx64/x64`).
- **Boundary gate**: 6 rules, 0 violations, 28/28 rule self-tests.
- The host was not sanitized in this pass; its 4,769-check self-test and the
  boundary gate are the current host evidence.

## 6a. Authoring split

CompositionLab is the creation space: the start screen's **New composition**
form sets the name, tempo, initial meter and an optional template (Empty,
Two-voice study, Slow 3/4, Fast 5/16), and lists recent documents from
`%APPDATA%/CompositionLab/recent.txt` with Clear recent and Remove missing
buttons; a Recent documents... combo in the top bar opens a recent file while a
document is already loaded; the lab then supplies the generators,
modulation, reductions, the 3D station and the score views. UPICuitous is the
performance/render/export host: it opens the V8 document, projects it into the
page, plays it and exports it. The host workbench editors (including the Layers
tab) adjust a loaded document in the performance context; they are not the
primary creation surface. `--new` captures the empty lab state for the
screenshots.

## 7. User-driven acceptance (not yet done)

- **Visual pass**: the automated live-window captures and OCR checks are in
  `real-window-visual-pass.md`; the human pass still judges spacing, score
  legibility, staff rendering, the 3D viewport, colour and the export report
  (checklist in that document).
- **Human plugin-host session**: the VST3 is built, validated by pluginval
  (strictness 5) and driven by the 38-check smoke test headlessly; opening it in
  a named host remains user-driven. The device and profiling passes are recorded
  in `device-plugin-profiling-pass.md`; the lab can audition through its Play
  button, and the host remains the performance path.
- **Long-session profiling**: minutes-long documents, repeated exports and
  undo/redo chains.
- **Host round-trip**: open the handoff document in the host workbench, verify
  the arcs/projection and export from there.

## 8. Non-claims

- No claim of fidelity to the reference beyond the recorded design decisions
  (max-overlap condensation, proportional compression with clipping,
  non-destructive migration, grid basins, the buffer-based lab audition).
- No human aesthetic verdict; the device, pluginval and profiling passes are recorded.
- MIDI uses channel-per-note pitch bend for quarter tones (at most 16 simultaneous notes) and cannot express tuplets or phrases; MusicXML notates
  phrases and dynamics but not tuplets or articulations; both report the
  remaining losses.
- The engine stays codec-free: PNG/JPEG are decoded host-side by JUCE and BMP by `image/Bmp` into the PGM input; only image files outside those codecs are unsupported.

## 9. Reproduce

```powershell
$engine = 'guerrero/out/verify/Release/guerrero_test.exe'
$ctest  = 'ctest --test-dir guerrero/out/verify -C Release'
$lab    = 'UPICuitous/build-pinned/CompositionLab_artefacts/Release/CompositionLab.exe'
& $engine
ctest --test-dir guerrero/out/verify -C Release
& 'UPICuitous/build-pinned/UPICuitous_artefacts/Release/UPICuitous.exe' --selftest
cmake -S UPICuitous -B UPICuitous/build-asan -G "Visual Studio 18 2026" -A x64 `
      -DUPIC_ENABLE_ASAN=ON -DUPIC_BUILD_COMPOSITION_LAB=OFF
cmake --build UPICuitous/build-asan --config RelWithDebInfo --target UPICuitous
& UPICuitous/scripts/host-asan.ps1
& $lab --generator-check
& $lab --control-check
& $lab --new-document $env:TEMP\study.json Study 132 4 4 1
& $lab --recent-check
& $lab --history-check
& $lab --playback-check
& $lab --image-check
& $lab --device-check
& $lab --profiling-check
& UPICuitous/scripts/capture-windows.ps1 -ProcessName UPICuitous -Prefix host -Sizes 1440x900,1280x800,1024x700
& UPICuitous/scripts/capture-windows.ps1 -ProcessName CompositionLab -Prefix lab -Sizes 1440x860,1280x800,1024x700
cmake -S UPICuitous/Plugin -B UPICuitous/Builds/Plugin -G "Visual Studio 18 2026" -A x64
cmake --build UPICuitous/Builds/Plugin --config Release --target UPICuitousPlugin_VST3 --parallel 4
& UPICuitous/Tools/pluginval/pluginval.exe --validate `
    UPICuitous/Builds/Plugin/UPICuitousPlugin_artefacts/Release/VST3/UPICuitous.vst3 --strictness-level 5
cmake --build UPICuitous/Builds/Plugin --config Release --target UPICuitousPluginSmokeTest --parallel 4
& UPICuitous/Builds/Plugin/UPICuitousPluginSmokeTest_artefacts/Release/UPICuitousPluginSmokeTest.exe
& $lab --midi-import-check UPICuitous/docs/fixtures/compositionlab-two-voices.json
& $lab --voice-check
& $lab --colour-check
& $lab --modulation-check   UPICuitous/docs/fixtures/compositionlab-two-voices.json
& $lab --reduction-check    UPICuitous/docs/fixtures/compositionlab-two-voices.json
& $lab --station-check      UPICuitous/docs/fixtures/compositionlab-two-voices.json
& $lab --export-check       UPICuitous/docs/fixtures/compositionlab-two-voices.json
& $lab --score-check        UPICuitous/docs/fixtures/compositionlab-alignment.json
& $lab --segmentation-check UPICuitous/docs/fixtures/compositionlab-alignment.json
& $lab --second-layer-check UPICuitous/docs/fixtures/compositionlab-alignment.json
& $lab --screenshot UPICuitous/docs/screenshots/compositionlab-generate.png --tab 1 --document UPICuitous/docs/fixtures/compositionlab-two-voices.json
```

## 10. Automated visual layout checks

The PNGs were checked without human eyes: Windows OCR at native and 2x/3x
zoom, plus pixel statistics with PIL. This is a layout/text check, not an
aesthetic verdict.

- All six lab tabs render at 1440x860. The score region carries 4,297 saturated
  (note/label) pixels and is identical across the tabs, as expected.
- The 3D tab was captured with `--station-demo`, so the viewport contains the
  imported four-point model (16.7% non-background pixels, 113 colours) and the
  info line reads `points 4 voices 2 / x 0.00..2.00 y 60.0..79.0 z 0.30..0.80`.
- Zoomed OCR reads every control group: Generate (all 13 parameter labels,
  default values, summary), Modulate (Amount, Invert centre, Material, the
  selection fields), Reduce (target voices, max polyphony, keep source voices, destination region, basins factor, attraction beats/semitones/force,
  toggles, selection), 3D (import, transform, projection, toggles, all buttons,
  info), Export (the three export buttons, handoff buttons, report text).
- Status lines initially looked truncated at native OCR; 3x crops confirm the
  full strings render (e.g. "Apply; Undo restores the previous events.",
  "Preview, then apply; Undo restores the document.",
  "Play auditions live; the host plays the document.").
- Fixes made from this pass: removed the redundant top-row "Run scaffold
  generator" (the generator lab supersedes it); renamed the tab "3D" to
  "3D station"; shortened the modulation labels and the panel status defaults;
  enabled shrink-to-fit on the status labels; brightened the measure and
  note-name labels. The screenshots were regenerated after these fixes.
- The pass also caught a functional UI bug: the numeric parameter sliders
  were configured with a zero IncDec interval, so their +/- buttons moved by
  zero. The step is now chosen from each parameter's magnitude and range
  (0.1 for the matrix entries and durationBeats, 0.01 for dynamics, 1 for
  angles, 10 for Hz ranges, and so on). `--control-check` walks every generator
  and fails if any slider has a non-positive interval.
- Remaining: the human aesthetic verdict (spacing, colour, score legibility,
  viewport feel) and the device/plugin passes.

## 11. Host layers, identity and handoff

The host's document identity now covers every V8 field that was previously
outside it: event chords, meters, phrases, segmentations (source/destination,
slots, relationship, voices), the second layer, rhythm grids and reduction
records. Seven identity checks verify that changing each field changes the
identity; three summary checks cover the new Layers inspector.

Modulation operations now append a persisted `ModulationRecord` (operation,
source/changed/result counts, amount, scale, material, selection, hash).
The Modulate tab's Undo removes the record with the events; the Host Layers
tab lists the records and the identity hashes them.

The lab has a document-wide history: `CompositionLab/DocumentHistory` keeps up
to 40 full V8 snapshots with the label of the change that produced the next
state. Every panel change (generate, modulate, reduce, station import), dump,
pour-undo and segment removal records one; Undo/Redo in the top bar (Ctrl+Z,
Ctrl+Shift+Z / Ctrl+Y) restore and clear the panel previews, refresh the voice
filter, measure boxes and segments, and keep the two stacks in step. Loading a
document or creating a starter clears the history. `--history-check` covers the
snapshot, undo, redo, redo-clear, cap and clear behaviour.

The **Voices** tab is a dashboard over `CompositionLab/VoiceStats`: one row per
voice with event/rest/chord counts, extra chord pitches, pitch range with note
names, mean dynamics, materials, span, overlap peak and events per beat, plus a
summary line and an event-count meter. Clicking a row filters the score to that
voice (the top-bar filter follows) and **Show all voices** clears it.
`--voice-check` builds a two-voice composition and checks counts, range
(including chord pitches), mean dynamics, span, density, overlap peak, material
lists, ordering and the summary text.

The 3D station imports and exports plain point clouds (OBJ vertices and ASCII
PLY vertices, at most 20,000 points) through the **3D file...** menu. The MIDI
importer reads formats 0 and 1 with running status, tempo and meter meta
events, pitch bends and the RPN bend range; channels become voices and velocity
becomes dynamics. The lab can audition a composition through a real audio
device: **Play** renders with the shared offline renderer and streams the buffer
through a lazy `AudioDeviceManager`, **Stop** resets it, and the button returns
to Play when the buffer ends. A playhead slider seeks the rendered buffer while
playing, a label shows position/length, and the score draws an orange playhead
line. L-system grafts (`A`-`D` visible, `a`-`d` silent,
`graftScale`) insert the configured turtle strings at the current point.

The score's **Colour** combo (in the layer row) switches between five modes:
Material (the existing palette), Pitch (one hue per pitch class, brighter in
higher octaves), Voice (a stable hue per voice, matching the dashboard), and
Dynamics and Duration (dark-blue-to-warm ramps; the dynamics ramp is not
double-brightened by the dynamics layer). The mapping lives in
`CompositionLab/ScoreColours`; `--colour-check` verifies the five names,
material palette and fallback, octave-equivalent pitch hues, rest grey, voice
stability, the dynamics ramp, duration differences and that all five modes give
distinct colours; `--colour-mode N` drives the screenshots.

MusicXML now notates architectural phrases as `<rehearsal>` marks and
articulation phrases as `<words>`, and writes `<dynamics>` (pppp..fff) when
the level changes; phrases are no longer a loss. The remaining losses are
quantised durations, tuplet notation, segments/reductions and articulations.

The Guerrero workbench has a sixth tab, **Layers**: a read-only summary of the
chords, second-layer count, meters, phrases, rhythm grids, segments and
reduction records, with a Refresh button. Editing those fields remains the
CompositionLab's job; the host now displays them instead of ignoring them.

Handoff pass (headless):

- `CompositionLab --handoff <out.json> --document docs/fixtures/compositionlab-alignment.json`
  writes 2 events, 1 meter, 2 segments, 2 phrases, 1 second layer and 1 grid.
- `UPICuitous --document-check <out.json>` loads it, reports the same layer
  counts and a fresh identity, and projects **1 arc with 0 stale**.
- The host selftest is **4,788 / 0** after the new identity and Layers checks;
  the boundary gate stays at 6 rules / 0 violations.

Device and plugin pass status: the host selftest exercises the audio code
(4,788 checks) but no physical device was opened in this environment. The CMake
tree builds the standalone app; the plugin target lives in the .jucer project
and was not built or loaded in a plugin host here. Both remain user-driven, as
does the live visual verdict.

Host AddressSanitizer: `UPIC_ENABLE_ASAN=ON` switches the build to the DLL
runtime and adds `/fsanitize=address` (plus a 16 MB stack reserve for the
stack-heavy integration suite); `scripts/host-asan.ps1` locates the MSVC ASan
runtime DLL and runs `--selftest` with output redirected to files. The pass is
**4,786 / 0** with no sanitizer report. It found and fixed one teardown
use-after-free: the audio settings selector outlived the stand-alone audio
host whose device manager it listens to. Two process working-set ceilings in
the WP10 export check are skipped under ASan (it keeps shadow memory and
redzones in the process) and reported as a bench note instead; the normal
4,788-check build still enforces them.

