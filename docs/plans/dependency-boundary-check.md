# The dependency-boundary check

The architecture note for the boundary R8.1 introduced. It describes the
check as it is after the refactoring wave.

## Why a source-level check

The review's R079–R082 want the dependency rules enforced by CMake targets
(`upic_domain`, `upic_application`, `upic_audio`, …). The plan adapts that:
the Windows gate builds the app through MSBuild on a Projucer-generated
project and builds the plugin through CMake in `Builds/Plugin`; the root
`CMakeLists.txt` - the one a target split would touch - serves CI and
Android only. A CMake-only restructuring would therefore not be verified by
the gate that guards this tree.

So the rule is enforced first where it can be seen: a source-level check
that reads the tree and fails when a boundary is broken. The CMake targets
can come later, and then the check is the thing that says the two agree.

## What is checked

`scripts/check-boundaries.ps1` runs seven rules.

| Rule | Says | Why |
|---|---|---|
| **B1** | the JUCE-free groups include no JUCE header | the geometry is pure: a rectangle in, a rectangle out. The domain's core is pure numbers. A JUCE header would drag the GUI back into them. |
| **B2** | the JUCE-free groups include no app header outside their group | the engines must not know the shell. `MainComponent.h` is 2,900 lines of GUI; an engine that includes it can never be tested without it. |
| **B3** | `UPICuitous.jucer` lists every `Source/*.cpp` on disk | the Projucer project is the committed source of truth for the file list. A new `.cpp` it does not know is not compiled by the app project - and the gate would pass without ever building it. |
| **B4** | the plugin's two CMake targets carry the same, complete source list | the VST3 and its smoke test build the same sources. A new engine or a new `MainComponent*.cpp` that is missing from one of them is a plugin that does not have the code it needs. |
| **B5** | the generated Visual Studio project lists every `Source/*.cpp` | the same trap as B3, on the machine that runs the gate. `Builds/VisualStudio2026` is generated and not in the repository, so this rule only runs where the project has been generated. |
| **B6** | the Android build compiles every `Source/*.cpp` on disk | the Android list is generated from the `.jucer` and committed; a stale list links an APK with holes (the 21 undefined symbols the Audit F1 link found). The committed snapshot may lag, but the CI sync rewrites it before the build. |
| **B7** | no production translation unit calls a `*ForTest` accessor | the test hooks are the seam that is shrinking; a production `.cpp` that calls one is production behaviour reaching into the test surface. The offscreen screenshot harness in `Source/Main.cpp` is the one sanctioned caller - documentation tooling, and its four doors are the only public way to load a piece and move the playhead without a message loop. |

B1 and B2 cover five groups, each with its own permitted project headers:

| Group | Files | May include |
|---|---|---|
| the layout engines | `LayoutRect.h`, `CardLayoutEngine.{h,cpp}`, `BottomLayoutEngine.{h,cpp}`, `OverlayLayoutEngine.{h,cpp}` | each other |
| the domain's numeric core | `UpicConstants.h`, `PieceLimits.h`, `UpicMath.h`, `Ids.h` | the units, the validation and the math |
| the arc | `Arc.h` | the units, the validation and the math |
| the arc's geometry | `ArcGeometry.h` | the arc it moves, and the domain's headers |
| the page | `Page.h` | the domain's headers it holds: the arc, the geometry, the group, the envelope, the frequency space, the ids, the limits, the sieve, the units, the theme and the waveform |

The codecs (`Source/ArcCodec.h`, `Source/PageCodec.h`,
`Source/ArcGroupCodec.h`, `Source/EnvelopeCodec.h`, `Source/WaveformCodec.h`,
`Source/ChannelCodec.h`, `Source/SampleCodec.h`, `Source/TuningCodec.h`,
`Source/SieveCodec.h`, `Source/PerformanceCodec.h` and
`Source/FreqSpaceCodec.h`) are deliberately **not** in a group: they are the
edge where the JUCE value types live. The plan keeps them there (R2), and
the check says so by leaving the edge out.

The document session (`Source/DocumentSession.h`, R3.1) is not in a group
either. It was JUCE-free while it owned only the document's state (three
counters), and it asks for JUCE now that it owns the history too (R3.2:
the labels are strings and the snapshots are pieces). Either way it is the
application layer's owner of the document, so a group for it would be a
rule that has to be taken back in a later phase. It is left out, as the
codecs are.

The selection model it owns (`Source/SelectionModel.h`, R3.3) is JUCE-free
- ids and a vector of ids - and it is out of the groups too: it is the
application layer's own, and the piece's data is still in the component's
members, so a rule about it would have to be taken back when the data
moves.

The command dispatcher (`Source/CommandDispatcher.h`, R3.4) needs JUCE too
- the label is a string and the snapshot it holds is a piece - and it is
out of the groups for the same reason the session is: it is the application
layer's mutation entry point. It is a header, so the source files the
check counts do not change (90 of them now).

