# P3 acceptance plan

The plan for the acceptance phase the gap analysis calls P3: the full host
integration/sanitizer pass, the real-window checklist, device profiling, and the
isolation of test hooks from shipping builds.

**This is a plan, not a result.** Nothing in this document has been run unless a
later entry records it against a build id and a date. A headless self-test run
supports the headless line only; it is not evidence for a real window, a device
or a plugin host.

> **Status (2026-12-05).** The headless gate is green on the current tree:
> engine 86/86, CTest 2/2, both oracles; host 4,766 PASS / 0 FAIL; the boundary
> gate 6 rules / 0 violations. The test-hook flag is implemented and the
> hooks-off configuration builds and links (section 8).
>
> A **partial real-window pass** ran on `0856389` (Windows stand-alone) and is
> recorded in `p3-window-record.md`: the launch/layout (current scaling, 150 %
> and 200 %, and the minimum size), audio, the document flow, the workbench, the
> files and the keyboard/focus items pass; the exports are partial (produced and
> structurally verified, not opened in a named application). The sanitizer pass,
> the device, the plugin host and the profiling records remain **not run**.
>
> **Verdicts recorded (2026-12-23, build `62d937e`, app/VST3 0.38.0, observer:
> Damianos).** The user accepted the **W** real-window visual pass (see
> `real-window-visual-pass.md` and §4) and the **P** plugin/DAW session in
> their host (§6): M1 version `0.38.0` visible, transport follow on/off,
> state save/reopen, multiple instances, L1 granular tick gone, L2 drag
> behaviour with mute-while-dragging off and on. Device (D), long-session
> profiling and opening exported MIDI/MusicXML in a named notation application
> remain not run.
>
> The branch was rebased onto `origin/main` (`88f8bb1`) on 2026-12-06; the
> rebased tree re-passes the headless gate at 4,766 checks.

## 1. Evidence classes

| Class | What it is | What it can support | What it cannot |
|---|---|---|---|
| **H — headless** | `UPICuitous.exe --selftest`, the engine probes, the Python oracles, the boundary gate | Model correctness, persistence, timing logic, the projections | Anything about a real window, audio device, DPI, touch, or a DAW |
| **W — real window** | A human (or a scripted UI driver) at a stand-alone window | Layout, focus, menus, overlays, device dialogs | Device-specific behaviour, plugin hosting |
| **D — device** | An installed Android build on a named device | Touch, process death, provider storage, low RAM | Desktop-only paths |
| **P — plugin** | The VST3/stand-alone plugin in a named DAW | Host transport, state save/load, editor | The stand-alone transport |

Every record names its class, the build (commit + configuration), the date and
the observer. "Passed" without those fields is not a record.

## 2. The headless gate (runnable anywhere)

Re-run on the candidate commit, in this order:

```text
# engine
cmake -S . -B out/verify -G "Visual Studio 18 2026" -A x64
cmake --build out/verify --config Release --parallel 4
out/verify/Release/guerrero_test.exe
ctest --test-dir out/verify -C Release --output-on-failure
python scripts/verify_formal_plan.py out/verify/Release/guerrero_formal_plan_probe.exe
python scripts/verify_rational_projection.py out/verify/Release/guerrero_projection_probe.exe

# host, engine enabled and disabled
UPICuitous.exe --selftest            (from the repository root, for the fixture)
scripts/check-boundaries.ps1         (6 rules, 0 violations, the source counts)
```

The expected figures are the ones the gap analysis records. A headless gate is
**necessary and not sufficient** for P3.

## 3. Sanitizer pass

| Build | Tool | Scope |
|---|---|---|
| Engine, GCC/Clang | UBSan (the existing `guerrero_ub` probe plus the test suite) | Arithmetic edges, overflow, rationals, the formal planner |
| Engine, Clang | ASan + UBSan | Parser, realization, provenance, the schedule builder |
| Host, MSVC | ASan (debug) where the toolchain supports it | The Guerrero paths: document, projections, renderer, workbench |

A sanitizer finding is a defect until it is explained; a suppressed category is
listed with the reason.

## 4. Real-window checklist (stand-alone, Windows)

Run on a named build and record each line.

1. **Launch and layout** — the window opens at the default size; at 100/150/200 %
   DPI the toolbar, the score, the panels and the Guerrero workbench do not clip
   or overlap; the minimum window size keeps the actions reachable.
2. **Audio** — the device opens; play/stop is click-free; a page renders; the
   sample rate and buffer changes take effect.
3. **Document flow** — load a Guerrero composition; the header shows its counts,
   revision and identity; project threads, form and events; the stale badge
   appears after an edit and clears after a re-bake; undo/redo are one step each.
4. **Workbench** — open it from the menu; switch all five tabs; apply one edit per
   tab (a knot, a preview, a transform, a mass, a section, a schedule check); a
   refused edit shows its message and changes nothing; Escape closes it.
5. **Export** — export MIDI and MusicXML; the inspector lists the losses; both
   files open in a named DAW and a named notation application; the notes, tempo
   and measures match the inspector's report.
6. **Files** — save a piece with projected arcs, reopen it: the arcs, the
   document sidecar and the provenance record survive; a failed load leaves the
   previous state alone.
7. **Keyboard and focus** — the shortcut map still works; the workbench and the
   overlays take and release focus cleanly; no typing leaks into the canvas.

**Result (2026-12-05), build `0856389`.** Items 1-4, 6 and 7 pass (item 1
includes the 150 % and 200 % sweep and the minimum size). Item 5 is partial: the
MIDI and MusicXML were produced and structurally verified but not opened in a
named DAW or notation application. The observations and the defects fixed on the
way are in `p3-window-record.md`.

**Result (2026-12-23), build `62d937e` (app 0.38.0, observer: Damianos),
CMake Guerrero build from `build-local`.** The live-window visual checklist
in `real-window-visual-pass.md` was accepted (spacing, score legibility,
colour modes, 3D viewport, export/status text, start/recent/new form,
playback controls, host compact reflow and hierarchy); no visual defect was
reported. The earlier item results above stand, and item 5's export opening
in a named notation application was not part of this pass.

## 5. Device checklist (Android, low RAM)

Run on a named device and Android version; logcat is captured for each line.

1. **Install and launch** — cold start to a usable window; no ANR; the release
   signature matches (a debug/release mismatch is a failed install, not a bug).
2. **Storage** — load/save a piece and a Guerrero document through the document
   provider; a cancelled picker changes nothing; a provider write failure is
   reported and the old file survives.
3. **Lifecycle** — background/foreground keeps the document; process death then
   restore keeps the last committed state (the recovery snapshot).
4. **Touch** — the score and the workbench tabs respond; no hidden 44 px targets;
   the overlays dismiss on the backdrop and on Escape where a keyboard exists.
5. **Audio** — the device plays; the sample rate is reported; a low-RAM device
   does not drop the audio thread under the worst-case page.
6. **Memory** — record the peak after the worst-case page and the workbench; an
   OOM is a failed item.

## 6. Plugin checklist (VST3)

1. **Load** in a named DAW; the editor opens and closes; no modal loop blocks the
   host.
2. **Transport** – follow-host on and off: play/stop/seek align with the DAW; the
   Guerrero schedule starts at the host's beat zero where the policy says so.
3. **State** – save the project, reopen; the piece, the document and the
   projection are restored; an older state loads without repair.
4. **Multiple instances** – two instances do not share document state.