An empty permitted list is a list: it forbids every project header. No group
uses one yet - the leaf rule is for the day the domain's value types move
(the plan defers that migration, section 2) - but the rule is now correct:
the checker used to skip the check when the list was empty, because an
empty array is falsy in PowerShell. R2.5 fixed that and added two
self-tests for it.

The page's group is the one that is not JUCE-free yet, and the check says
exactly what it checks: `Page.h` asks for **no JUCE header of its own**.
The JUCE the page still sees comes from the types it holds (the group's
`juce::String name` and `juce::Colour`, the envelope's and the wave's, the
sieve's presets and the tuning), not from its own code. When those leave
the domain's data, the page becomes JUCE-free in the whole sense and the
group's rule stays the same.

B4's required set is every `Source/*.cpp` that is not a selftest and whose
name says it belongs to the shell or to an engine (`MainComponent*.cpp`,
`*Engine.cpp`).

## The checker's own contract

A rule that cannot be shown to fire is not a rule the gate can rely on. The
checker therefore tests itself before it checks the tree - 37 cases, in
`scripts/check-boundaries.ps1`:

- each forbidden include fires (the JUCE umbrella header, quoted and not; a
  JUCE module header; a shell header), and the permitted ones do not (a
  header inside the group, the standard library);
- a group whose allowed list is empty forbids every project header, and may
  still use the standard library (the group's own boundary, R2.5);
- a rule file that is not in the tree is a violation, so a renamed engine
  cannot silently fall out of the boundary;
- each manifest rule fires on a broken manifest and stays quiet on a
  complete one;
- B7 fires on a hook call through `.` or `->`, and stays quiet on a hook
  definition, on a hook named in a comment, on a production file with no call
  and on the sanctioned screenshot harness;
- each manifest *reader* finds what it should: the `.jucer` entries under
  `Source/`, the right CMake target's source list across the lines, the
  Visual Studio project's `Source/` entries, and the Android app's compile
  units, including a file in a subdirectory (a tree without the generated
  project is skipped).

The self-test runs on every gate run, so a checker that stops detecting
anything fails the gate instead of passing it.

## How it fails

The check runs before the build - a boundary violation must not cost a
build. The gate's step is:

```
==> Dependency boundaries
    B1/B2 the layout engines (7 files): no JUCE header, no header outside the group
    B1/B2 the domain's numeric core (4 files): no JUCE header, no header outside the group
    B1/B2 the arc (1 file): no JUCE header, no header outside the group
    B1/B2 the arc's geometry (1 file): no JUCE header, no header outside the group
    B1/B2 the page (1 file): no JUCE header, no header outside the group
    B3 the Projucer project lists all 90 source files
    B4 the plugin's two targets carry the same 20 source files
    B5 the generated Visual Studio project lists all 90 source files
    B6 the Android build compiles all 90 source files
    B7 no production translation unit calls a *ForTest accessor (the screenshot harness in Main.cpp is the one entry point)
    dependency boundaries: 7 rules, 0 violations
```

A violation names the file, the line and the rule, and the gate stops:

```
dependency-boundary violations:
  B1/B2 the layout engines stay JUCE-free and know only each other: Source/OverlayLayoutEngine.cpp(124) includes the JUCE header 'JuceHeader.h'
FAILED: the dependency-boundary check failed
```

## What is not covered yet

- **B7 scans calls in the app's `.cpp` files, not header bodies.** A hook that
  delegates to another hook is the seam itself, not production behaviour, and
  the shell's header is where that seam lives while it shrinks. The rule's
  other half - a `*ForTest` declaration outside a designated test-access
  header - has its header now (`Source/SelfTests/SelfTestAccess.h` and
  `SelfTestPageAccess.h`); it can be enforced once the panels' hooks and the
  shell's delegation bridges have moved in.
- **The plugin still links the desktop shell.** R7.1 removed
  `MainComponent.h` from the processor and the editor - they reach the
  application through `PluginSession` - but the session's implementation still
  owns a `MainComponent`, and the check has no plugin-include rule. Extracting
  an application core is R080's job.
- **The CMake targets do not exist yet.** R079–R082 still to come; the check
  is what they will have to agree with.
- **The suites are split; the headless target is not.** R8.2-R8.4 split the
  model, the audio, the engine and the WP7 self-tests into headers. R089's
  domain-only headless target is still to come, tied to the domain wave; the
  suites still compile against the app's translation units.
- **The Android generated list.** `Builds/Android/app/CMakeLists.txt` lists
  the sources explicitly and is only rewritten by a Projucer resave, which
  the H5 wave owns. It is not checked here; B3 checks the `.jucer` it is
  generated from.

## Extending it

A new rule is a new entry in the rule table at the top of
`scripts/check-boundaries.ps1`, and a case in the self-test that shows it
firing. The rules that read the tree are written as a pure function over
the file's text (`Get-…FromText`) with a thin wrapper that reads the file,
so a rule can be tested without a tree.