**Result (2026-12-23), build `62d937e`, VST3 0.38.0 installed at
`C:\\Program Files\\VstPlugIns\\UPICuitous.vst3` (SHA-256
`584E1E02E9FBD491AC3FD8229F4CB9DAAB4E255C87B92D6A3BF9F4DA12902149`),
observer: Damianos, class P.** The human plugin-host session accepted items
1-4 in the user's DAW (host application name not recorded in the sign-off
note), and the audible checks: the host sees version `0.38.0`; transport
follow on/off, state save/reopen and independent multiple instances pass;
the granular pitch tick on a moving sample arc is gone (L1); dragging an arc
with mute-while-dragging off follows immediately without the 33 ms delay or
stutter, and with it on silences the voice during the drag and returns at
release (L2).

## 7. Profiling

| Scenario | Metric | Tool | Proposed threshold |
|---|---|---|---|
| Worst-case page (the self-test's fixture) | audio callback time, GUI frame time | the host's own timing check; Windows perf counters; Android systrace | the existing self-test ratios, recorded on the candidate device |
| Dense Guerrero projection (hundreds of arcs) | projection time, undo time | the timing checks | no regression against the previous record |
| PM voices at the 64-voice pool | render time per block | the renderer's timing check | no drops under the recorded block size |
| Idle GUI with the workbench open | frame time, memory | the same tools | steady, no timer-driven redraw storm |

The numbers are recorded, not invented: a threshold without a measurement is a
non-claim.

## 8. Test-hook isolation

The host has `*ForTest` hooks (the Guerrero document, the workbench, the
projection, the schedule and the renderer). The plan:

1. **Inventory** them by file and classify: model-only, UI-only, timing.
2. **Gate** them behind one compile-time flag (`UPIC_ALLOW_TEST_HOOKS=0` for
   shipping builds) rather than deleting them, so the self-test target keeps its
   coverage and a release build cannot call them.
3. **Verify** the shipping build: the flag off, the app builds, the hooks are not
   in the binary (a symbol search), the size difference is recorded.
4. **Keep the self-test target separate**; a shipping build does not run the
   self-test.

**Implemented (2026-12-03).** The flag exists (`UPIC_ALLOW_TEST_HOOKS`, a CMake
option, default ON so every existing build is unchanged):

- ON: the stand-alone app and the self-test, as before (`UPIC_ALLOW_TEST_HOOKS=1`).
- OFF: `UPIC_ALLOW_TEST_HOOKS=0`, every `Source/SelfTest*` translation unit is
  removed from the target, `Main.cpp`'s `--selftest` branch is compiled out, and
  the Guerrero hook group (its declarations in `MainComponent.h` and their
  definitions in the Guerrero/host model translation units) disappears.
- The Projucer/VS build, which does not pass the option, defaults to 1.

The wider inventory (the ~300 `*ForTest` members across the UI panels) is the
rollout; the flag is the mechanism and the Guerrero group is the first set.

**Verified (2026-12-03).** The hooks-off configuration builds and links:
`cmake -S . -B out/verify-ship -DUPIC_ALLOW_TEST_HOOKS=OFF`, then
`cmake --build out/verify-ship --config Release --target UPICuitous` ? exit 0,
and the executable is produced (10,041,856 bytes). The flag-on build is
unchanged at 4,766 PASS / 0 FAIL. In the hooks-off configuration the self-test
translation units are **not compiled at all** (removed from the target), which is
a stronger guarantee than a post-build symbol search; that build has no
self-test to run.

## 9. Exit criteria

P3 passes when:

- the headless gate is green on the candidate commit (engine and host, both
  engine configurations);
- the sanitizer pass has no unexplained finding;
- every real-window item has a W record, every device item a D record, and the
  plugin items a P record, each with build, date and observer;
- the test-hook flag is verified in a shipping build;
- the profiling table has at least the worst-case-page and PM voice records.

Anything not run stays "not run". A partial pass is recorded as partial; the
gap analysis keeps the remaining items open rather than rounding up.

## 10. Non-claims

- No item in this document is a result.
- A headless run does not support a real-window or device claim.
- A single device or DAW is not evidence for all of them.
- The proposed thresholds are planning values until they are measured.
