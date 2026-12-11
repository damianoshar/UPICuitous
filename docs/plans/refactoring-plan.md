# UPICuitous refactoring plan (R0–R9)

Source: `UPICuitous-docs/Refactoeing.md` - an external architectural review
of `main` at `b5368b1` (0.38.0), read 2026-11-26. It proposes 100 work items
(R001–R100), ten waves (R0–R9), a new `Source/Domain | Application | Audio |
Persistence | Presentation` tree, a modular CMake target list and a 24-PR
sequence.

This document is the repository's answer to that review: what is adopted, what
is adapted, what is deferred, and in what order. It is a plan, not a rewrite
schedule - every phase is small enough to review on its own and to abandon
without stranding the tree.

The review's own framing is right: **the split into `MainComponentSomething.cpp`
files has already happened and did not fix the concentration of responsibilities.**
Splitting the same class again into more files would repeat that mistake. The
work is to give each responsibility an owner, a lifetime and a contract.

## 1. Verified baseline

Measured on `main` at `b5368b1` (0.38.0), 2026-11-26. Total lines, as GitHub
counts them.

| File | KB | Lines |
|---|---|---|
| `Source/MainComponent.h` | 150.4 | 2,904 |
| `Source/MainComponentLayout.cpp` | 114.1 | 2,475 |
| `Source/MainComponentControls.cpp` | 111.2 | 2,691 |
| `Source/ScoreEditor.cpp` | 98.3 | 2,477 |
| `Source/MainComponentAudio.cpp` | 87.4 | 1,949 |
| `Source/MainComponentModel.cpp` | 85.7 | 2,251 |
| `Source/UpicEngine.cpp` | 76.8 | 1,632 |
| `Source/MainComponent.cpp` | 70.6 | 1,521 |
| `Source/MainComponentPiece.cpp` | 55.2 | 1,168 |
| `Source/UpicEngine.h` | 34.2 | 700 |
| `Source/UserLibrary.h` | 31.8 | 739 |
| `Source/LivePitch.h` | 31.1 | 645 |
| `Source/Arc.h` | 30.1 | 582 |

The `MainComponent` family is 13 files, **762 KB / 17,169 lines**. The test
family is 11 files, **905 KB** (`SelfTestModel.cpp` alone is 4,822 lines).

The four functions the review singles out, measured by brace matching:

| Function | Location | Lines | Review said |
|---|---|---|---|
| `resized()` | `MainComponentLayout.cpp:688` | **1,400** | ~1,500 ✓ |
| `loadFromVar()` | `MainComponentPiece.cpp:78` | **532** | ~530 ✓ |
| `renderScoreBlock()` | `MainComponentAudio.cpp:1533` | **292** | ~290 ✓ |
| `getNextAudioBlock()` | `MainComponentAudio.cpp:780` | **385** | ~750 ✗ |

`MainComponent.h` holds 18 nested types - `AudioBlock`, `TransportState`,
`OrdinaryPreviewState`, `UndoEntry`, `UpicLookAndFeel`, `AudioPreviewCallbackGate`,
`AudioMessage`, `AudioCallbackScope`, `PublishedSampleExtractPreview` and the
rest. The class is the owner of the piece, the snapshot, the engine, the
selection, the history, the transport, the preview routes, the panels and the
jobs.

Other structural facts the review depends on, verified here:

- `CMakeLists.txt:53` collects the source tree with
  `file(GLOB_RECURSE ... Source/*.cpp Source/*.h)` - no dependency boundary is
  expressed anywhere.
- `Plugin/PluginProcessor.cpp`, `Plugin/PluginEditor.cpp` and
  `Plugin/PluginSmokeTest.cpp` all `#include "MainComponent.h"` - the plugin
  cannot run without the desktop shell's header.
- All seven layout constructs (`FlowItem`, `FlowGroup`, `CardCell`, `CardLine`,
  `SpannerLayout`, `CardMetrics`, `PlacedCell`) are **local structs inside
  `resized()`** (lines 702–1479). Nothing else can see them.
- The Windows gate builds the app through **MSBuild** on
  `Builds/VisualStudio2026/UPICuitous.sln` (Projucer-generated, explicit file
  list); the plugin builds through CMake in `Builds/Plugin`; the root
  `CMakeLists.txt` serves CI and Android. **A change to the root CMake file
  alone is not covered by the Windows gate.**

## 2. Where the review and the tree differ

| Review claim | Verified | Decision |
|---|---|---|
| `getNextAudioBlock()` is ~750 lines | 385 lines | Adopt the goal, correct the size: the audio wave is justified by **ownership** (transport, snapshot, preview, device, render), not by that one function. |
| `resized()` is ~1,500 lines | 1,400 lines | Adopt - it is the single best first extraction: pure geometry, no audio, no document. |
| Move the tree into `Source/Domain/…` etc. | the Projucer project lists every file explicitly | **Adapt.** No bulk move. A file moves only when it is extracted, and each move updates the `.vcxproj` in the same commit. |
| Replace `juce::String` / `juce::var` in the domain | the piece codec *is* JSON (`juce::var`) | **Defer.** Keep JUCE value types at the codec edge. Enforce *no new* GUI dependencies instead of a type migration. The domain's data keeps its `juce::String` and `juce::Colour`; what the wave moves is the *file format* out of the data (R2.2, R2.4, R2.5, R2.6, …), type by type. |
| Enforce dependency rules with CMake targets | the gate builds through MSBuild, not CMake | **Adapt.** Enforce with a source-level dependency check in the gate first; CMake targets come later and must keep both build paths green. |
| Typed IDs (`ArcId`, `PageId`, …) | ids are plain ints in the file format | **Defer** until a specific confusion is demonstrated; if adopted, the serialized values stay ints. |
| `MainComponent.h` should reach 100–250 lines | — | **Not a quota.** The target is ownership, not a line count. |
| Plugin must not depend on the desktop shell | confirmed (`PluginProcessor.cpp:3`) | Adopt, but schedule it in R7 - it is the highest-risk change in the list and needs the plugin smoke test + pluginval gates. |

## 3. Working rules for every phase

1. **The gate is the same gate**: `.\scripts\build.ps1` must end green -
   app selftest, legacy v0.29 fixture, VST3, smoke, pluginval.
2. **The identity of the product does not move**: the golden render hash stays
   `0x6d7571bdd80e3cd9` and the legacy fixture stays `8BF28ABA7975`. A phase
   that changes either needs an explanation and an explicit decision.
3. **The selftest count never goes down**: 1,785 at the start of R0. A phase
   that removes a check must replace it with an equivalent one.
4. **Characterization before extraction** (the review's R050, and the most
   important idea in the document): a subsystem's current behaviour is written
   down as tests *before* it moves. The tests are the contract the extraction
   must keep.
5. **One phase per commit**, mechanical moves separated from semantic changes.
6. **No audio-thread allocation**: the `AllocCounter` checks stay green.
7. **No production code calls a `*ForTest` accessor.**
8. Windows-only work; no build outputs, no secrets in the tree.
9. Behaviour-preserving by default. A phase that changes what the user sees or
   hears is a feature, and belongs in a feature wave, not here.

## 4. The phases

The review's R0–R9 wave structure is sound and is adopted. What changes is the
*entry condition*: each phase starts with a characterization test, not with a
move.

| Phase | Goal | First concrete task | Review items | Exit criteria |
|---|---|---|---|---|
| **R0 Baseline** | Freeze the behaviour that must survive | Characterization tests for layout geometry, load/save round trip, transport transitions and preview routing; baseline metrics recorded here | R001–R004 | The four characterization suites exist and pass; this document carries the baseline table. |
| **R1 Low-risk extraction** | Take the pure geometry out of `MainComponent` | **Extract the card layout engine** out of `resized()` into `CardLayoutEngine` (pure, no JUCE components) | R039, R040, R054, R055, R010, R056, R089 | `resized()` applies a result instead of computing it; the layout characterization suite passes unchanged. |
| **R2 Domain boundaries** | Make the composition model testable without a GUI | The domain's numeric core loses JUCE (R2.1), then `Arc`'s codec edge and its geometry are split out | R012–R021, R084 | Domain headers depend on no GUI header; the domain tests run headless. |
| **R3 Document and commands** | One authoritative owner, one transaction per edit | `DocumentSession` façade over the existing piece model, then undo/selection behind it | R005–R010, R047, R030 | One model command = one labelled undo transaction; the revision counter advances per command. |
| **R4 Persistence** | Loading is transactional and validated | `PieceCodec` / validation split out of `loadFromVar()`; the file adapter split out of `loadFile()`/`savePieceToFile()`; the recovery snapshot's storage split out of the shell; a failed load leaves the active piece untouched | R059–R067, R090 | A malformed document fails with diagnostics and changes nothing; the v0.29 fixture still renders byte-identically. |
| **R5 UI decomposition** | Rendering, hit-testing and interaction are separate | `ScoreRenderer` + `ScoreHitTester` + a coordinate mapper, out of `ScoreEditor` | R043–R053, R058, R059 | A hit test can be run without painting; the UI checks pass unchanged. |
| **R6 Real-time audio** | The callback is an orchestrator | `TransportStateMachine`, then `SnapshotPublisher`, then `PreviewRouter`, then `AudioRuntime` | R021–R038 | The callback still allocates nothing, rejects stale events, and the golden render is unchanged. |
| **R7 Plugin and platform** | The plugin outlives its editor | Plugin processor owns the session; the editor attaches | R075–R079 | The plugin processes with no editor open; smoke and pluginval stay green. |
| **R8 Build and tests** | Boundaries enforced, suites split | A dependency-boundary check in the gate; split the 4,822-line model test | R079–R089, R097–R099 | The gate fails when a forbidden include appears; the test files are split by subsystem. |
| **R9 Integration and cleanup** | Remove the scaffolding | Delete the forwarding methods the extractions left behind | R074, R099, R100 | No dead forwarding code; the architecture note describes the tree as it is. |

R8 runs **alongside** the others: the dependency check and the test splits are
small, independent and improve every later phase.

### The 100 review items, mapped

| Review group | Items | Lands in |
|---|---|---|
| Foundation | R001–R004 | R0 |
| Application | R005–R012, R030, R069 | R3, R6 |
| Domain | R013–R020 | R2 (R013 typed IDs deferred) |
| Audio | R021–R038 | R6 |
| UI | R039–R059 | R1, R5 (R058 caches deferred until profiling) |
| Persistence | R060–R069 | R4 |
| Integrations | R070–R075 | R7, R9 |
| Platform | R076–R078 | R7 |
| Build | R079–R086 | R8 |
| Testing | R087–R098 | R0, R8 (R089 headless target lands with R2) |
| Documentation | R099, R100 | R9 |

## 5. Phase R0 in detail - the baseline

No functional change. R0 exists so that every later phase can prove it
changed nothing.

**R0.1 - the layout characterization suite.** `resized()` computes rectangles
for every card, toolbar control and panel at a given window size. Before the
engine moves, record what it produces: the component rectangles for a set of
window sizes (desktop 1600×1000, 1280×800, compact 1024×700, the minimum
supported size, and the Android portrait/landscape sizes), the card order, the
visibility decisions, and that the result is deterministic when computed twice.
The test must run without the production layout path - that is the point: the
engine becomes a pure function that the test can call.

**R0.2 - the document characterization suite.** The canonical representation of
a piece after load and after save, for the v0.29 fixture and for a piece with
every optional feature (tables, groups, sequences, channels, modulation,
workspace). This is the contract R4's codecs must keep.

**R0.3 - the transport and preview characterization suite.** The state
transitions (stopped → starting → playing → stopping), the stale-request
rejection (a stop request for session *n* must not stop session *n+1*), and
the preview route arbitration (which source interrupts which). These are the
contracts R6's `TransportStateMachine` and `PreviewRouter` must keep.

**R0.4 - the baseline metrics.** This section's tables, refreshed at the end of
R0, plus the gate line and the commit hash of the baseline.

## 6. Phase details

### 6.1 R1.1 - the card layout engine

The review's proposed first executable task, confirmed as the best one:

**What moves.** The seven local structs and the arithmetic that uses them
(lines 702–1479 of `MainComponentLayout.cpp`) become
`Source/CardLayoutEngine.h` (+ `.cpp`): `CardLayoutConstraints`,
`CardSpecification`, `CardLayoutResult`, `LayoutMetrics`, and the internal
`FlowItem` / `FlowGroup` / `CardCell` / `CardLine` / `SpannerLayout` /
`PlacedCell`.

**What stays.** `MainComponent::resized()` keeps the JUCE calls: it builds the
card specifications from the live widgets, hands them to the engine, and
applies the returned rectangles and visibility flags. The adapter is the
compatibility seam; the engine never touches a `juce::Component`.

**Constraints.** Same order, same spacing, same sizes, same visibility
decisions, desktop and Android unchanged. C++17, no new dependency, no layout
framework.

**Gate.** The R0.1 characterization suite passes unchanged (same rectangles,
same order, same visibility), the full gate is green, and the golden render
and legacy fixture are untouched.

**Deliverables.** The engine + the adapter, the characterization suite, before
and after metrics for `resized()` and the file, and an architecture note for
the new boundary.

**Shipped (R1.1, 2026-11-26).** The engine is `Source/CardLayoutEngine.{h,cpp}`
(705 lines: 140 header + 565 implementation); the adapter is the card/strip
section of `resized()`. `resized()` went from 1,400 to 1,051 lines and
`MainComponentLayout.cpp` from 2,475 lines / 114,402 bytes to 2,127 lines /
100,013 bytes (-348 lines, -14,389 bytes). The engine depends on `<vector>`,
`<algorithm>` and `<cmath>` only. The five-viewport component-tree digest was
identical before and after the extraction. See
[`card-layout-engine.md`](card-layout-engine.md) for the boundary.

### 6.2 R1.2 - the bottom layout engine

**What moves.** The bottom half of `MainComponent::resized()` becomes
`Source/BottomLayoutEngine.h` (+ `.cpp`): the editor height budget (the
150/110/300/240 dp rules, the 42% cap, the 6 px gap), the view bar's row,
each editor column (bank manager, preset row, focus button, editor), the
voice strip and voice column, the tab strip, the arc list's width rule
(300 dp, with 240 dp kept for the canvas) and the workspace splitter's
position.

**What stays.** `MainComponent::resized()` keeps the JUCE calls: it builds the
specification from the UI state and applies the rectangles. The focus views
call the engine's `layoutEditorColumn()` / `layoutTabStrip()` directly.
`PageWorkspace::boundsForCanvas()` and the canvas translation stay
component-side, because they are the workspace's own two-canvas rule.

**Constraints.** Same order, same spacing, same sizes, same visibility
decisions, including the controls that are hidden but keep their previous
bounds (PM, the score's focus button, the arc-list toggle) and the workspace
toggle's empty bounds. C++17, no new dependency, no layout framework.

**Gate.** The new R1.2 characterization suite (71 checks) passes unchanged,
the R0.1 suite is untouched, the full gate is green, and the golden render
and legacy fixture are unchanged.

**Shipped (R1.2, 2026-11-26).** The engine is `Source/BottomLayoutEngine.{h,cpp}`
(374 lines: 101 header + 273 implementation); the adapter is the bottom
section of `resized()`. `resized()` went from 1,051 to 989 lines and
`MainComponentLayout.cpp` from 2,127 lines / 100,013 bytes to 2,066 lines /
96,558 bytes (-61 lines, -3,455 bytes). The engine includes `<vector>`,
`<algorithm>` and `<cmath>` only and no JUCE header. The seven-viewport
component-tree digest was identical before and after the extraction. See
[`bottom-layout-engine.md`](bottom-layout-engine.md) for the boundary.

### 6.3 R1.3 - the overlay layout engine

**What moves.** The three in-app overlay cards (the audio device selector,
the MIDI + OSC settings and the "clear page?" warning) become
`Source/OverlayLayoutEngine.h` (+ `.cpp`): each card's padding, title row,
button row and the rows of its contents.

**What stays.** `MainComponent::layoutOverlays()` keeps the backdrops, the
visibility rules and every `setBounds()`. The card's frame stays with the
overlay component, because the overlay paints it.

**Also.** The rectangle the engines share moves into `Source/LayoutRect.h`:
the plain `upic::layout::Rect` and the `juce::Rectangle` semantics the
three engines need, so they cannot drift apart. The bottom engine's own
copies are gone.

**Constraints.** Same order, same spacing, same sizes, same visibility
decisions. The four MIDI Learn buttons keep the name "Learn", because the
button icons are chosen by the name. C++17, no new dependency.

**Gate.** The new R1.3 characterization suite (76 checks) passes unchanged,
the R0.1 and R1.2 suites are untouched, the full gate is green, and the
golden render and legacy fixture are unchanged.

**Shipped (R1.3, 2026-11-26).** The engine is
`Source/OverlayLayoutEngine.{h,cpp}` (187 lines: 64 header + 123
implementation) and the shared rectangle is `Source/LayoutRect.h` (79
lines). `layoutOverlays()` went from 100 to 73 lines, `resized()` from 989
to 980 lines, and `MainComponentLayout.cpp` from 2,066 lines / 96,558
bytes to 2,088 lines / 95,830 bytes (+22 lines: 45 of them are the
suite's hooks in the same file; -728 bytes). The four-viewport
component-tree digest was identical before and after the extraction. See
[`overlay-layout-engine.md`](overlay-layout-engine.md) for the boundary.

### 6.4 R8.1 - the dependency-boundary check

**What moves.** Nothing moves. R8.1 adds the check §2 promised: the
dependency rules are enforced by a source-level check in the gate, because
the Windows gate does not build through the root CMake file that the
review's CMake target split would touch.

**The rules.** B1: the layout engines include no JUCE header. B2: they
include no app header outside the engine group. B3: `UPICuitous.jucer`
lists every `Source/*.cpp`. B4: the plugin's two CMake targets carry the
same, complete source list. B5: the generated Visual Studio project lists
every `Source/*.cpp`.

**The checker's own contract.** The checker tests itself before it checks
the tree - 18 cases, one per rule and one per manifest reader - so a rule
that cannot be shown to fire fails the gate instead of passing it.

**Gate.** The check is green on the tree, the gate *fails* on a forbidden
include, on a source file the `.jucer` does not know and on a source missing
from the plugin's list, and the full gate is green with the new step.

### 6.5 R2.1 - the domain's numeric core

**What moves.** Nothing moves. R2.1 takes the JUCE umbrella header out of
the domain's numeric core: `UpicConstants.h` (the units),
`PieceLimits.h` (the validation), `UpicMath.h` (the conversions and the
lookups) and `Ids.h` (the id helpers).

**What stays.** Everything else. The three numeric helpers those headers
used (`juce::jmax`, `juce::jmin`, `juce::jlimit`) are the standard library's,
with the same expressions and therefore the same results.

**The contract.** A suite of the domain's own, written before the move:
`Source/SelfTests/SelfTestDomain.cpp`, 61 checks that exercise the domain through the
domain's headers alone - no `MainComponent`, no window, no component tree.

**Gate.** The suite passes unchanged, the rest of the selftest is untouched,
the golden render and the legacy fixture are unchanged, the full gate is
green, and the gate's second JUCE-free group is this one - a JUCE header in
any of the four headers fails the gate before the build.

### 6.6 R2.2 - the arc's codec edge

**What moves.** The arc's file format leaves the class: `Arc::toVar()` and
`Arc::fromVar()` become `upic::arcToVar (const Arc&)` and `upic::arcFromVar
(const juce::var&)` in the new `Source/ArcCodec.h`. `Source/Arc.h` loses
the JUCE umbrella header and the three numeric helpers it used for it.

**What stays.** The file format: the property names, their order, the
optional keys a default arc does not write and the clamps a crafted file
gets. The bodies are the old members, body for body. The plan keeps the
JUCE value types at the codec edge (R2).

**The contract.** A suite of the arc's own, written before the move:
`Source/SelfTests/SelfTestArc.cpp`, 87 checks that reach the arc through the
domain's headers alone - no `MainComponent`, no window, no component tree.
It pins the transformations, the interpolation and the codec, including
the file's short keys.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, the full
gate is green, and the gate's third JUCE-free group is the arc - a JUCE
header in `Arc.h` fails the gate before the build.

### 6.7 R2.3 - the arc's geometry

**What moves.** The page-as-a-surface operations move out of `Arc.h` into
the new `Source/ArcGeometry.h`: the frame (the page's normalised space),
the scope and its bounds, the pitch centre, the rule that writes a moved
point back, and the six operations - the rotation, the two mirrors, the
scale, the alignment, the repeat.

**What stays.** The arc's data in `Arc.h`: the points, the material, the
settings, the four classical transformations and the interpolation. The
direction is the point: the geometry knows the arc, the arc does not know
the geometry. This is the review's R012.

**The contract.** A suite of the geometry's own, written before the move:
`Source/SelfTests/SelfTestArcGeometry.cpp`, 58 checks that reach the geometry
through the domain's headers alone - no `MainComponent`, no window, no
component tree. It pins the frame, the bounds, the pitch centre, the
write-back rule and each transform with its edges and its invariants.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, the full
gate is green, and the gate's fourth JUCE-free group is the geometry.

### 6.8 R2.4 - the page's codec edge

**What moves.** The page's file format moves out of `Page.h` into the new
`Source/PageCodec.h`: `juce::var toVar()` and `static Page fromVar()`
become `upic::pageToVar (const Page&)` and `upic::pageFromVar (const
juce::var&, int* renamedIds)`. The bodies are the old members, body for
body. The page's own code loses JUCE with them: the numeric helpers it
used are the standard library's, and `Page.h` no longer includes
`<JuceHeader.h>`.

**What stays.** The page's data and its rules in `Page.h`: the arcs, the
zones, the four frequency spaces, the groups, the ambitus, the warp and
the time map. The JUCE the page still sees comes from the types it holds
(the group's `juce::String name` and `juce::Colour`), not from its own
code - that is the next step of the wave.

**The contract.** A suite of the edge's own, written before the move:
`Source/SelfTests/SelfTestPageCodec.cpp`, 73 checks that reach the page through the
domain's headers alone. It pins the keys and their order, the optional
keys, the clamps, the ids, the caps, the group's membership and the round
trip.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, the full
gate is green, and the gate's fifth group is the page.

### 6.9 R2.5 - the arc group's codec edge

**What moves.** The group's file format moves out of `ArcGroup.h` into the
new `Source/ArcGroupCodec.h`: `juce::var toVar()` and `static ArcGroup
fromVar()` become `upic::arcGroupToVar (const ArcGroup&)` and
`upic::arcGroupFromVar (const juce::var&, int fallbackId)`. The bodies are
the old members, body for body.

**What stays.** The group's data in `ArcGroup.h`: the id, the name, the
colour, the membership, the mute, the solo, the gain, the transpose and the
four bank ids - and the render-time override beside it. The name and the
colour stay JUCE's: the plan defers replacing the domain's value types
(§2), so `ArcGroup.h` still asks for the JUCE header and the group is not
one of the gate's JUCE-free groups.

**The contract.** A suite of the group's own, written before the move:
`Source/SelfTests/SelfTestArcGroup.cpp`, 43 checks that reach the group through the
domain's headers alone. It pins the keys and their order, the optional keys,
the id, the name, the colour, the membership, the clamps and the round trip.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.10 R2.6 - the envelope's codec edge

**What moves.** The envelope's file format moves out of `Envelope.h` into the
new `Source/EnvelopeCodec.h`: `juce::var toVar()` and `static Envelope
fromVar()` become `upic::envelopeToVar (const Envelope&)` and
`upic::envelopeFromVar (const juce::var&, int fallbackId)`. The bodies are
the old members, body for body.

**What stays.** The envelope's data in `Envelope.h`: the id, the name, the
colour, the points, the lookup the render walks and the five presets. The
name and the colour stay JUCE's: the plan defers replacing the domain's
value types (§2), so `Envelope.h` still asks for the JUCE header and the
envelope is not one of the gate's JUCE-free groups.

**The amplitude table comes along.** `AmplitudeTable` is an alias for
`Envelope` - the two banks share the type, the editor and the format - so
the table's file format *is* the envelope's, and the table's four call sites
move with it.

**The contract.** A suite of the envelope's own, written before the move:
`Source/SelfTests/SelfTestEnvelopeCodec.cpp`, 31 checks that reach the envelope
through the domain's headers alone. It pins the keys and their order, the
defaults the file uses (which are not the defaults the data uses), the id
(which is not clamped at all), the points and their clamps, the cap and the
round trip.

**One fix comes with it.** `Envelope.h` used `SegmentCursor` and
`followSegment` without including the header that declares them
(`Source/UpicMath.h`), so it only compiled when something else had included
it first. The header now says what it uses - the same include `Arc.h` and
`Channel.h` already have.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.11 R2.7 - the wave's codec edge

**What moves.** The wave's file format moves out of `Waveform.h` into the
new `Source/WaveformCodec.h`: `juce::var toVar()` and `static Waveform
fromVar()` become `upic::waveformToVar (const Waveform&)` and
`upic::waveformFromVar (const juce::var&, int fallbackId)`. The bodies are
the old members, body for body.

**What stays.** The wave's data in `Waveform.h`: the id, the name, the
colour, the table of samples, the generators and the lookup the oscillator
reads. The name and the colour stay JUCE's: the plan defers replacing the
domain's value types (§2), so `Waveform.h` still asks for the JUCE header
and the wave is not one of the gate's JUCE-free groups.

**The contract.** A suite of the wave's own, written before the move:
`Source/SelfTests/SelfTestWaveCodec.cpp`, 29 checks that reach the wave through the
domain's headers alone. It pins the keys and their order, the defaults the
file uses (which are not the defaults the data uses), the id (which is not
clamped at all), the table (its length, its cap, and the fact that its
values are not clamped) and the round trip.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.12 R2.8 - the channel's codec edge

**What moves.** The channel's file format moves out of `Channel.h` into the
new `Source/ChannelCodec.h`: `juce::var toVar()` and `static Channel
fromVar()` become `upic::channelToVar (const Channel&)` and
`upic::channelFromVar (const juce::var&, int fallbackId)`. The bodies are
the old members, body for body.

**What stays.** The channel's data in `Channel.h`: the id, the name, the
colour, the gain, the mute, the solo, the gain curve, the allocation-free
lookup, the resolved mixer (`ChannelMix`) and the build of it. The name and
the colour stay JUCE's: the plan defers replacing the domain's value types
(§2), so `Channel.h` still asks for the JUCE header and the channel is not
one of the gate's JUCE-free groups.

**The contract.** A suite of the channel's own, written before the move:
`Source/SelfTests/SelfTestChannelCodec.cpp`, 54 checks that reach the channel through
the domain's headers alone. It pins the keys and their order (and the ones
that are left out when they are at their default), the clamps (the id is
clamped, unlike the envelope's and the wave's), the name and its 64-character
cut, the gain, the curve and the round trip.

**One fix comes with it.** `Piece.h` holds a `std::vector<Channel>` but did
not include `Channel.h` - it got the type because `UpicModel.h` includes
`Channel.h` before it includes `Piece.h`. The header now says what it uses.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.13 R2.9 - the sample slot's codec edge

**What moves.** The sample slot's file format moves out of `Sample.h` into
the new `Source/SampleCodec.h`: `juce::var toVar()`, `juce::var toVar (bool
includeAudio)`, `static SampleSlot fromVar()` and `juce::MemoryBlock
toPcm16()` become `upic::sampleSlotToVar (const SampleSlot&)`,
`upic::sampleSlotToVar (const SampleSlot&, bool includeAudio)`,
`upic::sampleSlotFromVar (const juce::var&, int fallbackId)` and
`upic::sampleSlotToPcm16 (const SampleSlot&)`. The bodies are the old
members, body for body.

**What stays.** The slot's data and behaviour in `Sample.h`: the id, the
name, the rate, the shared audio buffer, the direction, the base pitch, the
level, the gain, the trim, the fades, the region's lookup and the material's
edits. The name stays JUCE's: the plan defers replacing the domain's value
types (§2), so `Sample.h` still asks for the JUCE header and the sample slot
is not one of the gate's JUCE-free groups.

**The PCM conversion comes along.** `toPcm16` *is* the format - it is the
PCM16 encoding the file's base64 carries, and the recovery snapshot writes
the same bytes to its sidecar. Leaving it in the data header would have
left half the format behind.

**The file reading is still in the domain.** `loadSampleFile` reads a
`juce::File` and decodes it. Reading a file is an edge of its own.

**The contract.** A suite of the sample slot's own, written before the move:
`Source/SelfTests/SelfTestSampleCodec.cpp`, 71 checks that reach the slot through the
domain's headers alone. It pins the keys and their order (and the ones that
come only when they carry something), the clamps, the defaults the file uses
(which are not the defaults the data uses), the two size checks the payload
gets and the duration cap.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.14 R2.10 - the tuning's codec edge

**What moves.** The tuning's file format moves out of `Tuning.h` into the
new `Source/TuningCodec.h`: `juce::var toVar()` and `static Tuning
fromVar()` become `upic::tuningToVar (const Tuning&)` and `upic::tuningFromVar
(const juce::var&)`. The bodies are the old members, body for body.

**What stays.** The tuning's data and behaviour in `Tuning.h`: the name, the
degrees, the base note and the custom flag, the degree-to-cents and
cents-to-degree mappings, the step and MIDI conversions, the snap, the range
test, the axis steps and the description. The name stays JUCE's: the plan
defers replacing the domain's value types (§2), so `Tuning.h` still asks for
the JUCE header and the tuning is not one of the gate's JUCE-free groups.

**The Scala importer is still in the domain.** `parseScalaTuning` and its
helpers read a Scala file. Reading a file is an edge of its own - the same
way the sample's file reading is.

**The contract.** A suite of the tuning's own, written before the move:
`Source/SelfTests/SelfTestTuningCodec.cpp`, 46 checks that reach the tuning through the
domain's headers alone. It pins the keys and their order, the clamps, the
rules a scale has to follow (the base is 0 cents, the degrees must rise,
they live in one octave, there are at most 256 of them) and the rule that a
broken tuning falls back to the default WHOLE.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.15 R2.11 - the sieve zone's codec edge

**What moves.** The sieve zone's file format moves out of `Sieve.h` into the
new `Source/SieveCodec.h`: `juce::var toVar()` and `static SieveZone
fromVar()` become `upic::sieveZoneToVar (const SieveZone&)` and
`upic::sieveZoneFromVar (const juce::var&)`. The bodies are the old
members, body for body.

**What stays.** The zone's data and behaviour in `Sieve.h`: the id, the time,
the frequency range, the modulus, the remainders, the time grid and the
stickiness, plus the containment test, the effective stickiness, the preset
library, the quantisation that uses the zones and the freehand curve
simplification.

**The contract.** A suite of the sieve zone's own, written before the move:
`Source/SelfTests/SelfTestSieveCodec.cpp`, 65 checks that reach the zone through the
domain's headers alone. It pins the keys and their order (and the two that
come only when they carry something), the order independence of the times
and the frequencies, the clamps, the defaults the file uses (which are not
the defaults the data uses), the folding of the remainders into the modulus
and the rule that the codec does not touch the id.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.16 R2.12 - the performance sequence's codec edge

**What moves.** The performance sequence's file format moves out of
`Performance.h` into the new `Source/PerformanceCodec.h`: `juce::var
toVar()` and `static PerformanceSequence fromVar()` become
`upic::performanceSequenceToVar (const PerformanceSequence&)` and
`upic::performanceSequenceFromVar (const juce::var&, int fallbackId)`. The
bodies are the old members, body for body.

**What stays.** The sequence's data and behaviour in `Performance.h`: the
point, the id, the name, the points and the loop flag, plus the length of
the sequence, the position the performance is at, the loop time and the
modulation factor. The name stays JUCE's: the plan defers replacing the
domain's value types (§2), so `Performance.h` still asks for the JUCE header
and the performance sequence is not one of the gate's JUCE-free groups.

**The header now stands on its own.** `Performance.h` uses
`kMaxPageSeconds` but used to ask for `UpicConstants.h` only through the
include order of the files that happened to include it first. It now asks
for it itself - a fix the phase's suite found.

**The contract.** A suite of the performance sequence's own, written before
the move: `Source/SelfTests/SelfTestPerformanceCodec.cpp`, 48 checks that reach the
sequence through the domain's headers alone. It pins the keys and their
order (and the one that comes only when the sequence does not loop), the
point's own three keys, the clamps, the cut of the name, the sort of the
points and the rule that an absent id takes the fallback.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.17 R2.13 - the frequency space definition's codec edge

**What moves.** The frequency space definition's file format moves out of
`FreqSpace.h` into the new `Source/FreqSpaceCodec.h`: `static juce::var
pointsToVar()`, `juce::var toVar (int index) const` and `static FreqSpaceDef
fromVar()` become `upic::freqSpacePointsToVar (const std::vector<TablePoint>&)`,
`upic::freqSpaceDefToVar (const FreqSpaceDef&, int index)` and
`upic::freqSpaceDefFromVar (const juce::var&)`. The bodies are the old
members, body for body.

**What stays.** The definition's data and behaviour in `FreqSpace.h`: the
preset, the editable flag, the table, the staircase and the inversion, plus
`isDefault`, `log2At`, the presets, the range of a space and the
render-time lookup table.

**The points helper came along.** `pointsToVar` is how the table's points
are written - it is the format, and the writer's only use of it was the
table.

**The contract.** A suite of the definition's own, written before the move:
`Source/SelfTests/SelfTestFreqSpaceCodec.cpp`, 47 checks that reach the definition
through the domain's headers alone. It pins the keys and their order (and
the ones that come only when they carry something), the point's own two
keys, the Hz the points carry, the clamps, the rules a table has to follow
(two points, the points in order) and the rule that the space index is
written but not read.

**The end of the sweep.** This is the last of the domain headers that
carried a file format: a sweep of `Source/` for `toVar` and `fromVar` now
finds only two comments in the codec headers. The whole piece format lives
at the edge.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.18 R3.1 - the document session

**What moves.** The document's own state leaves `MainComponent` and moves
into the new `Source/DocumentSession.h`: the model epoch, the model
revision and the piece's unsaved flag become `upic::DocumentSession`'s
`epoch()`, `revision()` and `isDirty()`, with `markChanged (bool
affectsPiece)`, `markSaved()` and the two reads beside them. The
component's `markModelChanged()`, `pieceHasUnsavedChanges()` and
`markPieceSaved()` keep their names and their meaning and become the
shell's way of asking the session.

**What stays.** The piece's data in the component's members (the
waveforms, the envelopes, the pages, the arcs, the channels, the sample
slots, the tuning, the sieve), the undo history, and the selection. They
come behind the session in R3.

**The ten read sites.** The status timer, the snapshot publisher, the
audio thread, the recovery snapshot, the saver (twice), "make unique"
(twice) and the undo transaction (twice) now ask the session.

**Why the revision and the epoch stay two counters.** They move together,
but they answer different questions for different threads: the revision is
the document's own counter (the status timer, the recovery snapshot, the
saver, "make unique", the undo transaction), the epoch is the audio
thread's "the model moved" signal. One thread must not have to know about
the other's users.

**The contract.** A suite of the session's own, written before the move:
`Source/SelfTests/SelfTestDocumentSession.cpp`, 30 checks that read the document's
state through one door. It pins the fresh document, what one model change
does, what a change that does not affect the piece does, what saving does,
the undo rule the revision backs, that an undo and a redo are model
changes, and that two documents share nothing.

**The class needs no JUCE.** Three counters: `<atomic>` and `<cstdint>`.
The undo history will bring JUCE with it.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.19 R3.2 - the undo history

**What moves.** The document's history leaves `MainComponent` and moves into
`Source/DocumentSession.h`: the undo stack, the redo stack, the pending
snapshot of the open transaction and the two bounds (50 steps, 64 MB)
become the session's own. `MainComponent`'s `UndoEntry` becomes the session's
private `Entry`, and `estimateModelBytes()` - the size of a snapshot, which
the memory bound counts - moves with it.

**What stays.** The shell's half of the undo: the gain slider's flag, the
selection (the selected wave, envelope, amplitude table, sequence and sample
slot), the transport (an undo does not silence the app) and the messages
("Undo: <label>", "The undo could not be applied"). The component installs
the session's two doors in its constructor - `capturePieceModel()` and
`restorePieceModel()` - and the restore goes through the normal loader, so an
undone piece gets the same checks and the same limits as a loaded one.

**The contract.** A suite of the history's own, written before the move:
`Source/SelfTests/SelfTestUndoHistory.cpp`, 59 checks. It pins the fresh document, one
edit, the undo, the redo, an undo with nothing to undo, the new branch, the
open transaction, the two bounds, the selection and the transport.

**The class needs JUCE now.** The labels are strings and the snapshots are
pieces, so the session asks for `<JuceHeader.h>` and `Piece.h`. It stays out
of the boundary check's JUCE-free groups, as it already did.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.20 R3.3 - the selection model

**What moves.** The document's selection leaves `MainComponent` and moves
behind the session: the nine members that said what the user is working on
- the selected wavetable, envelope, amplitude table, performance sequence,
group, mixer channel and sample slot, the arc the canvas points at, and
the arc selection the arc-list panel last showed - become
`upic::SelectionModel`'s, in the new `Source/SelectionModel.h`. The session
owns that class and has one door for it, `selection()`, beside the
revision, the epoch, the unsaved flag and the history.

**What stays.** The piece's data in the component's members, the canvas's
own multi-selection (the `ScoreEditor` owns it - the model carries the
mirror the panel and the toolbar follow), the transport and the messages.
The selection's *meaning* did not change: the same defaults, the same
fallbacks, the same loader behaviour.

**The contract.** A suite of the selection's own, written before the move:
`Source/SelfTests/SelfTestSelection.cpp`, 27 checks. It pins the fresh document, what
a load does to the selection, what deleting the selected item does to it,
that two documents keep their own selection, and that a load leaves no arc
selected.

**The class needs no JUCE.** The selection is ids and a vector of ids: it
asks for `<vector>` and nothing else. It is not in the boundary check's
JUCE-free groups either - it is the application layer's own, like the
session that owns it.

**Gate.** The suite passes unchanged, the rest of the selftest is
untouched, the golden render and the legacy fixture are unchanged, and the
full gate is green.

### 6.21 R3.4 - the command dispatcher

**What moves.** The way the model changes moves behind a new class,
`Source/CommandDispatcher.h`. `upic::CommandDispatcher` owns the command:
its label, the snapshot of the state from before the change, the flag
that says whether the command changed anything, and the rule that says
what a change means. The session owns the dispatcher and installs its
four doors - the capture (the piece from before the command), the commit
(the undo step) and the two halves of the change report (the epoch and
the revision).

`DocumentSession::pendingEdit_`, `pendingLabel_` and `pendingRevision_`
become the dispatcher's; `DocumentSession::beginEdit()`, `endEdit()` and
`hasOpenEdit()` become `CommandDispatcher::beginCommand()`,
`endCommand()` and `isCommandOpen()`; and the session's `markChanged()`
becomes `reportChange()` - the shell's way of asking for the change
report. The history's bookkeeping (the step, the redo stack, the bounds)
stays with the session, in `commitStep()`.

**What stays.** The call sites. The about eighty `markModelChanged()`
sites and the twenty-odd `beginEdit()` / `endEdit()` pairs keep their
names and their places, and the component's methods keep their names
too: `beginEdit` and `endEdit` are the shell's way of asking the session
for a command, `markModelChanged` is the shell's way of asking for the
change report.

**The semantics.** One command = one labelled undo transaction = one
revision:

- a change inside a command moves the **epoch** at once (the audio
  follows the gesture while it is drawn) and moves the **revision** when
  the command ends (the document changed once);
- a change outside a command is a change of its own: there is no
  transaction to put it in, so the epoch and the revision move straight
  away;
- a command that changes nothing is not an undo step and moves no
  counter.

**What changes for the user.** Nothing: the revision is an internal
counter. The five places that asked "did the model move?" ask the epoch
now - the status timer, the snapshot publisher, the saver, the recovery
snapshot and "make unique" - because the epoch is the signal that moves
with every change and the revision is the document's own counter (it
moves once per command). With the revision as the trigger, a drag's
snapshot would be published only when the mouse came up: the audio would
follow the gesture at the end of it, not while it is drawn. The saver
needs the same signal - a change that is still inside a command has to
be noticed, or the app would forget that the piece on the disk is older
than the one on the screen.

**The contract.** A suite of the command's own, written before the move:
`Source/SelfTests/SelfTestCommands.cpp`, 29 checks. It pins a change outside a
command, a change that does not affect the piece, one command, a command
with two changes, a command that changes nothing, two commands, a
command that was never closed, two documents and the undo.

One expectation changes with the move, and the plan says so here, before
the move: a command with two changes advances the revision by two before
the move and by one after it - that is the wave's exit criterion. Two
checks are added: the epoch follows the change inside the command, and
the revision waits for the command to end.

**The class needs JUCE.** The label is a string and the snapshot it
holds is a piece, so the dispatcher asks for `<JuceHeader.h>` and
`Piece.h`. It is the application layer's own, like the session that owns
it, and it stays out of the boundary check's JUCE-free groups.

**The mechanical check.** `upic_check_r34_dispatcher.ps1` proves that
the move changed the owner of the change report and nothing else: 120
source files identical, the history's bookkeeping identical (12 lines)
after the renames the move needs, the session's old transaction doors gone,
the five readers asking the epoch, the 109 mentions of
`markModelChanged` in the `.cpp` files untouched, and the production
code not calling the test-only door.

**What is still open.** The model still changes through
`markModelChanged()` at the end of about eighty call sites: each of them
is a change of its own, not a command with a label. The mechanism is
there - the dispatcher is the only way into the document - but the call
sites are not commands yet. That is R3.5, and the wave's exit criterion
is reached there.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.22 R3.5 - the edits become commands

**What moves.** The edits that still change the piece without a command.
R3.4 gave the document one way in; this phase makes the shell use it for
every user edit that changes the piece. Twenty of them are left, and they
are the controls added after the undo stack was built: the page
sequencer, the workspace split, the live pitch and reverse, the
modulation and step controls, the page's ambitus, acceleration and four
frequency spaces, the arc's space, the arc list's reverse and mode, the
sample's reverse, level and pitch, the tuning and the capture.

**The helper.** A gesture and a one-shot need the same thing - a command
that is open exactly once - so the shell gets one method: `runEdit
(label, fn)`. If a command is already open (a drag, a caller that
groups), it just runs `fn`; otherwise it opens the command with the
label, runs `fn` and closes it. A drag opens on drag start and closes on
drag end; a slider's value change inside the drag joins the drag's
command. This is the "standalone" pattern the channel gain already uses,
formalized for every edit.

**The rule.** A command carries the state the snapshot carries (the
`PieceModel`). The loop page is not in the piece, so its toggle stays a
change of its own. The two pitch modes are in the piece (they are written
into the file), so the live and the sample pitch selectors are commands
even though the engine holds them. A load, an undo or redo restore and a
recovery replace the document; they are not edits, they are not undoable,
and they stay changes of their own.

**The edits and their labels.**

| edit | site | label | gesture |
|---|---|---|---|
| the page sequencer | `seqBtn` | Sequence the pages | one-shot |
| the workspace split | `WorkspaceSplitter` | Resize the workspace | drag |
| the live pitch | `livePitchBox` | Live pitch | one-shot |
| the live reverse | `liveRevBtn` | Live reverse | one-shot |
| the wave use | `modUseBox` | Wave use | one-shot |
| the modulation rate | `modRateSlider` | Modulation rate | drag |
| the modulation depth | `modDepthSlider` | Modulation depth | drag |
| the stepped pitch | `stepBtn` | Step the pitch | one-shot |
| the step divisions | `stepDivSlider` | Step divisions | drag |
| the page's spaces | `spaceDefBox[]` | Frequency space | one-shot |
| the arc's space | `spaceBox` | Arc frequency space | one-shot |
| the page's ambitus | `ambitusBox` | Page ambitus | one-shot |
| the page's acceleration | `warpSlider` | Page acceleration | drag |
| the arc list's reverse | `ArcListPanel::onReverseToggled` | Arc reverse | one-shot |
| the arc list's mode | `ArcListPanel::onModeChosen` | Arc pitch mode | one-shot |
| the sample's reverse | `revBtn` | Reverse the material | one-shot |
| the sample's level | `levelSlider` | Slot level | drag |
| the sample's pitch | `samplePitchBox` | Sample pitch | one-shot |
| the tuning | `applyTuning()` | Tuning | one-shot |
| the capture | `finalizeCapture()` | Capture the material | one-shot |

**What stays raw, and why.** The loop toggle (`markModelChanged
(false)`), the page box (a page switch is navigation, not an edit), a
load, an undo or redo restore, a recovery, the refresh helpers that run
inside their caller's command, and the workspace open and close - which
changes the piece's layout but does not mark the model today, and this
phase does not add a mark. A change outside a command is legal; R3.4
defined what it means.

**The contract.** `Source/SelfTests/SelfTestModelCommands.cpp`, written before the
move. It drives the edits through the shell's own doors (the named
controls, the public methods, and the three doors added with the move -
the workspace split's drag and the arc list's two per-arc controls), the
way the audio and model suites already do. It pins today's behaviour -
the counters move, the piece is unsaved, there is no undo step - and
after the move each edit is one step with its label, the revision
advances once, and the epoch follows every change inside the command.
The live reverse has two changes in one callback: one step, the epoch +2
and the revision +1.

Nineteen of the twenty edits are driven by the suite: the tuning, the
page sequencer, the live pitch and reverse, the wave use, the
modulation rate and depth, the stepped pitch, the step divisions, the
page's spaces, the arc's space, the page's ambitus and acceleration, the
arc list's reverse and mode, the sample's reverse, level and pitch, and
the workspace split. The capture is the one the suite cannot drive - it
needs live audio - and the plan says so rather than pretending the suite
covers it.

**The mechanical check.** Every `markModelChanged` in the shell is
inside a command now, except the six that are named as raw above: the
loop toggle, the page box, the load, the undo or redo restore, the
recovery, and the test door that installs a sample slot. The twenty
callbacks are each inside a `runEdit` or between a drag's begin and end,
the production code does not call a test-only door, and the diff outside
the converted callbacks is empty.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.23 R4.1 - the document's codec

**What moves.** The document's read side moves out of
`MainComponent::loadFromVar()` into the new `Source/PieceCodec.h`: the
decode, the migration and the validation of a piece file, and the repairs
the loader makes when a document is not quite right. The codec hands back
a *candidate* - a `PieceModel` - and what it found out about the document
(the parts that did not make it in, the ids that were renumbered, the
references that were put back), and the caller puts the candidate in
force.

`Source/Piece.h` keeps the piece as data (`PieceModel`) and loses the
file format: `pieceToVar()` moves to `PieceCodec.h`, body for body, so
the piece's format lives in one file - the same place every other format
in the app lives (`PageCodec.h`, `ArcCodec.h` and their neighbours).

**What stays.** `MainComponent::loadFromVar()` keeps the *commit*: the
swap under the model lock, the selection, the controls, the engine, the
snapshot publication, the messages and the unsaved flag. And `loadFile()`
keeps the file adapter (the size cap, the JSON parse and the guard
around the parse). (R4.2 moved that half into an edge of its own - §6.24.) The load is transactional today and stays so: the
document is read into temporaries first, and the active piece is touched
only when the document really is a piece.

**The one change.** `pieceToVar()` writes the two pitch modes only when
the piece carries one. A document that carries none (an old piece)
leaves the session's mode alone - which is what the loader already did,
and what the old writer happened to lose on the way out. A live piece
always carries its modes, so the golden render and the v0.29 fixture do
not move.

**The diagnostics.** The review asks for structured load errors rather
than a single success flag (§32). The plan defers the type migration
(§2), so the diagnostics carry the JUCE types the edge already uses:
`PieceDiagnostics` holds the two messages the user is told (the parts
that did not make it in, the parts that were adjusted) and the counts
behind them. The wording of the messages does not change by a character.

**The contract.** `Source/SelfTests/SelfTestPieceCodec.cpp`, written before the
move. It pins what the loader does to a document today: what it refuses
(a document that is not a piece is refused, and the piece is left alone),
the defaults an old document gets, the clamps the numbers get, the sieve
remainders that are folded into the sieve, the caps (what does not fit
is dropped, and the user is told), the ids that are renumbered, the
references that are put back, the modulator loop that is broken, the
material's Ref that moves from the arc to the slot (M5), the workspace
layout that comes back with the document, the pitch modes, the round trip
and the unknown keys a document may carry.

The suite reaches the loader through one door, so the move touches the
suite in one place and the checks themselves do not change. After the
move the door is the codec, and the suite reaches the document's format
without a window, a component tree or an audio device.

**The mechanical check.** The codec holds the parse, the repairs and the
defaults, and the component holds the commit: the diff outside
`loadFromVar()`'s two halves is empty, the production code does not call
a test-only door, and the format's output is unchanged - the golden
render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.24 R4.2 - the document's file adapter

**What moves.** The document's file adapter moves out of the shell into the
new `Source/DocumentRepository.h`: the reader (the size cap, the read, the
JSON parse and the guard around the parse) and the writer (the JSON build,
the measurement, the refusal and the write). The review asks for the file
picking and the document's I/O to be separate (R064), and the adapter is
step 1 of the review's loading pipeline (§32) - "Read document: file
adapter and size limits".

The edge reads a document from a picked source and writes a piece to a
picked destination, and it owns the size limits and the words of the
refusals that belong to the file. The piece's *format* is the codec's
(R4.1) and the *commit* is the shell's, so the pipeline is the review's:
read (the edge), decode, migrate and validate (the codec), commit (the
shell).

**What stays.** The shell keeps the file picking (the chooser), the commit
(`loadFromVar()` and `commitPieceModel()`) and the app-state wording: "Not
a UPIC piece (the JSON is broken) - the current piece was kept", "This
file is not a UPIC piece - the current piece was kept" and "Saved X". The
edge says what happened; the shell words it for the user.

**The one change.** None in the behaviour. The duplication is gone: the
"Piece too large to save (X, the limit is Y) - shorten the capture or the
sample, or export the audio to a WAV instead" message was written twice -
once in the window's worker and once in the synchronous saver - and it is
the edge's now, written once. One unreachable branch goes with the move:
the load's "Piece too large (max N MB)" could never be reached, because
the file layer refuses the same file first, with "The file is too large:
X". The silent case stays silent: a file whose *text* is over the cap (the
text of a file can be bigger than the file) keeps the piece and says
nothing, as it did.

**The failures.** The review asks for structured load errors rather than a
single success flag (§32). The plan defers the type migration (§2), so the
results carry the JUCE types the edge already uses: `DocumentReadFailure`
names what went wrong (no file, missing, too large, the text too large,
broken JSON, unreadable), and `DocumentReadResult` and
`DocumentWriteResult` carry the document or the reason. The wording of the
messages does not change by a character.

**The contract.** `Source/SelfTests/SelfTestDocumentIO.cpp`, written before the move.
It pins what the adapter does today: the writer's refusal and its
message, the write and what it says, the round trip, the failed write and
the file that was there, the reader's refusals and their messages, and the
load's sentences and the piece that is kept. The writer is reached through
the shell's own door and the reader through the file layer's; the move
turns the reader's door into the edge's, and the load's sentences - which
live in the chooser's callback, where no test can reach them - get their
door with the move (the R3.5 precedent).

**The mechanical check.** The production code does not call a test-only
door, the diff outside the adapter's two halves is empty, and the
behaviour is unchanged - the golden render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.25 R4.3 - the recovery snapshot's repository

**What moves.** The storage of the crash-recovery snapshot moves out of the
shell into the new `Source/RecoveryRepository.h`: where the snapshots live,
the write (the piece JSON without the audio, the sidecars whose names carry
the hash of the audio, the removal of the sidecars that are not used any
more), the read (the piece JSON, the audio put back where the loader wants
it) and the cleanup. The review gives that responsibility a name - the
"recovery repository" (§33, the table of the storage responsibilities) -
and asks for the recovery to be a service of its own (R065, "Extract
RecoveryService").

The edge is the storage; the service is the shell's. The snapshot is still
written by `maybeWriteRecoverySnapshot()` (the 30 s interval, the epoch,
the unsaved check) and still offered by `offerRecovery()` (the dialog, the
recover and the discard); what moves is what the shell does to the disk.

**What stays.** The service and the words: "The recovery snapshot could not
be written: X", "Recovered the piece from the last session" and "The
recovery snapshot could not be opened". The edge says what happened; the
shell words it for the user.

**The one change.** None in the behaviour. The bodies are the shell's
methods, body for body: the property names, the 8 MB piece cap, the
`kMaxPieceBytes` audio cap, the hash (FNV-1a), the sidecar names, the order
of the checks and the wording of every refusal do not change by a
character.

**The contract.** `Source/SelfTests/SelfTestRecoveryRepository.cpp`, written before
the move. It pins where the snapshots live, the shape of a snapshot (the
piece file, the sidecar's name, the piece JSON that points at it), the
sidecars that are not used any more, the round trip, the cleanup and every
refusal with its words. The suite reached the storage through the shell's
static methods; the move turns them into the edge's, and the checks
themselves do not change (the R3.5 precedent: the doors come with the
move).

**The mechanical check.** The production code does not call a test-only
door, the diff outside the storage's four methods is empty, and the
behaviour is unchanged - the golden render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.26 R4.4 - the user library's repository

**What moves.** The storage of the user library moves out of
`Source/UserLibrary.h` into the new `Source/LibraryRepository.h`: where the
library lives (and the selftest's redirect), the kind-to-folder mapping, the
name-to-file-name slug, the publish (the collision counter and the atomic
temp-and-rename write), the read (the 4 MB cap, the parse and the envelope
validation), the listing, the first free library id and the reveal target.
The review gives the storage a name - the "library repository" (§34,
Persistence/Libraries) - and the reusable assets a format of their own - the
"library asset codec" (§33).

The asset's *format* stays in `Source/UserLibrary.h`: the kinds, the
envelope (`UserLibrary::assetToVar` / `assetFromVar`) and the payload
validation. The shell keeps the service: which asset is selected, the bank's
caps, the undo transaction and the words the user is told.

**What stays.** The shell keeps the five publish/import/reveal triples, the
`refreshUserLibraryBoxes()` refresh, the import's new local id, the bank
limits and the undo transaction. The edge says what happened; the shell
words it: `"The library asset was refused: " + error`, `"Published \"X\" to
the user library"` and `"The user library could not reveal that X: " +
error`.

**The one change.** None in the behaviour. The bodies are the old
`UserLibrary` methods, body for body: the six-property envelope, the 4 MB
asset cap, the atomic write, the `-2`…`-999` collision counter, the order of
the checks and the wording of every refusal do not change by a character.
The new `read (kind, fileName, …)` overload is the old shell line - the
selected name becomes a file in the kind's own folder - moved inside the
edge; it still does not guard the name (the listing produced it), while the
reveal path still does.

**The contract.** `Source/SelfTests/SelfTestLibraryRepository.cpp`, written before the
move, 47 checks. It pins where the library lives, the four folders and the
shared table folder, the slug rules, the envelope and the atomic write, the
publish refusals, the read refusals, the listing (the skipped files and the
other table kind), the first free id, and the reveal target's guard. It
reaches the storage through the old static methods; the move turns them
into the repository's, and the checks themselves do not change.

**The mechanical check.** The production code does not call a test-only
door, the diff outside the storage's methods is empty, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.27 R5.1 - the score canvas's render

**What moves.** The canvas's drawing moves out of `ScoreEditor` into the new
`Source/ScoreRenderer.h` / `Source/ScoreRenderer.cpp`: the frame, the grid
(the time lines, the pitch lines, the sieve's pitch guides and the zone's
time grid), the sieve zones, the arcs (the stroke, the dots and the tags),
the in-progress gesture (the stroke, the line's rubber band, the zone's
rubber rectangle and the selection marquee), the scrub line, the labels, the
playhead, the workspace's mark and the hint lines. The review asks for the
render to be a thing of its own (R043, "Separate ScoreRenderer from
ScoreEditor") and for the rendering, the hit testing and the coordinate
conversion to agree without being one operation.

The render draws what it is handed: a `View` (where the plot is and how the
page's time and pitch map onto the screen) and a `State` (the page, the
waves, the tuning, the selection, the layers, the flags and the gesture). It
owns nothing and it changes nothing.

**What stays.** `ScoreEditor` keeps the gesture (the mouse and the touch
handling, the tools, the quantisers, the commit of a stroke), the selection,
the model's commands and the wheel's view commands. The editor's public
mapping (`timeToX()`, `freqToY()`, …) stays, and now delegates to the same
`View` the render draws with, so the drawing and the hit testing cannot
drift apart.

**The one change.** None in the behaviour. The bodies are the editor's
`paint()`, body for body: the colours, the order of the passes (the zones
under the grid, the arcs over it, the labels above them, the playhead over
the labels) and the wording of the hint lines do not change by a character.
The `View` carries the mapping that used to live in the editor's five
methods; the formulas are the same, body for body.

**The contract.** `Source/SelfTests/SelfTestScoreRender.cpp`, written before the move,
18 checks. It paints the canvas off-screen into a `juce::Image` and pins the
picture: the background and the frame, the grid (on and off), the A440 and C
lines, the sample layer's Ref line, the arc's dot, the layer rule, the
selected arc's brighter dot, a zone's translucent fill, the playhead (and
its absence at zero), the workspace's mark, the hints (on and off change the
image), the render's determinism, and that painting mutates neither the
model nor the view. The probes read single pixels at positions the editor's
own public mapping gives them, so they do not hard-code the mapping.

**The mechanical check.** The production code does not call a test-only
door, the diff outside the render is empty, and the behaviour is unchanged -
the golden render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.28 R5.2 - the score canvas's coordinate mapper

**What moves.** The mapping between the page's musical coordinates and the
screen moves out of `ScoreEditor` and out of the renderer's header into the
new `Source/ScoreCoordinateMapper.h`: the time axis (`xToTime()` /
`timeToX()`), the pitch axis (`yToFreq()` / `freqToY()`) and a zone's
rectangle (`zoneRect()`). The review asks for the mapping to be a thing of
its own (R044, "Introduce ScoreCoordinateMapper") and says what it is for:
"`ScoreCoordinateMapper` should supply consistent mappings between musical
and screen coordinates" (§24).

The mapper is `upic::score_coordinates::ScoreCoordinateMapper`: a small value
that carries where the plot is on the screen, how long the page is, over
which ambitus the pitch runs and where the view is zoomed and scrolled. It
converts and it owns nothing.

**What stays.** `ScoreEditor` keeps the gesture, the selection, the model's
commands and the wheel's view commands (the zoom, the pan, the fit) - the
view's *state* is the editor's, and the mapper is handed it. The editor's
public mapping (`timeToX()`, `freqToY()`, …) stays, and now delegates to the
mapper.

**The one change.** None in the behaviour. The bodies are the editor's, body
for body: the clamping of a cursor outside the page, the deliberate
*non*-clamping of a pitch outside the ambitus (it is drawn off the edge, not
along the border) and the sorting of a zone's corners do not change by a
character.

**The contract.** `Source/SelfTests/SelfTestCoordinateMapper.cpp`, written before the
move, 14 checks. It reaches the mapping through the editor's own doors
(`timeToX()`, `xToTime()`, `freqToY()`, `yToFreq()`, `zoneRectForTest()`) and
pins: where time 0 and the page's end are on the screen, the round trips (a
time and a pitch survive the trip out and back), the ambitus (its low end is
the plot's bottom, its high end the plot's top), the non-clamping of a pitch
outside the ambitus, the clamping of a cursor outside the page, a zone's
rectangle (its times and its frequencies are order-independent), and the zoom
(it keeps the view's centre where it was, and a time survives the round trip
through it).

**The mechanical check.** The production code does not call a test-only
door, the diff outside the mapping is empty, and the behaviour is unchanged -
the golden render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.29 R5.3 - the score canvas's hit tester

**What moves.** The answer to "what is under the cursor?" moves out of
`ScoreEditor` into the new `Source/ScoreHitTester.h`: the arcs near a point
(`arcsNear()`), the nearest arc (`pickArc()`), the zone under a point
(`pickZone()`) and the zone's handle under a point (`zoneHandleAt()`). The
review asks for the hit testing to be a thing of its own (R045, "Extract
ScoreHitTester") and says what it is for: "`ScoreHitTester` should identify
arcs, points or handles under a given coordinate" (§24).

The hit tester answers from what it is handed: the mapper (R044), the page
(the arcs and the zones), the layer (only this layer's arcs are under the
cursor) and whether a touch pointer has been seen (a finger gets a wider
grab band). It reads them and writes nothing.

**What stays.** `ScoreEditor` keeps the gesture: it asks the hit tester the
question and acts on the answer (the selection, the marquee, the zone's
drag, the erase, the tools). The editor's private `arcsNear()`,
`pickArc()`, `pickZone()` and `zoneHandleAt()` stay as the editor's way in,
and now delegate.

**The one change.** None in the behaviour. The bodies are the editor's, body
for body: the 12-pixel grab band (20 for a touch), the nearest-first
ordering, the layer rule, the 4-pixel slack on a zone's border, the
topmost zone first and the eight handles do not change by a character.

**The contract.** `Source/SelfTests/SelfTestScoreHitTest.cpp`, written before the
move, 34 checks. It reaches the hit testing through the editor's own doors
(`arcsNearForTest()`, `pickArcForTest()`, `pickZoneForTest()`,
`zoneHandleAtForTest()`) and, for the last group, through the editor's real
mouse handling. It pins: the arcs near a point and their nearest-first
ordering, the nearest arc, the grab band (inside, outside and given), an
arc hit along its line and not only at its points, the layer rule, the zone
under a point, the border's slack, the topmost zone, the eight handles and
none, and the end-to-end click (the Select tool selects the arc under the
cursor, the Zone tool selects the zone under it).

**The mechanical check.** The production code does not call a test-only
door, the diff outside the hit testing is empty, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.30 R5.4 - the score canvas's editing tools

**What moves.** The per-drawing-mode conditions leave the canvas's mouse
handlers and move into the tools: the new `Source/ScoreEditingTools.h` holds
one controller per drawing mode - the freehand stroke (Draw and SineStroke),
the straight line, the selection and the move, the erase and the zone. The
review asks for exactly this (R046, "Introduce editing tools", §24):

> "Rather than allowing mouse handlers to accumulate conditions for every
> drawing mode, create an explicit tool controller."

The interface and the pointer's input are in the new
`Source/ScoreEditingTool.h`: `begin()`, `update()`, `end()` and `cancel()`,
and a `PointerInput` that carries the coordinates, the pressure, the
modifiers, the pointer's identity and where the gesture began - what the
review asks the pointer input to include (§24). The tools never see a JUCE
mouse event.

**What stays.** `ScoreEditor` keeps the canvas and the model: the gesture
state (the render borrows it), the commands (`commitStroke()`,
`commitLine()`, `deleteSelected()`, `addZone()`, the hit tester's answers)
and the canvas's own targets (the playhead's handle, the centre band's scrub
target, the pinch, the multi-touch). The mouse handlers keep only what is
the canvas's: the touch handling, the plot's bounds, the two scrub targets -
and then they ask the tool.

**The one change.** The gesture belongs to the tool that began it. Before,
the handlers asked "which tool is active?" on every event, so a tool change
in the middle of a drag changed who finished the gesture (a line drawn with
the Line tool was dropped when another tool was picked in between; a stroke
was committed). Now the tool that took the gesture finishes it. A tool change
during a drag needs a toolbar click, which needs the pointer to be released
first, so this cannot be reached by hand - it is the review's model made
explicit.

**The contract.** `Source/SelfTests/SelfTestEditingTools.cpp`, written before the
move, 45 checks. It drives the editor with synthesised mouse events - the
way the app's own UI tests do it - and pins: the freehand stroke (one arc,
the points sorted by time, the release's point part of the stroke, the
points on the page, the pressure, the material, the layer, the
simplification and the fine mode's exemption from it, the refusal of a
stroke that is too short, the layer switch that cancels it), the undo
transaction (one labelled transaction per gesture), the sine stroke (one
arc, the wobble around the line), the line (one arc that follows the drag,
its own label, the refusal of a line that is too short), the erase (the arc
under the cursor, and nothing on empty space), the selection (the click,
the ctrl-click, the shift-click, the click on empty space), the marquee, the
move, the zone (the drag, the times, the pitches, its label) and the scrub
band (it scrubs, and it draws nothing).

**The mechanical check.** The production code does not call a test-only
door, the bodies are the editor's body for body, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.31 R5.5 - the score canvas's gesture transactions

**What moves.** The gesture's transaction leaves the canvas's raw callbacks
and moves into the new `Source/ScoreGestureTransaction.h`: the lifecycle of
one command - `begin()` (with the label), `commit()` and `cancel()`. The
review asks for exactly this (R047, "Introduce gesture transactions", §25):

> "A stroke should have an explicit lifecycle: during drawing, temporary
> geometry should normally remain in the editor. On release, produce one
> validated editing command." (§25)

The document's dispatcher grows the third exit of a command
(`cancelCommand()`): the command is closed and dropped - no undo step, and
the revision does not move. The app grows the door that reaches it
(`MainComponent::cancelEdit()`), and the canvas grows the hook
(`onEditCancel`).

**What stays.** The document's dispatcher keeps the snapshot, the undo step
and the change report; the app keeps the wiring; the tools keep their bodies
(the stroke's resampling, the line's anchor, the marquee's rectangle, the
move's ratio, the zone's drag); the canvas keeps the gesture state (the
render borrows it) and the commands (`commitStroke()`, `commitLine()`,
`deleteSelected()`, `addZone()`).

**The one change.** A gesture is one transaction, and it ends in exactly one
of two ways: a command (one labelled undo step, and the document changed
once) or nothing (no step, no open transaction, the model as it was). Before,
a cancelled gesture left its transaction open - the next command was
swallowed by it, and a cancelled move left a phantom "Move the arc" step
behind. And a gesture that changed nothing - a click that only takes an arc,
a click that only takes a zone - still committed a step, because the release
reported a change that had not happened.

**The contract.** `Source/SelfTests/SelfTestGestureTransactions.cpp`, written before the
move, 45 checks. It drives the editor with synthesised mouse events and
watches the document's own transaction (`Source/CommandDispatcher.h`): the
stroke's transaction (it opens at the press with its label, it closes at the
release, the temporary geometry does not touch the model, the release is one
step and the document changed once), the line and the move (each with its own
label), the move's drag (the model moves while the pointer moves - the audio
follows the gesture - but the document has not changed yet), the refused
stroke (a transaction that opens and closes, and no step), the erase and the
zone (one command each), the click that only takes an arc or a zone (no step,
and the model is left alone), the move that ends where it started (no step),
the cancelled gesture (no step, no open transaction, the model as it was) and
the command after a cancelled gesture (a command of its own).

**The measurement.** §25 asks for the mouse-release behaviour to be profiled
("large curves, empty pages, maximum-sized pages"). The suite measures the
press, the drag and the release of a stroke on an empty page, on a page with
a large curve (1,000 points) and on a page at the arc limit (4,000 arcs), and
records the numbers as notes: the release is 0.033 ms, 0.037 ms and 0.611 ms
(the press - the snapshot the transaction takes - is 0.026 ms, 0.025 ms and
0.934 ms). The numbers are a baseline, not a threshold.

**The mechanical check.** The production code does not call a test-only
door, the bodies are the editor's body for body, and the behaviour is
unchanged where it should be - the golden render and the v0.29 fixture say
so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.32 R5.6 - the material inspector

**What moves.** The material inspector's *description* leaves the shell and
moves into the new `Source/MaterialInspector.h`: which controls belong to
which material, in which order, how each cell is drawn, and what each
material says about itself (the tab's label, its tooltip and the sidebar's
hint).

The review asks for the inspector to be decomposed (§28):

> | Functions | Proposed destination |
> |---|---|
> | `buildMaterialControls()` | MaterialInspector |
> | `buildPmControls()` | PhaseModulationPanel |
> | `buildSampleControls()` | SampleMaterialPanel |
> | `buildLiveInputControls()` | LiveInputPanel |

and

> "Many panel classes already exist. Extend those boundaries instead of
> creating unnecessary duplicate wrappers." (§28)

**What stays.** The widgets stay the shell's (`MainComponent` owns them), and
so do the commands: the Sample tab's slot, the PM tab's preset and the Live
tab's input keep their own builders - the PM, the Sample and the Live panels
are R049's and R052's business, not this phase's. The layout engine keeps the
card's geometry, the card engine keeps its rule (the plain controls first,
then the knobs), and the document keeps the piece.

**The one change.** The material's contents were written down **twice**: once
as the visibility rules (four lists of controls, plus three booleans) and
once as the card's cells (four branches in `MainComponent::resized()`). The
two had to agree, and nothing made them agree. Now they are one
description, and the app binds the roles to its widgets - so a control
cannot be shown without a cell, and cannot sit in the card without being
shown.

**The contract.** `Source/SelfTests/SelfTestMaterialInspector.cpp`, written before the
move, 50 checks. It drives the real component: it clicks the four tab
buttons and reads the card the layout built.

It pins:

- the four tabs: exactly one is on, and the tab follows the material;
- the hint: each material explains itself in the sidebar;
- the canvas: the material is the canvas's layer;
- the material card: each material's own controls, in the card's reading
  order (the caption above the control and the control's kind);
- the shared controls: the Ref belongs to the Sample and the Live tab, the
  carrier wave to the Osc and the PM tab.

The move added the checks that pin the edge against the app: every role is
bound to a widget, the visibility follows the edge, the card the layout
built is the edge's card, the tab and the hint are the edge's words, and the
edge's own table is sound (the four materials are named, the shared controls
belong to two materials each, a card only holds controls its material shows,
and exactly one control - the carrier wave - lives in another card).

**The mechanical check.** The production code does not call a test-only
door, the bodies are the editor's body for body, and the behaviour is
unchanged where it should be - the golden render and the v0.29 fixture say
so.

**Gate.** The suite passes, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.33 R5.7 - the sieve panel and the frequency inspector

**What moves.** Two more *descriptions* leave the shell and move into edges of
their own:

- `Source/SievePanel.h` - the sieve's contents: the sieve card (the switch,
  the preset library, the m and the R), the global magnets card (the stick and
  the time grid), the modulus' domain, the time grid's divisions, the
  remainder list's text format (read and written) and every control's
  wording;
- `Source/FrequencyInspector.h` - the frequency controls' contents: the page
  card (the ambitus, the four frequency spaces and the table button), the
  pitch card's space cell (the arc's own space), the acceleration card (the
  page's acceleration), the page's four spaces, the ambitus's "Custom" item
  rule, the acceleration's range and every control's wording.

The review asks for the frequency and the sieve controls to be decomposed
(§28):

> | Functions | Proposed destination |
> |---|---|
> | `buildSieveControls()` | SievePanel |
> | `buildFrequencyControls()`, `pushSpaceDefs()` | FrequencyInspector |

and, on the panels:

> "Many panel classes already exist. Extend those boundaries instead of
> creating unnecessary duplicate wrappers." (§28)

R5.7 takes the first step of that table, the same step R5.6 took for the
material inspector: the *description* becomes an edge, and the widgets and the
commands stay the shell's. The panels themselves are still R049's and R052's
business.

**The shared vocabulary.** The three panel descriptions draw their cards the
same way, so the way a cell is drawn lives in one place:
`Source/InspectorCell.h` holds `upic::inspector::Kind` (the control alone,
the caption above it, the caption beside it on its row, or a knob). Each edge
does `using Kind = upic::inspector::Kind;`, so `upic::material_inspector::Kind`
still compiles and the R5.6 suite is untouched.

**What stays.** The widgets stay the shell's (`MainComponent` owns them), and
so do the commands: the sieve's command (`pushSieve()`), the ambitus's
(`pushAmbitus()`), the acceleration's (`pushWarp()`) and the frequency spaces'
(`pushSpaceDefs()`) still write to the model. The card engine keeps its rule
(the plain controls first, then the knobs), the layout engine keeps the
geometry, and the document keeps the piece.

**The one change.** The sieve and the frequency controls were written down
**three times over**:

- the time grid's divisions were one array in the command, one array in the
  loader, and the dropdown's seven labels beside them;
- the remainder list's text format was written in the command, in the loader
  and in the preset library's handler;
- the ambitus's "Custom" item id was written down twice (once when the items
  were offered and once when the page's interval was read back).

Nothing made the copies agree. Now the divisions are one list, the remainder
list's format is one reader and one writer, and the "Custom" id is one rule.

**The second change.** `buildSieveControls()` held three things that are not
the sieve's: the polyagogy (the Osc material's own controls), the procedural
arc generator and the keyboard help. The polyagogy moves to
`buildMaterialControls()` (it is the Osc material's control, and the material
card has always held it), and the generator and the help move to a new
`buildToolsControls()`. The sieve's builder now holds the sieve and the global
magnets only.

**The contract.** Two suites, written before the move:

- `Source/SelfTests/SelfTestSievePanel.cpp` - 28 checks at the characterization, 42
  after the move;
- `Source/SelfTests/SelfTestFrequencyInspector.cpp` - 21 checks at the characterization,
  29 after the move.

Both drive the real component: they type into the fields, pick from the
dropdowns, move the knob and read the page.

They pin:

- the cards: the sieve card holds the switch, the preset library, the m and
  the R; the magnets card holds the stick and the time grid; the page card
  holds the ambitus, the four spaces and the table button; the pitch card
  holds the arc's own space; the acceleration card holds the page's
  acceleration;
- the sieve's rules: the switch reaches the canvas both ways, the modulus'
  domain (2..120 - an invalid one is refused and the last valid one is
  kept), the remainder list's separators, the tokens that are not numbers
  (skipped, not refused), the remainders taken modulo the modulus, an empty
  field keeping the last list, and the list following the modulus;
- the sieve's presets, the stickiness and the time grid's seven divisions;
- the ambitus's six presets plus "Custom" (which changes nothing), the four
  frequency spaces, the acceleration's range and the table button's target;
- the wording: every control says what it does.

The move added the checks that pin the edges against the app: every role is
bound to a widget, the app's cards are the edges' cell lists, the cells'
kinds agree with the widgets, the controls' wording is the edges' wording,
the dropdown's divisions are the edge's list, the remainder field is the
edge's text format, the "Custom" id is the edge's rule, and the edges' own
tables are sound (the edge reads the separators, skips what is not a number
and takes a remainder modulo the modulus).

**The mechanical check.** The production code does not call a test-only
door, the bodies are the editor's body for body, and the behaviour is
unchanged where it should be - the golden render and the v0.29 fixture say
so.

**Gate.** Both suites pass, the rest of the selftest is untouched, the
golden render and the legacy fixture are unchanged, and the full gate is
green.

### 6.34 R5.8 - the sequence card and the performance transport

**What moves.** The sequence card's *description* and the transport's *words*
move into an edge of their own, `Source/SequenceTransport.h`:

- the card's five cells - the sequence selector, Record, Play, Loop and the
  door to the sequence panel - with their kinds and widths;
- the roles (`Control`) and the list of every control;
- the wording: the tooltips and the two button labels (`Rec`/`Stop`,
  `Play`/`Stop`);
- the press rule (`recordAction`, `playAction`: a running switch stops the
  run, a stopped one starts it);
- the tempo's domain (40..240 BPM, 1 BPM apart, skew 0.5) and its tooltip;
- the page-duration fallback (30 s).

The review asks for the sequence and the performance controllers to be
decomposed (§28):

> | Functions | Proposed destination |
> |---|---|
> | `showPerformanceView()`, `refreshPerformanceTransport()` | PerformanceController |
> | `showSequencePanel()`, `sequenceRecordTick()` | SequenceController |
> | `startSequencePlayback()`, `stopSequencePlayback()` | SequenceTransport |

and, on the panels:

> "Many panel classes already exist. Extend those boundaries instead of
> creating unnecessary duplicate wrappers." (§28)

R5.8 takes the first step of that table, the same step R5.6 and R5.7 took for
the inspectors: the *description* and the *words* become an edge, and the
widgets and the commands stay the shell's. `showPerformanceView()`,
`showSequencePanel()`, `sequenceRecordTick()`, `startSequencePlayback()` and
`stopSequencePlayback()` are still `MainComponent`'s: they touch the document,
the clock and the undo transaction, which are the shell's. The controllers
themselves are a later phase's business.

**What stays.** The widgets stay the shell's (`MainComponent` owns them), and
so do the commands: the recorder (`startSequenceRecording()`,
`stopSequenceRecording()`, `sequenceRecordTick()`), the transport
(`startSequencePlayback()`, `stopSequencePlayback()`), the model's loop flag
(`toggleSequenceLoop()`), the panel's Trim, Replace and Clear, and the
performance view's page, scrub, reverse and tempo switches. The view is still
a view: it owns no clock and calls back into the app. One take is still one
labelled undo transaction.

**The one change.** The transport was written down on three surfaces, and
the copies disagreed:

- the press rule - `if running, stop else start` - was copied at all three
  call sites (the card, the panel and the view);
- Record said `Rec` on the card and in the view, `Record` in the panel;
- the Record tooltip said three different things, the card and the panel
  spelling out "(page + playhead)" and the view not, and the Loop tooltip
  said "the performance" on two surfaces and "the recorded performance" on
  the third;
- the tempo was two domains: the toolbar's knob offered 40..240 in whole BPM
  with a 0.5 skew, the view's slider 40..240 in half BPM with no skew;
- the page-duration fallback was spelled `30.0` in the sequence panel and
  again in the performance view.

Now there is one tooltip list, one pair of labels, one press rule, one tempo
domain and one fallback. The three surfaces cannot drift apart again.

**The deliberate change.** The panel's Record button is now labelled `Rec`,
the same short form as the card and the view; the pinned card button is 52 px
wide, and one short form keeps all three inside their cells. The view's tempo
slider now moves in whole BPM with the knob's skew, and the app's knob gained
the shared tooltip. Everything else keeps its words: the Record tooltip is the
card's and the panel's old one, and the Loop tooltip is the card's and the
panel's old one.

**The contract.** One suite, written before the move,
`Source/SelfTests/SelfTestSequenceTransport.cpp` - 33 checks at the characterization, 45
after the move.

It drives the real component: it presses the card's buttons, the panel's
buttons and the view's buttons, and reads the app's state. It pins:

- the card: the selector, Record, Play, Loop and View, their labels, their
  tooltips and their order;
- the commands: Record starts the recorder (and creates the sequence when the
  bank is empty), Record again stops it, Play needs two points, Loop writes
  the model's flag and View opens the panel;
- the one recorder and the one transport: a recording started on one surface
  stops on another, and a replay started on one surface stops on another;
- the view's own switches: its page, scrub, reverse, loop and tempo are the
  app's commands, and its tempo reaches the page;
- the panel's Clear, and the two panels' Close.

The move added the checks that pin the edge against the app: every role is
bound to a widget, the app's card is the edge's cell list in the edge's
order, the card's tooltips are the edge's wording, the labels follow the
edge's rule, the tempo knob and the tempo slider cover the same range in the
same steps and say the same words, and the edge's own tables are sound (the
press rule, the two labels, the two constants, the fallback).

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`sequence-transport-edge.md`](sequence-transport-edge.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.35 R5.9 - the channel controls and the modulation controls

**What moves.** Two more *descriptions* leave the shell and move into edges of
their own:

- `Source/ChannelControls.h` - the channel card (the selector and the button
  that opens the mixer), the wording of both controls, the mixer's button
  text and the channel list's item ids (Main is 1, the channel at the bank's
  index i is i + 2);
- `Source/ModulationControls.h` - the modulation card (the modulator, its
  target and the depth), the wording of the three controls, the modulator
  list's items and ids (None is 1, the arc with the id n is n + 1), the
  target list's items and ids (Pitch is 1, Amp is 2), the depth's domain
  (0..1 in steps of 0.001) and the depth the card shows when there is no arc
  to show a depth for (0.5).

The review asks for the channel and the modulation controls to be decomposed
(§28):

> | Functions | Proposed destination |
> |---|---|
> | `showChannelPanel()`, `refreshChannelBox()` | ChannelController |
> | `refreshModBox()` | ModulationInspector |

and, on the panels:

> "Many panel classes already exist. Extend those boundaries instead of
> creating unnecessary duplicate wrappers." (§28)

R5.9 takes the first step of that table, the same step R5.6, R5.7 and R5.8
took for the inspectors: the *description* and the *words* become an edge, and
the widgets and the commands stay the shell's. `showChannelPanel()`,
`refreshChannelBox()`, `refreshModBox()` and `setModOnSelection()` are still
`MainComponent`'s: they touch the document, the undo transaction and the
mixer's own panel, which are the shell's. The controllers themselves are a
later phase's business.

**What stays.** The widgets stay the shell's (`MainComponent` owns them), and
so do the commands: the routing (`setChannelOnSelection()`), the assignment
(`setModOnSelection()`), the cycle check (`modWouldCycle()`), the mixer's
panel (`ChannelPanel`) and the card's own captions ("Ch", "Mod", "Tgt",
"Depth"). One route is still one labelled undo transaction.

**The one change.** The modulation card's two dropdowns read the same way and
write the same command, and that reading was copied at both call sites:

```cpp
setModOnSelection (i <= 1 ? -1 : i - 1,
                   arcModTgtBox.getSelectedId() == 2 ? 1 : 0,
                   arcModSlider.getValue());
```

Now the two call sites call one method, `applyModulationControls()`, and the
item ids, the target and the depth are read through the edge's rules. The
channel list's ids were written down twice as well - "index + 2" when the list
was written and "item - 2" when it was read - and both are the edge's rule
now. The mix button's text ("Mix...") was in the widget's declaration and is
the edge's word now.

**The behaviour is unchanged.** The cards' cells keep their order, their
widths and their kinds - the edge carries the same numbers the layout had
(26/100 for the channel selector, 62 for the mix button; 30/100, 26/66 and
36/110 for the modulator, the target and the depth) - and the card engine
still puts the plain controls first, so the cards look the same. The lists
offer the same items with the same ids, the depth covers the same domain, and
the routing and the assignment are the old commands, body for body.

**The contract.** Two suites, written before the move,
`Source/SelfTests/SelfTestChannelControls.cpp` (19 checks at the characterization, 26
after the move) and `Source/SelfTests/SelfTestModulationControls.cpp` (22 checks at the
characterization, 38 after the move).

They drive the real component: they press the card's buttons, pick from the
card's dropdowns and read the app's state. They pin:

- the cards: the channel card's selector and mix button, the modulation
  card's modulator, target and depth, their captions and their tooltips;
- the channel list: Main first, then the mixer's own channels, and the item
  ids that go with them;
- the routing: picking a channel routes the selected arcs to it, picking Main
  brings them back, each route is one undo step, and one undo takes the arcs
  back to the channel;
- the mixer: the button opens the panel and the panel closes;
- the modulation lists: None and the page's arcs, Pitch and Amp, and their
  item ids;
- the depth: its domain, and the value it falls back to;
- the modulation commands: picking a modulator assigns it, picking a target
  writes it, picking None clears it, the slider writes the depth, a cycle is
  refused, and each of those is one undo step.

The move added the checks that pin the edges against the app: every role is
bound to a widget, the app's cards are the edges' cell lists in the edges'
order, the cards' tooltips are the edges' wording, the app's lists follow the
edges' ids and names, the depth slider covers the edge's domain, and each
edge's own tables are sound (the two id rules, the target rule, the depth
domain, the names).

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`channel-controls-edge.md`](channel-controls-edge.md) and
[`modulation-controls-edge.md`](modulation-controls-edge.md).

**Gate.** The suites pass, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.36 R5.10 - the MIDI settings, the sample material, the live input and the phase modulation

**What moves.** Four more *descriptions* leave the shell and move into edges of
their own:

- `Source/MidiSettings.h` - the MIDI settings section (the device row, the
  activity line and the four learn rows), the wording of every word it shows
  ("MIDI in", "no MIDI yet", "Learn", "Cancel", "-", "learning...", "CC 7 ch 3",
  "note 60 ch 1") and the device list's item ids (None is 1, the device at the
  hub's index i is i + 2);
- `Source/SampleMaterial.h` - the sample material panel (the slot list, the
  load button, the reverse, the level, the pitch list, the material's three
  edits and the extraction), the wording of the controls that say something,
  the pitch algorithm's list and its item ids (the engine's mode plus one), the
  level's domain (0..2 in steps of 0.01, skewed 0.2, 1 as loaded) and the slot
  list's item ids (the slot at the index i is the item i + 1);
- `Source/LiveInput.h` - the live input panel (the monitor, the capture, the
  input gain, the wave page, the pitch list, the grain and the reverse), the
  capture's two words ("Capture", "Stop"), the input gain's domain (0..1 in
  steps of 0.01, 0.8 as it starts), the grain's domain (5..500 ms in steps of
  1, 40 ms as the live one starts), the live pitch's list and its item ids and
  the reverse's buffer list (0.5 s, 1 s, 2 s);
- `Source/PhaseModulation.h` - the phase modulation panel (the operator count,
  the preset list, the ratio, the index, the index's envelope, the feedback and
  the preset files), the two operator counts and their item ids, the six
  presets and the voice each one writes (the ratio, the index, the envelope and
  the feedback) and the three knobs' domains (0.1..32 / 0..20 / 0..1, skewed
  0.4).

The review's row R052 asks for the MIDI and the sample controls to be
extracted, and its §28 names the four panels:

> | Functions | Proposed destination |
> |---|---|
> | `buildMidiControls()` | MidiSettingsPanel |
> | `buildPmControls()` | PhaseModulationPanel |
> | `buildSampleControls()` | SampleMaterialPanel |
> | `buildLiveInputControls()` | LiveInputPanel |

R5.10 takes the first step of that table, the same step R5.6, R5.7, R5.8 and
R5.9 took for the inspectors: the *description* and the *words* become an edge,
and the widgets and the commands stay the shell's. `buildMidiControls()`,
`buildPmControls()`, `buildSampleControls()`, `buildLiveInputControls()` and
`buildLiveControls()` are still `MainComponent`'s: they open the device, they
start the learn, they capture, they edit the material, they write the arcs and
they write the undo transactions, which are the shell's. The panels themselves
are a later phase's business.

**What stays.** The widgets stay the shell's (`MainComponent` owns them), and
so do the commands: the MIDI routing and the learn, the sample's loading and
its three edits, the capture's lifecycle, the PM arc's assignment and the
preset files. The material **card** is not the edge's: where the cells go and
which tab shows them is still the material inspector's (`Source/MaterialInspector.h`,
R5.6). The edges say what the controls *mean*, not where they sit.

**The one change.** The PM preset's five rows were if-chains that wrote four
locals, and the two operator counts were "the id is 2 ? 4 : 2" at three call
sites:

```cpp
if (sel == 2) { ratio = 2.0;   idx = 2.5; envId = 1; fb = 0.0; }
else if (sel == 3) { ratio = 1.0; idx = 1.0; envId = 0;  fb = 0.1; }
...
const int ops = (pmOpsBox.getSelectedId() == 2) ? 4 : 2;
```

Now the presets are one table in the edge and the operator count is one rule
(`opsCountForItemId()`), and the app reads them. The same holds for the other
three edges: the device list's ids ("index + 2" when it was written, "item - 2"
when it was read), the slot list's ids, the pitch lists' ids, the reverse's
lengths ("`id == 1 ? 0.5 : id == 3 ? 2.0 : 1.0`") and the MIDI binding's text
format are each written down once now.

**Two gaps are pinned, not fixed.** The characterization found them, and R5.10
records them as they are:

- **Two of the four Learn buttons are not wired.** The master gain's and the
  transport's buttons have a handler; the intensity's and the scrub's do not
  (their `onClick` is empty), so pressing them does nothing today. R5.10 moves
  the words and does not add handlers; the suite records the gap. Wiring them
  is a behaviour change and belongs to its own phase.
- **The PM preset does not open an undo transaction.** Picking a preset writes
  the selected PM arc directly, without `runEdit()`. R5.10 moves the words and
  does not change the commands; the suite records it. Making the preset
  undoable is a behaviour change and belongs to its own phase.

**The behaviour is unchanged.** The panels keep their controls, their order and
their wording: the lists offer the same items with the same ids, the level
covers the same domain and starts at the same value, the input gain covers the
same domain and starts at the same value, the grain covers the same domain,
the PM presets write the same voices, and the buttons say what they said. The
golden render and the v0.29 fixture say so.

**The contract.** Four suites, written before the move,
`Source/SelfTests/SelfTestMidiSettings.cpp` (23 checks at the characterization, 28
after the move), `Source/SelfTests/SelfTestSampleMaterial.cpp` (18 checks, 26),
`Source/SelfTests/SelfTestLiveInput.cpp` (21 checks, 31) and
`Source/SelfTests/SelfTestPhaseModulation.cpp` (17 checks, 26).

They drive the real component: they press the buttons, pick from the dropdowns
the user picks from, inject the hub's messages and read the app's piece. They
pin:

- the MIDI section: the device row's caption and tooltip, the activity line's
  first text, the four captions and the four binding labels, the device list's
  first item, the learn (the button's word, the row's "learning...", and the
  buttons back to "Learn" after the cancel), the binding's text for a CC and
  for a note and the cleared binding;
- the sample material: the level's domain, its start value and its wording,
  the slot list's eight items and their ids, the pitch list's four items and
  their ids, the material's three edits, the reverse and the extraction;
- the live input: the monitor, the capture and the input gain's domain and
  start value, the live pitch's three items, the reverse's three buffer
  lengths and the one the box starts on, the two grain sliders' domain and the
  live one's wording, and the wave page's wording;
- the phase modulation: the two operator counts and their ids, the six preset
  items and their ids, the three knobs' domains, the preset files' words, and
  a preset writing the selected PM arc.

The move added the checks that pin the edges against the app: every role is
bound to a widget, the roles point at the panels' own widgets, the tooltips are
the edges' wording, the lists follow the edges' items and ids, the domains
follow the edges, and each edge's own tables are sound.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`midi-settings-edge.md`](midi-settings-edge.md),
[`sample-material-edge.md`](sample-material-edge.md),
[`live-input-edge.md`](live-input-edge.md) and
[`phase-modulation-edge.md`](phase-modulation-edge.md).

**Gate.** The suites pass, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.37 R5.11 - the overlay card shell

**What moves.** The card's rectangle - the rule that puts the card in the
middle of the window - leaves the eight shells that draw one and moves into an
edge of its own:

- `Source/OverlayCard.h` - the shells that draw a card (the audio settings and
  the MIDI + OSC settings, the clear warning, the group panel, the mixer, the
  sequence panel, the amplitude tables, the frequency table and the performance
  view), each shell's card maximum, the window's margin (10), the card's
  padding (18 by 12) and the rule that puts the card in the middle.

The review's §29 ("Unify repeated editor functionality") names the shared
facility:

> | Shared facility | Potential consumers |
> |---|---|
> | Modal panel shell | Overlay-based panels |

R5.11 takes that row's *modal panel shell*: the card every overlay-based panel
draws. The app cannot use a floating dialog window - on Android there is no
title bar and no close button, so a dialog could never be dismissed - so every
editor and overlay is a plain `Component` that paints a backdrop, a card and
its own contents, and a tap on the backdrop dismisses it.

Eight of those shells wrote the same rule again:

```cpp
auto r = getLocalBounds().reduced (10);
return juce::Rectangle<int> (juce::jmin (maxW, r.getWidth()),
                             juce::jmin (maxH, r.getHeight())).withCentre (r.getCentre());
```

and fourteen call sites wrote the card's padding again (`reduced (18, 12)`).
Nothing made the eight copies agree, and a new shell would have had to copy the
rule a ninth time.

**What stays.** The widgets stay the shell's, and so do the painting, the
card's contents and the dismissal: the group panel's list, the mixer's
channels, the sequence's points, the tables' curves and the performance view's
groups are each shell's own. The colours (the backdrop `0xcc000000`, the card
`0xff1e1e26`, the border `0xff34343f`) and the 6 px corner radius stay too -
they are the theme's business (the review's R055), and R055 has to find them
in one place.

**The arithmetic is copied, not improved.** The old rule was `withCentre
(r.getCentre())`, and JUCE's centre is `pos + size / 2` with an integer
division that truncates. The edge copies that division, so the card lands on
the same pixel it landed on before - including in the odd-sized windows where
the rounding could have moved. The card also stays in the shell's own
coordinates (the old `getLocalBounds()`), so the painting, the hit testing and
the children's bounds are untouched.

**A gap is pinned, not fixed.** The performance view has no backdrop
dismissal: the other seven shells close on a tap outside the card, the
performance view does not (it has a close button of its own). R5.11 moves the
geometry and does not change the dismissal; the suite records the gap. Giving
the performance view the same rule is a behaviour change and belongs to its
own phase.

**The behaviour is unchanged.** The cards sit where they sat, the contents sit
where they sat, the backdrop still closes seven of the eight shells, and the
golden render and the v0.29 fixture say so.

**The contract.** One suite, written before the move,
`Source/SelfTests/SelfTestOverlayCard.cpp` (23 checks at the characterization, 38 after
the move).

It pins:

- the card of every shell at a 1280 x 800 window, at a 1024 x 700 window and
  at a 640 x 480 window - the last one is the window that is too small, where
  the card fills it;
- the MIDI + OSC settings' card, which is the audio settings' card;
- the performance view's card, which its close button shows;
- the group's content, which starts inside the card's padding;
- the dismissal rule of every shell: the backdrop closes it, the card keeps it
  - and the performance view, which has no backdrop dismissal at all.

The move added the checks that pin the edge against the app: every shell's
card is the edge's card, the performance view's card is the edge's card, the
content's padding is the edge's padding, the edge gives every shell a size,
and the dismissal rule is measured against the edge's card (the card's centre
comes from the edge).

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`overlay-card-edge.md`](overlay-card-edge.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.38 R5.12 - the card's look

**What moves.** The frame the eight card shells draw leaves the shells and
moves into a theme edge of its own:

- `Source/CardTheme.h` - the backdrop behind the card (`0xcc000000`), the
  card's own surface (`0xff1e1e26`), the card's border (`0xff34343f`), the
  border's width (1 px), the corner radius (6 px) and the border's inset (half
  the border's width).

The review's R055 asks for the LookAndFeel and the theme registry to be
extracted, and R5.11 left the colours behind with the note that they were the
theme's business. R5.12 pays that note: the first step of the theme registry
is the frame every overlay-based panel draws.

Eight shells wrote the frame again:

```cpp
g.fillAll (juce::Colour (0xcc000000));
auto card = cardRect();
g.setColour (juce::Colour (0xff1e1e26));
g.fillRoundedRectangle (card.toFloat(), 6.0f);
g.setColour (juce::Colour (0xff34343f));
g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 6.0f, 1.0f);
```

Nothing made the eight copies agree, and a new shell would have had to copy the
frame a ninth time.

**What stays.** The widgets stay the shell's, and so do the card's contents:
the panels' lists, their plots, their rows, their text and their titles are
each shell's own. The rest of the app's colours stay too - the lists'
background (`0xff14141a`), the plots' grid (`0xff2a2a36`), the selected row,
the row text, the dim text and the titles - they move with the rest of the
theme registry, not with the card's frame.

**The same value can be two roles.** `0xff1e1e26` is the card's surface here
and the score canvas's plot fill there; `0xff34343f` is the card's border here
and a button's colour there. R5.12 moved the *card frame's* role, and the
other roles keep their own literals until the theme registry says otherwise.

**The arithmetic is copied, not improved.** The old rule drew the border on
`card.toFloat().reduced (0.5f)` with a one-pixel pen, so the line covered the
card's outermost pixel exactly. The edge says the same thing once
(`kBorderInset` is `kBorderWidth * 0.5f`), and the shells ask for it by name.

**The behaviour is unchanged.** The cards look the same, and the golden render
and the v0.29 fixture say so.

**The contract.** One suite, written before the move,
`Source/SelfTests/SelfTestCardTheme.cpp` (17 checks at the characterization, 26 after the
move).

It paints each shell off-screen and reads the pixels - no window, no device and
no message loop. It pins:

- the backdrop every shell paints behind the card (`0xcc000000`);
- the frame every shell paints: the card's surface, its border and its radius,
  read from a twelve-pixel block at the card's corner (the block holds the
  whole six-pixel corner and no title) and compared with the frame the suite
  draws itself;
- the eight corners being pixel for pixel the same.

The move added the checks that pin the edge against the app: every shell's
frame is the theme's frame, and the theme holds the frame the shells have
always painted. The suite has teeth - a seven-pixel radius instead of the six
makes all eight frame checks fail, at the corner's arc.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`card-theme-edge.md`](card-theme-edge.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.39 R5.13 - the curve plot's mapping

**What moves.** The unit-square mapping every curve editor writes leaves the
editors and moves into an edge of its own:

- `Source/CurvePlot.h` - a plot's pixel rectangle (`Plot`: x, y, width,
  height), the forward mapping (`xFor`, `yFor`), its inverse (`normX`, `normY`
  and the top-based `normYTop`), the freehand rule (`kFreehandPx`,
  `freehandStep`, `shouldAppend`) and the drag delta (`deltaX`, `deltaY`).

The review's R053 asks for the curve editor's reusable facilities to be
consolidated. R5.13 takes the first slice: the mapping between the unit square
and the plot, which five curve editors and the envelope inspector all wrote
again:

```cpp
x = plot.x + clamp01 (n) * plot.width
y = plot.bottom - clamp01 (v) * plot.height
n = clamp01 ((px - plot.x) / max (1, plot.width))
v = clamp01 ((plot.bottom - py) / max (1, plot.height))
```

The amplitude tables and the frequency table also wrote the freehand rule
again: one sample per three pixels across, `3.0f / max (1, plot.width)`.

**What stays.** Every editor keeps its own plotting domain. The frequency
table's y is a log frequency, not a unit-square value; the sequence panel and
the performance view put the y in page lanes; the mixer does not use the
three-pixel rule at all - it records every point and decimates at the piece
format's cap. The widgets, the colours, the gestures and the commands stay
with the editors too.

**The arithmetic is copied, not improved.** The old guards are the edge's:
`max (1, width)` and `max (1, height)` keep a zero-sized plot finite, the
mapping clamps on the unit square, and the envelope's drag delta keeps its
unguarded division (`deltaX`/`deltaY`) exactly as it was. The envelope's
`toPixel` now asks for the clamped mapping; every point that reaches it has
already been clamped by the codec or by an edit.

**The behaviour is unchanged.** The curves land on the same pixels, the drag
and double-click inverses give the same points, and the golden render and the
v0.29 fixture say so.

**The contract.** One suite, written before the move,
`Source/SelfTests/SelfTestCurvePlot.cpp` (18 checks at the characterization, 24 after
the move).

It paints each editor off-screen and reads the pixels - no window, no device
and no message loop. It takes each plot from the editor's own `plotRect()`
where that is public (the amplitude tables, the mixer, the frequency table and
the sequence panel) and reconstructs it from the layout rule where it is
private (the envelope inspector and the performance view). It pins:

- the plot's frame at its corner;
- the curve passing through the unit square at the quarter and three-quarter
  positions;
- the amplitude tables' freehand count (one sample per three pixels) and the
  clamp past the plot's corner;
- the mixer adding the drag's points to the curve it started with;
- the envelope's pixel delta and its double-clicked point;
- the frequency table's line drag mapping back through the log axis;
- the sequence's points across the page and the performance trail across its
  plot;
- the edge against the old arithmetic, including a one-pixel plot, a
  zero-sized plot and fractional pixels.

The pixel probe reads one column, not a square: a curve is a function of x, so
a vertical error cannot slide along a shallow line. The suite has teeth - a
five-pixel shift makes all six curve checks fail, and a four-pixel freehand
step makes the amplitude sampling count fail (11 against 9).

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the editors are described in
[`curve-plot-edge.md`](curve-plot-edge.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.40 R5.14 - the canvas's look

**What moves.** The fill and the frame every plotting surface draws leave the
surfaces and move into a theme edge of their own:

- `Source/CanvasTheme.h` - the two canvas roles' fill and border (`kOverlay`:
  `0xff14141a` / `0xff3a4a6a`; `kInspector`: `0xff1e1e26` / `0xff34343f`) and
  the border's width (1 px).

The review's R055 asks for the LookAndFeel and the theme registry to be
extracted, and R5.12 left the plots' colours behind with the note that they
were the theme's business. R5.14 pays that note: the theme registry's second
step is the canvas every plot draws. The review's R053 also lists the curve
canvas among the facilities that repeat.

Eight surfaces wrote the canvas again:

```cpp
g.setColour (juce::Colour (fill));
g.fillRect (plot);
g.setColour (juce::Colour (border));
g.drawRect (plot, 1);
```

The overlay cards' canvases - the amplitude tables' transfer curve, the
mixer's envelope, the frequency table's plot, the sequence's plot and the
performance view's trajectory - share the dark fill and the blue frame. The
main window's inspector canvases - the score, the envelope and the waveform -
share the card's surface and the card's border.

Nothing made the eight copies agree, and a new plotting surface would have had
to copy the look a ninth time.

**What stays.** The canvases' contents stay with the surfaces: the grid, the
curves, the page lanes, the labels, the playhead, the selection and the
commands. The lists are not canvases: their `0xff14141a` fill and `0xff34343f`
border stay where they are. The rest of the app's colours - the text, the
grid, the selected row - move with the rest of the theme registry.

**The same value can be two roles.** `0xff1e1e26` is the inspector canvas's
fill here and the card's surface there; `0xff14141a` is the overlay canvas's
fill here and the lists' fill there. R5.14 moves the *canvas's* role, and the
other roles keep their own literals until the theme registry says otherwise.

**The arithmetic is copied, not improved.** The old frame was a one-pixel
`drawRect` on the plot; the edge says the width once (`kBorderWidth` is
`1.0f`), and the surfaces ask for it by name. The fill and the frame are the
same pixels.

**The behaviour is unchanged.** The canvases look the same, and the golden
render and the v0.29 fixture say so.

**The contract.** One suite, written before the move,
`Source/SelfTests/SelfTestCanvasTheme.cpp` (18 checks at the characterization, 28 after
the move).

It paints each surface off-screen and reads the pixels - no window, no device
and no message loop. It pins:

- the fill of each surface at a point away from the grid, the curve, the
  lanes and the labels;
- the frame at the plot's corner, exactly;
- the two roles being different.

The move added the checks that pin the edge against the app: each surface
paints the theme's role, the theme holds the values the surfaces have always
painted, and the theme keeps the two roles apart. The suite has teeth - a
one-step change to the overlay border makes all five overlay border checks
fail, and the theme's own values check with them.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays in the surfaces are described in
[`canvas-theme-edge.md`](canvas-theme-edge.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.41 R5.15 - the lists' look

**What moves.** The surface, the frame and the selected row every list-based
card draws leave the cards and move into a theme edge of their own:

- `Source/ListTheme.h` - the list's surface (`0xff14141a`), its border
  (`0xff34343f`), the selected row (`0xff2c3e58`) and the border's width
  (1 px).

The review's R055 asks for the LookAndFeel and the theme registry to be
extracted. R5.12 took the card's frame and R5.14 the canvases; R5.14 left the
lists behind with the note that they are not canvases. R5.15 pays that note:
the theme registry's third step is the list every list-based card draws.

Three lists wrote the look again:

```cpp
g.setColour (juce::Colour (0xff14141a));
g.fillRect (list);
g.setColour (juce::Colour (0xff34343f));
g.drawRect (list, 1);
...
if (i == sel)
{
    g.setColour (juce::Colour (0xff2c3e58));
    g.fillRect (row);
}
```

The amplitude tables' bank, the mixer's channel list and the arc-group panel's
list share the dark surface, the frame and the blue selected row. Nothing made
the three copies agree, and a fourth list would have had to copy the look
again.

**What stays.** The rows stay with the panels: the row height, the colour
chip, the row's inset, the text and the scroll position. The lists' text
colour (`0xffd0d0d8`) moves with the typography, not with the surface. The
mixer's scrollbar keeps its own colours. The rest of the app's colours - the
grid, the playhead, the labels - move with the rest of the theme registry.

**The same value can be two roles.** The list's surface is the overlay
canvas's fill today, and the list's border is the card's border today. R5.15
moves the *list's* role; the other roles keep their own values until the
theme registry says otherwise.

**The arithmetic is copied, not improved.** The old frame was a one-pixel
`drawRect` on the list; the edge says the width once, and the lists ask for it
by name. The surface, the frame and the selected row are the same pixels.

**The behaviour is unchanged.** The lists look the same, and the golden render
and the v0.29 fixture say so.

**The contract.** One suite, written before the move,
`Source/SelfTests/SelfTestListTheme.cpp` (13 checks at the characterization, 24 after
the move).

It paints each shell off-screen and reads the pixels - no window, no device
and no message loop. It pins:

- the surface below the last row, away from the rows and the text;
- the frame at the list's top-left corner, exactly;
- the selected row's fill at its right edge, past the chip and the text;
- the three lists agreeing on all three colours, and the selected row being a
  third colour.

The move added the checks that pin the edge against the app: each list paints
the theme's surface, border and selected row; the theme holds the values the
lists have always painted; and the theme keeps the selected row apart from the
surface and the frame. The suite has teeth - a one-step change to the selected
row makes the three selected-row checks fail, and the theme's own values check
with them.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays in the panels are described in
[`list-theme-edge.md`](list-theme-edge.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.42 R5.16 - the score's grid

**What moves.** The five colours the score canvas's grid is drawn with leave
the renderer and move into a palette edge of their own:

- `Source/ScoreGridTheme.h` - the time lines (`0xff2a2a35`), the faint pitch
  lines (`0xff26262f`), the strong pitch lines (`0xff3a3a4d`), the reference
  line (`0xffff9f0a`) and the labels (`0xff8a8a99`).

The review's R055 lists the score palette among the tokens the theme registry
should own. R5.12 took the card, R5.14 the canvas and R5.15 the list; R5.16
takes the first slice of the score: the grid. The review's R056 (the optional
historical theme) is the reason the score's colours are worth naming - a
historical score palette can replace these five roles without touching the
renderer's branches.

The grid wrote the five colours in every branch:

```cpp
g.setColour (juce::Colour (0xff2a2a35));   // the time lines
g.setColour (juce::Colour (0xff26262f));   // the faint lines
g.setColour (juce::Colour (0xff3a3a4d));   // the strong lines
g.setColour (juce::Colour (0xffff9f0a));   // A440 / Ref
g.setColour (juce::Colour (0xff8a8a99));   // the labels
```

The same five appear in the osc layer's chromatic lines, the sample and live
layers' ratio lines and the custom tuning's degrees. Nothing made the branches
agree, and a historical palette would have had to find them all.

**What stays.** The grid's geometry stays with the renderer: the time step,
the pitch range, the octave rule, the label text and the label positions. The
rest of the score's palette - the zones, the arcs' selection, the sample
layer's overlays, the playhead, the gesture and the hints - is still the
renderer's. The arc colours are the waves' data, not the theme's.

**The same value can be two roles.** The reference line's orange is the
palette's orange too; the grid's role is named here so a historical theme can
move it without moving the arc palette. The labels' grey is the lists' text
grey today; the roles are separate.

**The arithmetic is copied, not improved.** The five values are the ones the
renderer has always painted. The branches still choose which role to paint;
the edge only says what each role is.

**The behaviour is unchanged.** The grid looks the same, and the golden render
and the v0.29 fixture say so.

**The contract.** The score render's suite (`Source/SelfTests/SelfTestScoreRender.cpp`)
grew by three checks at the characterization and seven with the move, from 18
to 28.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. It pins:

- the time grid's colour, on and off;
- the faint pitch lines, by count and at a known line;
- a C line's strong colour and the A440 line's orange;
- the labels' colour.

The move added the checks that pin the edge against the app: each of the five
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the five roles apart. The
suite has teeth - a one-step change to the time grid makes the grid's own
check fail, and the theme's own values check with it.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays in the renderer are described in
[`score-grid-theme.md`](score-grid-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.43 R5.17 - the sieve zones' look

**What moves.** The four colours the score canvas's sieve zones are drawn with
leave the renderer and move into a palette edge of their own:

- `Source/ScoreZoneTheme.h` - the zone's fill (`0x2a5ac8fa`), its border
  (`0x805ac8fa`), the selected zone's border (`0xff8ad4ff`) and the zone's
  label (`0xffb8e0ff`).

R5.16 took the score's grid; R5.17 takes the score's zones. The review's R055
lists the score palette among the tokens the theme registry should own, and
the review's R056 (the optional historical theme) is the reason the zones'
colours are worth naming: a historical score paints its zones differently, and
the roles make that a change of four values.

The renderer wrote the four colours again:

```cpp
g.setColour (juce::Colour (0x2a5ac8fa));
g.fillRect (rect);
g.setColour (z.id == s.selectedZone ? juce::Colour (0xff8ad4ff)
                                    : juce::Colour (0x805ac8fa));
g.drawRect (rect, z.id == s.selectedZone ? 2.0f : 1.0f);
...
overlay.push_back({ lab, 10.0f, juce::Colour (0xffb8e0ff), ... });
```

**What stays.** The zones' geometry and their meaning stay with the renderer:
the rectangle, the selection rule, the label's text, the label's position and
the border's thickness. The rest of the score's palette - the arcs'
selection, the sample layer's overlays, the playhead, the workspace's mark,
the gesture and the hints - is still the renderer's.

**The same value can be two roles.** The zone's fill is the arc palette's blue
today; the zone's role is named here so a historical theme can move it without
moving the arcs.

**The arithmetic is copied, not improved.** The four values are the ones the
renderer has always painted. The renderer still chooses which role to paint
and how thick the frame is; the edge only says what each role is.

**The behaviour is unchanged.** The zones look the same, and the golden render
and the v0.29 fixture say so.

**The contract.** The score render's suite (`Source/SelfTests/SelfTestScoreRender.cpp`)
grew by four checks at the characterization and six with the move, from 28 to
38.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. It pins:

- the zone's fill, as the translucent blend it is;
- the zone's border, on the top edge and on the left edge;
- the zone's label.

The zone the new checks use is placed so that its edges land on whole pixels:
a frame on a fractional edge is spread over two rows, and the two rows are
blends of the border and of what is behind it - not the border's colour. The
suite reads the zone's rectangle from the editor's own `zoneRectForTest`.

The translucent blend is compared within one step: the renderer blends and
truncates, while `juce::Colour::overlaidWith` rounds, and the two can differ
by one in a channel. The opaque fill and label are compared exactly.

The move added the checks that pin the edge against the app: each of the four
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the four roles apart. The
selected zone's border is the one role no check reads from a pixel - the
editor has no public way to select a zone, so the theme's own values check
pins it. The suite has teeth - a one-step change to the fill makes the fill's
two checks fail, and the theme's own values check with them.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays in the renderer are described in
[`score-zone-theme.md`](score-zone-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.44 R5.18 - the score's chrome

**What moves.** The six colours the score canvas draws its own furniture with
leave the renderer and move into a palette edge of their own:

- `Source/ScoreChromeTheme.h` - the playhead (`0xffff375f`), the workspace's
  mark (`0xff30d158`), the centre scrub line (`0x5042506a`), the plate under
  the canvas's labels (`0xcc0e0e14`), the hint line (`0xff9a9aa5`) and the
  second hint line (`0xff6f7080`).

R5.16 took the score's grid, R5.17 the score's zones and R5.18 the score's
chrome: the things the canvas draws over the piece that are the app's and not
the piece's. The review's R056 (the optional historical theme) is the reason
these are worth naming - a historical score has its own playhead, its own
hints, and the roles make that a change of six values.

The renderer wrote the six colours again:

```cpp
g.setColour (juce::Colour (0x5042506a));   // the centre scrub line
g.setColour (juce::Colour (0xcc0e0e14));   // the plate under the labels
g.setColour (juce::Colour (0xffff375f));   // the playhead
g.setColour (juce::Colour (0xff30d158));   // the workspace's mark
drawHintRight (hint, 11.0f, juce::Colour (0xff9a9aa5), ...);
drawHintRight (help, 10.0f, juce::Colour (0xff6f7080), ...);
```

**What stays.** The chrome's geometry and its meaning stay with the renderer:
the playhead's position, the triangle's shape, the grip's row, the plate's
inset, the hints' text and their positions. The rest of the score's palette -
the sieve's pitch guides, the in-progress gesture and the marquee - is still
the renderer's. The arcs' colours are the waves' data, not the theme's.

**The same value can be two roles.** The playhead's red is the arc palette's
pink today, and the hint's grey is the status label's grey in the toolbar.
The roles are named here so they can move apart; the other roles keep their
own values until the theme registry says otherwise.

**The arithmetic is copied, not improved.** The six values are the ones the
renderer has always painted. The two translucent ones are still blended over
the canvas by the renderer.

**The behaviour is unchanged.** The chrome looks the same, and the golden
render and the v0.29 fixture say so.

**The contract.** The score render's suite (`Source/SelfTests/SelfTestScoreRender.cpp`)
grew by six checks at the characterization and nine with the move, from 38 to
53.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. It pins:

- the playhead's line and its triangle;
- the workspace's mark;
- the centre scrub line;
- the plate under the labels;
- the two hint lines.

The probes are where the renderer actually draws. The playhead's triangle is
read one column to the left of the line: the triangle's own pixels, not the
line's, and not the antialiased edge between them. The scrub line is read
clear of the note labels' plates at the plot's left end. The plate and the
scrub line are translucent, so they are read as the blend they are - within
one step, because the renderer blends and truncates while
`juce::Colour::overlaidWith` rounds.

The move added the checks that pin the edge against the app: each of the six
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the six roles apart. The
suite has teeth - a one-step change to the playhead makes the playhead's two
pixel checks fail, and the theme's own values check with them.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays in the renderer are described in
[`score-chrome-theme.md`](score-chrome-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.45 R5.19 - the score's guides

**What moves.** The three colours the magnetic sieves are drawn with leave
the renderer and move into a palette edge of their own:

- `Source/ScoreGuideTheme.h` - the page's sieve's pitch guides
  (`0x2438bdf8`), a zone's sieve's pitch guides (`0x3048e0a0`) and a zone's
  time grid (`0x2848e0a0`).

R5.16 took the score's grid, R5.17 the zones, R5.18 the chrome and R5.19 the
guides: the lines the sieves draw so that the magnet's reach is visible. The
review's R056 (the optional historical theme) is the reason these are worth
naming - a historical score draws its sieves differently.

The renderer wrote the three colours again:

```cpp
drawSievePitches (..., juce::Colour (0x2438bdf8));   // the page's sieve
drawSievePitches (..., juce::Colour (0x3048e0a0));   // the zone's sieve
g.setColour (juce::Colour (0x2848e0a0));             // the zone's grid
```

**What stays.** The guides' geometry and their meaning stay with the renderer:
which pitches the sieve lets through, the tuning's axis, the zone's clip, the
time grid's step and the guard on the number of lines. The in-progress
gesture and the marquee are still the renderer's.

**The arithmetic is copied, not improved.** The three values are the ones the
renderer has always painted. All three are translucent, and the renderer still
blends them over what is behind them.

**The behaviour is unchanged.** The guides look the same, and the golden render
and the v0.29 fixture say so.

**The contract.** The score render's suite (`Source/SelfTests/SelfTestScoreRender.cpp`)
grew by three checks at the characterization and five with the move, from 53 to
61.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. It pins:

- the page's sieve's pitch guides, with the sieve on;
- a zone's sieve's pitch guides;
- a zone's time grid.

The probes are where the renderer actually draws. The page's guide is read on
a C pitch with the grid off, so the backdrop is the canvas. The zone's guides
are read inside the zone, over the zone's own fill, and the two are read
apart: the pitch guide on a column that is not one of the zone's time grid
lines (they are every half second), and the time grid on a row that is not
one of the pitch guides. All three are translucent, so they are read as the
blend they are - within one step, because the renderer blends and truncates
while `juce::Colour::overlaidWith` rounds.

The move added the checks that pin the edge against the app: each of the three
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the three roles apart.

**The suite has teeth - and the translucent roles show why the values check
matters.** A one-step change to the page's guide (`0x2438bdf8` to
`0x2438bdf9`) leaves the rendered blend untouched - the guide is drawn at 14%
alpha, so one step of one channel is a fraction of a step of a pixel - and
only the theme's own values check fails. A larger step (the alpha from `0x24`
to `0x30`) makes the guide's own pixel check fail with it. Two failures, no
others.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays in the renderer are described in
[`score-guide-theme.md`](score-guide-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.46 R5.20 - the score's gesture

**What moves.** The three colours the score canvas draws the pointer's work
with leave the renderer and move into a palette edge of their own:

- `Source/ScoreGestureTheme.h` - the gesture's ink (`0xffffffff`), the
  selection marquee's fill (`0x30ffffff`) and its frame (`0xff8ab0ff`).

R5.16 took the score's grid, R5.17 the zones, R5.18 the chrome, R5.19 the
guides and R5.20 the gesture: the last of the score's palette. The review's
R056 (the optional historical theme) is the reason these are worth naming - a
historical score draws its gestures differently.

The renderer wrote the colours again:

```cpp
g.setColour (juce::Colours::white.withAlpha (0.9f));   // the stroke
g.setColour (juce::Colours::white.withAlpha (0.7f));   // the rubber band
g.setColour (juce::Colours::white.withAlpha (0.5f));   // the rubber rectangle
g.setColour (juce::Colour (0x30ffffff));               // the marquee's fill
g.setColour (juce::Colour (0xff8ab0ff));               // the marquee's frame
```

**What stays.** The gesture's geometry and its meaning stay with the renderer:
the stroke's path, the band's anchor, the rubber rectangle's corners, the
marquee's rectangle and the three opacities. The opacities stay because they
are the gesture's own meaning - the stroke is the strongest, the rubber band
is fainter and the rubber rectangle fainter still - and not a colour.

**The arcs' colours are the waves' data.** The live arc's neutral white is
the waves' side of the line and is not the theme's.

**The behaviour is unchanged.** The gesture looks the same, and the golden
render and the v0.29 fixture say so.

**The contract.** The score render's suite (`Source/SelfTests/SelfTestScoreRender.cpp`)
grew by five checks at the characterization and seven with the move, from 61 to
73.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. It pins:

- the freehand stroke in progress;
- the line's rubber band;
- the zone's rubber rectangle;
- the selection marquee's fill and its frame.

The gesture is the one thing the canvas draws that the pointer has to start,
so the suite drives the pointer the way the app's own UI tests do: a
`juce::MouseEvent` down and a drag, through the editor's own mouse handlers,
with the gesture left in progress (no release). Each gesture is driven with
its own tool - Draw, Line, Zone, Select - and the grid is off, so the
backdrop is the canvas.

The probes are where the renderer actually draws. The stroke and the band are
1.5 px wide, so they are read on a half-pixel row (100.5), where the row is
fully covered instead of split over two. The rubber rectangle's frame is read
on its top edge, clear of the corners. The marquee's frame is read on its top
edge and its fill inside it. The three inks are translucent, so they are read
as the blend they are - within one step, because the renderer blends and
truncates while `juce::Colour::overlaidWith` rounds.

The move added the checks that pin the edge against the app: each of the three
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the three roles apart. The
suite has teeth - a one-step change to the marquee's frame makes the frame's
own check fail, and the theme's own values check with it.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays in the renderer are described in
[`score-gesture-theme.md`](score-gesture-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.47 R5.21 - the theme registry

**What moves.** The values of the eight named palettes leave their eight
headers and move into one registry:

- `Source/ThemeRegistry.h` - the roles (one value set per surface), the
  themes (one value set per theme id) and the lookup.

R5.12 took the card's frame, R5.14 the canvases, R5.15 the lists and R5.16
through R5.20 the score's five slices: the app's look was written down once
per role, but in eight places, and there was no way to hold a second set of
them. R5.21 gives those eight slices a registry - which is what the review's
R056 ("Add optional historical theme boundary") needs: a historical score
draws its sieves differently, and with the values in one table per theme,
that becomes a table rather than a hunt through the renderer.

The eight headers each held their roles as constants:

```cpp
constexpr std::uint32_t kPlayhead = 0xffff375f;   // the score's chrome
constexpr std::uint32_t kFill = 0xff1e1e26;       // the card's surface
```

**What stays.** The eight headers stay, and they stay the doors: each one
keeps its role names and hands back the active theme's slice. The surfaces
that draw themselves still draw themselves, and their geometry and their
meaning stay where they are. The arcs' colours are the waves' data, and the
app's other colours - the panels' text, the knobs, the buttons - are still
their own literals: they are roles without a name, and naming them is the
rest of R055.

**The arithmetic is copied, not improved.** The modern theme holds the values
the app has always painted, coincidences included: the card's fill is the
inspector canvas's fill, the list's fill is the overlay canvas's fill, the
list's border is the card's border. Those are facts about the look, and a
theme is free to let them differ - so the registry keeps them apart as
roles.

**The behaviour is unchanged.** The look is the same, and the golden render
and the v0.29 fixture say so.

**The contract.** The registry's own suite (`Source/SelfTests/SelfTestThemeRegistry.cpp`)
grew by nineteen checks at the characterization and four with the move, from 0
to 23.

It writes the whole named palette down as one table - the eight slices and
the values they hold - and it writes down the two kinds of relationship
between the roles:

- the coincidences: some roles share a value today;
- the separations: some roles must stay apart (the selected row is neither
  the list's surface nor its border, the two canvases are different
  surfaces, a zone's fill is not its border, and so on).

It also pins that the arcs' colours are the waves' data: `upic::paletteColour`
belongs to the piece, not to a theme.

The move added the checks that pin the registry against the app: the active
theme is the modern one, the active theme *is* the modern theme's table, the
lookup gives the modern theme, and the eight doors read the registry's theme
rather than a copy of it.

**The suite has teeth.** A one-step change to the card's fill in the registry
makes two checks fail: the registry's own table check and the card's own
pixel check - the card shell paints the registry's value, so the pixel moves
with it.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays with the surfaces are described in
[`theme-registry.md`](theme-registry.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.48 R5.22 - the look and feel

**What moves.** The app's `LookAndFeel` leaves the window's shell:

- `Source/UpicLookAndFeel.h` - the class, at the app's namespace, in a file
  of its own.

The class was nested in `MainComponent` - 258 lines of the shell's own body,
between the layout's declarations and the shell's data. Nothing outside the
shell could name it, and the shell could not be read without the window.
R5.21 gave the app's *colours* an owner; R5.22 gives the app's *widgets'
behaviour* one.

**What stays.** The class is still the window's look and feel: `MainComponent`
installs it (`setLookAndFeel (&appLaf)`) and still owns it as a member. The
layout still feeds it the scale (`appLaf.uiScale = s`), the icons still come
from `Source/UpicButtonIcons.h`, and the knob's fallback track still comes
from `Source/Knob.h`. The class body is the old one, moved verbatim.

**The behaviour is unchanged.** The look and feel paints what it painted:
the fonts scale with the layout, the icons sit beside the captions, the
status line stays on one line and the knob's fallback track is the slider's
own area. The golden render and the v0.29 fixture say so.

**The contract.** The look and feel's own suite
(`Source/SelfTests/SelfTestLookAndFeel.cpp`) grew by twelve checks at the
characterization and one with the move, from 0 to 13.

It reads the look and feel through the one door there is - the one the window
has installed - and it pins:

- that the window's look and feel is the app's own and not JUCE's default:
  the button's font does not follow the button's height;
- the fonts: the button's, the combo box's and the label's;
- that the fonts follow the layout's scale;
- the knob's fallback: the slider's area is the knob's own track, and an
  ordinary slider keeps JUCE's layout;
- the button's icon: it is drawn, the caption is still drawn beside it, and
  a button with no icon of its own draws none.

The move added the check that pins the edge against the app: the window's
look and feel is the app's own class and not a copy of it.

**The suite has teeth.** Changing the app's design font size in the class
(from 16 to 12) makes two checks fail: the button's font is the design size,
and the fonts follow the layout's scale. Nothing else.

**Two facts the suite found.** The layout's scale at 1280x800 is 0.779, not
1.0 - the toolbar does not fit at that height - so the app's button font is
12.46 px there and the design size is only reached in a taller window. And
an image is read after the `Graphics` that drew into it has gone: a pixel
read while the graphics is still alive reads the image before the draw.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the fonts and what stays with the window are described in
[`look-and-feel.md`](look-and-feel.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.49 R5.23 - the controls' look

**What moves.** The interactive chrome's colours join the theme registry's
ninth slice:

- `Source/ThemeRegistry.h` - `SliderLook`, `KnobLook`, `EditorLook` and
  `ControlLook`, and `Theme::controls`;
- `Source/ControlTheme.h` - the door into the active theme's control roles.

The slider block was copy-pasted four times - the main window and the mixer,
group and performance panels - with the same five colours. The button's face
was written ten times across seven panels. The knob's disc and its value
pill were six literals in `Source/Knob.h`, and its value editor four more.
R5.21 gave the app's *colours* an owner and R5.22 its *widgets' behaviour*;
R5.23 gives the controls' own look one.

**What stays.** The widgets themselves stay where they are: the slider's
text-box sizes, the knob's geometry (the disc's side, the arc's thickness,
the pill's radius) and the button's layout are the widgets' business. The
buttons' *on* colours - the mute's red, the solo's green, the play's green,
the stop's and the record's reds - are the buttons' meaning, not the app's
chrome, and they stay with the buttons that carry them. The knob's value arc
already reads the slider's track colour, so it follows the theme without a
second role. The panels' text levels, the plot surface, the arc list's
selected row and the sample panel's signal line are not in this slice: the
first is the typography's and the others are the other surfaces'.

**The behaviour is unchanged.** The controls paint the same colours, and the
golden render and the v0.29 fixture say so.

**The contract.** The controls' own suite
(`Source/SelfTests/SelfTestControlTheme.cpp`) grew by 27 checks at the characterization
and four with the move, from 0 to 31.

It reads the controls through the components that own them:

- the sliders, by their five colour ids, in the main window and in the three
  panels that theme their own sliders;
- the buttons, by their face, in the seven panels that paint one;
- the knob's disc, by four pixels - the body's top and bottom, the rim and
  the track's arc;
- the knob's value pill, by two pixels - its fill and its frame;
- the knob's value editor, by its four colour ids.

It also writes down the look's coincidences: the slider's groove and its
frame are the same colour, the knob's editor repeats the slider's text and
accent, its selection is that accent at `0x33` alpha, and the knob's body has
two ends.

The move added the four checks that the theme's table holds the look the
controls paint. The registry's own suite grew by one - the controls' table -
and its doors check now covers nine doors.

**The suite has teeth.** A one-step change to the slider's groove and to the
knob's body top makes ten checks fail: the registry's table check, the
slider's and the knob's theme checks, all six slider probes, and the
pre-existing "all the numeric sliders wear the same colours" check - the
controls read the table, so the widgets move with it.

**A fact the suite found.** The knob's disc gradient is drawn by JUCE's
packed-byte tween, which biases the dark end by a few steps: the bottom pixel
reads a little darker than the role's value. The suite pins the top exactly
and the bottom with a tolerance of 4, and leaves the role's exact value to
the theme's table. The old `SelfTestUi.cpp` check over all 28 sliders stays
green, and now also proves the wiring beyond the suite's six named probes.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays with the widgets are described in
[`control-theme.md`](control-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.50 R5.24 - the app's text

**What moves.** The app's text levels join the theme registry's tenth slice:

- `Source/ThemeRegistry.h` - `TextLook` and `Theme::text`;
- `Source/TextTheme.h` - the door into the active theme's text roles.

The app wrote its text colours down as literals, over and over: the window's
labels were white, the panels' labels `0xffc9c9d4`, the hints `0xff7a7a86`,
the status line `0xff9a9aa5`, and the three lists drew their rows' text in
`0xffd0d0d8`. R5.21 gave the app's *colours* an owner, R5.22 its *widgets'
behaviour* and R5.23 the controls' own look; R5.24 gives the text one.

**What stays.** The fonts stay where they are: they are sizes that scale, and
the look and feel owns them for now. The outliers stay where they are too,
and each for a reason: the OSC status label's `0xff9a9aa6` is one step from
the hint level, the MIDI and OSC section labels wear their own accents, the
wave shape buttons' captions are white on the wave's own colour, the score
view bar's editors keep their own empty-text colour, the arc list has a
palette of its own, the plot axis labels are one step from the dim level, and
the sample panel's signal line is a line, not text. The wave and envelope
editors' captions belong to those editors.

**The behaviour is unchanged.** The text is painted in the same colours, and
the golden render and the v0.29 fixture say so.

**The contract.** The text's own suite (`Source/SelfTests/SelfTestTextTheme.cpp`) grew
by 15 checks at the characterization and three with the move, from 0 to 18.

It reads the text through the components that own it:

- 23 labels, by their colour id: the window's toolbar, OSC and live labels,
  the score view bar's readout and point labels, the material's labels, the
  voice label, the two hints, the status line and the sample panel's info
  label;
- the three lists' row text and the sample panel's empty message, by their
  pixels.

It also writes down the look's relationships: the levels are apart, and the
status line's hint is the score canvas's hint - the same colour today, and a
theme is free to let them differ.

The move added the three checks that the theme holds the text and that its
levels stay apart. The registry's own suite grew by one - the text's table -
and its doors check now covers ten doors.

**The suite has teeth.** A one-step change to the secondary level makes six
checks fail: the registry's table check, the theme's own table check and the
four label checks that read that level. A gross change to the row level - the
lists' text - makes the three list checks fail as well, because the lists
draw their rows' text in the level's colour.

**A fact the suite found.** A drawn glyph is read by its pixels, and a
glyph's core is the text's own colour while its edges are blends: the pixel
checks therefore carry a tolerance of three, and a one-step drift in a
drawn colour is caught by the theme's table rather than by the pixels. The
score view bar's editors keep their own empty-text colour, because a
headless render does not draw an editor's placeholder.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the levels and what stays with the text's owners are described
in [`text-theme.md`](text-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.51 R5.25 - the arc list's palette

**What moves.** The arc list's palette joins the theme registry's eleventh
slice:

- `Source/ThemeRegistry.h` - `RevLook`, `ModeLook`, `ArcListLook` and
  `Theme::arcList`;
- `Source/ArcListTheme.h` - the door into the active theme's arc list roles.

The arc list is the score's inventory: the panel that says what the score
holds - a group header per kind of arc, then a row per arc with its pitch
range, its time span, its page and its frequency space. It draws everything
by hand, and it wrote its colours down as literals: the panel's frame
(`0xff24242c`), the column header (`0xff6a6a76`), the selected row's wash
(`0x30ffffff`), the rows' titles (`0xffd6d6e0`, and white when the row is
chosen), the rows' columns (`0xff9a9aa8`, and `0xffe8e8f0` when chosen), the
Rev box (four colours) and the mode box (three). R5.21 gave the app's
*colours* an owner, R5.22 its *widgets' behaviour*, R5.23 the controls' own
look, R5.24 the app's text; R5.25 gives the arc list's palette one.

**What stays.** The panel's layout stays with the panel: the columns' widths,
the row heights, the header's titles and the padding. The group's accent
stays too, and it is data for the same reason the arcs' palette is data: the
group header wears the *kind's* colour - the OSC group's blue, the sample
group's amber, the live group's red, the PM group's violet - and the model
sets it (`MainComponent::rebuildArcList`). The panel's background is the
window's background (`upic::uiBackground()`), not a role of its own.

**The behaviour is unchanged.** The panel paints the same colours, and the
golden render and the v0.29 fixture say so.

**The contract.** The arc list's own suite (`Source/SelfTests/SelfTestArcListTheme.cpp`)
grew by 18 checks at the characterization and one with the move, from 0 to
19.

It paints the panel off-screen and reads the palette by its pixels. The
panel's scale is one when it is 620 tall, so the rows land where the probes
expect them: the column header is 14 tall, a row is 20, a group header is 22,
and the first row starts at y = 20.

It reads:

- the frame, the column header and the selected row's wash;
- the rows' titles and their columns, plain and chosen;
- the Rev box's face when the arc is reversed and when it is not, its frame
  and the ink of its "R";
- the mode box's face, its frame and its caption;
- the group header's accent, to say that the group's colour is the kind's own.

It also writes down the palette's relationships: the rows' two levels are
apart, the selected row's fill is a wash rather than a colour of its own, and
the two boxes wear different faces.

The move added the check that the theme holds the palette. The registry's own
suite grew by one - the arc list's table - and its doors check now covers
eleven doors.

**The suite has teeth.** A one-step change to the Rev box's face makes three
checks fail: the registry's table check, the theme's own table check and the
box's own face check, which reads the face exactly. A five-step change to the
rows' title makes the title's pixel check fail as well. Both were run: the
registry was perturbed, the suite was rebuilt, and four checks failed.

**Two facts the suite found.**

- **The panel did not include what it used.** `Source/ArcListPanel.h` called
  `upic::uiBackground()` without including `Source/UpicTheme.h`; it worked
  because every translation unit that included the panel had included
  `UpicTheme.h` first. The header now includes it.
- **A one-pixel frame is read where it is drawn.** A rounded box's frame is a
  stroke over its own face, at half coverage, so the frame's colour is read
  as the blend of the two - `face.overlaidWith (frame.withAlpha (0.5f))` -
  and the software renderer agrees with that arithmetic exactly. The filled
  faces are read exactly, and a drawn glyph's core carries its colour while
  its edges are blends, so the text is read with a tolerance of one.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays with the arc list are described in
[`arc-list-theme.md`](arc-list-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.52 R5.26 - the app's typography

**What moves.** The app's type joins the theme registry's twelfth slice:

- `Source/ThemeRegistry.h` - `TypeStep`, `TypeLook` and `Theme::type`;
- `Source/TypeTheme.h` - the door into the active theme's type steps.

The app painted its text with sizes written down at the site: eighty-two type
sites in eighteen files, seventy-two of them naming a size as a literal (14
bold for a panel's title, 10 plain for a plot's caption, 12.5 bold for a hint,
16 for a button). R5.21 gave the app's *colours* an owner, R5.22 its *widgets'
behaviour*, R5.23 the controls' own look, R5.24 the app's text and R5.25 the
arc list's palette; R5.26 gives the app's type one.

**What stays.** The sizes that scale stay with the owner that scales them:
the look and feel's button and toggle fonts are the design sizes scaled by
the layout's scale, the score view bar's readout and fields are the small
steps scaled by the bar's scale, and the knob's caption is its design size
scaled by the knob's scale. The clamps stay too - the button's font is
clamped to 8..16 px, the toggle's to 8..15 px, the score view bar's to at
least 9 px, the knob's caption to 7..13 px, the sidebar's hints to
8..12.5 px. Those are the owners' rules about how small a control may get,
not the app's type. Two sizes are not sizes at all and stay where they are:
the knob's value pill draws its number at 46% of the pill's height, and the
look and feel draws a label at the label's own height times the layout's
scale.

**The behaviour is unchanged.** The app paints the same type, and the golden
render and the v0.29 fixture say so.

**The contract.** The type's own suite (`Source/SelfTests/SelfTestTypeTheme.cpp`) grew
by 34 checks at the characterization and 9 with the move, from 0 to 43.

The suite reads the type through the fonts themselves, not through pixels.
JUCE's `Graphics` takes a graphics context and the context's `setFont` is
virtual, so a context that writes nothing and remembers the type it is given
sees exactly what a panel draws with:

```cpp
struct FontRecorder : juce::LowLevelGraphicsContext
{
    std::vector<Type> types;
    juce::Font current { juce::FontOptions{} };   // JUCE's own default

    void setFont (const juce::Font& f) override
    {
        const Type t { f.getHeight(), f.isBold() };
        if (types.empty() || ! (types.back() == t))
            types.push_back (t);
        current = f;
    }
    ...
};
```

It reads:

- the panels - the amplitude table, the mixer, the frequency table, the
  groups, the performance view, the sequence panel, the sample panel, the
  clear page's warning, the arc list, the wave, the material and the envelope
  editors, and the score canvas with and without its grid;
- the labels - the window's sections, hints, headings and OSC labels, the
  panels' own labels, the knob's editor, the score view bar's readout and
  fields;
- the look and feel - the button, the toggle, the combo box and the label;
- the knob's caption.

It also writes down the scale's relationships: no two steps are alike, and
five sizes carry both a plain and a bold step.

The move added the checks that pin the edge against the app: the panels'
recorded type is the theme's steps, step for step; the labels wear the
theme's steps; the look and feel's controls wear the theme's design sizes;
and the theme's sixteen steps are all apart. The registry's own suite grew by
one - the type's table - and its doors check now covers twelve doors.

**The suite has teeth.** A one-step change to the rows' text (12 plain →
12.5 plain) makes seven checks fail: the registry's table check, the three
panels' type checks that wear that step, the arc list's type check, and the
two label checks that read that step. It was run: the registry was perturbed,
the suite was rebuilt, and seven checks failed.

**Three facts the suite found.**

- **A font is a JUCE type, so the door is not JUCE-free.** The registry holds
  a number and a flag, and the whole scale can be checked without a window;
  the door hands out `juce::Font`s, so it has to speak JUCE. It is the one
  door of the twelve that does.
- **`Graphics::setFont (float)` inherits.** It takes the font in force and
  changes its height, so the typeface, the flags and the metrics kind come
  from the font that was already there. The wave and the envelope editors set
  their captions' *size* only, and the weight they inherit is the weight the
  panel had before - the move had to keep that.
- **JUCE's default font is 14 pt plain.** The sample panel's "No material in
  this slot" message is drawn with it, because that panel sets no font of its
  own, and it stays that way.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the roles and what stays with the type's owners are described
in [`type-theme.md`](type-theme.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.53 R6.1 - the transport's state machine

R6's first step, and the review's R023 ("Extract TransportStateMachine"). The
review puts the *audio session guards* under this owner: the state transitions
and the stale-event rejection.

**What moves.** `Source/TransportStateMachine.h` - a new, JUCE-free header:

- `TransportState` - the four states (`stopped`, `starting`, `playing`,
  `stopping`), the values the shell's atomic always carried;
- `TransportOutcome` - what a request did (`ignored`, `started`, `resumed`,
  `fading`, `idle`);
- `TransportStateMachine` - the table itself: the two requests (`play()`,
  `stop()`), the two fade edges (`startCompleted()`, `stopCompleted()`) and
  the three edges that are not fades (`prepare()`, `runEnded()`, `reset()`).

The table was in six places in the shell: the Play column and the Stop column
in `MainComponent::startPlayback()` and `MainComponent::stopPlayback()`, the
two fade edges in `MainComponent::applyTransportGain()`, the device-restart
edge in `MainComponent::prepareToPlay()`, the run-ended edge at five sites in
`MainComponentAudio.cpp` and the piece-replaced edge in
`MainComponentPiece.cpp`.

**What stays.** The gain envelope - the ramp, its length (`kStopFadeSec`, 30
ms) and its continuity - is the shell's; so are the engine reset, the
playhead (the rewind at the end of a page, the direction-aware seek and the
sync the audio thread's stop message carries back), the button, the score and
the preallocated mailbox. The preview routes are the preview router's
business, and they are not in this phase.

**The behaviour is unchanged.** The table is the same table, the fades are the
same fades, and the golden render and the v0.29 fixture say so.

**One subtlety the move had to keep.** A Play's side effects - the preview
routes are cancelled, the playhead is rewound, the voices are re-anchored -
have to be in place *before* the audio thread can see the new state: at the
end of a page, a block rendered under `Starting` at the old playhead would
end the page again. So `play()` takes a preparation callback, runs it first
and tells it what the request does (a fresh run rewinds and re-anchors; a
cancelled fade does neither). The machine's `stop()` is the plain request.

**The contract.** The transport's own suite (`Source/SelfTests/SelfTestTransportMachine.cpp`)
grew by 41 checks at the characterization and 27 with the move, from 0 to 68.

The characterization wrote the machine's facts down at the level the machine
will own them: the four states and the three questions the rest of the code
asks of them; the two fades' lengths (the 30 ms ramp completes on the third
512-sample block at 44.1 kHz and on the first at 8 kHz); the device-restart
edge; the run-ended edge (the page's end stops the transport *without* a fade
- no `Stopping` is seen and the page ends inside its own blocks); the
piece-replaced edge; and the idle Stop, which is a no-op for the state *and*
for the message playhead.

The move added the checks that pin the machine against the app: the machine's
own table walked on its own (eight cells - every state, every request, the
state it must leave behind and the outcome it must report), the app walked
through the same table (the shell's state is the machine's state, cell by
cell), and the machine's five edges - including the race fix, where the
cancelled fade's late completion must not stop the transport.

**The suite has teeth.** Two perturbations of the machine - Play from Stopping
storing `Starting` instead of `Playing`, and a preparation settling `Starting`
to `Stopped` instead of `Playing` - make 11 of the 4,077 checks fail: R0's
table, the F1 fade check, the characterization's cancel and preparation
checks, the machine's table and edge checks, and the app's walk. It was run:
the machine was perturbed, the suite was rebuilt, and eleven checks failed.

The boundary, the table and what stays with the shell are described in
[`transport-state-machine.md`](transport-state-machine.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.54 R6.2 - the snapshot publication

R6's second step, and the review's R026 ("Extract SnapshotPublisher"). The
review puts the *snapshot publication* under this owner: the route between the
message thread and the audio thread, and the policy that decides when the
model goes out.

**What moves.** `Source/SnapshotPublisher.h` - a new header:

- `SnapshotPublisher` - the publication itself: the handover, the policy
  (`shouldPublish()`), the count, and the reader's three doors (`take()`,
  `retireReader()`, `clear()`).

The publication lived in five places in the shell: the handover in
`MainComponent::publishModelSnapshot()`, the policy in
`MainComponent::timerCallback()`, the reader's take in
`MainComponentAudio.cpp`, the reader's retirement in `MainComponentLayout.cpp`,
and three scalars in `MainComponent.h` - the published epoch, the safety-net
clock and the publication count.

**What stays.** The snapshot's *content* is still the shell's: the pages, the
compiled LUTs, the resolved groups and the extraction preview are built by
`MainComponent::publishModelSnapshot()` and handed over finished. So are
`ModelSnapshot` (the immutable snapshot itself) and `SnapshotHandover` (the
one-writer/one-reader contract the two threads share). The publisher owns the
*route*, not the *parcel*.

**The behaviour is unchanged.** The same snapshots are published at the same
moments, the audio thread takes the same ones, and the golden render and the
v0.29 fixture say so.

**One subtlety the move had to keep.** The publication is a one-writer,
one-reader handover and the reader is the audio thread: it never allocates and
never frees. The publisher keeps the reader's live pointer *inside* itself, so
the reader's pointer and the writer's handover cannot drift apart. Before the
move the handover and the pointer sat next to each other, and the policy's two
facts and the count sat ninety lines further down, at the other end of the
class.

**The contract.** The publisher's own suite
(`Source/SelfTests/SelfTestSnapshotPublisher.cpp`) grew by 20 checks at the
characterization and 25 with the move, from 0 to 45.

The characterization wrote the publication's facts down at the level the owner
would own them: the handover (the reader takes the newest snapshot, keeps the
last one when nothing new came, and the writer - never the reader - frees what
the reader retired), the policy (the epoch signal and the 2 s safety net), the
count, the load that publishes at once, and the real-time invariant: the
reader's path neither allocates nor frees.

The move added the checks that pin the owner against the app: the publisher's
own policy walked on its own (quiet, the epoch, the safety net's 2 s), the
publisher's own handover and shutdown, and the app walked through the same
policy (the shell's count is the publisher's count; the app's tick follows the
publisher's answer; a change publishes what the publisher says is due).

**The suite has teeth.** Two perturbations of the publisher - the policy losing
the epoch signal (only the 2 s safety net speaks), and the shell publishing
unconditionally instead of asking the publisher - make 6 and 4 of the 4,122
checks fail. It was run: the publisher was perturbed, the suite was rebuilt, and
six checks failed; then the shell was perturbed, the suite was rebuilt, and
four checks failed.

**The edge.** The publisher is a door, not a leaf: it speaks the model's
snapshot type, so it carries JUCE with it. It is **not** one of the gate's
JUCE-free groups - the gate's five groups are the same five as before this
phase, and adding this header to the checker's list is R8's business. The
suite pins the header instead.

**What is not covered yet.** The ordinary preview's own handover
(`ordinaryPreviewSnapshots`) and the extraction preview's generation are still
the shell's, and so are the preview routes - they are the preview router's
business (R6.3). The audio runtime's lifecycle is R6.4; the callback's own
orchestration is R028. There is no publication id: the epoch says which model
the snapshot was built from and the snapshot carries the revision and the page
epoch, but the publisher does not number its publications.

The boundary, the policy and what stays with the shell are described in
[`snapshot-publisher.md`](snapshot-publisher.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.55 R6.3 - the preview routes

R6's third step, and the review's R025 ("Extract PreviewRouter"). The review
gives the preview mechanisms one owner: a route arbitration table instead of
overlapping flags.

**What moves.** `Source/PreviewRouter.h` - a new header:

- `AudioPreviewRoute` and its token helpers stay at global scope: they are the
  audio thread's contract and the app's existing vocabulary;
- `PreviewRouter` - the token, the ordinary record and its handover, and the
  table: `claimScrub()`, `claimFreeze()`, `updateFreezeStop()`,
  `cancelFreeze()`, `cancelOrdinary()`, `claimExtraction()`,
  `beginLifecycle()` / `endLifecycle()`, and the audio thread's
  `takeOrdinary()`.

The table was spread over five functions and three files: the ordinary claims
and the tail in `MainComponentAudio.cpp`, the extraction column in
`MainComponentSampleExtract.cpp`, the host boundary across both, and the state
in `MainComponent.h`.

**What stays.** The shell keeps *when* a source claims: the gestures, the
transport question, the extraction panel, the material and the snapshot. The
extraction claim hands the router a preparation lambda; the ordinary claims
hand it the extraction-cancellation callback. Both run inside the router's
lock, so the two families are arbitrated at one point. The audio thread keeps
its private transport and its renderers.

**One subtlety the move had to keep.** The old claim captured the lifecycle
epoch, then paused (selftest), then took the route lock. The move keeps that
order exactly: the capture, the pause, then the router's lock. The extraction
generation is captured *after* `beginLifecycle()` returns, never before, so a
claim that was already inside the lock is included in the deferred
cancellation. And the old conditional extraction cancel is preserved in the
shell's lambda: a scrub with no armed extraction preview does not publish a
snapshot.

**The contract.** The router's own suite
(`Source/SelfTests/SelfTestPreviewRouter.cpp`) grew by 42 checks at the characterization
and 21 with the move, from 0 to 63.

The characterization wrote the routes' facts down at the level the owner would
own them: the token, the ordinary sources' coexistence and interruption, the
stale tail and cancel ownership, the extraction family's exclusivity, Play,
the page change, the host boundary, shutdown, and the claim after a boundary.

The move added the owner's own walk - the router's token, record, exact-token
release, extraction cancellation and lifecycle - and the edge-vs-app check
that the shell's doors read the router's state.

**The suite has teeth.** Two perturbations of the router - the claim ignoring
the lifecycle epoch, and the ordinary cancel stealing the extraction route -
make 1 and 2 of the 4,185 checks fail. It was run: the claim was perturbed, the
suite was rebuilt, and one check failed; then the cancel was perturbed, the
suite was rebuilt, and two checks failed.

**The edge.** Like the publisher, the router is a door, not a leaf: it carries
the model's snapshot type and JUCE with it. The gate's five JUCE-free groups
are unchanged; adding this header to the checker's list is R8's business.

**What is not covered yet.** The audio thread's own orchestration - the
callback body, the route choice per block, the renderers and the mailbox - is
still the shell's; decomposing it is R028. What R6.4 owns is the runtime's
lifecycle: the preparation generations and the deferred-work gate. The
extraction engine stays tied to the snapshot, not to the router.

The token, the table, the epoch and what stays with the shell are described in
[`preview-router.md`](preview-router.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.56 R6.4 - the audio runtime

R6's fourth and last step, and the review's R024 ("Extract AudioRuntime"), with
R021 ("Extract AudioLifecycle") and R022 ("Extract AudioCallbackGate") folded
in rather than kept as separate steps: they are the two facts R6.1's record
named as still living in the shell.

**What moves.** `Source/AudioRuntime.h` - a new, JUCE-free header:

- the preparation generations: `requestPreparation()`,
  `invalidatePreparation()`, `preparationIsCurrent()`, `audioIsPrepared()`,
  `publishPreparation()`, `requestedGeneration()`, `publishedGeneration()`;
- the deferred-work gate: `Gate`, `gate()`, `gateIsAlive()`, `closeGate()`.

The old state was four members in `MainComponent.h` -
`requestedAudioPreparationGeneration`, `publishedAudioPreparationGeneration`,
`audioPreparationRequestLock` and `audioPreviewCallbackGate` - and the rule was
spread over five functions in `MainComponentAudio.cpp`, `MainComponent.h` and
`MainComponentLayout.cpp`.

**What stays.** The shell keeps the engine preparation itself: the engine
preparation lock, the engine reset, the vocoder memory, the live rings and the
scratch buffers. It keeps the host-thread deferral through JUCE's message
queue, because that is delivery, not state. It keeps the callback body - the
snapshot, the route, the renderers and the mailbox - and the preview lifecycle
boundary. The runtime owns *whether* the callback may render, not what it
renders.

**The generation contract.** A preparation is a number, not a boolean. The
host thread records a request and gets its generation; the message thread
applies that request and publishes the same number; the callback renders only
while the newest request and the last publication are equal. Zero means no
preparation has ever been requested, and it is never current and never
prepared.

A release moves the request, not the publication. The callback is silent from
the release onward even while the deferred part of the release is still queued
on the message thread. An apply that a newer request overtook is refused three
times: at the lifecycle boundary, before the engine lock, and at publication.
The last check is what keeps a stale apply from publishing over a newer one.

**One subtlety the move had to keep.** The request lock serialises both
`requestPreparation()` and `invalidatePreparation()`, so a release that races
a host prepare still leaves the generations monotonic. The audio thread never
takes that lock: it reads the two atomics and nothing else. The gate is
equally narrow - a queued message-thread callback captures the shared gate,
locks it, and checks `alive`; the destructor closes it under the same lock
before any member is torn down.

**The contract.** The runtime's own suite (`Source/SelfTests/SelfTestAudioRuntime.cpp`)
grew by 25 checks at the characterization and 19 with the move, from 0 to 44.

The characterization wrote the facts down at the app level: a fresh shell has
no preparation and is silent; a message-thread preparation publishes one
generation, the device's rate, and renders; a release invalidates without
publishing and the next preparation publishes a newer generation; an
off-thread preparation is a pending request, two of them publish only the
newest and its rate, and a stale apply does not install its rate; an
off-thread release invalidates at once; the gate starts open, a device release
leaves it open and shutdown closes it; a block larger than the prepared size
still renders and a block beyond the scratch buffers is refused with silence.

The move added the owner's own walk - the request/publication/stale-publication
contract, invalidation, monotonic generations and the gate's open/close/
idempotence - and the edge-vs-app checks that the shell's doors read the
runtime's state rather than a second copy of it, and that a preparation, a
release and the next preparation move the runtime.

**The suite has teeth.** Two perturbations of the runtime - `audioIsPrepared()`
ignoring the publication, and `publishPreparation()` skipping the current
check - make 9 and 3 of the 4,229 checks fail. It was run: the publication was
ignored, the suite was rebuilt, and nine checks failed (owner-level and
app-level); then the current check was skipped, the suite was rebuilt, and
three checks failed.

**The edge.** Unlike the publisher and the router, the runtime is a leaf: no
JUCE, no model, no DSP. It is pure standard C++, so it could join the gate's
JUCE-free groups; adding it to the checker's list is R8's business, and the
gate's five groups are unchanged in this phase. The suite pins the header.

**What is not covered yet.** The callback body is still the shell's, and
decomposing it is R028. The engine preparation and the host-thread deferral
stay where they are. The extraction engine stays tied to the snapshot.

**R6 is complete** with this step: the transport's machine, the snapshot
publication, the preview routes and the audio runtime each have an owner, and
the shell keeps the policy that decides when each is used.

The generations, the gate and what stays with the shell are described in
[`audio-runtime.md`](audio-runtime.md).

**Gate.** The suite passes, the rest of the selftest is untouched, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.57 R7.1 - the plugin's session

R7's first step, and the review's R075 ("Separate plugin processor from desktop
UI", §44). R075 is the plugin wave's highest-risk item: the app's selftest never
constructs the plugin, so only the smoke test and pluginval see this code.

**What moves.** `Plugin/PluginSession.h` and `Plugin/PluginSession.cpp` - a new
plugin-local owner:

- the host's preparation and release;
- one host block: the MIDI injection, the host transport hand-off, the input
  and output channel counts, the main-bus view and `getNextAudioBlock`;
- the host state: the piece's JSON text, the untrusted-blob checks, the parse
  and the message-thread load behind a lifetime-safe handle;
- the latency callback from the component to the processor;
- the component the editor attaches.

The old code had all of it in `UpicuitousAudioProcessor`: the processor
included `MainComponent.h`, owned the `MainComponent` and handed it to the
editor, and `PluginEditor` included the same header. The processor now owns
`upic::PluginSession`; the editor attaches `session.component()`.
`PluginSession.cpp` is the one production translation unit that includes
`MainComponent.h`.

**What stays.** The processor keeps the JUCE host adapter: the bus layout
check, the playhead read into `PluginHostTransport` (plain numbers), the bus
views (`getBusBuffer`), `createEditor()` and the `alive` flag around the latency
callback. The shell keeps the application - the piece, the engine, the
transport and the panels. Extracting an application core out of
`MainComponent` is not this step; R7.1 moves the plugin's boundary, not the
application's.

**The lifetime.** The session is constructed in the processor's constructor,
before any editor can exist, and destroyed with the processor. The editor is a
view: it attaches the component in its constructor and removes the child in
its destructor, so closing the editor leaves the component and the audio
running, and a second editor reattaches the same component. The session's
latency callback is declared before the component member, so it outlives the
component's teardown; the processor's `alive` flag keeps a teardown tick from
calling into the processor after its destructor has run.

**The state.** The host state is still the piece's JSON text - the same text as
a saved `.upic.json` file - not a plugin-only blob. The blob is untrusted: a
null pointer, a non-positive size and a size over `kMaxPieceBytes` are refused
before parsing; a non-piece is refused and the live piece kept. The apply is
marshalled to the message thread with a `SafePointer` handle, so a state blob
that arrives after the component died is skipped. `applyState()` stays public
because the smoke test pins that behaviour; production reaches it only through
`setStateInformation()`.

**The contract.** `Plugin/PluginSmokeTest.cpp` grew from 22 checks to 37 at the
characterization and to 39 with the move; the review asks for the existing test
to be extended, not replaced.

The characterization wrote down the plugin's life without an editor: a fresh
processor has no editor; a state load needs no editor; a processor renders with
no editor, a released processor is silent and a re-prepared one renders again;
the editor opens at 1280x800, hosts the component and renders while open,
detaches cleanly and the audio keeps rendering after it is gone; a second
editor reattaches the same session and the piece is unchanged by the round
trip; a 48 kHz / 1024-sample preparation publishes its rate and renders, and a
96 kHz / 256-sample one does the same; two processors keep separate pieces and
render their own.

The move added the two boundary checks: the session's `component()` is the
application component, and the editor's child is the session's component.

**The suite has teeth.** Two perturbations of the session - a no-op
`releaseResources()` and a latency callback that is not forwarded - make 1 and
1 of the 39 checks fail: "a released processor is silent with no editor" and
"host latency reported for a live-only page" (0 samples instead of 9,702). Both
were run, then reverted.

**The edge.** The processor and the editor no longer name `MainComponent`; the
session header forward-declares it, and the session implementation owns it.
`PluginSession.cpp` joined both plugin source lists (the VST3 and the smoke
test), so B4's two lists still agree at 20 files. The dependency checker has
no plugin-include rule yet; adding one is R8's business, and the smoke test
pins the behaviour meanwhile.

**What is not covered yet.** The session still owns the whole application
component and the plugin still compiles the whole `Source/` tree; the
application target is R080's job. Host transport discontinuities and offline
bounce are not in the smoke test yet. The editor-open and editor-closed renders
are compared by peak and by the piece's text, not sample for sample. The
stand-alone host adapter is the review's R076, the next R7 step.

The boundary, the lifetime and the state are described in
[`plugin-session.md`](plugin-session.md).

**Gate.** The app selftest is unchanged at 4,229/4,229, the smoke test is
39/39, the golden render and the legacy fixture are unchanged, and the full
gate is green.

### 6.58 R7.2 - the stand-alone audio host

R7's second step, and the review's R076 ("Introduce standalone audio host
adapter").

**What moves.** `Source/StandaloneAudioHost.h` - a new adapter:

- the `juce::AudioDeviceManager`;
- the open and the re-open (`AudioDeviceManager::initialise`) and the close
  (`removeAudioCallback` and `closeAudioDevice`);
- the device callback: prepare on start, the in-place block, release on stop;
- the source lock that keeps a release from racing a block in flight.

The old code had all of it in JUCE's `juce::AudioAppComponent`: `MainComponent`
inherited it, the constructor called `setAudioChannels (0, 2)`, the live input
called `setAudioChannels (2, 2)` and then `(0, 2)`, the destructor called
`shutdownAudio()`, the timer and the input check read the public
`deviceManager`, and the settings overlay edited it.

**What stays.** `MainComponent` keeps the application and is now a
`juce::AudioSource`: `prepareToPlay()`, `releaseResources()` and
`getNextAudioBlock()` are unchanged, and the plugin's session still calls them
directly. The audio runtime's generations and gate (R6.4) still decide whether
a block renders. The settings overlay, the 30 Hz timer and the live-input
enable/revert go through the host now - `deviceManager()`, `currentDevice()`
and `open()`.

**The callback.** The adapter mirrors `AudioSourcePlayer` (JUCE 8): it compacts
the non-null channels, copies input k into output k, zeroes an output without
an input, sends extra inputs to a spare buffer sized at device start, holds a
lock across the block, and stays silent after a release. It applies no gain:
the app never changed the player's gain, so its 1 -> 1 ramp was a no-op.

**The lifetime.** The host is constructed before the device opens and declared
last in the component, so it is destroyed first; the destructor closes it
before the snapshots are retired. `close()` is idempotent and releases the
source once. The callback is registered before the first `initialise()`, so
the first open prepares the source exactly once - the old `initialise` ->
`addAudioCallback` -> `setSource` sequence also prepared once, because the
player had no source during the first start. In plugin mode the host exists -
the settings card needs a manager to show - but it never opens a device.

**The contract.** `Source/SelfTests/SelfTestStandaloneAudio.cpp` grew from 0 to 7 checks
at the characterization and to 16 with the move (4,229 -> 4,236 -> 4,245).

The characterization wrote the device's facts down at the app level: the
stand-alone app owns a device manager; the default open asks for no input
channels; the settings overlay edits that same manager; closing the overlay
leaves the manager alone; the plugin opens no device and asks for no channels;
the component is a `juce::AudioSource`.

The move added the adapter's own walk - prepare with the device's rate and
block; the input lands in the source in place; the render lands in the device's
outputs; a stop releases once; a close after a stop does not release again; a
close releases a prepared source once; a block after the release is silent -
and the edge-vs-app checks that the host drives the app's own source and that
the app's manager is the host's.

**The suite has teeth.** Two perturbations of the adapter - the input copy
dropped, and a close that does not release - make 1 and 2 of the 4,245 checks
fail: "the adapter hands the device's input to the source in place"; and
"closing the adapter releases the prepared source once" together with "a block
after the release is silent". Both were run, then reverted.

**The edge.** The adapter is header-only: the Android CMake list cannot be
edited, so a new `Source/*.cpp` would be invisible to that build. The `.jucer`
lists the header, and B3/B5 see 89 source files (the new suite file is the
89th). The gate's five JUCE-free groups are unchanged.

**What is not covered yet.** The real selector's device changes are JUCE's;
the suite pins the manager identity and the default request, not a hardware
change. The input enable/revert path is rewritten to the host's open, but the
suite does not open a microphone. The application target and the header split
are R8's business.

The device, the callback and the lifetime are described in
[`standalone-audio-host.md`](standalone-audio-host.md).

**Gate.** The suite is 4,245/4,245, the smoke test is 39/39, the golden render
and the legacy fixture are unchanged, and the full gate is green.

### 6.59 R7.3 - the file and device platform APIs

R7's third executable step, and the review's R078 ("Consolidate file and
device platform APIs"). The review's R077 ("Consolidate Android platform
adapters") is deferred: it is Android-only, the Windows-only gate cannot
compile the `JUCE_ANDROID` branch, and the Android project is frozen and
stale. So this step takes R078.

**What moves.** Two header-only edges:

- `Source/ApplicationPaths.h` - the app's folders: the application-data root
  (`<userApplicationData>/UPICuitous`), the recovery folder, the library
  folder, documents, home and temp. `recoveryDirectory()` and
  `library_repository::rootFolder()` keep their names and delegate; the
  library override still wins in the tests.
- `Source/FilePickerService.h` - the chooser: `Request` (title, initial
  folder, pattern, flags), `Completion` (a `juce::URL`), and
  `openFile`/`saveFile`/`chooseDirectory`. The default launcher builds the
  `juce::FileChooser`, keeps it alive through the callback and reads
  `getURLResult()` once. A launcher override is the test seam.

The old code built the recovery and library folders from the same literal
expression in two repositories, and built documents, home and temp at the
eight chooser sites and the stems export. Each chooser site also built its
own `FileChooser`, captured the `shared_ptr` and read the URL.

**What stays.** The shell's words and its handling of the result: every
title, initial folder and pattern; the safe pointer; the provider copy
(`PickedFile`); the forced extension (`pickedURLWithExtension`); the
temporary stems folder and the jobs. `PickedFile` and `MidiHub` stay as they
are - they already are the platform file service and the MIDI device
adapter. No new boundary rule.

**The picker contract.** `openFile()` asks for `openMode | canSelectFiles`;
`saveFile()` for `saveMode | canSelectFiles`; `chooseDirectory()` for
`openMode | canSelectDirectories`. The completion receives a `juce::URL`,
never a `juce::File`: a local file is a `file://` URL, Android's document
provider is a `content://` URL, and a cancelled chooser is an invalid URL.
The service reads `getURLResult()` once, so a call site cannot regress to
`getResult()`, which drops the provider URL. The chooser outlives the
selection: the default launcher captures the `shared_ptr` in JUCE's
callback, the same rule the old call sites wrote out eight times.

**The contract.** `Source/SelfTests/SelfTestPlatformAdapters.cpp` grew from 0 to 9
checks at the characterization and to 22 with the move (4,245 -> 4,254 ->
4,267).

The characterization wrote the old edges down: the recovery folder, the
library folder, that they are separate and share the app root; a plain file
URL is local, a provider URL is not; the local extension is forced and the
provider name is kept; the MIDI device list is JUCE's list.

The move added the six path values, the picker's three requests, the URL the
completion receives, the cancelled chooser, and the two shell dialogs the
suite can reach without a window: the save dialog and the Scala import. Both
go through the picker with the old title, initial folder and pattern.

**The suite has teeth.** Two perturbations make 1 check fail each: changing
`chooseDirectory()`'s flags to `saveMode` fails "the file picker asks for a
folder"; dropping the save dialog's `piece.upic.json` name fails "the shell's
save dialog goes through the file picker". Both were run, then reverted.

**The edge.** Both files are header-only: the Android CMake list cannot be
edited, so a new `Source/*.cpp` would be invisible to that build. The
`.jucer` lists both headers, and B3/B5 see 90 source files (the new suite
file is the 90th). The gate's five JUCE-free groups are unchanged.

**What is not covered yet.** The real chooser needs a window; the fake
launcher replaces the default one, so the default launcher's
`getURLResult()` read is not exercised by the suite - the completion
contract is. The provider path is Android's; the suite classifies a
`content://` URL but does not read or write one on this machine. A live MIDI
device is not opened; the suite pins the device list and the hub's fake
device, not a keyboard. R077 remains deferred.

The folders, the picker and the device edge are described in
[`platform-file-device-apis.md`](platform-file-device-apis.md).

**Gate.** The suite is 4,267/4,267, the smoke test is 39/39, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.60 R8.2 - the model self-tests split

R8's second executable step, and the review's R086 ("Split model self-tests
by subsystem"). The review's R079-R085 (the CMake targets and the build
options) come later: the plan adapts them because the Windows gate builds
through MSBuild, and the boundary check (R8.1) is the gate's enforcement. The
suite split is the next half of R8 that the Windows gate can verify.

**What moves.** The 4,831-line `Source/SelfTests/SelfTestModel.cpp` becomes a 16-line
aggregator over eight subsystem headers:

- `SelfTestModelPitch.h` - the transform, the model math and the sieve (927
  lines);
- `SelfTestModelTuning.h` - the Scala tuning (191);
- `SelfTestModelLibrary.h` - the wavetable/envelope library and the drawn
  frequency and amplitude tables (841);
- `SelfTestModelStructure.h` - the groups and the sequences (557);
- `SelfTestModelModulation.h` - the modulating arcs, the channel model and
  the channel commands (584);
- `SelfTestModelPerformance.h` - the WP8 transforms, commands and view (425);
- `SelfTestModelWorkspace.h` - the WP9 curve, Convert As and workspace (647);
- `SelfTestModelFormat.h` - the WP10 envelope, arc, wave and page (639).

**What stays.** Every check body, name and order; the 23 `run*Checks`
declarations in `SelfTest.h`; the runner's call order; the test doors, the
fixtures and the golden render.

**Why header-only.** The Android CMake list names `SelfTestModel.cpp` as the
one model-test translation unit and cannot be edited. The headers are
included by that file, so the Android build sees the same translation unit;
the `.jucer` lists the headers; B3/B5 still see 90 source files.

**The proof.** The characterization commit `277b5c4` added the eight seams
and the includes; the suite stayed 4,267/4,267. The move `948e584` put the
bodies into the headers; the suite is still 4,267/4,267, and the PASS log is
compared line-for-line: all 4,267 check names and their order are identical.
The only textual differences are the measured details in the brackets (block
counts, MB, ms, ratios), which vary from run to run. There is no perturbation
to run: the change moves test code, it does not change it, and the identical
name list is the stronger proof.

**What is not covered yet.** This is an organizational split, not a separate
target; the eight headers still compile into one translation unit. A
headless domain-only target is R089's business. The Android list is not
edited.

The split is described in [`model-selftest-split.md`](model-selftest-split.md).

**Gate.** The suite is 4,267/4,267, the smoke test is 39/39, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.61 R8.3 - the audio and engine self-tests split

R8's third executable step, and the review's R087 ("Split audio and engine
self-tests"). The review's R079-R085 (the CMake targets and the build
options) stay later for the reason in §6.60: the Windows gate builds through
MSBuild, and the boundary check (R8.1) is the gate's enforcement.

**What moves.** `Source/SelfTests/SelfTestAudio.cpp` (2,982 lines) becomes a 13-line
aggregator over five headers:

- `SelfTestAudioThread.h` - the audio thread (no allocation) and the
  thread-shared values (636 lines);
- `SelfTestAudioLive.h` - the live input, its reverse and the live path
  (653);
- `SelfTestAudioRealtime.h` - the realtime render and the allocation guard
  (225);
- `SelfTestAudioTransport.h` - the transport (the signed playhead and the
  tape) and its state machine (958, from two ranges: the material checks sit
  between the transport checks and the transport state checks);
- `SelfTestAudioMaterial.h` - the material's Ref and the material's own
  edits (496).

`Source/SelfTests/SelfTestEngine.cpp` (1,585 lines) becomes a 13-line aggregator over
five headers:

- `SelfTestEngineShared.h` - the shared `withSlotRef` fixture (11);
- `SelfTestEngineDsp.h` - the pitch and envelope curves and the offline
  render (388);
- `SelfTestEngineCursor.h` - the cursor render path (84);
- `SelfTestEngineContinuity.h` - the continuity of the output and the
  per-arc overrides (401);
- `SelfTestEngineGolden.h` - the golden render and the channel routing
  (687).

**What stays.** Every check body, name and order; the 13 `run*Checks`
declarations in `SelfTest.h` (seven audio, six engine); the runner's call
order; the test doors, the fixtures, the golden render hash and the legacy
fixture.

**Why header-only.** The Android CMake list names `SelfTestAudio.cpp` and
`SelfTestEngine.cpp` as the audio and engine test translation units and
cannot be edited. The headers are included by those files, so the Android
build sees the same translation units; the `.jucer` lists the headers; B3/B5
still see 90 source files.

**The proof.** The characterization commit `e953021` added the ten seams and
the includes; the suite stayed 4,267/4,267. The move `0744ba8` put the
bodies into the headers; the suite is still 4,267/4,267, and the PASS log is
compared line-for-line: all 4,267 check names and their order are identical.
The only textual differences are the measured details in the brackets (block
counts, MB, ms, ratios), which vary from run to run. There is no
perturbation to run: the change moves test code, it does not change it.

**What is not covered yet.** This is an organizational split, not a separate
target; each pair of headers still compiles into one translation unit. A
headless domain-only target is R089's business. The Android list is not
edited.

The split is described in
[`audio-engine-selftest-split.md`](audio-engine-selftest-split.md).

**Gate.** The suite is 4,267/4,267, the smoke test is 39/39, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.62 R8.4 - the WP7 self-tests split

R8's fourth executable step, and the review's R088 ("Split WP7 tests by
behaviour"). Unlike R8.2/R8.3, the WP7 suite was one 2,717-line function
with seven numbered section blocks, so the split extracts the blocks into
six inline functions rather than moving whole top-level functions.

**What moves.** `Source/SelfTests/SelfTestWP7.cpp` becomes a 37-line aggregator over a
shared fixture header and six behaviour headers:

- `SelfTestWP7Shared.h` - the Windows include, the JUCE includes, the
  `juce_messageWindowHandle` declaration and the anonymous-namespace fixture
  (the temp library root, the payload builders and the selectors), 313
  lines;
- `SelfTestWP7Library.h` - sections 1 and 2: the five formats' round trip,
  the exact schema and the refusals (436);
- `SelfTestWP7Analysis.h` - section 3: the 441 Hz cycle, the determinism and
  the RMS/Peak contours (149);
- `SelfTestWP7Panel.h` - section 4: capture, the A/B preview, the saves and
  the invalidation (549);
- `SelfTestWP7Commands.h` - section 5: publish, import, the one transaction,
  the destination-bound tables and the caps (513);
- `SelfTestWP7Independence.h` - section 6: the piece does not depend on the
  library (605);
- `SelfTestWP7Realtime.h` - section 7: the preview snapshot renders without
  an allocation (123).

**What stays.** Every check body, name and order; the `runWP7Checks`
declaration in `SelfTest.h`; the runner's call order; the test doors, the
fixtures, the golden render hash and the legacy fixture. The aggregator
keeps the original `try`, both `catch` blocks and the cleanup
(`clearRootForTest()` and the temp folder's removal), so an exception still
stops the run and reports `wp7: no exception`.

**Why header-only.** The Android CMake list names `SelfTestWP7.cpp` as the
WP7 test translation unit and cannot be edited. The headers are included by
that file, so the Android build sees the same translation unit; the `.jucer`
lists the headers; B3/B5 still see 90 source files.

**The proof.** The characterization commit `a8f08b8` added the seven seams
and the includes; the suite stayed 4,267/4,267. The move `6ab8870` extracted
the sections; the suite is still 4,267/4,267, and the PASS log is compared
line-for-line: all 4,267 check names and their order are identical. The only
textual differences are the measured details in the brackets. The extracted
section bodies are byte-identical to the committed ranges.

**What is not covered yet.** This is an organizational split, not a separate
target; the seven headers still compile into one translation unit. A
headless domain-only target is R089's business. The Android list is not
edited.

The split is described in [`wp7-selftest-split.md`](wp7-selftest-split.md).

**Gate.** The suite is 4,267/4,267, the smoke test is 39/39, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.63 R9.1 - the hit tester's public seam

R9's first executable step, and the first of the forwarding layers to go.
R5.3 extracted the hit testing into `Source/ScoreHitTester.h` but kept four
private one-line forwards on `ScoreEditor` as its way in; R5.4 then had the
tools call those forwards too. R9.1 removes the middle man.

**What moves.** The characterization commit `149350b` made
`ScoreEditor::hitTester()` public and left every caller and every check as it
was; the suite stayed 4,267/4,267. The move `9b5f55b` deleted the four
declarations and definitions and rewired their callers:

- the editor's gesture: `beginArcMenu()`, `showTouchMenu()` and
  `beginZoneDrag()` call `hitTester().pickArc()` / `pickZone()` /
  `zoneHandleAt()`;
- the tools: `Source/ScoreEditingTools.h` calls `editor.hitTester()`;
- the four self-test doors (`arcsNearForTest()`, `pickArcForTest()`,
  `pickZoneForTest()`, `zoneHandleAtForTest()`) stay and call `hitTester()`
  directly.

**What stays.** The hit tester's answers, body for body: the 12-pixel grab
band (20 for a touch), the nearest-first ordering, the layer rule, the
4-pixel slack on a zone's border, the topmost zone first and the eight
handles. The gesture, the doors and the suite are unchanged.

**Why.** R9's exit criterion is no dead forwarding code and an architecture
note that describes the tree as it is. The four methods had become a middle
man: the hit tester owns the answers, and the tools already spoke to the
editor. The seam is `hitTester()`; it builds a value from the live mapper,
page, layer and touch state, so asking twice gives the same answer.

**The proof.** The suite is 4,267/4,267 before and after; the PASS log is
compared line-for-line, all 4,267 check names and their order are identical.
The only textual differences are the measured details in the brackets. The
hit-test suite's own 34 checks are unchanged.

**What is not covered yet.** Point-level hit testing is still absent (the
review's R046 family brings the tool that needs it), and the gesture's state
and the selection's rules still live in the canvas. R074 (shared interchange
fixtures) and R099/R100 (the architecture decisions and migration guide) are
R9's remaining steps.

The removal is described in [`hit-tester-seam.md`](hit-tester-seam.md); the
R5.3 note now points at it.

**Gate.** The suite is 4,267/4,267, the smoke test is 39/39, the golden
render and the legacy fixture are unchanged, and the full gate is green.

### 6.64 R9.2 - the architecture decisions and migration guide

R9's second step, and the review's R099 ("Publish architecture decisions and
migration guide"). R9.1 removed the last forwarding layer; R9.2 writes down
the decisions the wave made, so a reader of the tree does not have to
reconstruct them from the phase notes.

**What is published.** A permanent architecture area in the developer docs
repository (`UPICuitous-docs/docs/architecture/`), 13 files:

- `README.md` - the index and how the ADRs, the phase notes and the plan fit
  together;
- `overview.md` - the shape, the owners, what is still the shell and the
  identity that must not move;
- `module-dependencies.md` - the five boundary rules (B1-B5), the five
  JUCE-free groups, the 20-case self-test and what is not covered;
- `ownership-model.md` - the owners, their lifetimes and their contracts;
- `threading-model.md` - the message, audio and host threads, the snapshot
  handover, the preparation gate, the preview routes and the frequency-table
  binding;
- `migration-guide.md` - the old-to-new map, how to add an owner or an edge,
  how to add a boundary rule, the build and test commands and the contracts
  every change must keep;
- `adr/` - six accepted ADRs: the modular monolith, the document's single
  writer, the immutable snapshots, the command-based editing, the JUCE-free
  domain edges and the plugin session.

**What stays.** No code changes. The phase notes, the plan and the wave notes
keep their roles; the architecture area links to them rather than copying
them. The boundary note's counts and its "suites not split" bullet are
brought up to date: 90 source files, the suites split by R8.2-R8.4, the
headless target (R089) still open.

**Why the developer docs repository.** The release repository's `docs/` is
public; the developer notes are private by design. The plan stays in the
release repository because it is the working record of the phases; the
architecture decisions are reference material and live with the other
developer notes.

**The proof.** The docs repository commit `0f4346f` adds the area; a link
check finds no broken relative link and no non-ASCII character in the new
files. The app's tree is unchanged, so the gate stays at 4,267/4,267, smoke
39/39, pluginval SUCCESS and boundaries 5 rules / 0 violations.

**What is not covered yet.** R074 (shared interchange fixtures) is deferred:
it depends on the Guerrero and GENDY interchange contracts (R072/R073), and
there is no second consumer yet. R100 ("Copy filtered backlog") is the
review's planning-checklist meta-item, not a code or documentation
deliverable. The CMake target split (R079-R082),
the headless target (R089) and the application core (R080) stay deferred.

The area is at `UPICuitous-docs/docs/architecture/` (private repository); its
entry point is `docs/architecture/README.md`.

## 7. Deliberately not doing (yet)

Taken from the review's own §62 "patterns to avoid", plus the adaptations in
§2 above:

- **No bulk file move.** No `Source/Domain/…` tree until a module is actually
  extracted into it.
- **R077 (Android window adapters) deferred.** The review's Android
  consolidation cannot be verified by the Windows-only gate: the
  `JUCE_ANDROID` branch does not compile here, and the Android project is
  frozen and stale. R7 takes R078 instead; R077 waits for a working Android
  build.
- **R074 (shared interchange fixtures) deferred.** It depends on R072 (the
  Guerrero interchange contract) and R073 (the GENDY integration boundary),
  which are not in this wave: the projects are distinct, the Guerrero branch
  is excluded from the merge audits, and there is no second consumer for a
  shared fixture yet. The review's own rule is to introduce the shared
  library only after two independent consumers; the fixtures wait with the
  contract.
- **No JUCE type migration** in the domain. `juce::String` and `juce::var`
  stay at the edges; the piece format is JSON and the codec is `juce::var`.
  What the wave moves is the *file format* out of the domain's data, one
  type at a time - the value types the data holds stay as they are.
- **No CMake target split before the boundary check.** The Windows gate does
  not use the root CMake file, so a CMake-only restructuring would be
  unverified by the gate.
- **No rewriting of the DSP kernels.** The synthesis is extracted as it is,
  under the golden-render gate; it is not "improved".
- **No typed-ID migration** until a concrete confusion is on record.
- **No UI redesign.** The card-based interface is preserved exactly.
- **No render cache** until a profile says a cache would pay for itself.
- **No new framework**, no event bus, no god class called `ApplicationContext`
  (it is a construction root, nothing more).

## 8. Progress

| Phase | Status | Commit | Gate |
|---|---|---|---|
| R0 Baseline | **shipped** | `0003f33`, `620a3e9`, `12f8a61` | app selftest 1,846/1,846, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS. |
| R1 Low-risk extraction | **R1.3 shipped** | `1ba66d2`, `713dabd`, `84bc261` | app selftest 1,993/1,993, R0.1 unchanged, R1.2 71/71, R1.3 76/76, seven- and four-viewport digests identical, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS. |
| R2 Domain boundaries | **R2.1 + R2.2 + R2.3 + R2.4 + R2.5 + R2.6 + R2.7 + R2.8 + R2.9 + R2.10 + R2.11 + R2.12 + R2.13 shipped** | `ea83dac`, `d58120d`, `bb23e1c`, `bb0d88c`, `f3aa455`, `f44c399`, `9ff1c1c`, `829f977`, `856fa7a`, `54f07c5`, `806b0de`, `2fdf7d1`, `43fc917`, `b90c295`, `2300f93`, `b44e1c1`, `46aeb11`, `6f29d51`, `d927503`, `f581985`, `1cd17b5`, `395f121`, `fce238c` | app selftest 2,706/2,706, the domain's numeric core, the arc, the arc's geometry and the page are JUCE-free and checked by the gate, the domain's own suite 61/61, the arc's own suite 87/87, the geometry's own suite 58/58, the page's own suite 73/73, the group's own suite 43/43, the envelope's own suite 31/31, the wave's own suite 29/29, the channel's own suite 54/54, the sample slot's own suite 71/71, the tuning's own suite 46/46, the sieve zone's own suite 65/65, the performance sequence's own suite 48/48, the frequency space definition's own suite 47/47, every domain header's file format at the codec edge, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS. |
| R3 Document and commands | **R3.5 shipped** | `27f2a62`, `4f8be2a`, `15c77b8`, `63f3576`, `9b4e6f7`, `ab32a05`, `9142a17`, `0432be3` | app selftest 2,993/2,993, the document's revision, the epoch, the unsaved flag, the undo history, the selection and the command dispatcher have one owner - the document session, the session's own suite 30/30, the history's own suite 59/59, the selection's own suite 27/27, the command's own suite 29/29 and the edits' own suite 140/140 - every user edit that changes the piece is one labelled undo transaction and the revision advances once per edit, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS. |
| R4 Persistence | **R4.1 + R4.2 + R4.3 + R4.4 shipped** | `479d99b`, `6691a55`, `808dd88`, `f2e6fe2`, `d9762fb`, `04b9619`, `27b4305`, `ac0b707` | app selftest 3,166/3,166, the document's file format lives at the codec edge (`Source/PieceCodec.h`) - the decode, the migration, the validation and the repairs - and the shell keeps the commit, the codec's own suite 82/82, a refused document leaves the piece alone, the document's file adapter lives at an edge of its own (`Source/DocumentRepository.h`) - the read, the write and the size limits - and the shell keeps the picking and the wording, the adapter's own suite 22/22, the recovery snapshot's storage lives at an edge of its own (`Source/RecoveryRepository.h`) - the folder, the write, the read and the cleanup - and the shell keeps the service and the words, the repository's own suite 21/21, the user library's storage lives at an edge of its own (`Source/LibraryRepository.h`) - the folder, the atomic write, the validated read, the listing and the reveal - while the asset's format stays in `Source/UserLibrary.h` and the shell keeps the service, the library repository's own suite 47/47, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS. |
| R5 UI decomposition | **R5.1, R5.2, R5.3, R5.4, R5.5, R5.6, R5.7, R5.8, R5.9, R5.10, R5.11, R5.12, R5.13, R5.14, R5.15, R5.16, R5.17, R5.18, R5.19, R5.20, R5.21, R5.22, R5.23, R5.24, R5.25 and R5.26 shipped** | `bf1ad70`, `e7dd14c`, `c2437c2`, `3b23d62`, `be94fc2`, `a563576`, `a3b3eb0`, `1d6ad4d`, `40f93dd`, `caaf6cd`, `4793e09`, `c960480`, `2cd45f1`, `39e7cbb`, `c84a287`, `9dbd160`, `3148d5d`, `60b7224`, `27c85a6`, `1112dc3`, `7ce31c9`, `cb6595c`, `14a2c83`, `4ba1c49`, `53f3ca0`, `167fa8e`, `d9e534d`, `4e73ff4`, `70ec20c`, `06413aa`, `8cd1a87`, `c375f08`, `fa16099`, `23fe4e7`, `b00f58b`, `b40f2f8`, `fdc20f0`, `c0938e5`, `5e126c4`, `72524c4`, `cfc5811`, `13e3998`, `c24fbc9`, `2396674`, `dedc62c`, `f4ed294`, `f1de4fd`, `545400d`, `c536d1d`, `70ffc34`, `90b5dfb`, `617992d`, `54d565d` | app selftest 4,009/4,009, the score canvas's render lives at an edge of its own (`Source/ScoreRenderer.h`) - the frame, the grid, the zones, the arcs, the gesture and the playhead - while the editor keeps the gesture, the selection and the commands; the canvas's coordinates live at an edge of their own (`Source/ScoreCoordinateMapper.h`) and the hit testing at another (`Source/ScoreHitTester.h`), so the drawing and the hit testing share one mapping; each drawing mode has its own controller (`Source/ScoreEditingTools.h`), so the mouse handlers no longer accumulate a condition per mode; each gesture has an explicit transaction (`Source/ScoreGestureTransaction.h`), so it ends in a command or in nothing - never in a dangling command; and the material inspector's contents live in one description (`Source/MaterialInspector.h`), so the material card and the visibility rules can no longer disagree. R5.7 gives the sieve and the frequency controls descriptions of their own (`Source/SievePanel.h`, `Source/FrequencyInspector.h`) and a shared cell vocabulary (`Source/InspectorCell.h`), so the time grid's divisions, the remainder list's text format and the ambitus's "Custom" item id are each written down once. R5.8 gives the sequence card and the performance transport one description of their own (`Source/SequenceTransport.h`), so the card's cells, the three surfaces' wording, the press rule, the tempo's domain and the page-duration fallback are each written down once. R5.9 gives the channel and the modulation controls descriptions of their own (`Source/ChannelControls.h`, `Source/ModulationControls.h`), so the two cards' cells, the channel list's item ids, the modulation list's items and ids, the target rule and the depth's domain are each written down once. R5.10 gives the MIDI settings, the sample material, the live input and the phase modulation descriptions of their own (`Source/MidiSettings.h`, `Source/SampleMaterial.h`, `Source/LiveInput.h`, `Source/PhaseModulation.h`), so the four learn rows' captions, the device list's item ids, the slot list's item ids, the pitch lists' items and ids, the level's and the input gain's domains, the operator counts, the six presets and the three knobs' domains are each written down once. R5.11 gives the overlay card shell one description (`Source/OverlayCard.h`), so the eight shells' card rectangle, their card's maximum size and the content's padding are each written down once. R5.12 gives the card shell one look (`Source/CardTheme.h`), so the eight shells' backdrop, card, border and corner radius are each written down once. R5.13 gives the curve editors one mapping (`Source/CurvePlot.h`), so the unit square, its inverse and the freehand rule are each written down once. R5.14 gives the canvases one look (`Source/CanvasTheme.h`), so the overlay and inspector surfaces' fill and border are each written down once. R5.15 gives the lists one look (`Source/ListTheme.h`), so the three lists' surface, border and selected row are each written down once. R5.16 gives the score's grid one look (`Source/ScoreGridTheme.h`), so the score canvas's five grid roles are each written down once. R5.17 gives the sieve zones one look (`Source/ScoreZoneTheme.h`), so the score canvas's four zone roles are each written down once. R5.18 gives the score's chrome one look (`Source/ScoreChromeTheme.h`), so the score canvas's six chrome roles are each written down once. R5.19 gives the score's guides one look (`Source/ScoreGuideTheme.h`), so the score canvas's three sieve-guide roles are each written down once. R5.20 gives the score's gesture one look (`Source/ScoreGestureTheme.h`), so the score canvas's three gesture roles are each written down once - the score's palette is now whole. R5.21 gives the app's whole look one owner (`Source/ThemeRegistry.h`), so every named role is written down once per theme, and a second theme is a table rather than a hunt through the renderer. R5.22 gives the app's look and feel an edge of its own (`Source/UpicLookAndFeel.h`), so the fonts, the icons and the knob's fallback track live in a file of their own instead of inside the window's shell. R5.23 gives the controls' look one owner (`Source/ControlTheme.h` over the registry's ninth slice), so the sliders, the button's face, the knob's disc and the knob's value editor are each written down once per theme. R5.24 gives the app's text one owner (`Source/TextTheme.h` over the registry's tenth slice), so the window's labels, the panels' labels, the lists' row text, the status line and the hints are each written down once per theme. R5.25 gives the arc list's palette one owner (`Source/ArcListTheme.h` over the registry's eleventh slice), so the panel's frame, the column header, the selected row's wash, the rows' titles and their columns, the Rev box and the mode box are each written down once per theme. R5.26 gives the app's type one owner (`Source/TypeTheme.h` over the registry's twelfth slice), so the panels' titles, the sections' labels, the rows' text, the hints, the plots' captions, the score canvas' labels, the knob's caption and the toggles' and the buttons' design sizes are each written down once per theme. The render's own suite 73/73, the mapper's own suite 14/14, the registry's own suite 27/27, the look and feel's own suite 13/13, the controls' own suite 31/31, the text's own suite 18/18, the arc list's own suite 19/19, the type's own suite 43/43, the hit tester's own suite 34/34, the tools' own suite 45/45, the transactions' own suite 45/45, the inspector's own suite 50/50, the sieve panel's own suite 42/42, the frequency inspector's own suite 29/29, the sequence transport's own suite 45/45, the channel controls' own suite 26/26, the modulation controls' own suite 38/38, the MIDI settings' own suite 28/28, the sample material's own suite 26/26, the live input's own suite 31/31, the phase modulation's own suite 26/26, the overlay card's own suite 38/38, the card theme's own suite 26/26, the curve plot's own suite 24/24, the canvas theme's own suite 28/28, the list theme's own suite 24/24, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS. |
| R6 Real-time audio | **shipped** | `aca31d9`, `b6e1662`, `94c03eb`, `7d0960b`, `0e0ef34`, `81ba0d5`, `a9f3156`, `de8609b` | app selftest 4,229/4,229, the transport's state and the table that moves it live at an edge of their own (`Source/TransportStateMachine.h`) - the four states, the two requests and the five edges - and the shell keeps the gain envelope, the engine reset, the playhead, the button and the mailbox; the transport's own suite 68/68, the machine's table walked on its own and the app walked through the same table agree cell by cell; the snapshot publication has an owner too (`Source/SnapshotPublisher.h`) - the handover, the policy (the epoch signal and the 2 s safety net) and the count - and the shell keeps the snapshot's content, the load and the capture that publish at once; the publisher's own suite 45/45, the publisher's policy walked on its own and the app walked through the same policy agree; the preview routes have an owner too (`Source/PreviewRouter.h`) - the token, the ordinary record and the arbitration table - and the shell keeps when a source claims, the transport question and the extraction panel; the router's own suite 63/63, the router's table walked on its own and the app walked through the same table agree; the audio runtime has an owner too (`Source/AudioRuntime.h`) - the preparation request/publication generations and the deferred-work gate - and the shell keeps the engine preparation, the host-thread deferral through JUCE's message queue, the callback body and the preview lifecycle boundary; the runtime's own suite 44/44, the runtime's generations and gate walked on its own and the app walked through the same generation contract agree, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations (88 source files). |
| R7 Plugin and platform | **R7.1 + R7.2 + R7.3 shipped** | `7f22f1a`, `427b50c`, `6bbb4d9`, `91c5bd5`, `3b7b5d6`, `3f0d7a5` | app selftest 4,267/4,267, the plugin's session has an owner of its own (`Plugin/PluginSession.h`) - the host's preparation and release, one host block (the MIDI, the transport, the bus channels and the render), the host state and its untrusted-blob checks, the latency callback and the component the editor attaches - while the processor keeps the JUCE host adapter (the bus layout, the playhead, the bus views and `createEditor`) and the shell keeps the application; the processor and the editor no longer include `MainComponent.h`, and only `PluginSession.cpp` does; the smoke test grew from 22 checks to 39 (15 at the characterization, 2 with the move) and covers processing with no editor, editor open/close during playback, state restore, repeated preparation/release, sample-rate and block-size changes, two independent instances and the editor's attachment; the stand-alone app's audio device has an adapter of its own (`Source/StandaloneAudioHost.h`) - the manager, the open and the close, the device callback and the prepare/release - while `MainComponent` is a `juce::AudioSource` and no longer inherits `juce::AudioAppComponent`; the settings overlay, the input count and the live-input reopen go through the host; the suite grew by 7 checks at the characterization and 9 with the move (4,229 -> 4,236 -> 4,245); the file and device platform APIs have edges of their own (`Source/ApplicationPaths.h`, `Source/FilePickerService.h`) - the app's folders, the chooser's request, lifetime and URL result, and the MIDI device list - while the shell keeps its words, the provider copy, the extension rule and the jobs; `PickedFile` and `MidiHub` stay as the platform file service and the MIDI device adapter; the suite grew by 9 checks at the characterization and 13 with the move (4,245 -> 4,254 -> 4,267); golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations (90 source files). |
| R8 Build and tests | **R8.1 + R8.2 + R8.3 + R8.4 shipped** | `3c3293f`, `277b5c4`, `948e584`, `e953021`, `0744ba8`, `a8f08b8`, `6ab8870` | dependency boundaries 5 rules / 20 self-tests over five JUCE-free groups, the gate fails on a forbidden include, on a source the `.jucer` does not know and on a source missing from the plugin's list, app selftest 4,267/4,267, the model's 4,831-line self-test is split into eight subsystem headers over a 16-line aggregator (`Source/SelfTests/SelfTestModel*.h`), the audio's 2,982-line and engine's 1,585-line self-tests are split into five headers each over 13-line aggregators (`Source/SelfTests/SelfTestAudio*.h`, `Source/SelfTests/SelfTestEngine*.h`), the WP7's 2,717-line self-test is split into six behaviour headers plus a shared fixture over a 37-line aggregator (`Source/SelfTests/SelfTestWP7*.h`), the check bodies, names and order unchanged, all 4,267 PASS names identical before and after each split, the splits are header-only because the Android source list names the owning `.cpp` files, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations (90 source files). |
| R9 Integration and cleanup | **R9.1 + R9.2 shipped** | `149350b`, `9b5f55b`; docs `0f4346f` | app selftest 4,267/4,267, the four `ScoreEditor` hit-test forwards (`arcsNear`, `pickArc`, `pickZone`, `zoneHandleAt`) are gone, `ScoreEditor::hitTester()` is public, the tools, the editor's gesture and the four self-test doors ask it directly, the hit tester's own suite 34/34, the answers body for body unchanged, the PASS names and order identical before and after, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations (90 source files). The architecture decisions and migration guide are published in `UPICuitous-docs/docs/architecture/` (13 files, six ADRs, the boundary note brought up to date, a link check clean), R074 (shared interchange fixtures) is deferred (it depends on the Guerrero/GENDY contracts, R072/R073), R100 ("Copy filtered backlog") is the review's planning-checklist meta-item, not a deliverable. |
| Audit F1 + F3 - the Android build | **shipped** | `d3869aa` | the Android build's source list is derived from the `.jucer` instead of read out of a stale snapshot (`scripts/android_sources.ps1`, `scripts/fix_android.ps1 -SyncSources`), the Android job and the release job sync it before they build, the boundary check grew a B6 rule ("the Android build compiles every source file on disk") and the check now runs in the CI (a `boundaries` job and the Windows job), the checker's own tests grew from 20 to 28, the debug APK builds and links again (the 21 symbols the link was missing are defined), golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files). |
| UPIC-278 - the device settings | **shipped** | `a59cea2`, `5d3f649` | the app remembers the audio device and the MIDI input, so a restart does not cost the two choices again: the choice has a shape of its own (`Source/DeviceSettings.h` - the type, the output, the input and the MIDI identifier, the store's codec and the decision about what can still be used), the audio half travels as the platform's own `DEVICESETUP` state and the MIDI half by its identifier, the choices live in the store the session settings already use under their own key ("devices"), the restore happens before the first open (the saved device is the one that opens) and the save at the three points where the choice can change; the live-input re-open no longer resets the device to the type's default (it re-opens with the setup of the device that is open) - measured on a four-output machine, the old call lost the choice and the new one keeps it; the selftest never opens a saved device (the persistence is off there, and the suite proves it); the suite grew by 14 checks (4,267 -> 4,281), golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files). See [`device-settings-edge.md`](device-settings-edge.md). |
| The bank cards' button row (2026-12-01) | **shipped** | `2d2f9f8` | the amplitude-table bank and the group panel pin New/Dup/Del (New/Del) to the bottom of the list column and stop the painted list above it (`listColumn()` / `listRect()`); the root cause was `resized()` placing the row after the last painted row while `setBank()` only repaints, so New painted the fresh row where the buttons were and a full bank squeezed the row to no height; `runOverlayListChecks` adds 12 checks, 6 of them fail against the old layout; app selftest 4,293/4,293, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files). |
| The toolbar's four bands (2026-12-01) | **shipped** | `7fdd256` | the toolbar's cards are four bands - File, Transport, seq, Pages, Voice; amp, mod, ch, Sieve, Generator; Tempo, Acceleration, Levels, Material, Magnets, Scrub settings, Drag, Pitch; Page, Clock, Status - and each band starts on a new row at the toolbar's left edge (`CardSpecification.band`: a change of band starts a row, so the band's first card is snapped to the left); File leads the first band (the user's choice); the band tables in `MainComponentLayout.cpp` drive the rank sort as well; `SelfTestLayout` adds 10 checks (each band's first card at `toolbarBounds.x`, every later band below the previous band's last card); the taller toolbar exposed a stacked-editor height bug at 460x1400 (the wave editor had no height), fixed by reserving two editor heights in the fit loop; app selftest 4,301/4,303 (the two absolute realtime-budget checks missed under the foreground game's load; the per-arc ratio check passed), golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files). |
| The Sample card's two rows (2026-12-01) | **shipped** | `d174356` | the Sample card follows the Pitch card - row 1: Slot, Load sample, Rev, Pitch; row 2: Norm, Fade, Reset, Mon, Capture, Slot -> Wave, Extract, then the Ref, level, grain and input knobs; the break is the description's `newLine` on Normalise (the field the Pitch card already uses), so no app code names the Sample tab, and the engine's plain-before-knob order puts the knobs at the end of the second row; `SelfTestMaterialInspector.cpp` adds one check that reads the rows out of the built card (the cells that share a bottom); app selftest 4,301/4,304 (three timing checks missed under the foreground game's load - the Live-tab stopwatch and the two absolute realtime budgets; both per-arc ratio checks passed), golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files). |
| The Sample card's knob column (2026-12-02) | **shipped** | `b9763ab` | the Sample card's four knobs (Ref, level, grain, input) stand in the card's right column and span the two rows beside them, so the rows are neighbours instead of being separated by the knobs' height (the 68 px band is gone - the gap is 12 px); the card engine's span grew from one knob to a group (the cells that carry `spansRows` and follow each other share the right column), the material description says so (`Cell::spansRows`), and the app names no cell; the Pitch card and every card without a span lay out identically to before, which a throwaway engine harness proved by comparing the old and new engine; `SelfTestMaterialInspector.cpp` adds "v1.36 the Sample card's knobs are a column that spans the rows"; app selftest 4,302/4,305 (the three timing checks missed under the foreground game's load - the Live-tab stopwatch and the two absolute realtime budgets), golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files). |
| The README screenshots (2026-12-02) | **shipped** | `6a65fe7` | the three UI screenshots are regenerated from the app itself, offscreen: `Source/Main.cpp` has a `--screenshot` mode (a 1280x800 window rendered at 1.25x to 1600x1000; no window is shown, nothing is captured, no focus is taken) and `Tools/make_readme_screenshots.py` writes the demo piece (a synthesized 1.6 s sample at ref 261.63 Hz and 14 arcs across the oscillator, sample, live and PM layers) and drives the app for each image; the mode ticks the app's timer once (the Clock and Status cards were blank without a message loop) and moves the material time bar to the scrub position; the overview shows the four toolbar bands, the two Sample images show the two-row card with its knob column and the arc ratio curves (0.25x-4x); the README's toolbar paragraph and the two captions follow; app selftest 4,305/4,305, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, boundaries 6 rules / 0 violations (90 source files); the plugin is untouched (the app entry point is not compiled into it). |
| The Sample selftest's Android text (2026-12-02) | **shipped** | `b54000d` | the v1.35 and v1.36 checks' detail strings streamed a `size_t` (`rows.size()`, `slotRow.size()`, `editsRow.size()`, `knobCells.size()`) into a `juce::String`; Android's clang rejects that insertion as ambiguous, so the counts are cast to `int`; the check bodies, the reads and the PASS names are unchanged; app selftest 4,305/4,305, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, boundaries 6 rules / 0 violations (90 source files). |
| The Unix selftest (2026-12-02) | **shipped** | `506f297` | the macOS and Linux jobs are green: the selftest dispatches the queued host callbacks by hand on Unix as well (the app is compiled with `JUCE_MODAL_LOOPS_PERMITTED` there and the two drains use `runDispatchLoopUntil (5)` - one dispatch turn, and a moment rather than zero, because macOS hands the message over from the main run loop; the app itself never opens a modal loop); the construction-time slider values no longer fire a user command (`juce::dontSendNotification`), which had invalidated the extraction source and dropped the armed preview; the WP7 route check flushes the queue before its scenario; the write-refusal checks block the path with a non-empty directory (POSIX unlinks a read-only file and removes an empty directory); the translucent zone fills are compared with the file's own `near()` helper and the grid-off check compares pixel counts; the list panels render at 2x and the arc-list rows are read with a tolerance of 64; Linux keeps its own golden render `0xd84b9e6ed177b385`; app selftest 4,305/4,305 on Windows and 4,303/4,303 on Linux (the two missing checks are the Windows-only working-set checks), golden render `0x6d7571bdd80e3cd9` unchanged on Windows/macOS, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files); the CI run for `a80bdbe` is green on all six jobs - Android, Windows, macOS, Linux, the boundaries and the security scan. |
| The README's consistency (2026-12-03) | **shipped** | `28ed991` | the README described a repository that no longer exists: the "Builds in this repo" table listed the Python and the WebAudio prototypes and the commands that run them, but both were untracked in `24a6830` and are kept outside the repository; the version in the table and in the two commands that name it was v0.28.1 where the project is 0.38.0; the Requirements named JUCE 8.0.6 where the tree holds 8.0.16 (`8.0.16-security`); the Tests section counted 730 headless checks and a 22-check plugin smoke test where the gate runs 4,305 and 39; the Layout block named the pre-split selftest areas, put the allocation counter under `SelfTest.*` (it is `AllocCounter.h`), missed `MainComponentSampleExtract.cpp` and `scripts/android_sources.ps1`, and listed the two prototype directories; the MobMuPlat paragraph promised a patch file the repository does not carry (only the instructions are there); no code changed, so the app gate is untouched (app selftest 4,305/4,305, golden render `0x6d7571bdd80e3cd9`, legacy fixture `8BF28ABA7975`, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source files)). |

Baseline commit: `b5368b1` (0.38.0), app selftest 1,785/1,785, legacy fixture
`8BF28ABA7975…`, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS.

### R0 record (2026-11-26)

Three characterization suites, 61 new checks, no production-code change:

| Suite | File | Checks | Pins |
|---|---|---|---|
| Layout | `Source/SelfTests/SelfTestLayout.cpp` | 30 | The card rank order and placement at five viewports (1600×1000, 1280×800, 1024×700, 800×600, 460×360), no overlap, the cards inside the window and the toolbar, every toolbar control on a card, determinism (twice, and after a resize and back), the document untouched, the permanent strip at every size. |
| Document | `Source/SelfTests/SelfTestDocument.cpp` | 10 | A piece with every optional feature (WP2 table, WP4 sequence, WP5 modulation, WP6 channel, M4 tuning, WP9 workspace) keeps its banks and the arcs' material names through load and save, the canonical form is stable across save/load/save, a non-piece is rejected without touching the active piece, and a plain piece does not grow the optional properties. |
| Transport and preview | `Source/SelfTests/SelfTestTransport.cpp` | 21 | Play and Stop from each of the four states (including the no-ops and the cancelled fade), previews refused while the transport is not stopped, one route at a time, a stale cancel cannot release a newer route, Play from Stopped cancels the routes. |

Test family after R0: 14 files, 938 KB, 19,296 lines (was 11 files,
905 KB). The `MainComponent` family is unchanged: 13 files, 762 KB,
17,169 lines. The R0 commits contain test code and three `.jucer` file
entries only.

### R1.1 record (2026-11-26)

The card layout engine is out of `resized()`; `upic::layout` owns the
geometry and `MainComponent` applies it.

| Measure | Before | After |
|---|---|---|
| `resized()` | 1,400 lines | 1,051 lines |
| `MainComponentLayout.cpp` | 2,475 lines / 114,402 bytes | 2,127 lines / 100,013 bytes |
| the engine | - | `CardLayoutEngine.h` 140 + `CardLayoutEngine.cpp` 565 lines |

The engine's types: `LayoutMetrics`, `CellSpecification`,
`CardSpecification`, `CardLayoutConstraints`, `CellPlacement`,
`CardPlacement`, `CardLayoutResult`, `StripCardPlacement`,
`StripLayoutResult`. It includes `<vector>`, `<algorithm>` and `<cmath>` and
no JUCE header. The adapter keeps the widget pointers (`FlowItem` /
`FlowGroup`), the text measurement (`neededWidth`, `captionWidthDp`,
`headerWidthDp`), the knob's design scale/caption/fallback and every
`setBounds` / `setVisible` call. See `card-layout-engine.md`.

The proof is two-layered: the R0.1 suite (30 checks) passes unchanged, and
a temporary digest of every descendant's bounds and visibility plus every
card rectangle was identical at all five viewports before and after
(`ec5437a1…`, `40f5233c…`, `bedc4aa2…`, `9b09ff5f…`, `1f982028…`). The
digest was removed; the structural suite stays.

The plugin's `Plugin/CMakeLists.txt` and the `.jucer` list carry the new
source. The Android generated list (`Builds/Android/app/CMakeLists.txt`,
explicit sources) picks it up on the next Projucer resave; the H5 wave owns
that step.

Gate: app selftest 1,846/1,846, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS.

### R1.2 record (2026-11-26)

The bottom half of `resized()` is out as well; `upic::layout` owns the
panels below the toolbar and `MainComponent` applies them.

| Measure | Before | After |
|---|---|---|
| `resized()` | 1,051 lines | 989 lines |
| `MainComponentLayout.cpp` | 2,127 lines / 100,013 bytes | 2,066 lines / 96,558 bytes |
| the engine | - | `BottomLayoutEngine.h` 101 + `BottomLayoutEngine.cpp` 273 lines |
| the suite | - | `Source/SelfTests/SelfTestBottomLayout.cpp`, 71 checks |

The engine's types: `EditorColumnLayout`, `VoiceLayout`, `TabStripLayout`,
`BottomLayoutConstraints`, `BottomLayoutResult`, and the entry points
`layoutEditorColumn()`, `layoutTabStrip()` and `layoutBottom()`. It
includes `<vector>`, `<algorithm>` and `<cmath>` and no JUCE header. The
adapter keeps the UI state flags, the preset buttons' ideal widths, every
`setBounds` / `setVisible` call, the rule that a hidden control keeps its
previous bounds, `PageWorkspace::boundsForCanvas()` and the canvas origin.
See `bottom-layout-engine.md`.

The proof is two-layered: the new structural suite (71 checks) passes, and
a temporary digest of every descendant's bounds and visibility was
identical at all seven viewports before and after (`5d39547a…`,
`13c5ae71…`, `1e9bb2f4…`, `f6286086…`, `39644fb4…`, `8905b165…`,
`8460fc44…`). The digest was removed; the structural suite stays. The R0.1
suite is untouched.

The seven viewports are the five R0 ones plus 700×900 (a wide portrait
window, the editors side by side) and 460×1400 (a tall portrait window,
the editors stacked). The tall window is deliberate: at 460×800 the
toolbar's fit-shrink drops the layout scale to 0.55, and the 460 dp
side-by-side threshold shrinks with the scale, so the editors do not stack
there. At 460×1400 the scale stays at 1.0 and the stacked branch is
reached.

The plugin's `Plugin/CMakeLists.txt` (both targets) and the `.jucer` list
carry the new source. The Android generated list picks it up on the next
Projucer resave; the H5 wave owns that step.

Gate: app selftest 1,917/1,917, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS.

### R1.3 record (2026-11-26)

The overlay cards are out as well; `upic::layout` owns the three cards and
`MainComponent` applies them. With R1.3, `MainComponent` no longer computes
any layout geometry of its own.

| Measure | Before | After |
|---|---|---|
| `layoutOverlays()` | 100 lines | 73 lines |
| `resized()` | 989 lines | 980 lines |
| `MainComponentLayout.cpp` | 2,066 lines / 96,558 bytes | 2,088 lines / 95,830 bytes |
| the engine | - | `OverlayLayoutEngine.h` 64 + `OverlayLayoutEngine.cpp` 123 lines |
| the shared rectangle | - | `Source/LayoutRect.h`, 79 lines |
| the suite | - | `Source/SelfTests/SelfTestOverlayLayout.cpp`, 76 checks |

The engine's types: `AudioOverlayLayout`, `SettingsOverlayLayout`,
`ClearOverlayLayout`, and the entry points `layoutAudioOverlay()`,
`layoutSettingsOverlay()` and `layoutClearOverlay()`. It includes
`<cmath>` only and no JUCE header. The adapter keeps the backdrops, the
visibility rules and every `setBounds()` call; the card's frame stays with
the overlay component, because the overlay paints it. See
`overlay-layout-engine.md`.

`Source/LayoutRect.h` now holds the rectangle the engines share and the
`juce::Rectangle` semantics they need (`reduced`, `removeFromTop`,
`removeFromBottom`, `removeFromLeft`, `removeFromRight`, with the
clamping). The card engine, the bottom engine and the overlay engine use
that one implementation.

The proof is two-layered: the new structural suite (76 checks) passes, and
a temporary digest of every widget's bounds and visibility was identical at
all four viewports before and after (`1298551f…`, `3d438b40…`,
`d1fc67f6…`, `411e71af…`). The digest was removed; the structural suite
stays. The R0.1 and R1.2 suites are untouched.

The suite runs last in the selftest: it opens the audio device selector and
refreshes the MIDI device list, and nothing after it should see that. The
four MIDI Learn buttons all carry the name "Learn" (the button icons are
chosen by the name), so the suite tells them apart by the row they are in.

The plugin's `Plugin/CMakeLists.txt` (both targets) and the `.jucer` list
carry the new sources. The Android generated list picks them up on the
next Projucer resave; the H5 wave owns that step.

Gate: app selftest 1,993/1,993, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS.

### R8.1 record (2026-11-26)

The boundary is now enforced instead of described. R8 runs alongside the
other waves; this is its first piece.

| Measure | Before | After |
|---|---|---|
| the dependency rules | written down in the notes | 5 rules, checked by the gate |
| the check | - | `scripts/check-boundaries.ps1`, 432 lines, 18 self-tests |
| the gate | 6 steps | 7 steps - the boundaries run before the build |

The rules: **B1** the layout engines include no JUCE header; **B2** they
include no app header outside the engine group (`LayoutRect.h`,
`CardLayoutEngine.h`, `BottomLayoutEngine.h`, `OverlayLayoutEngine.h`);
**B3** `UPICuitous.jucer` lists every `Source/*.cpp` on disk; **B4** the
plugin's two CMake targets carry the same, complete source list; **B5** the
generated Visual Studio project lists every `Source/*.cpp` on disk.

B3 to B5 are the silent-omission rules. A new `.cpp` that the Projucer does
not know about is not compiled by the app project, so the gate would pass
without ever building it - the failure mode R1.3 walked into by hand. B4
catches the same omission in the plugin, where a new engine would otherwise
be missing from the VST3 and from its smoke test.

The checker is tested before it is trusted: 18 cases prove that every rule
fires on a tree that breaks it, that the permitted includes stay quiet, and
that each manifest reader reads the real manifest (the `.jucer` entries
under `Source/`, the right CMake target's list across the lines, the Visual
Studio project's entries). The self-test runs on every gate run, so a
checker that stops detecting anything fails the gate rather than passing
it. Two of the readers were wrong when the check was first written - a
multi-line CMake block that was not matched and a selftest file that the
plugin pattern caught - and the tree check found both before the check
reached the gate.

The negative test is the real proof, and it was run on the tree: a JUCE
header in `OverlayLayoutEngine.cpp`, a source file the `.jucer` does not
know, and a source missing from the plugin's list each fail the gate with
the file and the line named, before the build starts.

What the check does not cover yet: the plugin still depends on the desktop
shell (`PluginProcessor.cpp` includes `MainComponent.h`) - that is R7's job
and the highest-risk change in the list; the CMake targets do not exist yet
(R079–R082); the test suites are not split yet (R086–R089); and the
Android generated list is not checked, because it is only rewritten by a
Projucer resave, which the H5 wave owns. See
[`dependency-boundary-check.md`](dependency-boundary-check.md).

Gate: dependency boundaries 5 rules / 18 self-tests, app selftest
1,993/1,993, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.1 record (2026-11-26)

The domain wave starts with its numeric core: the four headers the rest of
the model stands on no longer depend on JUCE.

| Measure | Before | After |
|---|---|---|
| the domain's numeric core | 4 headers, 3 of them including `<JuceHeader.h>` | 4 headers, no JUCE header |
| the numeric helpers | `juce::jmax` / `jmin` / `jlimit` | `std::max` / `std::min` / `std::clamp` |
| the domain's own suite | - | `Source/SelfTests/SelfTestDomain.cpp`, 61 checks |
| the gate's JUCE-free groups | 1 (the layout engines) | 2 (the layout engines, the domain's numeric core) |

The four headers are `UpicConstants.h` (the units - the frequency range, the
default ambitus, the page's length), `PieceLimits.h` (the validation - the
file caps, the id range, the array sizes, and the clamps that reject a
NaN), `UpicMath.h` (the conversions and the lookups - MIDI and frequency,
the pitch space, the page's own interval, the snap, the time grid, the stop
fade, the segment search and the cursor) and `Ids.h` (the id helpers).
Three of them included the JUCE umbrella header for three numeric helpers
and nothing else.

The replacements are the standard library's, with the same expressions:
`jmax (a,b)` and `std::max (a,b)` are both `a < b ? b : a`, `jmin (a,b)`
and `std::min (a,b)` are both `b < a ? b : a`, and `jlimit (lo,hi,v)` and
`std::clamp (v,lo,hi)` are both `v < lo ? lo : (hi < v ? hi : v)`. The NaN
behaviour is therefore the same - all three leave a NaN unchanged, which is
exactly why the domain has its own `clampFinite`.

The suite came first. `Source/SelfTests/SelfTestDomain.cpp` (61 checks) was written
against the headers as they were, and it passes unchanged after the move. It
pins the units (A4 is 440 Hz, the round trip, the clamping; the pitch
space's ends and its logarithmic middle; the page's own interval, including
the rule that a pitch outside it is *off the page* and not clamped), the
validation (the clamps, the NaN rule, the infinities, the gain and the
intensity), the lookups (the segment search finds the first point at or
after the key; the cursor follows the time forwards and backwards and
answers the same) and the ids (the duplicate that gets a free id, the
impossible id that gets replaced, the bank's first hole). Those checks did
not exist before: the units and the lookups were covered only indirectly,
through the app.

The gate's second JUCE-free group is this one, so the boundary cannot be
broken quietly: a JUCE header in any of the four headers fails the gate
before the build. The negative test was run on the tree - `#include
<JuceHeader.h>` in `UpicMath.h` fails the gate with the file and the line
named.

What is still open: `Arc.h` needs JUCE for its `juce::var` serialization,
so the codec edge has to move out of the class first (R2.2); the other
domain headers still carry their own `toVar` / `fromVar` members; and
there is no headless domain target yet - the suite runs inside the app's
selftest binary, which is a JUCE application (the review's R089). See
[`domain-numeric-core.md`](domain-numeric-core.md).

Gate: app selftest 2,054/2,054, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.2 record (2026-11-26)

The arc's codec edge: the model's central type no longer depends on JUCE.

| Measure | Before | After |
|---|---|---|
| the arc | `Source/Arc.h`, 582 lines, including `<JuceHeader.h>` | `Source/Arc.h`, 524 lines, no JUCE header |
| the codec | two members of the class | `Source/ArcCodec.h`, two free functions |
| the arc's own suite | - | `Source/SelfTests/SelfTestArc.cpp`, 87 checks |
| the gate's JUCE-free groups | 2 (the layout engines, the domain's numeric core) | 3 (the layout engines, the domain's numeric core, the arc) |

The two members became `upic::arcToVar (const Arc&)` and `upic::arcFromVar
(const juce::var&)`. The bodies are the old members, body for body: the
property names, their order, the optional keys a default arc does not
write and the clamps a crafted file gets are the file format, and not a
character of them changed. The rest of the class lost JUCE in the same
step - `juce::jmax`, `juce::jmin` and `juce::jlimit` became `std::max`,
`std::min` and `std::clamp`, the same substitution R2.1 made in the
numeric core, with the same expressions and therefore the same results.

The suite came first. `Source/SelfTests/SelfTestArc.cpp` (87 checks) was written
against the arc as it was, and it passes unchanged after the move; it
reaches the codec through two helpers at the top of the file, so the
rename touched the suite in one place only. It pins the arc's defaults,
the four classical transformations with their edges (an empty arc, a
single-point arc, a zero or non-finite factor, the clamps), the
interpolation the engine reads per sample (the log-domain pitch, the life,
the pressure, the cursor that follows the time forwards and backwards),
and the codec: the round trip of every field, the defaults of an arc that
is not there, the clamps a crafted file gets, the points that come back in
time order, and the file's shape - the short keys and the optional keys a
default arc does not write.

The last part is why the suite is written this way: the property names
are the file format. A rename in the codec would silently drop everything
a piece carries, and no golden render would notice.

The gate's third JUCE-free group is the arc, so the boundary cannot be
broken quietly: a JUCE header in `Arc.h` fails the gate before the build.
The negative test was run on the tree - `#include <JuceHeader.h>` in
`Arc.h` fails the gate with the file and the line named.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (the page's codec is the next one that
matters - it holds the arcs); the arc's geometry is still in the same file
as its data (the review's R012); and there is no headless domain target
yet - the suite runs inside the app's selftest binary, which is a JUCE
application (the review's R089). See
[`arc-codec-edge.md`](arc-codec-edge.md).

Gate: app selftest 2,141/2,141, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.3 record (2026-11-26)

The arc's data and the arc's geometry are separate now - the review's
R012.

| Measure | Before | After |
|---|---|---|
| the arc | `Source/Arc.h`, 524 lines: the data and the geometry | `Source/Arc.h`, 264 lines: the data only |
| the geometry | in the same file | `Source/ArcGeometry.h`, 291 lines |
| the geometry's own suite | - | `Source/SelfTests/SelfTestArcGeometry.cpp`, 58 checks |
| the gate's JUCE-free groups | 3 (the layout engines, the domain's numeric core, the arc) | 4 (the layout engines, the domain's numeric core, the arc, the arc's geometry) |

The whole WP8 block moved, the same text in the same order: the frame (the
page's normalised space), the scope and its bounds, the pitch centre, the
rule that writes a moved point back, the rule that puts the points back in
time order, and the six operations the UPIC's page could do to a drawing
- the rotation, the two mirrors, the scale, the alignment, the repeat.

`Source/Arc.h` keeps the data: `ArcPoint`, `Arc`, the four classical
transformations and the interpolation the engine reads per sample.

The direction is the point: the geometry knows the arc, the arc does not
know the geometry. The gate says so - `ArcGeometry.h` may include
`Arc.h`, `Arc.h` may not include `ArcGeometry.h` - and the geometry is the
gate's fourth JUCE-free group, so a JUCE header in it fails the gate
before the build. The negative test was run on the tree: `#include
<JuceHeader.h>` in `ArcGeometry.h` fails the gate with the file and the
line named.

The suite came first. `Source/SelfTests/SelfTestArcGeometry.cpp` (58 checks) was
written against the geometry where it was, and it passes unchanged after
the move; it reaches the geometry through one include, so the move touched
the suite in one place. It pins the frame (the times to 0..1, the ambitus
to 0..1, the conversions are their own inverse - and the edges: a frame
without time, a frame without an ambitus, a pitch below 1 Hz), the bounds
of a scope, the pitch centre, the write-back rule, and each transform
with its edges and its invariants: a transform may move a curve, but it may
not leave it unsorted, out of range or not a number.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (the page's codec is the next one that
matters - it holds the arcs); the coordinate conversions are still in two
places - the frame's in the geometry, the model's in `UpicMath.h` (the
review's R015 asks for one); and there is no headless domain target yet -
the suites run inside the app's selftest binary, which is a JUCE
application (the review's R089). See
[`arc-geometry.md`](arc-geometry.md).

Gate: app selftest 2,199/2,199, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.4 record (2026-11-27)

The page's data and the page's file format are separate now - the review's
R020, "Remove unnecessary JUCE dependencies from domain", one step further.

| Measure | Before | After |
|---|---|---|
| the page | `Source/Page.h`, 547 lines: the data, the rules and the file format | `Source/Page.h`, 381 lines: the data and the rules, no JUCE header |
| the page's codec | two members of the class | `Source/PageCodec.h`, 214 lines: `pageToVar` and `pageFromVar` |
| the page's own suite | - | `Source/SelfTests/SelfTestPageCodec.cpp`, 73 checks |
| the gate's JUCE-free groups | 4 (the layout engines, the domain's numeric core, the arc, the arc's geometry) | 5 (the same, plus the page) |

The two members became two free functions:

| before | after |
|---|---|
| `Page::toVar()` | `upic::pageToVar (const Page&)` |
| `Page::fromVar (const juce::var&)` | `upic::pageFromVar (const juce::var&, int* renamedIds)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `p.` the free function needs. The
property names, their order, the optional keys a default page does not
write and the clamps a crafted file gets are the file format itself, and
they did not change by a character.

`Source/Page.h` keeps the data and the rules: the arcs, the zones, the
four frequency spaces, the groups, the ambitus, the warp and the time map.
It lost JUCE with the codec: the numeric helpers it used (`juce::jlimit`,
`juce::jmax`, `juce::jmin`) are the standard library's, with the same
expressions and therefore the same results - the same substitution R2.1
made in the numeric core and R2.2 made in the arc. `Page.h` no longer
includes `<JuceHeader.h>`.

The page is the gate's fifth group, so the boundary cannot be broken
quietly: a JUCE header in `Page.h` fails the gate before the build, and so
does a shell header the page has no business knowing. The negative test was
run on the tree: `#include <JuceHeader.h>` in `Page.h` fails the gate with
the file and the line named.

The JUCE the page still sees comes from the types it holds (the group's
`juce::String name` and `juce::Colour`), not from its own code. That is
the next step of the wave: the `juce::String` and the `juce::Colour` leave
the domain's data.

The suite came first. `Source/SelfTests/SelfTestPageCodec.cpp` (73 checks) was
written against the codec where it was, and it passes unchanged after the
move; it reaches the codec through one door (the `encode` / `decode`
helpers at the top of the file), so the move touched the suite in one
place. It pins the keys and their order, the optional keys, the clamps,
the ids, the caps, the group's membership and the round trip.

Two things came out of writing it:

- **`Source/Page.h` called `uniquifyIds()` without including `Ids.h`.** It
  only compiled because every file that reached the page included
  `UpicModel.h` first, and the model included `Ids.h` before `Page.h`. The
  new suite reaches the page directly, and the compiler said so. The page
  now includes what it uses.
- **A renamed group is not reported.** The counter the loader hands back
  counts the arcs and the zones; the groups are counted after the counter
  was read. The suite pins the behaviour as it is - a refactoring phase does
  not change what a piece load tells the user - and the note is on record
  so that a later phase can decide whether it is a bug worth fixing on its
  own.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Envelope.h`, `Piece.h`, `Sample.h`,
`Tuning.h`, `Sieve.h`, `Waveform.h`, `ArcGroup.h`, `Channel.h`,
`Performance.h`, `FreqSpace.h`), and the domain's data still holds JUCE
values (the `juce::String name` and the `juce::Colour` of the groups, the
envelopes, the waveforms and the channels); the sample's file reading is
still in the domain (`Source/Sample.h` reads `juce::File`s); and there is
no headless domain target yet - the suites run inside the app's selftest
binary, which is a JUCE application (the review's R089). See
[`page-codec-edge.md`](page-codec-edge.md).

Gate: app selftest 2,272/2,272, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.5 record (2026-11-27)

The arc group's data and the arc group's file format are separate now - the
third codec edge, after the arc's (R2.2) and the page's (R2.4).

| Measure | Before | After |
|---|---|---|
| the group | `Source/ArcGroup.h`, 112 lines: the data and the file format | `Source/ArcGroup.h`, 65 lines: the data only |
| the group's codec | two members of the class | `Source/ArcGroupCodec.h`, 79 lines: `arcGroupToVar` and `arcGroupFromVar` |
| the group's own suite | - | `Source/SelfTests/SelfTestArcGroup.cpp`, 43 checks |
| the gate's JUCE-free groups | 5 | 5 (the group is not one of them - its value types are deferred, §2) |

The two members became two free functions:

| before | after |
|---|---|
| `ArcGroup::toVar()` | `upic::arcGroupToVar (const ArcGroup&)` |
| `ArcGroup::fromVar (const juce::var&)` | `upic::arcGroupFromVar (const juce::var&, int fallbackId)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `g.` the free function needs. The
property names, their order, the optional keys a default group does not
write and the clamps a crafted file gets are the file format itself, and
they did not change by a character.

**The value types stay.** The group holds `juce::String name` and
`juce::Colour colour`. A first cut of this phase replaced them with text
and an ARGB number, which made the group JUCE-free and let it join the
gate's groups; that was the type migration §2 defers, so it was taken back.
The separation stays - the file format is at the edge - and the data keeps
what it had. The gate's groups are the same five as before this phase.

**The checker learned one thing.** An empty permitted list is a list: it
forbids every project header. The old test skipped the check when the list
was empty (an empty array is falsy in PowerShell), so a group that may
include no project header at all could not be expressed. No group uses one
yet - the leaf rule is for the day the domain's value types move - but the
rule is now correct, and two self-tests cover it (18 → 20).

**The suite came first.** `Source/SelfTests/SelfTestArcGroup.cpp` (43 checks) was
written against the codec where it was, and it passes unchanged after the
move. It reaches the codec through one door (the `encode` / `decode` helpers
at the top of the file) and reads the name and the colour through two more
helpers, so the move touched the suite in one place and the checks
themselves did not change.

What the suite pins, and what is worth knowing:

- **A value that is not a number falls to the lower bound.** The domain's
  `clampFinite` returns the lower bound for a value that is not finite, so a
  NaN gain becomes 0 and a NaN transpose becomes -48. That is what the file
  has always done, and the suite says so.
- **An id of zero is 1, not the fallback.** The clamp runs first, so the
  fallback only matters when the file carries no id at all.
- **The colour is an ARGB number, and it stays one.** The file wrote
  `(int) colour.getARGB()` and reads `(uint32) (int) value` - a negative
  number in the file, and the same colour back.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Envelope.h`, `Piece.h`, `Sample.h`,
`Tuning.h`, `Sieve.h`, `Waveform.h`, `Channel.h`, `Performance.h`,
`FreqSpace.h`), and the domain's data still holds JUCE values (the
`juce::String name` and the `juce::Colour` of the groups, the envelopes,
the waves and the channels) - that is the deferred type migration; the
sample's file reading is still in the domain (`Source/Sample.h` reads
`juce::File`s); and there is no headless domain target yet - the suites run
inside the app's selftest binary, which is a JUCE application (the review's
R089). See [`arc-group-data.md`](arc-group-data.md).

Gate: app selftest 2,315/2,315, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.6 record (2026-11-27)

The envelope's data and the envelope's file format are separate now - the
fourth codec edge, after the arc's (R2.2), the page's (R2.4) and the arc
group's (R2.5).

| Measure | Before | After |
|---|---|---|
| the envelope | `Source/Envelope.h`, 86 lines: the data and the file format | `Source/Envelope.h`, 61 lines: the data only |
| the envelope's codec | two members of the class | `Source/EnvelopeCodec.h`, 56 lines: `envelopeToVar` and `envelopeFromVar` |
| the envelope's own suite | - | `Source/SelfTests/SelfTestEnvelopeCodec.cpp`, 31 checks |
| the gate's JUCE-free groups | 5 | 5 (the envelope is not one of them - its value types are deferred, §2) |

The two members became two free functions:

| before | after |
|---|---|
| `Envelope::toVar()` | `upic::envelopeToVar (const Envelope&)` |
| `Envelope::fromVar (const juce::var&, int)` | `upic::envelopeFromVar (const juce::var&, int fallbackId)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `e.` the free function needs and the
whitespace: 8 lines for the writer, 14 for the reader. The property names,
their order, the defaults a file without them falls back to and the clamps
a crafted file gets are the file format itself, and they did not change by
a character.

**The amplitude table comes along.** `AmplitudeTable` is an alias for
`Envelope` - the two banks share the type, the editor and the format - so
the table's file format *is* the envelope's, and the table's four call sites
(the piece's writer and reader, the library's publish and import) moved
with it.

**The value types stay.** The envelope holds `juce::String name` and
`juce::Colour colour`. The plan defers replacing the domain's value types
(§2), so `Source/Envelope.h` still asks for the JUCE header and the
envelope is not one of the gate's JUCE-free groups. The gate's groups are
the same five as before this phase.

**One fix came with the phase.** `Envelope.h` used `SegmentCursor` and
`followSegment` without including the header that declares them
(`Source/UpicMath.h`), so it only compiled when something else had included
it first. The suite reaches the envelope on its own, so the header now says
what it uses - the same include `Arc.h` and `Channel.h` already have. No
behaviour changes.

**The suite came first.** `Source/SelfTests/SelfTestEnvelopeCodec.cpp` (31 checks) was
written against the codec where it was, and it passes unchanged after the
move. It reaches the codec through one door (the `encode` / `decode` helpers
at the top of the file) and reads the name and the colour through two more
helpers, so the move touched the suite in one place and the checks
themselves did not change.

What the suite pins, and what is worth knowing:

- **The file's defaults are not the data's defaults.** A new envelope is
  called *Flat* and has the palette's orange (`0xffffa500`); a file without
  a name gives *Env*, and a file without a colour gives the file's own
  orange (`0xffff9f0a`). Two different colours, and the file's default is
  the one a crafted or old file gets.
- **The id is not clamped at all.** A negative id stays negative, a huge one
  stays huge, and a fractional one is cut towards zero. The other banks
  clamp their ids; the envelope's does not.
- **A value that is not a number falls to the lower bound.** The domain's
  `clampFinite` returns the lower bound for a value that is not finite, so a
  NaN x falls to 0 and a NaN y falls to 0 as well - not to the y default of
  1, which is what a *missing* y gets.
- **The cap is applied in the file's order, before the sort.** A file with
  more than a thousand points keeps the first thousand *as the file wrote
  them*, and only then are the points sorted in time order.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Piece.h`, `Sample.h`, `Tuning.h`, `Sieve.h`,
`Waveform.h`, `Channel.h`, `Performance.h`, `FreqSpace.h`), and the domain's
data still holds JUCE values (the `juce::String name` and the
`juce::Colour` of the groups, the envelopes, the waves and the channels) -
that is the deferred type migration; the sample's file reading is still in
the domain (`Source/Sample.h` reads `juce::File`s); and there is no headless
domain target yet - the suites run inside the app's selftest binary, which
is a JUCE application (the review's R089). See
[`envelope-codec-edge.md`](envelope-codec-edge.md).

### R2.7 record (2026-11-27)

The wave's data and the wave's file format are separate now - the fifth
codec edge, after the arc's (R2.2), the page's (R2.4), the arc group's
(R2.5) and the envelope's (R2.6).

| Measure | Before | After |
|---|---|---|
| the wave | `Source/Waveform.h`, 139 lines: the data and the file format | `Source/Waveform.h`, 108 lines: the data only |
| the wave's codec | two members of the class | `Source/WaveformCodec.h`, 61 lines: `waveformToVar` and `waveformFromVar` |
| the wave's own suite | - | `Source/SelfTests/SelfTestWaveCodec.cpp`, 29 checks |
| the gate's JUCE-free groups | 5 | 5 (the wave is not one of them - its value types are deferred, §2) |

The two members became two free functions:

| before | after |
|---|---|
| `Waveform::toVar()` | `upic::waveformToVar (const Waveform&)` |
| `Waveform::fromVar (const juce::var&, int)` | `upic::waveformFromVar (const juce::var&, int fallbackId)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `w.` the free function needs and the
whitespace: 9 lines for the writer, 19 for the reader. The property names
(id, name, colour, samples), their order, the defaults a file without them
falls back to ("Wave", `0xff5ac8fa`) and the cap a table over the limit gets
(4096) are the file format itself, and they did not change by a character.

**The value types stay.** The wave holds `juce::String name` and
`juce::Colour colour`. The plan defers replacing the domain's value types
(§2), so `Source/Waveform.h` still asks for the JUCE header and the wave is
not one of the gate's JUCE-free groups. The gate's groups are the same five
as before this phase.

**The behaviour stayed too.** The wave's generators (`makeSine`, `makeSaw`,
`makeSquare`, `makeTriangle`, `makeNoise`, `makeRandomSmooth`), its
`normalize`, its `smooth`, its `valueAt` lookup and `waveFromTake` - the
digitising of a recording - are the wave's behaviour, not its file format,
so they stayed in `Waveform.h`.

**The suite came first.** `Source/SelfTests/SelfTestWaveCodec.cpp` (29 checks) was
written against the codec where it was, and it passes unchanged after the
move. It reaches the codec through one door (the `encode` / `decode` helpers
at the top of the file) and reads the name and the colour through two more
helpers, so the move touched the suite in one place and the checks
themselves did not change.

What the suite pins, and what is worth knowing:

- **The file's defaults are not the data's defaults.** A new wave is called
  *Sine* and has the palette's cyan (`0xff00ffff`); a file without a name
  gives *Wave*, and a file without a colour gives the file's own blue
  (`0xff5ac8fa`). The file's defaults are the ones a crafted or old file
  gets, and they are not the ones a new wave has.
- **The id is not clamped at all.** A negative id stays negative, a huge one
  stays huge, and a fractional one is cut towards zero. The other banks
  clamp their ids; the wave's does not.
- **The samples are not clamped either.** A file may carry a value outside
  -1..1 and it survives the read untouched - and so does a value that is not
  a number at all. The table is the wave's, not the engine's.
- **The table keeps the length the file gave it.** The piece carries the
  samples, so a wave imported with 4096 samples stays a 4096-sample wave;
  the table is not padded to the default size. Two exceptions, both pinned:
  an **empty** table and a file with **no** table leave the default table of
  1024 zeros in place.
- **A sample is a double in the file**, not a float: the writer adds
  `(double) s`, and the reader reads it back as `(float) (double)`.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Piece.h`, `Sample.h`, `Tuning.h`, `Sieve.h`,
`Channel.h`, `Performance.h`, `FreqSpace.h`), and the domain's data still
holds JUCE values (the `juce::String name` and the `juce::Colour` of the
groups, the envelopes, the waves and the channels) - that is the deferred
type migration; the sample's file reading is still in the domain
(`Source/Sample.h` reads `juce::File`s); and there is no headless domain
target yet - the suites run inside the app's selftest binary, which is a
JUCE application (the review's R089). See
[`wave-codec-edge.md`](wave-codec-edge.md).

### R2.8 record (2026-11-27)

The channel's data and the channel's file format are separate now - the
sixth codec edge, after the arc's (R2.2), the page's (R2.4), the arc
group's (R2.5), the envelope's (R2.6) and the wave's (R2.7).

| Measure | Before | After |
|---|---|---|
| the channel | `Source/Channel.h`, 168 lines: the data and the file format | `Source/Channel.h`, 123 lines: the data only |
| the channel's codec | two members of the class | `Source/ChannelCodec.h`, 77 lines: `channelToVar` and `channelFromVar` |
| the channel's own suite | - | `Source/SelfTests/SelfTestChannelCodec.cpp`, 54 checks |
| the gate's JUCE-free groups | 5 | 5 (the channel is not one of them - its value types are deferred, §2) |

The two members became two free functions:

| before | after |
|---|---|
| `Channel::toVar()` | `upic::channelToVar (const Channel&)` |
| `Channel::fromVar (const juce::var&, int)` | `upic::channelFromVar (const juce::var&, int fallbackId)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `c.` the free function needs and the
whitespace: 20 lines for the writer, 21 for the reader. The property names
(id, name, colour, gain, mute, solo, env), their order, the keys that are
left out when they are at their default, the clamps a crafted file gets and
the cap a curve over the limit gets are the file format itself, and they
did not change by a character.

**The value types stay.** The channel holds `juce::String name` and
`juce::Colour colour`. The plan defers replacing the domain's value types
(§2), so `Source/Channel.h` still asks for the JUCE header and the channel
is not one of the gate's JUCE-free groups. The gate's groups are the same
five as before this phase.

**The behaviour stayed too.** The allocation-free `envelopeAt` lookup, the
resolved mixer (`ChannelMix`, with its 64-point LUT) and the build of it
(`buildChannelMix`) are the channel's behaviour, not its file format, so
they stayed in `Channel.h`.

**One fix came with the phase.** `Piece.h` holds a `std::vector<Channel>`
but did not include `Channel.h` - it got the type because `UpicModel.h`
includes `Channel.h` *before* it includes `Piece.h`. The header now says
what it uses (`#include "ChannelCodec.h"`, which carries `Channel.h` with
it), so it stands on its own. No behaviour changes.

**The suite came first.** `Source/SelfTests/SelfTestChannelCodec.cpp` (54 checks) was
written against the codec where it was, and it passes unchanged after the
move. It reaches the codec through one door (the `encode` / `decode` helpers
at the top of the file) and reads the name and the colour through two more
helpers, so the move touched the suite in one place and the checks
themselves did not change.

What the suite pins, and what is worth knowing:

- **The channel's id is clamped.** It is pulled into `1..1000000`, so a
  negative id becomes one and a huge one becomes the last id. The
  envelope's and the wave's ids are not clamped at all.
- **An id of zero becomes one - it does not take the fallback.** The
  fallback is used only when the file has no `id` at all; a file that says
  `0` gets the clamp, not the fallback. (The second line of the reader -
  `if (c.id <= 0) c.id = jmax (1, fallbackId);` - cannot run, because the
  clamp above already left the id at one or above. It is the format as it
  was, and the move kept it.)
- **The keys are conditional.** Only `id`, `name` and `colour` are always
  written. `gain`, `mute`, `solo` and `env` come only when they carry
  something: a gain of exactly 1.0 is not written, a mute of false is not
  written, and a channel with no curve has no `env` key at all. The file is
  smaller, and a file read back gives the same channel.
- **An empty name falls back to "Channel".** The envelope's and the wave's
  empty names stay empty; the channel's does not. A name longer than 64
  characters is cut to the first 64.
- **The file's colour default is the data's colour default.** The channel is
  the first bank where the two agree: a file without a colour gets the same
  blue (`0xff5ac8fa`) a new channel has.
- **A point without a `y` gets 1, not 0.** The reader's default for a
  missing `y` is 1 - the flat curve - while a fresh `EnvPoint` has `y` 0.
  The channel's curve is read with the envelope's defaults, not with the
  point's own.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Piece.h`, `Sample.h`, `Tuning.h`, `Sieve.h`,
`Performance.h`, `FreqSpace.h`), and the domain's data still holds JUCE
values (the `juce::String name` and the `juce::Colour` of the groups, the
envelopes, the waves and the channels) - that is the deferred type
migration; the sample's file reading is still in the domain
(`Source/Sample.h` reads `juce::File`s); and there is no headless domain
target yet - the suites run inside the app's selftest binary, which is a
JUCE application (the review's R089). See
[`channel-codec-edge.md`](channel-codec-edge.md).

### R2.9 record (2026-11-27)

The sample slot's data and the sample slot's file format are separate now -
the seventh codec edge, after the arc's (R2.2), the page's (R2.4), the arc
group's (R2.5), the envelope's (R2.6), the wave's (R2.7) and the channel's
(R2.8).

| Measure | Before | After |
|---|---|---|
| the sample slot | `Source/Sample.h`, 411 lines: the data, the behaviour and the file format | `Source/Sample.h`, 286 lines: the data and the behaviour |
| the sample slot's codec | four members of the class | `Source/SampleCodec.h`, 156 lines: `sampleSlotToPcm16`, `sampleSlotToVar` (twice) and `sampleSlotFromVar` |
| the sample slot's own suite | - | `Source/SelfTests/SelfTestSampleCodec.cpp`, 71 checks |
| the gate's JUCE-free groups | 5 | 5 (the sample slot is not one of them - its value types are deferred, §2) |

The members became free functions:

| before | after |
|---|---|
| `SampleSlot::toVar()` | `upic::sampleSlotToVar (const SampleSlot&)` |
| `SampleSlot::toVar (bool includeAudio)` | `upic::sampleSlotToVar (const SampleSlot&, bool includeAudio)` |
| `SampleSlot::fromVar (const juce::var&, int)` | `upic::sampleSlotFromVar (const juce::var&, int fallbackId)` |
| `SampleSlot::toPcm16()` | `upic::sampleSlotToPcm16 (const SampleSlot&)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `s.` the free functions need and the
whitespace: 29 lines for the writer, 57 for the reader, 18 for the PCM16
conversion, 1 for the one-argument writer. The property names, their order,
the keys that come only when they carry something, the clamps a crafted file
gets, the size checks the payload gets and the PCM conversion are the file
format itself, and they did not change by a character.

**The PCM conversion came along.** `toPcm16` *is* the format - it is the
PCM16 encoding the file's base64 carries, and the recovery snapshot writes
the same bytes to its sidecar. Leaving it in the data header would have
left half the format behind.

**The value types stay.** The slot holds `juce::String name` and a
`juce::AudioBuffer`. The plan defers replacing the domain's value types
(§2), so `Source/Sample.h` still asks for the JUCE header and the sample
slot is not one of the gate's JUCE-free groups. The gate's groups are the
same five as before this phase.

**The behaviour stayed too.** `loaded`, the region's lookup, the peak,
`normalise`, `applyFade` and `resetEdits` are the material's behaviour, not
its file format, so they stayed in `Sample.h`.

**The file reading is still in the domain.** `loadSampleFile` reads a
`juce::File` and decodes it. Reading a file is an edge of its own.

**The suite came first.** `Source/SelfTests/SelfTestSampleCodec.cpp` (71 checks) was
written against the codec where it was, and it passes unchanged after the
move. It reaches the codec through one door (the `encode` / `decode` helpers
at the top of the file) and reads the name through one more helper, so the
move touched the suite in one place and the checks themselves did not
change.

What the suite pins, and what is worth knowing:

- **The id is clamped to the bank's size.** The slot's id is pulled into
  `1..8` (`kMaxSampleSlots`) - the tightest id range of any bank. The
  envelope's and the wave's ids are not clamped at all.
- **The file's default base pitch is 0, not the data's 261.63.** A file
  without a `ref` means "not set": a piece written before M5 carries no Ref
  on the slot, and the loader then gives the slot the Ref of the first arc
  that uses it - so such a piece sounds exactly as it did. A fresh slot
  starts at the app's default. The two defaults are not the same, and the
  file's is the one an old piece gets.
- **The name is not cut.** The channel's name is cut to 64 characters; the
  slot's is not cut at all.
- **The gain has a floor of 0.01, not 0.** A file that says `gain: 0` gets
  0.01 - the material is never silenced by the file. The level, on the
  other hand, may be 0.
- **The audio is guarded twice.** The base64's length is checked against
  the size the file claims *before* it is decoded, so an oversized payload
  is rejected without ever being expanded; and the decoded size must cover
  the claimed frames, so a payload shorter than it claims is refused too.
  Either way the slot comes back without audio.
- **The frame count is clamped before anything is allocated.** The cap is
  the duration - 60 s at the material's *own* rate - and the memory budget.
  A frame count over the cap is *cut*, not refused: the slot comes back with
  the capped number of frames.

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Piece.h`, `Tuning.h`, `Sieve.h`,
`Performance.h`, `FreqSpace.h`), and the domain's data still holds JUCE
values (the `juce::String name` and the `juce::Colour` of the groups, the
envelopes, the waves and the channels) - that is the deferred type
migration; the sample's file reading is still in the domain
(`Source/Sample.h` reads `juce::File`s); and there is no headless domain
target yet - the suites run inside the app's selftest binary, which is a
JUCE application (the review's R089). See
[`sample-codec-edge.md`](sample-codec-edge.md).

### R2.10 record (2026-11-27)

The tuning's data and the tuning's file format are separate now - the
eighth codec edge, after the arc's (R2.2), the page's (R2.4), the arc
group's (R2.5), the envelope's (R2.6), the wave's (R2.7), the channel's
(R2.8) and the sample slot's (R2.9).

| Measure | Before | After |
|---|---|---|
| the tuning | `Source/Tuning.h`, 505 lines: the data, the behaviour and the file format | `Source/Tuning.h`, 468 lines: the data and the behaviour |
| the tuning's codec | two members of the class | `Source/TuningCodec.h`, 65 lines: `tuningToVar` and `tuningFromVar` |
| the tuning's own suite | - | `Source/SelfTests/SelfTestTuningCodec.cpp`, 46 checks |
| the gate's JUCE-free groups | 5 | 5 (the tuning is not one of them - its value types are deferred, §2) |

The two members became two free functions:

| before | after |
|---|---|
| `Tuning::toVar()` | `upic::tuningToVar (const Tuning&)` |
| `Tuning::fromVar (const juce::var&)` | `upic::tuningFromVar (const juce::var&)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `t.` the free function needs and the
whitespace: 7 lines for the writer, 23 for the reader. The property names
(name, base, cents), their order, the clamps a crafted file gets, the rules
a scale has to follow and the rule that a broken tuning falls back to the
default WHOLE are the file format itself, and they did not change by a
character.

**The value types stay.** The tuning holds `juce::String name`. The plan
defers replacing the domain's value types (§2), so `Source/Tuning.h` still
asks for the JUCE header and the tuning is not one of the gate's JUCE-free
groups. The gate's groups are the same five as before this phase.

**The behaviour stayed too.** `isDefault`, `degrees`, `baseFreq`,
`degreeToCents`, `centsToDegree`, `stepToFreq`, `freqToStep`, `midiToFreq`,
`freqToMidi`, `snapToStep`, `stepInRange`, `axisStepsInRange`,
`stepFreqsInRange` and `describe` are the tuning's behaviour, not its file
format, so they stayed in `Tuning.h`.

**The Scala importer is still in the domain.** `parseScalaTuning` and its
helpers read a Scala file. Reading a file is an edge of its own - the same
way the sample's file reading is.

**The suite came first.** `Source/SelfTests/SelfTestTuningCodec.cpp` (46 checks) was
written against the codec where it was, and it passes unchanged after the
move. It reaches the codec through one door (the `encode` / `decode` helpers
at the top of the file) and reads the name through one more helper, so the
move touched the suite in one place and the checks themselves did not
change.

What the suite pins, and what is worth knowing:

- **A broken scale discards the whole tuning.** The fallback is a fresh
  `Tuning{}`, not a tuning with a bad scale: the name and the base note go
  with the degrees. A piece must always load, and the rule is "the tuning
  is good or it is the default one".
- **The scale must start at the base.** The first degree has to be 0 cents,
  within a hundredth of a cent: 0.01 is accepted, 0.02 is not.
- **The degrees must strictly rise.** Two degrees the same are refused as
  firmly as one that falls.
- **The degrees live in one octave.** A degree at 1200 cents is refused -
  the octave repeats the base, so it is not a degree.
- **The base note is clamped to MIDI 0..127**, and the name is *not* length
  cut (the channel's name is).

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Piece.h`, `Performance.h`, `FreqSpace.h`), and
the domain's data still holds JUCE values (the `juce::String name` and the
`juce::Colour` of the groups, the envelopes, the waves and the channels) -
that is the deferred type migration; the file
readers are still in the domain (the Scala importer in `Source/Tuning.h` and
the sample's `loadSampleFile`); and there is no headless domain target yet
- the suites run inside the app's selftest binary, which is a JUCE
application (the review's R089). See
[`tuning-codec-edge.md`](tuning-codec-edge.md).

Gate: app selftest 2,546/2,546, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.11 record (2026-11-27)

The sieve zone's data and the sieve zone's file format are separate now - the
ninth codec edge, after the arc's (R2.2), the page's (R2.4), the arc
group's (R2.5), the envelope's (R2.6), the wave's (R2.7), the channel's
(R2.8), the sample slot's (R2.9) and the tuning's (R2.10).

| Measure | Before | After |
|---|---|---|
| the sieve zone | `Source/Sieve.h`, 198 lines: the data, the behaviour and the file format | `Source/Sieve.h`, 161 lines: the data and the behaviour |
| the sieve zone's codec | two members of the class | `Source/SieveCodec.h`, 79 lines: `sieveZoneToVar` and `sieveZoneFromVar` |
| the sieve zone's own suite | - | `Source/SelfTests/SelfTestSieveCodec.cpp`, 65 checks |
| the gate's JUCE-free groups | 5 | 5 (the zone is not one of them - its neighbours' value types are deferred, §2) |

The two members became two free functions:

| before | after |
|---|---|
| `SieveZone::toVar()` | `upic::sieveZoneToVar (const SieveZone&)` |
| `SieveZone::fromVar (const juce::var&)` | `upic::sieveZoneFromVar (const juce::var&)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `z.` the free function needs and the
whitespace: 13 lines for the writer, 21 for the reader. The property names
(id, t0, t1, f0, f1, m, r), their order, the optional keys a default zone
does not write (timeGrid, stick), the order independence of the times and
the frequencies, the clamps a crafted file gets, the folding of the
remainders into the modulus and the 5000 remainder cap are the file format
itself, and they did not change by a character.

**The behaviour stayed too.** `contains`, `effectiveStickiness`, `zoneAt`,
`quantizePoint`, `sievePresets` and `simplifyArcPoints` are the zone's
behaviour, not its file format, so they stayed in `Sieve.h`.

**The suite came first.** `Source/SelfTests/SelfTestSieveCodec.cpp` (65 checks) was
written against the codec where it was, and it passes unchanged after the
move. It reaches the codec through one door (the `encode` / `decode` helpers
at the top of the file), so the move touched the suite in one place and the
checks themselves did not change.

What the suite pins, and what is worth knowing:

- **The file's default frequencies are the whole range, not 20 Hz.** A zone
  with no `f0` and no `f1` comes back spanning 0.01 Hz to 22050 Hz. A
  *fresh* zone is a point at 20 Hz. The two defaults are not the same: the
  file's default is the safe one (a zone that covers everything), the
  data's is the useful one (a zone you can see).
- **A zone with no remainders allows nothing.** The data's default is the
  C's (`{0}`); the file's default is an empty list. An empty remainder list
  is not the chromatic set - it is no set at all.
- **The times and the frequencies are written in order.** A zone drawn
  "backwards" is written forwards, and the containment test is
  order-independent anyway - so the file never carries a zone that reads
  the wrong way round.
- **The remainders are folded into the modulus, and the modulus is clamped
  first.** A zone whose file says `m: 1` comes back with `m: 2`, and its
  remainder 5 comes back as 1. A negative remainder wraps (a `-1` in a
  12-tone sieve is the 11), a fractional one is cut to a whole one, and the
  order and the duplicates are kept - the file's list is the zone's list.
- **A stick of zero is a stick.** It is written, because it means "this zone
  does not stick" - not "follow the global". A negative stick is not
  written, and it means "follow the global"; that is how a zone written
  before the per-zone stick (v1.33.2) keeps behaving the way it did.
- **The codec does not touch the id.** A zero, a negative and a huge id
  all survive the codec. The *page's* loader is what makes a piece's ids
  unique (`uniquifyIds` in `Source/Ids.h`) - the zone's codec is not where
  that happens.

The clamps, for the record: the time 0..3600 s (the page's length), the
frequency 0.01..22050 Hz (the app's range), the modulus 2..120, the time
grid 0..64 divisions per second, the stickiness 0..1, and the remainders
at most 5000. A value that is not a number falls to the lower bound - and
a stickiness that is not a number means "follow the global", because a NaN
is not "greater than or equal to zero".

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Piece.h`, `Performance.h`, `FreqSpace.h`), and
the domain's data still holds JUCE values (the `juce::String name` and the
`juce::Colour` of the groups, the envelopes, the waves and the channels) -
that is the deferred type migration; and there is no headless domain target
yet - the suites run inside the app's selftest binary, which is a JUCE
application (the review's R089). See
[`sieve-codec-edge.md`](sieve-codec-edge.md).

Gate: app selftest 2,611/2,611, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.12 record (2026-11-27)

The performance sequence's data and the performance sequence's file format
are separate now - the tenth codec edge, after the arc's (R2.2), the page's
(R2.4), the arc group's (R2.5), the envelope's (R2.6), the wave's (R2.7),
the channel's (R2.8), the sample slot's (R2.9), the tuning's (R2.10) and
the sieve zone's (R2.11).

| Measure | Before | After |
|---|---|---|
| the performance sequence | `Source/Performance.h`, 153 lines: the data, the behaviour and the file format | `Source/Performance.h`, 111 lines: the data and the behaviour |
| the performance sequence's codec | two members of the class | `Source/PerformanceCodec.h`, 82 lines: `performanceSequenceToVar` and `performanceSequenceFromVar` |
| the performance sequence's own suite | - | `Source/SelfTests/SelfTestPerformanceCodec.cpp`, 48 checks |
| the gate's JUCE-free groups | 5 | 5 (the sequence is not one of them - its value types are deferred, §2) |

The two members became two free functions:

| before | after |
|---|---|
| `PerformanceSequence::toVar()` | `upic::performanceSequenceToVar (const PerformanceSequence&)` |
| `PerformanceSequence::fromVar (const juce::var&, int)` | `upic::performanceSequenceFromVar (const juce::var&, int fallbackId)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `s.` the free function needs and the
whitespace: 15 lines for the writer, 23 for the reader. The property names
(id, name, points), their order, the optional key a looping sequence does
not write (loop), the point's own three keys (t, page, pos), the clamps a
crafted file gets, the cut of the name and the sort of the points are the
file format itself, and they did not change by a character.

**The value types stay.** The sequence holds `juce::String name`. The plan
defers replacing the domain's value types (§2), so `Source/Performance.h`
still asks for the JUCE header and the performance sequence is not one of
the gate's JUCE-free groups. The gate's groups are the same five as before
this phase.

**The behaviour stayed too.** `lengthSec`, `sequencePositionAt`,
`sequenceLoopTime` and `modulationFactor` are the sequence's behaviour, not
its file format, so they stayed in `Performance.h`.

**The header now stands on its own.** `Performance.h` uses
`kMaxPageSeconds` but used to ask for `UpicConstants.h` only through the
include order of the files that happened to include it first. It now asks
for it itself - a fix the phase's suite found.

**The suite came first.** `Source/SelfTests/SelfTestPerformanceCodec.cpp` (48 checks)
was written against the codec where it was, and it passes unchanged after
the move. It reaches the codec through one door (the `encode` / `decode`
helpers at the top of the file) and reads the name through one more helper,
so the move touched the suite in one place and the checks themselves did
not change.

What the suite pins, and what is worth knowing:

- **The name is cut to 64 characters**, and an empty name becomes
  `"Sequence"`. The sample slot's and the tuning's names are not cut at all;
  this one is.
- **The id is clamped to 1..1000000.** An explicit `id: 0` becomes **1** and
  does *not* take the fallback - the fallback applies only when `id` is
  absent. (The reader's `if (s.id <= 0)` line is unreachable, because the
  clamp's lower bound is already 1; it was kept as it is.)
- **The loop flag is written only when the sequence does not loop.** A
  looping sequence carries no flag at all - the flag's absence *is* "it
  loops".
- **The points come back in time order.** The file's order is not kept: the
  points are sorted by their time (with `std::sort`, so points that share a
  time may swap places).
- **The point's time and the point's position have different caps, both
  3600 s.** The time is capped by `kMaxSequenceSeconds` (an hour of
  performance) and the position by `kMaxPageSeconds` (the length of a
  page). They happen to be the same number today, and they are two different
  limits.
- **A point with nothing in it is at the start of the first page**, and a
  point whose time or position is not a number is there too (a NaN falls to
  the lower bound).

The clamps, for the record: the time 0..3600 s, the position 0..3600 s, the
page 0..99 (`kMaxPages - 1`), and the points at most 20000
(`kMaxSequencePoints` - an eleven-minute gesture at the 30 Hz recorder).

What is still open: the other domain headers still carry their own
`toVar` / `fromVar` members (`Piece.h`, `FreqSpace.h`), and the domain's
data still holds JUCE values (the `juce::String name` and the `juce::Colour`
of the groups, the envelopes, the waves and the channels) - that is the
deferred type migration; and there is no headless domain target yet - the
suites run inside the app's selftest binary, which is a JUCE application
(the review's R089). See
[`performance-codec-edge.md`](performance-codec-edge.md).

Gate: app selftest 2,659/2,659, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R2.13 record (2026-11-27)

The frequency space definition's data and the frequency space definition's
file format are separate now - the eleventh codec edge, and the last of
them: after the arc's (R2.2), the page's (R2.4), the arc group's (R2.5),
the envelope's (R2.6), the wave's (R2.7), the channel's (R2.8), the sample
slot's (R2.9), the tuning's (R2.10), the sieve zone's (R2.11) and the
performance sequence's (R2.12).

| Measure | Before | After |
|---|---|---|
| the frequency space definition | `Source/FreqSpace.h`: the data, the behaviour and the file format | `Source/FreqSpace.h`: the data and the behaviour |
| the definition's codec | three members of the class | `Source/FreqSpaceCodec.h`: `freqSpacePointsToVar`, `freqSpaceDefToVar` and `freqSpaceDefFromVar` |
| the definition's own suite | - | `Source/SelfTests/SelfTestFreqSpaceCodec.cpp`, 47 checks |
| the gate's JUCE-free groups | 5 | 5 |

The three members became three free functions:

| before | after |
|---|---|
| `FreqSpaceDef::pointsToVar (const std::vector<TablePoint>&)` | `upic::freqSpacePointsToVar (const std::vector<TablePoint>&)` |
| `FreqSpaceDef::toVar (int index) const` | `upic::freqSpaceDefToVar (const FreqSpaceDef&, int index)` |
| `FreqSpaceDef::fromVar (const juce::var&)` | `upic::freqSpaceDefFromVar (const juce::var&)` |

The bodies are the old members, body for body - the comparison is
mechanical, line for line, modulo the `d.` the free function needs and the
whitespace: 9 lines for the points, 9 for the writer, 31 for the reader.
The property names, their order, the optional keys a default definition
does not write, the Hz the points carry, the clamps a crafted file gets, the
rules a table has to follow and the fact that the space index is written but
not read are the file format itself, and they did not change by a character.

**The points helper came along.** `pointsToVar` is how the table's points
are written - it is the format, and the writer's only use of it was the
table.

**The behaviour stayed too.** `isDefault` and `log2At` are the definition's
behaviour, not its file format, so they stayed in `FreqSpace.h`.

**The suite came first.** `Source/SelfTests/SelfTestFreqSpaceCodec.cpp` (47 checks)
was written against the codec where it was, and it passes unchanged after
the move. It reaches the codec through one door (the `encode` / `decode`
helpers at the top of the file), so the move touched the suite in one place
and the checks themselves did not change.

What the suite pins, and what is worth knowing:

- **The file carries the table's frequency in Hz, not in log2.** The data
  holds `log2Hz`; the writer converts back with `exp2` and the reader
  converts forward with `log2`. The file is therefore in the same units a
  person reads - and it is a *float* on the way in, so a pitch comes back
  to within a hundredth of a Hz, not exactly.
- **A table of fewer than two points is dropped whole.** The editable flag
  is turned off *and* the points are cleared: one point is not a curve, and
  a constant pitch is not what the composer asked for.
- **A table on a space that is not editable is dropped too** - the points
  are cleared whatever they are. The editable flag is what decides whether
  the table means anything.
- **The `editable` flag is always written**, even when it is false. Every
  other flag is written only when it carries something; the editable flag
  is the one key that is always there.
- **The space index is written but never read.** The definition's reader
  ignores the `space` key: the *page's* codec is what puts a table in the
  right slot (and what clamps the index to the four spaces).
- **A point with nothing in it is at `x = 0` at 440 Hz.** The `x` default is
  zero and the `hz` default is middle A.

The clamps, for the record: the preset 0..6 (the seven presets), the
divisions 0..99 (`kMaxStepDivisions`), the point's `x` 0..1, the point's
frequency 0.01..22050 Hz (the app's range), and the points at most 16384
(`kMaxTablePoints`). A value that is not a number falls to the lower bound.

**The end of the sweep.** This is the last of the domain headers that
carried a file format: a sweep of `Source/` for `toVar` and `fromVar` now
finds only two comments in the codec headers. The whole piece format lives
at the edge.

What is still open: the domain's data still holds JUCE values (the
`juce::String name` and the `juce::Colour` of the groups, the envelopes,
the waves and the channels, the `juce::String name` of the sample slots,
the sequences and the tunings) - that is the deferred type migration; the
file readers are still in the domain (the Scala importer in
`Source/Tuning.h` and the sample's `loadSampleFile`); and there is no
headless domain target yet - the suites run inside the app's selftest
binary, which is a JUCE application (the review's R089). See
[`freqspace-codec-edge.md`](freqspace-codec-edge.md).

Gate: app selftest 2,706/2,706, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R3.1 record (2026-11-27)

R3 begins. The document's own state - the revision, the epoch and the
unsaved flag - has one owner now: the document session.

| Measure | Before | After |
|---|---|---|
| the document's state | three members of `MainComponent` | `Source/DocumentSession.h`: the session owns them |
| the model's own counter | `MainComponent::modelRevision` | `DocumentSession::revision()` |
| the audio thread's signal | `MainComponent::modelEpoch` | `DocumentSession::epoch()` |
| the unsaved flag | `MainComponent::pieceDirty` | `DocumentSession::isDirty()` |
| the session's own suite | - | `Source/SelfTests/SelfTestDocumentSession.cpp`, 30 checks |
| the gate's JUCE-free groups | 5 | 5 |

The state moved:

| before | after |
|---|---|
| `MainComponent::modelEpoch` (`std::atomic<int>`) | `DocumentSession::epoch()` |
| `MainComponent::modelRevision` (`std::atomic<uint64_t>`) | `DocumentSession::revision()` |
| `MainComponent::pieceDirty` (`std::atomic<bool>`) | `DocumentSession::isDirty()` |
| `markModelChanged (bool affectsPiece)` | the same method, over `markChanged (bool affectsPiece)` |
| `pieceHasUnsavedChanges()` | the same method, over `isDirty()` |
| `markPieceSaved()` | the same method, over `markSaved()` |

The ten read sites now ask the session: the status timer, the snapshot
publisher, the audio thread, the recovery snapshot, the saver (twice),
"make unique" (twice) and the undo transaction (twice).

**The revision and the epoch stay two counters.** They move together - one
model change moves both - but they answer different questions for
different threads. The revision is the document's own counter (the status
timer publishes a snapshot only when it moved, the recovery snapshot
notices a change, the saver notices that the disk is already older than
the screen, "make unique" notices that its own work changed something, and
the undo transaction notices that a gesture changed something at all). The
epoch is the audio thread's "the model moved" signal: the audio thread
asks "did it move since I looked?", and it must not have to know about the
revision's other users.

**The suite came first.** `Source/SelfTests/SelfTestDocumentSession.cpp` (30 checks)
was written against the counters where they were, and it passes unchanged
after the move. It reads the document's state through one door (the
`state` helper), so the move touched the suite in one place and the checks
themselves did not change. The components in the suite are made in plugin
mode: the document's state does not depend on the window, and the plugin
mode does not open an audio device.

What the suite pins, and what is worth knowing:

- **A change that does not affect the piece still moves the counters.**
  The loop toggle is not part of the piece, so it does not make the app
  ask to save - but the model did move, so the revision and the epoch move
  with it. It is also still a change for the undo rule: a gesture whose
  only change was the loop toggle is an undo step.
- **Saving moves neither counter.** It clears the unsaved flag and nothing
  else: the piece on the disk now matches the piece on the screen, but the
  model did not change.
- **An undo and a redo are model changes.** They advance the revision and
  the epoch, and they leave the piece unsaved - the piece on the screen is
  not what is on the disk any more.
- **The epoch and the revision count the same changes.** The suite pins
  that their difference stays what it was.

**The class needs no JUCE.** Three counters: `<atomic>` and `<cstdint>`.
That will not last - the undo history comes behind the session, and it
holds pieces (which hold JUCE values) and labels (which are strings) - and
the session will be an application-level class then.

**The piece's data has not moved.** The component still holds the
waveforms, the envelopes, the pages, the arcs, the channels, the sample
slots, the tuning and the sieve as its own members. The session owns the
document's *state*, not its *data*; moving the data is a much bigger job,
and it comes later in R3.

What is still open: the undo history (the review's R007) and the
selection (R006) are still the component's own, and the model still
changes through `markModelChanged()` at the end of a hundred call sites
rather than through a command that says what it did (R008) - one command
= one labelled transaction = one revision is R3's exit criterion, and it
is not reached yet. See
[`document-session.md`](document-session.md).

Gate: app selftest 2,736/2,736, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R3.2 record (2026-11-27)

The document's history has one owner now: the document session. The
review's R007 ("the undo history lives outside the document session") is
answered.

| Measure | Before | After |
|---|---|---|
| the history's owner | `MainComponent` | `Source/DocumentSession.h`: the session owns the steps |
| the steps | `MainComponent::undoStack`, `redoStack` (`std::vector<UndoEntry>`) | `DocumentSession::undoStack_`, `redoStack_` (`std::vector<Entry>`) |
| one step | `MainComponent::UndoEntry` | `DocumentSession::Entry` |
| the open transaction | `pendingEdit`, `pendingRevision`, `pendingLabel` | `pendingEdit_`, `pendingRevision_`, `pendingLabel_` |
| the memory the steps take | `undoBytes`, `redoBytes` | `undoBytes_`, `redoBytes_` |
| the bounds | `kMaxUndoSteps`, `kMaxUndoBytes` | `DocumentSession::Limits` (50 steps, 64 MB) |
| the size of a snapshot | `estimateModelBytes()` in `MainComponentJobs.cpp` | `DocumentSession::estimateModelBytes()` |
| the history's own suite | - | `Source/SelfTests/SelfTestUndoHistory.cpp`, 59 checks |
| the gate's JUCE-free groups | 5 | 5 |

The state moved:

| before | after |
|---|---|
| `MainComponent::UndoEntry` | `DocumentSession::Entry` |
| `MainComponent::undoStack`, `redoStack` | `DocumentSession::undoStack_`, `redoStack_` |
| `MainComponent::undoBytes`, `redoBytes` | `DocumentSession::undoBytes_`, `redoBytes_` |
| `MainComponent::pendingEdit` | `DocumentSession::pendingEdit_` |
| `MainComponent::pendingRevision` | `DocumentSession::pendingRevision_` |
| `MainComponent::pendingLabel` | `DocumentSession::pendingLabel_` |
| `MainComponent::kMaxUndoSteps`, `kMaxUndoBytes` | `DocumentSession::Limits::steps`, `Limits::bytes` |
| `estimateModelBytes()` (a free function) | `DocumentSession::estimateModelBytes()` |
| `canUndo()`, `canRedo()`, `undoDepth()`, `redoDepth()` | the same methods, one-liners over the session |
| `undoLabel()`, `redoLabel()` | the same methods, over the session |

**The suite came first.** `Source/SelfTests/SelfTestUndoHistory.cpp` (59 checks) was
written against the history where it was, and it passes unchanged after the
move. It reads the history through the component's own doors (canUndo,
undoLabel, undoDepth, ...), so the move touched the suite in one place and
the checks themselves did not change.

What the suite pins, and what is worth knowing:

- **A fresh app already has the demo page.** Five arcs, not none: the suite
  had to learn that before it could count the arcs.
- **The loader puts the selection on the first item of the bank it loads.**
  The undo's own restore puts the selection back when the material is still
  there, and falls back to the first wave when it is gone.
- **An undo with nothing to undo leaves an open gesture open.** The gesture's
  step is pushed when the gesture ends, not before - so an undo that has
  nothing to undo does not close a slider drag behind the user's back.
- **An undo closes an open gesture and undoes its step.** The gesture's step
  is closed and undone like any other.
- **A new edit after an undo clears the redo stack.** A new branch.
- **Both bounds evict the oldest first.** 50 steps, and 64 MB of snapshots;
  a step that does not fit the memory bound at all is not kept.
- **The failed restore loses the entry.** The step is popped before the
  restore, so a piece that cannot be put back is gone from the stack. That
  is the existing behaviour and it is kept as it is; it is not reachable
  through the public API (the loader only refuses a piece that is not a
  piece, and a snapshot is always one).

**The shell keeps its half.** The gain slider's flag, the selection, the
transport and the messages stay with the component: they are the shell's
work, not the document's. The component installs the session's two doors in
its constructor - `capturePieceModel()` and `restorePieceModel()` - and the
restore goes through the normal loader, so an undone piece gets the same
checks and the same limits as a loaded one. The undo's failure path moved to
the caller: the session says "failed", the component says "The undo could
not be applied".

**The mechanical check.** The bodies moved line for line, after the renames
the move needs: `estimateModelBytes` (15 lines), `beginEdit` (7), `endEdit`
(22), `undoLabel` (3), `redoLabel` (3), the undo's stacks (14), the redo's
stacks (14), the undo's selection (6) and restore (4), the redo's selection
(6) and restore (4), the loader call and the four messages. All identical.

**The class needs JUCE now.** The labels are strings and the snapshots are
pieces, so the session asks for `<JuceHeader.h>` and `Piece.h`. It stays
out of the boundary check's JUCE-free groups - as it already did, and for
the reason the note gives.

What is still open: the selection (the review's R006) is still the
component's own, and the model still changes through `markModelChanged()`
at the end of a hundred call sites rather than through a command that says
what it did (R008) - one command = one labelled transaction = one revision
is R3's exit criterion, and it is not reached yet. See
[`document-session.md`](document-session.md).

Gate: app selftest 2,795/2,795, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R3.3 record (2026-11-27)

The document's selection has one owner now: the document session. The
review's R006 ("Extract SelectionModel") is answered.

| Measure | Before | After |
|---|---|---|
| the selection's owner | `MainComponent` | `Source/SelectionModel.h`, owned by `DocumentSession` |
| the door | - | `DocumentSession::selection()` |
| the selected wavetable | `MainComponent::selWave` | `SelectionModel::wave` |
| the selected envelope | `MainComponent::selEnv` | `SelectionModel::envelope` |
| the selected sample slot | `MainComponent::selSlot` | `SelectionModel::sampleSlot` |
| the selected amplitude table | `MainComponent::selAmpTableId` | `SelectionModel::ampTable` |
| the selected performance sequence | `MainComponent::selSeqId` | `SelectionModel::sequence` |
| the selected group | `MainComponent::selGroupId` | `SelectionModel::group` |
| the selected mixer channel | `MainComponent::selChannelId` | `SelectionModel::channel` |
| the selected arc | `MainComponent::selectedArcId` | `SelectionModel::arc` |
| the panel's mirror of the canvas selection | `MainComponent::lastArcSelection` | `SelectionModel::arcSelection` |
| the selection's own suite | - | `Source/SelfTests/SelfTestSelection.cpp`, 27 checks |
| the gate's JUCE-free groups | 5 | 5 |

The nine members were scattered over three hundred lines of the component's
header - the channel's selection sat between the channels and the next
channel id, the amplitude table's between the editor and its button, the
arc's beside the arc-list panel. They are one class now, and the session
owns it beside the revision, the epoch, the unsaved flag and the history.
Every use asks the session: `document.selection().wave` and its eight
siblings. 220 uses, and the mechanical check counts all 220.

**The suite came first.** `Source/SelfTests/SelfTestSelection.cpp` (27 checks) was
written against the selection where it was, and it passes unchanged after
the move. It reads the selection through the component's own doors (the
`selected*ForTest` accessors), so the move touched the suite in one place
and the checks themselves did not change.

What the suite pins, and what is worth knowing:

- **A fresh document selects the first wavetable and the first envelope,
  and the first sample slot** - and no amplitude table, no sequence, no
  group, no mixer channel and no arc.
- **A load follows the piece it loads**: the first wavetable, the first
  envelope, the first sample slot, the first mixer channel and the first
  performance sequence.
- **A load does not touch the amplitude table and the group selection.**
  The loader leaves them alone - the two are not part of the piece's own
  banks in the same way.
- **Deleting the selected item moves the selection.** The delete acts on
  the selected wavetable (or envelope), and the replacement takes its place
  in the selection.
- **Two documents keep their own selection.**
- **A load leaves no arc selected.** The canvas's own selection is the
  editor's; the model carries the mirror the panel follows.

**The defaults did not move.** The first wavetable, the first envelope and
the first sample slot (0), and -1 for the amplitude table, the sequence,
the group, the mixer channel and the arc.

**The mechanical check.** The text moved line for line, after the renames
the move needs: the eight component `.cpp` files are identical (8,669
lines), `MainComponent.h` is identical apart from the nine removed
declarations (1,986 lines), and the 220 uses all ask the session.

**The class needs no JUCE.** The selection is ids and a vector of ids: it
asks for `<vector>` and nothing else. It is not in the boundary check's
JUCE-free groups either - it is the application layer's own, like the
session that owns it.

What is still open: the model still changes through `markModelChanged()`
at the end of a hundred call sites rather than through a command that says
what it did (R008) - one command = one labelled transaction = one revision
is R3's exit criterion, and it is not reached yet. See
[`document-session.md`](document-session.md).

Gate: app selftest 2,822/2,822, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS.

### R3.4 record (2026-11-27)

The document's changes go through one owner now: the command dispatcher.
The review's R008 ("Introduce CommandDispatcher") is answered - the
mechanism is there; the call sites become commands in R3.5.

The characterization commit is `9b4e6f7`, the move `ab32a05`.

| Measure | Before | After |
|---|---|---|
| the open transaction | `DocumentSession::pendingEdit_`, `pendingLabel_`, `pendingRevision_` | `Source/CommandDispatcher.h`, owned by `DocumentSession` |
| the transaction's doors | `DocumentSession::beginEdit()` / `endEdit()` / `hasOpenEdit()` | `CommandDispatcher::beginCommand()` / `endCommand()` / `isCommandOpen()` |
| the change report | `DocumentSession::markChanged()` | `CommandDispatcher::reportChange()` (the session's `reportChange()`) |
| "did anything change?" | compare the revision at the end (`pendingRevision_`) | the dispatcher's `changed_` flag, set by the change report |
| the undo step | made by the session at `endEdit()` | still made by the session, asked by the dispatcher's commit door |
| the epoch | moves once per change | moves once per change; the five readers ask it |
| the revision | moves once per change | moves once per command |
| the session's own suite | 30 checks | 30 checks |
| the history's own suite | 59 checks | 59 checks |
| the selection's own suite | 27 checks | 27 checks |
| the command's own suite | - | `Source/SelfTests/SelfTestCommands.cpp`, 29 checks |

**What the dispatcher owns.** The label, the snapshot of the state from
before the change, the flag that says whether the command changed anything,
and the rule that says what a change means. The session installs four
doors: the capture (the piece from before the command), the commit (the
undo step), the model-moved half of the change report (the epoch and the
unsaved flag) and the document-changed half (the revision). The history's
own bookkeeping - the steps, the redo stack, the two bounds - stays with
the session, in `commitStep()`.

**The semantics.** One command = one labelled undo transaction = one
revision:

- a change inside a command moves the **epoch** at once and the
  **revision** when the command ends - however many changes it has;
- a change outside a command is a change of its own: no transaction to
  put it in, so the epoch and the revision move straight away;
- a command that changes nothing is not an undo step and moves no
  counter;
- a command that is still open when the next one begins is closed first.

**The suite came first.** `Source/SelfTests/SelfTestCommands.cpp` (29 checks) was
written against the old session and passes after the move with exactly one
expectation changed: a command with two changes advanced the revision by
two and advances it by one now. That is the wave's exit criterion, and the
plan said so before the move (§6.21). Two checks were added: the epoch
follows the change inside the command, and the revision waits for the
command to end.

What the suite pins:

- **A change outside a command** moves the revision and the epoch by one,
  marks the piece unsaved, and leaves no undo step.
- **A change that is not part of the piece** (the loop toggle) moves the
  counters but not the unsaved flag.
- **One command** is one undo step with its label.
- **Two changes in one command** are one step, epoch +2, revision +1.
- **A command that changes nothing** is no step and moves no counter.
- **Two commands** are two steps.
- **An unclosed command** is closed by the next one.
- **Two documents** are independent.
- **An undo** is a change that leaves the piece unsaved.

**What changes for the readers.** The five places that asked "did the
model move?" ask the epoch now - the status timer (`MainComponent.cpp`),
the snapshot publisher (`MainComponentAudio.cpp`), the saver
(`MainComponentPiece.cpp`), the recovery snapshot
(`MainComponentRecovery.cpp`) and "make unique"
(`MainComponentModel.cpp`). The epoch moves with every change; the
revision moves once per command. With the revision as the trigger, a
drag's snapshot would be published only on mouse-up - the audio would
follow the gesture at its end, not while it is drawn - and the saver
would miss a change still inside a command, losing the "the disk is older
than the screen" warning.

**The revision has no production reader now.** Only the snapshot field and
the test accessor. This is deliberate: the revision is the document's own
counter (one command, one revision), not the signal the audio, the saver or
the recovery follow. R3.5 will turn the call sites into the commands that
move it.

**The mechanical check.** The move changed the owner of the change report
and nothing else: 120 source files identical, the history's bookkeeping
identical (12 lines) after the renames the move needs, the session's old
transaction doors gone, the five readers asking the epoch, the 109 mentions of
`markModelChanged` in the `.cpp` files untouched, and the production code
not calling the test-only door `commandOpenForTest()`.

**The class needs JUCE.** The label is a string and the snapshot it holds
is a piece, so the dispatcher asks for `<JuceHeader.h>` and `Piece.h`. It
is the application layer's own, like the session that owns it, and it is
not in the boundary check's JUCE-free groups; the check still counts 51
source files, because a header does not add one.

What is still open: the model still changes through `markModelChanged()`
at the end of about eighty call sites, and each of them is a change of its
own, not a command with a label. The mechanism is there - the dispatcher
is the only way into the document - but the call sites are not commands
yet. That is **R3.5**, and it is where one command = one labelled
transaction = one revision is reached.

Gate: app selftest 2,853/2,853, the session's own suite 30/30, the
history's own suite 59/59, the selection's own suite 27/27 and the
command's own suite 29/29, golden render `0x6d7571bdd80e3cd9` unchanged,
legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22,
pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations (51
source files).

### R3.5 record (2026-11-27)

The edits are commands now, and the wave's exit criterion is reached: one
model command = one labelled undo transaction, and the revision advances
per command.

The characterization commit is `9142a17`, the move `0432be3`.

| Measure | Before | After |
|---|---|---|
| the edits that changed the piece | 20 raw changes | 20 commands, one label each |
| the shell's helper | - | `MainComponent::runEdit (label, fn)` |
| a gesture | one raw change per tick | one command, from the drag's start to its end |
| the revision | once per mark | once per command |
| an undo step | none for these edits | one per edit |
| the edits' own suite | - | `Source/SelfTests/SelfTestModelCommands.cpp`, 140 checks |
| the source files | 52 | 53 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestModelCommands.cpp` was written
against the old code: 68 checks, and every edit they drove changed the
document (the revision and the epoch move by one), marked the piece
unsaved and left no undo step. The move turned that last expectation
around - each edit is now one step under its label - and the suite grew
by 72 checks: the eight edits that had no driving door (the three doors
added with the move, and the five that could be driven through the named
controls).

**What the helper is.** One method in the shell:

```cpp
void MainComponent::runEdit (const juce::String& label,
                             const std::function<void()>& fn);
```

If a command is already open it just runs `fn`; otherwise it opens the
command with the label, runs `fn` and closes it. So a one-shot edit is
one command, and a gesture - which opens the command at its drag start
and closes it at its drag end - is one command too, with the value
changes in between joining it. The knobs use the slider's own
`onDragStart` / `onDragEnd`; the workspace's divider grows two callbacks
for the drag's edges (`PageWorkspace.h`).

This is the "standalone" pattern the channel gain already used, with the
`modLevelsEditing` flag replaced by the dispatcher's own "is a command
open?" answer.

**The twenty edits and their labels.**

| edit | site | label |
|---|---|---|
| the page sequencer | `seqBtn` | Sequence the pages |
| the workspace split | `WorkspaceSplitter` | Resize the workspace |
| the live pitch | `livePitchBox` | Live pitch |
| the live reverse | `liveRevBtn` | Live reverse |
| the wave use | `modUseBox` | Wave use |
| the modulation rate | `modRateSlider` | Modulation rate |
| the modulation depth | `modDepthSlider` | Modulation depth |
| the stepped pitch | `stepBtn` | Step the pitch |
| the step divisions | `stepDivSlider` | Step divisions |
| the page's spaces | `spaceDefBox[]` | Frequency space |
| the arc's space | `spaceBox` | Arc frequency space |
| the page's ambitus | `ambitusBox` | Page ambitus |
| the page's acceleration | `warpSlider` | Page acceleration |
| the arc list's reverse | `ArcListPanel::onReverseToggled` | Arc reverse |
| the arc list's mode | `ArcListPanel::onModeChosen` | Arc pitch mode |
| the sample's reverse | `revBtn` | Reverse the material |
| the sample's level | `levelSlider` | Slot level |
| the sample's pitch | `samplePitchBox` | Sample pitch |
| the tuning | `applyTuning()` | Tuning |
| the capture | `finalizeCapture()` | Capture the material |

**The behaviour change.** These edits are undoable now, and the
document's revision advances once per edit instead of once per mark.
That is the point of the phase: before it, a user who moved the page's
ambitus or the slot's level could not undo it, and the undo menu's
labels said nothing about them.

The live reverse is the one edit with two changes in one callback (the
arcs' direction and the re-anchor of the live voices): it is one step,
the epoch +2 and the revision +1.

**What stays raw, and why.** Six sites, and the plan names them before
the move:

- the **loop toggle** (`markModelChanged (false)`) - a change that does
  not affect the piece, so it is not a command and does not make the app
  ask to save;
- the **page box** - a page switch is navigation, not an edit;
- a **load** (`loadFromVar`), an **undo or redo restore**
  (`restorePieceModel`) and a **recovery** (`offerRecovery`) - these
  replace the document, so they are not edits and they are not
  undoable;
- the **test door** that installs a sample slot (`setSampleSlotForTest`)
  - the suite's own way in, not the user's.

The workspace's open and close change the piece's layout but do not mark
the model today, and this phase does not add a mark.

**The mechanical check.** Every `markModelChanged` in the shell is
inside a command now, except the six named above: the twenty callbacks
are each inside a `runEdit` or between a drag's begin and end, the
production code does not call a test-only door, and the diff outside the
converted callbacks is empty.

**The revision still has no production reader.** The epoch is the signal
the audio, the saver and the recovery follow; the revision is the
document's own counter (one command, one revision), and the suite reads
it. That is deliberate and unchanged by this phase.

**The capture is the one edit the suite cannot drive** - it needs live
audio - and the plan says so rather than pretending the suite covers it.

Gate: app selftest 2,993/2,993, the edits' own suite 140/140, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (53 source files).

### R4.1 record (2026-11-27)

The document's file format is an edge now, and the shell keeps only the
commit.

The characterization commit is `479d99b`, the move `6691a55`.

| Measure | Before | After |
|---|---|---|
| the document's read side | 345 lines in `MainComponentPiece.cpp` | 433 lines in `Source/PieceCodec.h` |
| `MainComponent::loadFromVar()` | 532 lines (decode + commit) | 14 lines: decode, hand over, commit |
| the shell's commit | the tail of `loadFromVar()` | `MainComponent::commitPieceModel (m, diag)` |
| `Source/Piece.h` | the data **and** the file format | the data only (75 lines) |
| the load's diagnostics | a `bool` and two local strings | `upic::PieceDiagnostics` (the two messages and the counts) |
| the codec's own suite | - | `Source/SelfTests/SelfTestPieceCodec.cpp`, 82 checks |
| the source files | 53 | 54 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestPieceCodec.cpp` was written
against the old code and drove the loader through `MainComponent`: 82
checks that pin what the loader refuses, what it repairs, what it drops,
what it tells the user and what the document looks like afterwards. The
move turned the door from the component to the codec, and the checks
themselves did not change - the suite now reaches the document's format
without a window, a component tree or an audio device.

**The codec.** `Source/PieceCodec.h` holds the piece's format, the same
place every other format in the app lives (`PageCodec.h`, `ArcCodec.h`
and their neighbours):

```cpp
namespace upic
{
    struct PieceDiagnostics
    {
        bool ok = false;
        juce::String notLoaded;   // "This piece is bigger than the app supports - not loaded: ..."
        juce::String adjusted;    // "This piece was adjusted: ..."
        int renamedIds = 0;
        int fixedRefs = 0;
        int droppedItems = 0;
        int droppedFrames = 0;
    };

    bool pieceFromVar (const juce::var& v, PieceModel& out, PieceDiagnostics& diag);
    juce::var pieceToVar (const PieceModel& m, bool includeSampleAudio);
}
```

`pieceFromVar()` decodes, migrates, validates and repairs the document
into a *candidate* and hands it over. It touches nothing of the running
app, and a document that is not a piece is refused with the caller's
candidate left exactly as it was - the transaction the loader already
had, now at the edge.

**The commit.** `MainComponent::commitPieceModel()` puts the candidate
in force: the swap under the model lock, the selection, the controls,
the engine, the snapshot the audio thread reads, the messages and the
unsaved flag. The diff outside the two halves is empty - the commit is
the old tail of `loadFromVar()`, with the values read from the candidate
instead of from the document.

**The diagnostics.** The review asks for structured load errors rather
than a single success flag (§32). The plan defers the type migration
(§2), so the diagnostics carry the JUCE types the edge already uses,
and the wording of the two messages does not change by a character. The
counts behind them are new: the ids that were renumbered, the references
that were put back, the items and the sample frames that did not make
it in.

**The one change.** `pieceToVar()` writes the two pitch modes only when
the piece carries one. Before, a piece that was saved without a mode
came back with a mode of zero - the session's mode was lost on the way
out and back. Now a document that carries none (an old piece) leaves
the session's mode alone, which is what the loader already did. A live
piece always carries its modes, so the golden render and the v0.29
fixture do not move.

**The mechanical check.** The production code does not call a test-only
door, the diff outside `loadFromVar()`'s two halves is empty, and the
format's output is unchanged - the golden render and the v0.29 fixture
say so.

The boundary, the diagnostics and the one change are described in
[`piece-codec-edge.md`](piece-codec-edge.md).

Gate: app selftest 3,076/3,076, the codec's own suite 82/82, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (54 source files).

### R4.2 record (2026-11-28)

The document's file adapter is an edge now, and the shell keeps the picking
and the wording.

The characterization commit is `808dd88`, the move `f2e6fe2`.

| Measure | Before | After |
|---|---|---|
| the document's file adapter | 105 lines in `MainComponentPiece.cpp`, inside the chooser's callback, the saver and the window's worker | 209 lines in `Source/DocumentRepository.h` (the reader, the writer and the failures) |
| the load's file half | inside `MainComponent::loadFile()`'s callback | `upic::readDocument (url, maxBytes)` |
| the write | twice (the window's worker and `savePieceToURL()`) | once: `upic::writeDocument (url, model, maxBytes)` |
| the "too large to save" message | written twice | written once, in the edge |
| the size in words | `humanPieceSize()` and a copy of it | `upic::humanPieceSize (bytes)` |
| the load's failures | a `bool` and two local strings | `upic::DocumentReadFailure` and `upic::DocumentReadResult` |
| the shell's load | the chooser's callback | `MainComponent::loadFromURL (url)` (80 lines: the wording and the commit) |
| the adapter's own suite | - | `Source/SelfTests/SelfTestDocumentIO.cpp`, 22 checks |
| the source files | 54 | 55 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestDocumentIO.cpp` was written
against the old code: 17 checks that pin what the adapter refuses, what it
writes, what it says and what it leaves alone. The writer was driven
through the shell's own door (`MainComponent::savePieceToFile`) and the
reader through the file layer's (`upic::readPickedFile`).

**The door.** The load's sentences - "Not a UPIC piece (the JSON is
broken) - the current piece was kept" and "This file is not a UPIC piece -
the current piece was kept" - lived in the chooser's callback, where no
test could reach them: the read had no door. The move gives it one
(`MainComponent::loadFromURLForTest`), the R3.5 precedent - the doors come
with the move - and five more checks pin the sentences and the piece that
is kept.

**The edge.** `Source/DocumentRepository.h` is the file adapter:

```cpp
enum class DocumentReadFailure
{
    none, noFile, missing, tooLarge, tooLargeText, brokenJson, unreadable
};

struct DocumentReadResult
{
    bool ok = false;
    juce::var document;
    DocumentReadFailure failure = DocumentReadFailure::none;
    juce::String error;
};

struct DocumentWriteResult
{
    bool ok = false;
    juce::String error;
    juce::int64 bytes = 0;
};

DocumentReadResult readDocument (const juce::URL& url, juce::int64 maxBytes);
DocumentWriteResult writeDocument (const juce::URL& url, const PieceModel& model,
                                   juce::int64 maxBytes);
```

The reader hands the *document* over: it does not know whether the
document is a piece. That is the codec's business (`Source/PieceCodec.h`),
and the commit is the shell's. The pipeline is the review's: read (the
edge), decode, migrate and validate (the codec), commit (the shell).

**The wording stays in the shell.** "The current piece was kept" and "Saved
X" are the app's state, not the file's, so they are the shell's. The edge
says what happened - `brokenJson`, `tooLarge`, `missing` - and the shell
words it.

**The one change.** None in the behaviour. The duplication is gone (the
"too large to save" message was written twice), and one unreachable branch
went with the move: the load's "Piece too large (max N MB)" could never be
reached, because the file layer refuses the same file first. The silent
case stays silent: a file whose text is over the cap keeps the piece and
says nothing, as it did.

**The mechanical check.** The production code does not call a test-only
door, the diff outside the adapter's two halves is empty, and the
behaviour is unchanged - the golden render and the v0.29 fixture say so.

The boundary, the failures and the two details of the old code are
described in [`document-io-edge.md`](document-io-edge.md).

Gate: app selftest 3,098/3,098, the adapter's own suite 22/22, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (55 source files).

### R4.3 record (2026-11-28)

The recovery snapshot's storage is an edge now, and the shell keeps the
service.

The characterization commit is `d9762fb`, the move `04b9619`.

| Measure | Before | After |
|---|---|---|
| the snapshot's storage | 206 lines in `MainComponentRecovery.cpp`, four static methods of the shell | 262 lines in `Source/RecoveryRepository.h` (the folder, the write, the read and the cleanup) |
| where the snapshots live | `MainComponent::recoveryDirectory()` | `upic::recoveryDirectory()` |
| the write | `MainComponent::writeRecoverySnapshot()` | `upic::writeRecoverySnapshot (dir, model, error)` |
| the read | `MainComponent::readRecoverySnapshot()` | `upic::readRecoverySnapshot (dir, pieceOut, error)` |
| the cleanup | `MainComponent::deleteRecoverySnapshot()` | `upic::deleteRecoverySnapshot (dir)` |
| the service | `maybeWriteRecoverySnapshot()` and `offerRecovery()` in the shell | unchanged - the shell's |
| the repository's own suite | - | `Source/SelfTests/SelfTestRecoveryRepository.cpp`, 21 checks |
| the source files | 55 | 56 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestRecoveryRepository.cpp` was
written against the old code, through the shell's four static methods: 21
checks that pin where the snapshots live, the shape of a snapshot, the
sidecars that are not used any more, the round trip, the cleanup and every
refusal with its words.

**The edge.** `Source/RecoveryRepository.h` is the storage:

```cpp
juce::File recoveryDirectory();

bool writeRecoverySnapshot (const juce::File& dir, const PieceModel& model,
                            juce::String& error);
bool readRecoverySnapshot (const juce::File& dir, juce::var& pieceOut,
                           juce::String& error);
void deleteRecoverySnapshot (const juce::File& dir);
```

The bodies are the shell's methods, body for body. The property names, the
8 MB piece cap, the `kMaxPieceBytes` audio cap, the hash (FNV-1a), the
sidecar names, the order of the checks and the wording of every refusal do
not change by a character.

**The service stays in the shell.** When the snapshot is written (the 30 s
interval, the epoch, the unsaved check) and how it is offered (the dialog,
the recover and the discard) are the app's behaviour, not the storage's.
The review's R065 asks for that service to be a thing of its own too; R4.3
extracts the repository (§33's storage responsibility) and leaves the
service where it can still be reached by the window.

**The mechanical check.** The production code does not call a test-only
door, the moved bodies are the shell's body for body, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`recovery-repository-edge.md`](recovery-repository-edge.md).

Gate: app selftest 3,119/3,119, the repository's own suite 21/21, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (56 source files).

### R4.4 record (2026-11-28)

The user library's storage is an edge now, and the shell keeps the service.

The characterization commit is `27b4305`, the move `ac0b707`.

| Measure | Before | After |
|---|---|---|
| the library's storage | the storage methods of `UserLibrary`, in `Source/UserLibrary.h` (813 lines) | 366 lines in `Source/LibraryRepository.h` (the folder, the write, the read, the listing, the first free id and the reveal) |
| the asset's format | the envelope and the validation inside the same class | `Source/UserLibrary.h` (534 lines): the kinds, `assetToVar` / `assetFromVar` and `payloadIsValid` |
| where the library lives | `UserLibrary::rootFolder()` | `upic::library_repository::rootFolder()` |
| the write | `UserLibrary::publish()` | `upic::library_repository::publish()` |
| the read | `UserLibrary::read (kind, file, …)` | `upic::library_repository::read (kind, file, …)` and `read (kind, fileName, …)` |
| the listing | `UserLibrary::list()` | `upic::library_repository::list()` |
| the first free id | `UserLibrary::nextLibraryId()` | `upic::library_repository::nextLibraryId()` |
| the reveal | `UserLibrary::reveal*()` | `upic::library_repository::reveal*()` |
| the service | the five publish/import/reveal triples in the shell | unchanged - the shell's |
| the repository's own suite | - | `Source/SelfTests/SelfTestLibraryRepository.cpp`, 47 checks |
| the source files | 56 | 57 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestLibraryRepository.cpp` was
written against the old code, through `UserLibrary`'s static methods: 47
checks that pin where the library lives, the four folders and the shared
table folder, the slug rules, the envelope and the atomic write, the
publish refusals, the read refusals, the listing (the skipped files and the
other table kind), the first free id, and the reveal target's guard.

**The edge.** `Source/LibraryRepository.h` is the storage:

```cpp
juce::File rootFolder();
juce::File folderFor (UserAssetKind kind);
juce::String slugFor (const juce::String& name);

bool publish (UserAssetKind kind, int id, const juce::String& name,
              juce::Colour colour, const juce::var& payload,
              juce::String& error);
bool read (UserAssetKind kind, const juce::File& file,
           UserAsset& out, juce::String& error);
bool read (UserAssetKind kind, const juce::String& fileName,
           UserAsset& out, juce::String& error);
std::vector<UserAsset> list (UserAssetKind kind, int* skipped = nullptr,
                             juce::StringArray* failures = nullptr);
int nextLibraryId (UserAssetKind kind);
bool revealTarget (UserAssetKind kind, const juce::String& fileName,
                   juce::File& target, juce::String& error);
bool reveal (UserAssetKind kind, const juce::String& fileName,
             juce::String& error);
bool revealFolder (UserAssetKind kind);
```

The bodies are the old `UserLibrary` methods, body for body. The
six-property envelope, the 4 MB asset cap, the atomic temp-and-rename
write, the `-2`…`-999` collision counter, the order of the checks and the
wording of every refusal do not change by a character.

**The codec stays.** `Source/UserLibrary.h` keeps the asset's format: the
kinds, `userAssetKindName()`, `userAssetFolderName()`, `UserAsset`, the new
envelope `UserLibrary::assetToVar()` / `assetFromVar()`, and the payload
validation with all of its refusals. The envelope's property names and
order are the old file's.

**The service stays in the shell.** The five publish/import/reveal triples
in `Source/MainComponentModel.cpp` keep the selection, the bank limits, the
undo transaction, the destination-bound frequency tables and the words. The
edge says what happened; the shell words it.

**The one asymmetry, kept.** The import's read takes the file name from the
manager's list, so the old shell built the path without a guard; the reveal
takes a typed name, so it guards. R4.4 moves the path-building into the
edge's `read (kind, fileName, …)` and keeps the asymmetry body for body. It
is recorded in the edge's header and in the architecture note.

**The mechanical check.** The production code does not call a test-only
door, the moved bodies are the old methods body for body, and the behaviour
is unchanged - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`library-repository-edge.md`](library-repository-edge.md).

Gate: app selftest 3,166/3,166, the library repository's own suite 47/47,
golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness
5 SUCCESS, boundaries 5 rules / 0 violations (57 source files).

### R5.1 record (2026-11-28)

The score canvas's render is an edge now, and the editor keeps the gesture.

The characterization commit is `bf1ad70`, the move `e7dd14c`.

| Measure | Before | After |
|---|---|---|
| the canvas's render | 380 lines in `ScoreEditor::paint()` | 372 lines in `Source/ScoreRenderer.cpp` (the frame, the grid, the zones, the arcs, the gesture, the labels, the playhead and the hints) |
| the canvas's source | `Source/ScoreEditor.cpp`, 2,477 lines / 98.3 KB | 2,136 lines / 79.8 KB (the render is out) |
| the coordinate mapping | five methods in `ScoreEditor` (`xToTime`, `timeToX`, `yToFreq`, `freqToY`, `zoneRect`) | `upic::score_render::View` (`Source/ScoreRenderer.h`); the editor's methods delegate to it |
| the render's own suite | - | `Source/SelfTests/SelfTestScoreRender.cpp`, 18 checks |
| the source files | 57 | 59 (the suite and the render) |

**The suite came first.** `Source/SelfTests/SelfTestScoreRender.cpp` was written
against the old code: 18 checks that paint the canvas off-screen into a
`juce::Image` and read single pixels - the background and the frame, the
grid on and off, the A440 and C lines, the sample layer's Ref line, the
arc's dot, the layer rule, the selected arc's brighter dot, a zone's
translucent fill, the playhead and its absence at zero, the workspace's
mark, the hints, the determinism and the untouched model.

The probes read the pixels at positions the editor's *own* public mapping
gives them (`timeToX()`, `freqToY()`), so the suite pins the agreement
between the drawing and the mapping as well as the colours.

**The edge.** `Source/ScoreRenderer.h` is the render's contract:

```cpp
namespace upic::score_render
{
    struct View   // where the plot is and how time and pitch map onto it
    {
        juce::Rectangle<float> plot;
        double durationSec, pitchLo, pitchHi;
        double timeZoom, timeOffset, freqZoom, freqOffset;

        double xToTime (float x) const;
        float timeToX (double t) const;
        double yToFreq (float y) const;
        float freqToY (double f) const;
        juce::Rectangle<float> zoneRect (const SieveZone& z) const;
    };

    struct State  // what is drawn
    {
        View view;
        const Page* page; const std::vector<Waveform>* waves;
        const Tuning* tuning; const std::vector<int>* selArcs;
        const std::vector<int>* sieveR;
        int layer; bool showGrid, showHints, sieveOn; int sieveM;
        double timeGrid, stickiness; bool recordPressure;
        bool workspaceMarked; juce::String workspaceCaption, toolName;
        bool zoneTool; double curRef; int selectedZone;
        const std::vector<StrokePoint>* strokePts;
        bool hasLineAnchor; juce::Point<float> lineAnchor, lastMouse;
        bool drawingZone; juce::Rectangle<float> zoneRubberRect;
        bool selectingMarquee; juce::Rectangle<float> marqueeRect, scrubGrip;
        bool hasPlayhead; double playhead; bool isPlaying, scrubbing;
    };

    void paint (juce::Graphics& g, const State& s);
}
```

The bodies are the editor's `paint()`, body for body. The colours, the
order of the passes and the wording of the hint lines do not change by a
character.

**The one view.** The mapping that used to live in the editor's five methods
is now the `View`, and the editor's methods delegate to it. The drawing and
the hit testing therefore share one mapping - which is what the review asks
for ("Rendering, hit testing and coordinate conversion should agree, but
they should not be implemented as one operation", §24). The review gives
the mapping a name of its own in R044 ("Introduce ScoreCoordinateMapper");
until then it lives next to the render that needs it, and R044 moves it.
(R5.2 did: the `View` is now
`upic::score_coordinates::ScoreCoordinateMapper`, in
`Source/ScoreCoordinateMapper.h`.)

**The service stays in the editor.** The gesture, the tools, the
quantisers, the commit of a stroke, the selection and the model's commands
stay in `ScoreEditor`. They need the editor's state, the model's lock and
the app's hooks; they are not the picture.

**The mechanical check.** The production code does not call a test-only
door, the moved bodies are the editor's body for body, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the editor are described in
[`score-renderer-edge.md`](score-renderer-edge.md).

Gate: app selftest 3,184/3,184, the render's own suite 18/18, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5
rules / 0 violations (59 source files).

### R5.2 record (2026-11-28)

The canvas's coordinates are a thing of their own, and the editor keeps the
view's state.

The characterization commit is `c2437c2`, the move `3b23d62`.

| Measure | Before | After |
|---|---|---|
| the coordinate mapping | `upic::score_render::View` in `Source/ScoreRenderer.h`, with the bodies in `Source/ScoreRenderer.cpp` | `upic::score_coordinates::ScoreCoordinateMapper` in `Source/ScoreCoordinateMapper.h` (100 lines, header-only) |
| the renderer's header | 125 lines, the mapping among them | 99 lines - the drawing's contract only |
| the renderer's source | 453 lines | 414 lines |
| the canvas's source | `Source/ScoreEditor.cpp`, 2,136 lines | 2,136 lines (the editor still builds the mapper) |
| the mapper's own suite | - | `Source/SelfTests/SelfTestCoordinateMapper.cpp`, 14 checks |
| the source files | 59 | 60 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestCoordinateMapper.cpp` was written
against the old code: 14 checks that reach the mapping through the editor's
own doors (`timeToX()`, `xToTime()`, `freqToY()`, `yToFreq()`,
`zoneRectForTest()`) and pin where time 0 and the page's end are on the
screen, the round trips (a time and a pitch survive the trip out and back),
the ambitus (its low end is the plot's bottom, its high end the plot's
top), the non-clamping of a pitch outside the ambitus, the clamping of a
cursor outside the page, a zone's rectangle (its times and its frequencies
are order-independent), and the zoom (it keeps the view's centre where it
was, and a time survives the round trip through it).

The tolerances are the float's precision, not the last bit: the screen
coordinates are floats, so the round trip is exact to the float's
precision.

**The edge.** `Source/ScoreCoordinateMapper.h` is the mapper's contract:

```cpp
namespace upic::score_coordinates
{
    struct ScoreCoordinateMapper
    {
        // The plot's rectangle on the screen.
        juce::Rectangle<float> plot;

        // The page's length and ambitus.
        double durationSec = 30.0;
        double pitchLo = kDefaultPitchLo;
        double pitchHi = kDefaultPitchHi;

        // The view's zoom and scroll.
        double timeZoom = 1.0, timeOffset = 0.0;
        double freqZoom = 1.0, freqOffset = 0.0;

        // The time axis: seconds <-> pixels.
        double xToTime (float x) const;
        float timeToX (double t) const;

        // The pitch axis: Hz <-> pixels (logarithmic).
        double yToFreq (float y) const;
        float freqToY (double f) const;

        // A zone's rectangle (its times and its frequencies are sorted).
        juce::Rectangle<float> zoneRect (const SieveZone& z) const;
    };
}
```

The bodies are the editor's, body for body. The clamping of a cursor
outside the page, the deliberate *non*-clamping of a pitch outside the
ambitus and the sorting of a zone's corners do not change by a character.

**The mapper is a value, and the editor builds it.** The view's *state* -
the zoom, the scroll, the plot's rectangle, the page's current length and
ambitus - is the editor's, and the editor hands it to the mapper
(`ScoreEditor::coordinateMapper()`). The mapper converts and owns nothing.
That is why the editor's public doors (`timeToX()`, `freqToY()`, …) stay:
they are the app's way in, and they now go through the mapper.

**One mapping, three users.** The render (R043) draws with it, the editor
maps the cursor and the strokes with it, and the hit tester (R045) will use
it too. The review asks for exactly this: "Rendering, hit testing and
coordinate conversion should agree, but they should not be implemented as
one operation" (§24).

**The service stays in the editor.** The gesture, the tools, the
quantisers, the commit of a stroke, the selection, the model's commands and
the wheel's view commands (the zoom, the pan, the fit) stay in
`ScoreEditor`. The view commands change the view's state and then repaint;
they belong with the editor, not with the conversion.

**The mechanical check.** The production code does not call a test-only
door, the moved bodies are the editor's body for body, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the editor are described in
[`score-coordinate-mapper-edge.md`](score-coordinate-mapper-edge.md).

Gate: app selftest 3,198/3,198, the mapper's own suite 14/14, the render's
own suite 18/18, golden render `0x6d7571bdd80e3cd9` unchanged, legacy
fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval
strictness 5 SUCCESS, boundaries 5 rules / 0 violations (60 source files).

### R5.3 record (2026-11-28)

What is under the cursor is answered by the hit tester, and the editor
keeps the gesture.

The characterization commit is `be94fc2`, the move `a563576`.

| Measure | Before | After |
|---|---|---|
| the hit testing | four private methods in `ScoreEditor` (`arcsNear`, `pickArc`, `pickZone`, `zoneHandleAt`), about 75 lines | `upic::score_hit_test::ScoreHitTester` in `Source/ScoreHitTester.h` (142 lines, header-only); the editor's methods delegate |
| the canvas's source | `Source/ScoreEditor.cpp`, 2,136 lines | 2,132 lines |
| the hit tester's own suite | - | `Source/SelfTests/SelfTestScoreHitTest.cpp`, 34 checks |
| the source files | 60 | 61 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestScoreHitTest.cpp` was written
against the old code: 34 checks that reach the hit testing through the
editor's own doors (`arcsNearForTest()`, `pickArcForTest()`,
`pickZoneForTest()`, `zoneHandleAtForTest()`) and, for the last group,
through the editor's real mouse handling - a synthesised click, the way the
app's own tests do it.

It pins:

- the arcs near a point, nearest first, and the nearest arc alone;
- the grab band: 12 pixels for the mouse (20 for a touch), inside, outside
  and given;
- an arc is hit along its line, not only at its points;
- the layer rule: an arc of another layer is not under the cursor;
- the zone under a point, the border's slack (4 pixels), the topmost zone
  first;
- the zone's handles: the four edges (1..4), the four corners (5..8) and
  none (0);
- the end-to-end click: the Select tool selects the arc under the cursor and
  clears the selection on empty space, the Zone tool selects the zone under
  the cursor.

The probes place the cursor with the editor's own mapping (`timeToX()`,
`freqToY()`), so they do not hard-code where a time or a pitch is.

**The edge.** `Source/ScoreHitTester.h` is the hit tester's contract:

```cpp
namespace upic::score_hit_test
{
    struct ScoreHitTester
    {
        score_coordinates::ScoreCoordinateMapper mapper;
        const Page* page = nullptr;
        int layer = 0;
        bool touchSeen = false;

        std::vector<int> arcsNear (juce::Point<float> pos, float maxD = -1.0f) const;
        int pickArc (juce::Point<float> pos) const;
        int pickZone (juce::Point<float> pos) const;
        int zoneHandleAt (const SieveZone& z, juce::Point<float> pos) const;
    };
}
```

The bodies are the editor's, body for body. The 12-pixel grab band (20 for a
touch), the nearest-first ordering, the layer rule, the 4-pixel slack on a
zone's border, the topmost zone first and the eight handles do not change
by a character.

**The hit tester answers; the editor acts.** The hit tester is a value: the
editor builds one for every use (`ScoreEditor::hitTester()`), handing it the
mapper, the page, the layer and the touch's grab band. The editor's
private `arcsNear()`, `pickArc()`, `pickZone()` and `zoneHandleAt()` stay
as its way in, and the gesture - the selection, the marquee, the zone's
drag, the erase, the tools - stays in the editor.

**One mapping, two answers.** The render (R043) draws with the mapper and
the hit tester (R045) asks with the same mapper, so the picture and the
grab agree about where a time and a pitch are. That is the review's
requirement: "Rendering, hit testing and coordinate conversion should
agree, but they should not be implemented as one operation" (§24).

**The mechanical check.** The production code does not call a test-only
door, the moved bodies are the editor's body for body, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the editor are described in
[`score-hit-tester-edge.md`](score-hit-tester-edge.md).

Gate: app selftest 3,232/3,232, the hit tester's own suite 34/34, the
mapper's own suite 14/14, the render's own suite 18/18, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5
rules / 0 violations (61 source files).

### R5.4 record (2026-11-28)

Each drawing mode has its own controller, and the canvas's mouse handlers
have stopped accumulating a condition per mode.

The characterization commit is `a3b3eb0`, the move `1d6ad4d`.

| Measure | Before | After |
|---|---|---|
| the mouse handlers | about 390 lines, with a branch per drawing mode (the zone, the right button, the selection, the marquee, the move, the erase, the stroke, the line) | about 110 lines: the touch handling, the plot's bounds, the two scrub targets - and then the tool |
| the drawing modes | conditions in `ScoreEditor::mouseDown()`, `mouseDrag()` and `mouseUp()` | five controllers in `Source/ScoreEditingTools.h` (the freehand stroke for Draw and SineStroke, the line, the selection and the move, the erase, the zone) |
| the interface | none | `Source/ScoreEditingTool.h`: `EditingTool` (`begin`, `update`, `end`, `cancel`) and `PointerInput` |
| the canvas's source | `Source/ScoreEditor.cpp`, 2,136 lines | 1,933 lines |
| the tools' own suite | - | `Source/SelfTests/SelfTestEditingTools.cpp`, 45 checks |
| the source files | 61 | 62 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestEditingTools.cpp` was written
against the old code: 45 checks that drive the editor with synthesised
mouse events - the way the app's own UI tests do it.

It pins:

- the freehand stroke: one arc per drag, the points sorted by time, the
  release's point part of the stroke, the points on the page, the pressure,
  the stroke temporary until the release, the current material, the layer the
  stroke was drawn in, the simplification (a straight drag is simplified to
  its two ends) and the fine mode's exemption from it, the refusal of a
  stroke that is too short (and the message), and the layer switch that
  cancels the stroke;
- the undo transaction: one labelled transaction per gesture ("Draw", "Draw
  a line", "Delete", "Move the arc", "Add a sieve zone");
- the sine stroke: one arc, and the wobble around the line (0.166 octaves in
  the suite's stroke);
- the line: one arc that runs from the drag's start to its end and is
  subdivided along it, its own label, and the refusal of a line that is too
  short (and the message);
- the erase: the arc under the cursor is deleted, and nothing on empty
  space;
- the selection: a click selects the arc under the cursor, a ctrl-click
  unselects it, a shift-click adds another, a click on empty space clears the
  selection;
- the marquee: it takes the arcs inside it;
- the move: a selected arc follows the pointer;
- the zone: a drag draws one, with the times and the pitches of the drag, and
  its own label;
- the scrub band: it moves the playhead and draws nothing, whatever the tool
  is.

**The edge.** `Source/ScoreEditingTool.h` is the interface and the pointer's
input:

```cpp
namespace upic::score_tools
{
    struct PointerInput
    {
        juce::Point<float> position;
        juce::Point<float> downPosition;
        float pressure = 1.0f;
        juce::ModifierKeys mods;
        int pointerId = 0;
        bool isTouch = false;
    };

    class EditingTool
    {
    public:
        virtual ~EditingTool() = default;
        virtual void begin  (const PointerInput&) = 0;
        virtual void update (const PointerInput&) = 0;
        virtual void end    (const PointerInput&) = 0;
        virtual void cancel () = 0;
    };
}
```

`Source/ScoreEditingTools.h` holds the five controllers. The bodies are the
editor's, body for body: the stroke's resampling, the line's anchor and its
rubber band, the selection's click rules (the ctrl-click's toggle, the
shift-click's add), the marquee's rectangle, the move's ratio, the erase's
pick and delete, the zone's draw and drag - none of them changes by a
character.

**The canvas keeps what is the canvas's.** The scrub targets (the playhead's
handle, the centre band), the multi-touch and the pinch are not tools: they
belong to the canvas, whatever tool is active. The right button is a tool's
business, because the Zone tool has its own menu and every other tool opens
the arc's.

**The tool that began the gesture finishes it.** Before, every event asked
"which tool is active?", so a tool change in the middle of a drag changed
who finished the gesture. Now the canvas remembers the tool that took the
gesture (`gestureTool`) and the drag, the release and the cancel go to it.
This is the review's model made explicit; it cannot be reached by hand (a
tool change needs a toolbar click, which needs the pointer to be released
first).

**The tools act; the canvas owns.** The tools are the canvas's own
controllers, so they act on the canvas's gesture state (the render borrows
it) and call the canvas's commands (`commitStroke()`, `commitLine()`,
`deleteSelected()`, `addZone()`). The canvas declares them friends, which
keeps the app's public API unchanged.

**The mechanical check.** The production code does not call a test-only
door, the moved bodies are the editor's body for body, and the behaviour is
unchanged - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the canvas are described in
[`score-editing-tools-edge.md`](score-editing-tools-edge.md).

Gate: app selftest 3,277/3,277, the tools' own suite 45/45, the hit
tester's own suite 34/34, the mapper's own suite 14/14, the render's own
suite 18/18, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness
5 SUCCESS, boundaries 5 rules / 0 violations (62 source files).

### R5.5 record (2026-11-28)

Every gesture on the score canvas is one transaction, and it ends in exactly
one of two ways: a command or nothing.

The characterization commit is `40f93dd`, the move `caaf6cd`.

| Measure | Before | After |
|---|---|---|
| the gesture's transaction | two callbacks (`onEditStart`, `onEditEnd`) and no third exit | a lifecycle of its own (`Source/ScoreGestureTransaction.h`): `begin`, `commit`, `cancel` |
| the canvas's doors | the tools called the callbacks directly | three doors: `beginGesture()`, `commitGesture()`, `cancelGesture()` |
| the document's exits | `beginCommand()`, `endCommand()` | `beginCommand()`, `endCommand()`, `cancelCommand()` |
| the app's doors | `beginEdit()`, `endEdit()` | `beginEdit()`, `endEdit()`, `cancelEdit()` |
| the canvas's hooks | `onEditStart`, `onEditEnd` | `onEditStart`, `onEditEnd`, `onEditCancel` |
| the cancelled gesture | the transaction stayed open; the next command joined it | the transaction is closed and dropped |
| a click that only takes an arc | an undo step ("Move the arc"), and the piece marked as changed | no step, and the piece is not marked as changed |
| the transactions' own suite | - | `Source/SelfTests/SelfTestGestureTransactions.cpp`, 45 checks |
| the source files | 62 | 63 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestGestureTransactions.cpp` was written
against the old code: 45 checks that drive the editor with synthesised mouse
events and watch the document's own transaction
(`Source/CommandDispatcher.h`) - the same class the app uses.

It pins:

- the stroke: the transaction opens at the press with its label ("Draw") and
  closes at the release; the temporary geometry does not touch the model; the
  release is one undo step, and the document changed once;
- the line and the move: the same, each with its own label ("Draw a line",
  "Move the arc");
- the move's drag: the model moves while the pointer moves (the audio follows
  the gesture), but the document has not changed yet - the revision waits for
  the release;
- the refused stroke (too short): the transaction opens and closes, and there
  is no step - a gesture that changed nothing is not an undo step;
- the erase and the zone: one command each, with their own labels;
- the click that only takes an arc, and the click that only takes a zone: no
  step, and the model is left alone;
- the move that ends where it started: no step, and the arc is where it was;
- the cancelled gesture: no step, no open transaction, the model as it was -
  and a cancelled move puts the arc back, and the model that moved back is
  heard;
- the command after a cancelled gesture: a command of its own.

**The edge.** `Source/ScoreGestureTransaction.h` is the lifecycle:

```cpp
namespace upic::score_gesture
{
    class GestureTransaction
    {
    public:
        using Open  = std::function<void (const juce::String& label)>;
        using Close = std::function<void()>;   // the command is kept
        using Drop  = std::function<void()>;   // the command is dropped

        void setDoors (Open open, Close close, Drop drop);
        void begin (const juce::String& label);
        void commit();
        void cancel();
        bool isOpen() const noexcept;
    };
}
```

The class owns no model and no document: the doors are the canvas's hooks,
and the class only remembers whether a transaction is open and what it was
called.

**The one change.** A gesture is one transaction, and it ends in exactly one
of two ways: a command (one labelled undo step, and the document changed
once) or nothing (no step, no open transaction, the model as it was).

Before, a cancelled gesture left its transaction open. The next command was
swallowed by it (`MainComponent::runEdit()` folds its change into a command
that is already open), and a cancelled move left a phantom "Move the arc"
step behind, because the dispatcher's `changed_` flag was still set from the
drag.

And a gesture that changed nothing still produced a step: a click that takes
an arc also starts the move (so that a drag can move it in one go), and the
release reported a change that had not happened - an undo step labelled "Move
the arc" for a click, and a piece marked as changed by a click. The same
held for a click that takes a zone.

Now the release compares the model with the state the gesture started from:
the move compares the arcs' points, the zone compares its bounds. If nothing
moved, the gesture ends in nothing - the transaction is dropped, and there is
no step.

**The live audition is unchanged.** The epoch still moves with every change
during the drag, and the status timer still publishes one snapshot per tick -
the bounded transient preview §25 asks for. The cancel is the one new
signal: when a gesture had changed the model and was then undone, the epoch
moves once more, so the audio hears the state the gesture left behind.

**The measurement.** §25 asks for the mouse-release behaviour to be profiled.
The suite measures the press, the drag and the release of a stroke:

| the page | the press | the drag | the release |
|---|---|---|---|
| an empty page | 0.026 ms | 0.001 ms | 0.033 ms |
| a page with a large curve (1,000 points) | 0.025 ms | 0.001 ms | 0.037 ms |
| a page at the arc limit (4,000 arcs) | 0.934 ms | 0.002 ms | 0.611 ms |

The press is the snapshot the transaction takes (a copy of the piece); the
release is the commit and the undo step's measurement. The numbers are
notes, not thresholds - they are the baseline a later phase compares
against.

**The mechanical check.** The production code does not call a test-only
door, the bodies are the editor's body for body, and the behaviour is
unchanged where it should be - the golden render and the v0.29 fixture say
so.

The boundary, the API and what stays in the canvas are described in
[`score-gesture-transaction-edge.md`](score-gesture-transaction-edge.md).

Gate: app selftest 3,322/3,322, the transactions' own suite 45/45, the
tools' own suite 45/45, the hit tester's own suite 34/34, the mapper's own
suite 14/14, the render's own suite 18/18, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5
rules / 0 violations (63 source files).

### R5.6 record (2026-11-28)

The material inspector's contents are written down once.

The characterization commit is `4793e09`, the move `c960480`.

| Measure | Before | After |
|---|---|---|
| the material's contents | written down twice: the visibility rules and the card's cells | one description (`Source/MaterialInspector.h`) |
| the visibility rules | four lists of controls and three booleans in `MainComponent::resized()` | one walk over the inspector's controls, driven by the edge |
| the material card | four branches in `MainComponent::resized()` | the edge's cells, in the edge's order |
| the material's hint | a nested ternary in `MainComponent::setMaterial()` | the edge's hint |
| the tabs' labels and tooltips | four strings in `buildMaterialTabs()` | the edge's words |
| the roles and the widgets | the layout named the widgets itself | the app binds the roles to its widgets (`materialControls`) |
| the inspector's own suite | - | `Source/SelfTests/SelfTestMaterialInspector.cpp`, 50 checks |
| the source files | 63 | 64 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestMaterialInspector.cpp` was written
against the old code: 50 checks that drive the real component - they click
the four tab buttons and read the card the layout built.

It pins:

- the four tabs: exactly one is on, and the tab follows the material;
- the hint: each material explains itself in the sidebar;
- the canvas: the material is the canvas's layer;
- the material card: each material's own controls, in the card's reading
  order (the caption above the control and the control's kind) - the Sample
  card holds fifteen cells, the PM card eight, the Live card five and the
  Osc card three;
- the shared controls: the Ref belongs to the Sample and the Live tab, the
  carrier wave to the Osc and the PM tab.

The move added the checks that pin the edge against the app: every role is
bound to a widget, the visibility follows the edge, the card the layout
built is the edge's card, the tab and the hint are the edge's words, and the
edge's own table is sound (the four materials are named, the shared controls
belong to two materials each, a card only holds controls its material shows,
and exactly one control - the carrier wave - lives in another card).

**The edge.** `Source/MaterialInspector.h` is the description:

```cpp
namespace upic::material_inspector
{
    enum class Material { Osc = 0, Sample = 1, Live = 2, Pm = 3 };

    enum class Control { Wave, Ref, ModUse, /* ... */ count };
    enum class Kind { Plain, Labelled, Knob };

    struct Cell
    {
        Control control;
        Kind kind;
        int labelWidth = 0;
        int width = 0;
    };

    struct Description
    {
        Material material;
        const char* name;
        const char* tooltip;
        const char* hint;
        std::vector<Cell> card;      // the material card's cells, in order
        std::vector<Control> shown;  // the controls the material shows
        bool shows (Control control) const;
    };

    const Description& describe (int mode);
    const std::vector<Control>& allControls();
}
```

The header holds no widget and no document, and it is free of JUCE: the
description is data, and the data can be checked without a window.

**The binding.** The app owns the widgets, so the app binds the roles to
them - once, in `buildMaterialControls()`:

```cpp
bindMaterialControl (mi::Control::Slot, &slotLab, &sampleBox);
bindMaterialControl (mi::Control::LoadSample, nullptr, &loadSampleBtn);
```

The controls that live in another card are bound there too (the carrier
wave lives in the voice card, the polyagogy with the sieve's builders): the
binding is about the role, not about who adds the widget.

**The one change.** The material's contents were written down twice. Once as
the visibility rules - four lists of controls (`sampleCtl`, `liveCtl`,
`pmCtl`, `oscModCtl`) and three booleans (`showSampleCtl`, `showLiveCtl`,
`showPmCtl`, plus `showRefCtl` and `showWaveCtl`). And once as the card's
cells - four branches in `MainComponent::resized()`. The two had to agree,
and nothing made them agree: a control added to a tab had to be added to
both, or the tab would show a control the card did not hold.

Now the description says it once. The layout walks the edge's controls and
asks it what to show, and builds the card from the same description's cells.

**The behaviour is unchanged.** The card's cells keep their order, their
widths and their kinds - the edge carries the same numbers the layout had
(34/180 for the Slot, 110 for "Load sample", 64 for the buttons, and so on).
The card engine still puts the plain controls first and the knobs after them,
so the card looks the same. The hint and the tooltips say the same words.

**The mechanical check.** The production code does not call a test-only
door, the bodies are the editor's body for body, and the behaviour is
unchanged where it should be - the golden render and the v0.29 fixture say
so.

The boundary, the API and what stays in the shell are described in
[`material-inspector-edge.md`](material-inspector-edge.md).

Gate: app selftest 3,372/3,372, the inspector's own suite 50/50, the
transactions' own suite 45/45, the tools' own suite 45/45, the hit tester's
own suite 34/34, the mapper's own suite 14/14, the render's own suite 18/18,
golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness
5 SUCCESS, boundaries 5 rules / 0 violations (64 source files).

### R5.7 record (2026-11-28)

The sieve and the frequency controls are written down once.

The characterization commit is `39e7cbb`, the move `c84a287`.

| Measure | Before | After |
|---|---|---|
| the sieve's contents | four branches in `MainComponent::resized()` | one description (`Source/SievePanel.h`) |
| the frequency's contents | four branches in `MainComponent::resized()` | one description (`Source/FrequencyInspector.h`) |
| how a cell is drawn | three enums, one per description | one vocabulary (`Source/InspectorCell.h`) |
| the roles and the widgets | the layout named the widgets itself | the app binds the roles to its widgets (`sieveControls`, `frequencyControls`) |
| the time grid's divisions | three copies (the command, the loader, the labels) | one list (`timeGridDivisions()`) |
| the remainder list's text | three copies (the command, the loader, the presets) | one reader and one writer (`parseRemainders`, `formatRemainders`) |
| the ambitus's "Custom" id | two copies (the builder, the read-back) | one rule (`ambitusCustomItemId`) |
| the page's four spaces | the literal `4` in six places | one count (`kSpaceCount`) |
| the acceleration's range | two copies (the knob, the command) | one range (`kMinWarp`, `kMaxWarp`, `kWarpInterval`) |
| `buildSieveControls()` | the sieve, the polyagogy, the magnets, the generator and the help | the sieve and the magnets; the polyagogy goes to the material, the generator and the help to `buildToolsControls()` |
| the sieve panel's own suite | - | `Source/SelfTests/SelfTestSievePanel.cpp`, 42 checks |
| the frequency inspector's own suite | - | `Source/SelfTests/SelfTestFrequencyInspector.cpp`, 29 checks |
| the source files | 64 | 66 (the two suites) |

**The suites came first.** `Source/SelfTests/SelfTestSievePanel.cpp` (28 checks) and
`Source/SelfTests/SelfTestFrequencyInspector.cpp` (21 checks) were written against the
old code: they type into the fields, pick from the dropdowns, move the knob
and read the page.

They pin:

- the cards: the sieve card holds the switch, the preset library, the m and
  the R; the magnets card holds the stick and the time grid; the page card
  holds the ambitus, the four spaces and the table button; the pitch card
  holds the arc's own space; the acceleration card holds the page's
  acceleration;
- the sieve's rules: the switch reaches the canvas both ways, the modulus'
  domain (2..120 - an invalid one is refused and the last valid one is
  kept), the remainder list's separators, the tokens that are not numbers
  (skipped, not refused), the remainders taken modulo the modulus, an empty
  field keeping the last list, and the list following the modulus;
- the sieve's presets, the stickiness and the time grid's seven divisions;
- the ambitus's six presets plus "Custom" (which changes nothing), the four
  frequency spaces, the acceleration's range and the table button's target;
- the wording: every control says what it does.

The move added the checks that pin the edges against the app: every role is
bound to a widget, the app's cards are the edges' cell lists, the cells'
kinds agree with the widgets, the controls' wording is the edges' wording,
the dropdown's divisions are the edge's list, the remainder field is the
edge's text format, the "Custom" id is the edge's rule, and the edges' own
tables are sound.

**The edges.** `Source/SievePanel.h` is the sieve's description:

```cpp
namespace upic::sieve_panel
{
    using Kind = upic::inspector::Kind;

    enum class Control { On, Modulus, Remainders, Preset, Stickiness, TimeGrid, count };

    struct Cell
    {
        Control control;
        Kind kind;
        int labelWidth = 0;
        int width = 0;
        bool newLine = false;
    };

    struct Description
    {
        const char* name;
        std::vector<Cell> card;     // the sieve card's cells
        std::vector<Cell> magnets;  // the global magnets card's cells
    };

    const Description& describe();
    const std::vector<Control>& allControls();

    constexpr int kMinModulus = 2;
    constexpr int kMaxModulus = 120;

    struct Division { const char* label; double value; };
    const std::vector<Division>& timeGridDivisions();
    int timeGridDivisionIndex (double value);

    std::string formatRemainders (const std::vector<int>& remainders);
    std::vector<int> parseRemainders (const std::string& text, int modulus);

    const char* tooltip (Control control);
}
```

and `Source/FrequencyInspector.h` is the frequency controls':

```cpp
namespace upic::frequency_inspector
{
    using Kind = upic::inspector::Kind;

    enum class Control { Space, Ambitus, Warp, SpaceDef1, /* ... */ Table, count };

    struct Cell { Control control; Kind kind; int labelWidth; int width; bool newLine; };

    struct Description
    {
        const char* name;
        std::vector<Cell> page;   // the page card's cells
        std::vector<Cell> pitch;  // the pitch card's frequency cell
        std::vector<Cell> accel;  // the acceleration card's cells
    };

    const Description& describe();
    const std::vector<Control>& allControls();

    constexpr int kSpaceCount = 4;
    constexpr double kMinWarp = -0.9;
    constexpr double kMaxWarp = 0.9;
    constexpr double kWarpInterval = 0.05;

    int ambitusCustomItemId (int presetCount);

    const char* tooltip (Control control);
    std::string labelTooltip (Control control);
}
```

Both headers hold no widget and no document, and they are free of JUCE: the
descriptions are data, and the data can be checked without a window.

**The shared vocabulary.** The three panel descriptions draw their cards the
same way, so the way a cell is drawn lives in one place -
`Source/InspectorCell.h`:

```cpp
namespace upic::inspector
{
    enum class Kind { Plain, Labelled, Inline, Knob };
}
```

Each edge does `using Kind = upic::inspector::Kind;`, so
`upic::material_inspector::Kind::Knob` still compiles and the R5.6 suite is
untouched.

**The bindings.** The app owns the widgets, so the app binds the roles to
them - once, in `buildSieveControls()` and `buildFrequencyControls()`:

```cpp
bindSieveControl (sp::Control::Modulus, &sieveMLab, &sieveMEdit);
bindFrequencyControl (fi::Control::Ambitus, &ambitusLab, &ambitusBox);
```

The layout then builds the cards from the edges' cells, with one helper that
handles the four kinds:

```cpp
auto addCell = [&] (FlowGroup& group, const ControlBinding& binding,
                    upic::inspector::Kind kind,
                    int labelWidth, int width, bool startsNewLine);
```

**The one change.** The sieve and the frequency controls were written down
three times over. The time grid's divisions were one array in the command,
one array in the loader, and the dropdown's seven labels beside them. The
remainder list's text format was written in the command, in the loader and in
the preset library's handler. The ambitus's "Custom" item id was written
down twice - once when the items were offered and once when the page's
interval was read back. Nothing made the copies agree.

Now the divisions are one list, the remainder list's format is one reader and
one writer, and the "Custom" id is one rule. The page's four spaces and the
acceleration's range are one count and one range each.

**The second change.** `buildSieveControls()` held three things that are not
the sieve's. The polyagogy (the Osc material's own controls) moves to
`buildMaterialControls()` - it is the Osc material's control, and the
material card has always held it. The procedural arc generator and the
keyboard help move to a new `buildToolsControls()`. The sieve's builder now
holds the sieve and the global magnets only.

**The behaviour is unchanged.** The cards' cells keep their order, their
widths and their kinds - the edge carries the same numbers the layout had
(64 for the switch, 150 for the preset library, 18/52 for the m, 18/84 for
the R, 84 for the stick, 86/84 for the time grid, 58/170 for the ambitus,
46/120 for a space, 66 for the table button, 44/170 for the arc's space and
40 for the acceleration). The card engine still puts the plain controls first
and the knobs after them, so the cards look the same. The wording says the
same words.

**The mechanical check.** The production code does not call a test-only
door, the bodies are the editor's body for body, and the behaviour is
unchanged where it should be - the golden render and the v0.29 fixture say
so.

The boundaries, the APIs and what stays in the shell are described in
[`sieve-panel-edge.md`](sieve-panel-edge.md) and
[`frequency-inspector-edge.md`](frequency-inspector-edge.md).

Gate: app selftest 3,443/3,443, the sieve panel's own suite 42/42, the
frequency inspector's own suite 29/29, the inspector's own suite 50/50, the
transactions' own suite 45/45, the tools' own suite 45/45, the hit tester's
own suite 34/34, the mapper's own suite 14/14, the render's own suite 18/18,
golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness
5 SUCCESS, boundaries 5 rules / 0 violations (66 source files).

### R5.8 record (2026-11-28)

The sequence card and the performance transport are written down once.

The characterization commit is `9dbd160`, the move `3148d5d`.

| Measure | Before | After |
|---|---|---|
| the sequence card | built inline in `MainComponentLayout.cpp` | one description (`Source/SequenceTransport.h`) |
| the roles and the widgets | the layout named the widgets itself | the app binds the roles to its widgets (`sequenceControls`) |
| Record and Play's press rule | the `if running, stop` test at three call sites | one rule (`recordAction`, `playAction`) behind the shell's two toggles |
| the Record button's label | `Rec` on the card and in the view, `Record` in the panel | one label rule (`recordButtonText`) |
| the Play button's label | three copies of `playing ? "Stop" : "Play"` | one label rule (`playButtonText`) |
| the Record tooltip | three wordings | one tooltip (the card's and the panel's old one) |
| the Loop tooltip | `the performance` on two surfaces, `the recorded performance` on the third | one tooltip (`the performance`) |
| the tempo's domain | the knob 40..240 / 1 BPM / skew 0.5, the view's slider 40..240 / 0.5 BPM / no skew | one range and one skew (`kMinTempoBpm`, `kMaxTempoBpm`, `kTempoIntervalBpm`, `kTempoSkew`) |
| the page-duration fallback | `30.0` in the sequence panel and in the performance view | one constant (`kDefaultPageSeconds`) |
| the sequence transport's own suite | - | `Source/SelfTests/SelfTestSequenceTransport.cpp`, 45 checks |
| the source files | 66 | 67 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestSequenceTransport.cpp` (33 checks)
was written against the old code: it presses the card's buttons, the panel's
buttons and the view's buttons and reads the app's state.

It pins:

- the card: the selector, Record, Play, Loop and View, their labels, their
  tooltips and their order;
- the commands: Record starts the recorder (and creates the sequence when the
  bank is empty), Record again stops it, Play needs two points, Loop writes
  the model's flag and View opens the panel;
- the one recorder and the one transport: a recording started on one surface
  stops on another, and a replay started on one surface stops on another;
- the view's own switches: its page, scrub, reverse, loop and tempo are the
  app's commands, and its tempo reaches the page;
- the panel's Clear, and the two panels' Close.

The move added the checks that pin the edge against the app: every role is
bound to a widget, the app's card is the edge's cell list in the edge's order,
the card's tooltips are the edge's wording, the labels follow the edge's rule,
the tempo knob and the tempo slider cover the same range in the same steps and
say the same words, and the edge's own tables are sound.

**The edge.** `Source/SequenceTransport.h` is the sequence transport's
description:

```cpp
namespace upic::sequence_transport
{
    using Kind = upic::inspector::Kind;

    enum class Control { Sequence, Record, Play, Loop, Open, count };

    struct Cell
    {
        Control control;
        Kind kind;
        int labelWidth = 0;
        int width = 0;
        bool newLine = false;
    };

    struct Description
    {
        const char* name;       // "Sequence"
        std::vector<Cell> card; // the sequence card's cells
    };

    const Description& describe();
    const std::vector<Control>& allControls();

    const char* tooltip (Control control);
    const char* recordButtonText (bool recording);
    const char* playButtonText (bool playing);

    enum class Action { Start, Stop };
    Action recordAction (bool recording);
    Action playAction (bool playing);

    constexpr double kDefaultPageSeconds = 30.0;
    constexpr double kMinTempoBpm = 40.0;
    constexpr double kMaxTempoBpm = 240.0;
    constexpr double kTempoIntervalBpm = 1.0;
    constexpr double kTempoSkew = 0.5;
    const char* tempoTooltip();
}
```

The header holds no widget and no document, and it is free of JUCE: the
description is data, and the data can be checked without a window.

**The bindings.** The app owns the widgets, so the app binds the roles to
them - once, where the sequence card is built:

```cpp
bindSequenceControl (st::Control::Record, nullptr, &seqRecBtn);
bindSequenceControl (st::Control::Sequence, &seqLab, &seqBox);
```

The layout then builds the card from the edge's cells, with the R5.7 helper:

```cpp
for (auto& cell : upic::sequence_transport::describe().card)
    addCell (seq, sequenceControls[(size_t) cell.control],
             cell.kind, cell.labelWidth, cell.width, cell.newLine);
```

The tooltips, the labels and the tempo's range come from the edge too, so the
card, the sequence panel and the performance view read the same words. The
press rule lives in the edge, and the shell runs it in
`toggleSequenceRecording()` and `toggleSequencePlayback()` - the three call
sites now call those two functions.

**The one change.** The transport was written down on three surfaces, and the
copies disagreed: the press test was copied at every call site, Record said
`Rec` on two surfaces and `Record` on the third, the Record tooltip had three
wordings, the Loop tooltip had two, the tempo had two domains and the 30 s
fallback had two spellings. Nothing made the copies agree. Now there is one
tooltip list, one pair of labels, one press rule, one tempo domain, one
tooltip for the tempo and one fallback.

**The deliberate change.** The panel's Record button is now labelled `Rec`,
the same short form as the card and the view; the card's pinned button is
52 px wide, so one short form keeps all three inside their cells. The view's
tempo slider now moves in whole BPM with the knob's skew, and the app's knob
gained the shared tooltip. Everything else keeps its words: the Record
tooltip is the card's and the panel's old one, and the Loop tooltip is the
card's and the panel's old one.

**The behaviour is unchanged.** The card's cells keep their order, their
widths and their kinds - the edge carries the same numbers the layout had
(30/110 for the selector, 52, 54, 52 and 54 for the switches) - and the card
engine still puts the plain controls first, so the card looks the same. The
recorder, the loop command, the panel's edits and the view's page, scrub,
reverse and tempo switches are the old commands, body for body.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`sequence-transport-edge.md`](sequence-transport-edge.md).

Gate: app selftest 3,488/3,488, the sequence transport's own suite 45/45, the
frequency inspector's own suite 29/29, the sieve panel's own suite 42/42, the
inspector's own suite 50/50, the transactions' own suite 45/45, the tools'
own suite 45/45, the hit tester's own suite 34/34, the mapper's own suite
14/14, the render's own suite 18/18, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations
(67 source files).

### R5.9 record (2026-11-28)

The channel card and the modulation card are written down once.

The characterization commit is `60b7224`, the move `27c85a6`.

| Measure | Before | After |
|---|---|---|
| the channel card | built inline in `MainComponentLayout.cpp` | one description (`Source/ChannelControls.h`) |
| the modulation card | built inline in `MainComponentLayout.cpp` | one description (`Source/ModulationControls.h`) |
| the roles and the widgets | the layout named the widgets itself | the app binds the roles to its widgets (`channelControls`, `modulationControls`) |
| the channel list's ids | "index + 2" when the list was written, "item - 2" when it was read | one rule (`itemIdForChannelIndex`, `channelIndexForItemId`, `isMainItem`) |
| the mixer's button text | in the widget's declaration | the edge's word (`openButtonText`) |
| the modulation dropdowns' dispatch | the same three lines copied at both call sites | one method (`applyModulationControls`) |
| the modulator list's items and ids | "Arc " + id and id + 1, written in two places | one rule (`arcName`, `itemIdForArc`, `arcForItemId`, `isNoneItem`) |
| the target list's items and ids | "Pitch"/"Amp" and 1/2, written in two places | one rule (`targetName`, `itemIdForTarget`, `targetForItemId`) |
| the depth's domain | 0..1 in steps of 0.001, written in two places | one domain (`kMinDepth`, `kMaxDepth`, `kDepthInterval`) |
| the depth's fallback | `0.5` in the refresh | one constant (`kDefaultDepth`) |
| the channel controls' own suite | - | `Source/SelfTests/SelfTestChannelControls.cpp`, 26 checks |
| the modulation controls' own suite | - | `Source/SelfTests/SelfTestModulationControls.cpp`, 38 checks |
| the source files | 67 | 69 (the two suites) |

**The suites came first.** `Source/SelfTests/SelfTestChannelControls.cpp` (19 checks)
and `Source/SelfTests/SelfTestModulationControls.cpp` (22 checks) were written against
the old code: they press the card's buttons, pick from the card's dropdowns
and read the app's state.

They pin:

- the cards: the channel card's selector and mix button, the modulation
  card's modulator, target and depth, their captions and their tooltips;
- the channel list: Main first, then the mixer's own channels, and the item
  ids that go with them;
- the routing: picking a channel routes the selected arcs to it, picking Main
  brings them back, each route is one undo step, and one undo takes the arcs
  back to the channel;
- the mixer: the button opens the panel and the panel closes;
- the modulation lists: None and the page's arcs, Pitch and Amp, and their
  item ids;
- the depth: its domain, and the value it falls back to;
- the modulation commands: picking a modulator assigns it, picking a target
  writes it, picking None clears it, the slider writes the depth, a cycle is
  refused, and each of those is one undo step.

The move added the checks that pin the edges against the app: every role is
bound to a widget, the app's cards are the edges' cell lists in the edges'
order, the cards' tooltips are the edges' wording, the app's lists follow the
edges' ids and names, the depth slider covers the edge's domain, and each
edge's own tables are sound.

**The edges.** `Source/ChannelControls.h` is the channel card's description:

```cpp
namespace upic::channel_controls
{
    using Kind = upic::inspector::Kind;

    enum class Control { Channel, Open, count };

    struct Cell
    {
        Control control;
        Kind kind;
        int labelWidth = 0;
        int width = 0;
        bool newLine = false;
    };

    struct Description
    {
        const char* name;       // "Channel"
        std::vector<Cell> card; // the channel card's cells
    };

    const Description& describe();
    const std::vector<Control>& allControls();

    const char* tooltip (Control control);
    const char* openButtonText();   // "Mix..."

    constexpr int kMainItemId = 1;
    const char* mainName();         // "Main"
    int itemIdForChannelIndex (int index);
    bool isMainItem (int itemId);
    int channelIndexForItemId (int itemId);
}
```

`Source/ModulationControls.h` is the modulation card's description:

```cpp
namespace upic::modulation_controls
{
    using Kind = upic::inspector::Kind;

    enum class Control { Modulator, Target, Depth, count };

    struct Cell
    {
        Control control;
        Kind kind;
        int labelWidth = 0;
        int width = 0;
        bool newLine = false;
    };

    struct Description
    {
        const char* name;       // "Modulation"
        std::vector<Cell> card; // the modulation card's cells
    };

    const Description& describe();
    const std::vector<Control>& allControls();

    const char* tooltip (Control control);

    constexpr int kNoneItemId = 1;
    const char* noneName();          // "None"
    std::string arcName (int arcId); // "Arc 7"
    int itemIdForArc (int arcId);
    bool isNoneItem (int itemId);
    int arcForItemId (int itemId);

    constexpr int kPitchTarget = 0, kAmpTarget = 1;
    constexpr int kPitchItemId = 1, kAmpItemId = 2;
    const char* targetName (int target);
    int itemIdForTarget (int target);
    int targetForItemId (int itemId);

    constexpr double kMinDepth = 0.0, kMaxDepth = 1.0, kDepthInterval = 0.001;
    constexpr double kDefaultDepth = 0.5;
}
```

Both headers hold no widget and no document, and they are free of JUCE: the
descriptions are data, and the data can be checked without a window.

**The bindings.** The app owns the widgets, so the app binds the roles to
them - once, where the cards are built:

```cpp
namespace cc = upic::channel_controls;
bindChannelControl (cc::Control::Channel, &channelLab, &channelBox);
bindChannelControl (cc::Control::Open, nullptr, &channelBtn);

namespace moc = upic::modulation_controls;
bindModulationControl (moc::Control::Modulator, &arcModLab, &arcModBox);
bindModulationControl (moc::Control::Target, &arcModTgtLab, &arcModTgtBox);
bindModulationControl (moc::Control::Depth, &arcModDepthLab, &arcModSlider);
```

The layout then builds the cards from the edges' cells, with the R5.7 helper:

```cpp
for (auto& cell : upic::channel_controls::describe().card)
    addCell (ch, channelControls[(size_t) cell.control],
             cell.kind, cell.labelWidth, cell.width, cell.newLine);
```

The lists' items, their ids, the depth's domain and the wording come from the
edges too, so the cards, the lists and the commands cannot disagree.

**The one change.** The modulation card's two dropdowns read the same way and
write the same command, and that reading was copied at both call sites:

```cpp
setModOnSelection (i <= 1 ? -1 : i - 1,
                   arcModTgtBox.getSelectedId() == 2 ? 1 : 0,
                   arcModSlider.getValue());
```

Now the two call sites call one method, `applyModulationControls()`, and the
item ids, the target and the depth are read through the edge's rules. The
channel list's ids were written down twice as well - "index + 2" when the
list was written and "item - 2" when it was read - and both are the edge's
rule now. The mix button's text ("Mix...") was in the widget's declaration and
is the edge's word now.

**The behaviour is unchanged.** The cards' cells keep their order, their
widths and their kinds - the edge carries the same numbers the layout had
(26/100 for the channel selector, 62 for the mix button; 30/100, 26/66 and
36/110 for the modulator, the target and the depth) - and the card engine
still puts the plain controls first, so the cards look the same. The lists
offer the same items with the same ids, the depth covers the same domain, and
the routing and the assignment are the old commands, body for body.

**The mechanical check.** The production code does not call a test-only door,
the bodies are the old ones, and the behaviour is unchanged where it should
be - the golden render and the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`channel-controls-edge.md`](channel-controls-edge.md) and
[`modulation-controls-edge.md`](modulation-controls-edge.md).

Gate: app selftest 3,552/3,552, the modulation controls' own suite 38/38, the
channel controls' own suite 26/26, the sequence transport's own suite 45/45,
the frequency inspector's own suite 29/29, the sieve panel's own suite 42/42,
the inspector's own suite 50/50, the transactions' own suite 45/45, the
tools' own suite 45/45, the hit tester's own suite 34/34, the mapper's own
suite 14/14, the render's own suite 18/18, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries
5 rules / 0 violations (69 source files).

### R5.10 record (2026-11-28)

The MIDI section, the sample panel, the live input and the phase modulation
panel are written down once.

The characterization commit is `1112dc3`, the move `7ce31c9`.

| Measure | Before | After |
|---|---|---|
| the MIDI settings | built inline in `MainComponentControls.cpp` and `MainComponentMidi.cpp` | one description (`Source/MidiSettings.h`) |
| the sample material | built inline in `MainComponentControls.cpp` | one description (`Source/SampleMaterial.h`) |
| the live input | built inline in `MainComponentControls.cpp` and `MainComponent.cpp` | one description (`Source/LiveInput.h`) |
| the phase modulation | built inline in `MainComponentControls.cpp` | one description (`Source/PhaseModulation.h`) |
| the roles and the widgets | the shell named the widgets itself | the app binds the roles to its widgets (`sampleMaterialControls`, `liveInputControls`, `phaseModulationControls`) |
| the device list's ids | "index + 2" when the list was written, "item - 2" when it was read | one rule (`itemIdForDeviceIndex`, `deviceIndexForItemId`, `isNoneItem`) |
| the MIDI section's words | in the widgets' declarations and in `updateMidiLabels()` | the edge's words (`deviceCaption`, `noActivityText`, `learnText`, `cancelText`, `unboundText`, `learningText`, `bindingText`) |
| the slot list's ids | "index + 1" when the list was written, "item - 1" when it was read | one rule (`itemIdForSlotIndex`, `slotIndexForItemId`) |
| the sample's pitch list | four items written in the build, "id - 1" when it was read | one rule (`pitchModes`, `pitchItemId`, `pitchModeForItemId`) |
| the live's pitch list | three items written in the build, "id - 1" when it was read | one rule (`pitchModes`, `pitchItemId`, `pitchModeForItemId`) |
| the reverse's lengths | "0.5 s", "1 s", "2 s" written in the build, "id == 1 ? 0.5 : id == 3 ? 2.0 : 1.0" when it was read | one rule (`reverseLengths`, `reverseLengthItemId`, `reverseLengthForItemId`) |
| the level's domain | 0..2 / 0.01 / 0.2, written in the build | one domain (`kLevelMin`, `kLevelMax`, `kLevelInterval`, `kLevelSkew`) |
| the input gain's domain | 0..1 / 0.01 / 0.8, written in the build | one domain (`kInputGainMin`, `kInputGainMax`, `kInputGainInterval`) |
| the grain's domain | 5..500 / 1, written in two places | one domain (`kGrainMinMs`, `kGrainMaxMs`, `kGrainIntervalMs`) |
| the operator counts | "the id is 2 ? 4 : 2", written at three call sites | one rule (`opsCounts`, `opsItemId`, `opsCountForItemId`) |
| the PM presets | five if-chains that wrote four locals, and the names in the list | one table (`presets`, `presetForItemId`, `isManualItem`) |
| the PM voice's domains | three ranges written in the build | three domains (`kRatioMin`..., `kIndexMin`..., `kFeedbackMin`...) |
| the MIDI settings' own suite | - | `Source/SelfTests/SelfTestMidiSettings.cpp`, 28 checks |
| the sample material's own suite | - | `Source/SelfTests/SelfTestSampleMaterial.cpp`, 26 checks |
| the live input's own suite | - | `Source/SelfTests/SelfTestLiveInput.cpp`, 31 checks |
| the phase modulation's own suite | - | `Source/SelfTests/SelfTestPhaseModulation.cpp`, 26 checks |
| the source files | 69 | 73 (the four suites) |

**The suites came first.** `Source/SelfTests/SelfTestMidiSettings.cpp` (23 checks),
`Source/SelfTests/SelfTestSampleMaterial.cpp` (18 checks),
`Source/SelfTests/SelfTestLiveInput.cpp` (21 checks) and
`Source/SelfTests/SelfTestPhaseModulation.cpp` (17 checks) were written against the old
code: they press the buttons, pick from the dropdowns the user picks from,
inject the hub's messages and read the app's piece.

They pin:

- the MIDI section: the device row's caption and tooltip, the activity line's
  first text, the four captions and the four binding labels, the device list's
  first item and its ids, the learn (the button's word, the row's
  "learning...", and the buttons back to "Learn" after the cancel), the
  binding's text for a CC and for a note, and the cleared binding;
- the sample material: the level's domain, its start value and its wording,
  the slot list's eight items and their ids, the pitch list's four items and
  their ids, the material's three edits, the reverse and the extraction;
- the live input: the monitor, the capture and the input gain's domain and
  start value, the live pitch's three items, the reverse's three buffer
  lengths and the one the box starts on, the two grain sliders' domain and the
  live one's wording, and the wave page's wording;
- the phase modulation: the two operator counts and their ids, the six preset
  items and their ids, the three knobs' domains, the preset files' words, and
  a preset writing the selected PM arc.

The move added the checks that pin the edges against the app: every role is
bound to a widget, the roles point at the panels' own widgets, the tooltips are
the edges' wording, the lists follow the edges' items and ids, the domains
follow the edges, and each edge's own tables are sound.

**The edges.** The four headers are descriptions - data, no widgets, no
document, no JUCE:

```cpp
namespace upic::midi_settings
{
    enum class Target { MasterGain = 0, Intensity = 1, Scrub = 2, Transport = 3, count };
    struct Row { Target target; const char* caption; };
    const std::vector<Row>& rows();
    const char* deviceCaption();   const char* deviceTooltip();
    const char* noActivityText();
    const char* learnText(); const char* cancelText();
    const char* unboundText(); const char* learningText();
    std::string bindingText (bool note, int number, int channel);
    constexpr int kNoneItemId = 1;
    int itemIdForDeviceIndex (int index);
    int deviceIndexForItemId (int itemId);
    bool isNoneItem (int itemId);
}

namespace upic::sample_material
{
    enum class Control { Slot, LoadSample, Reverse, Level, Pitch, Normalise,
                         Fade, Reset, Extract, count };
    const std::vector<Control>& allControls();
    const char* tooltip (Control control);
    constexpr double kLevelMin = 0.0, kLevelMax = 2.0;
    constexpr double kLevelInterval = 0.01, kLevelSkew = 0.2, kDefaultLevel = 1.0;
    struct PitchMode { const char* name; int mode; };
    const std::vector<PitchMode>& pitchModes();
    int pitchItemId (int mode); int pitchModeForItemId (int itemId);
    int itemIdForSlotIndex (int index); int slotIndexForItemId (int itemId);
}

namespace upic::live_input
{
    enum class Control { Monitor, Capture, InputGain, WaveFromSlot, Pitch,
                         Grain, Reverse, ReverseLength, count };
    const std::vector<Control>& allControls();
    const char* tooltip (Control control);
    const char* captureText(); const char* stopText();
    constexpr double kInputGainMin = 0.0, kInputGainMax = 1.0;
    constexpr double kInputGainInterval = 0.01, kDefaultInputGain = 0.8;
    constexpr double kGrainMinMs = 5.0, kGrainMaxMs = 500.0, kGrainIntervalMs = 1.0;
    struct PitchMode { const char* name; int mode; };
    const std::vector<PitchMode>& pitchModes();
    struct ReverseLength { const char* name; double seconds; };
    const std::vector<ReverseLength>& reverseLengths();
}

namespace upic::phase_modulation
{
    enum class Control { Ops, Preset, Ratio, Index, IndexEnv, Feedback,
                         Import, Export, count };
    const std::vector<Control>& allControls();
    const char* tooltip (Control control);
    constexpr double kRatioMin = 0.1, kRatioMax = 32.0, kRatioSkew = 0.4;
    constexpr double kIndexMin = 0.0, kIndexMax = 20.0, kIndexSkew = 0.4;
    constexpr double kFeedbackMin = 0.0, kFeedbackMax = 1.0, kFeedbackSkew = 0.4;
    struct Ops { const char* name; int count; };
    const std::vector<Ops>& opsCounts();
    struct Preset { int itemId; const char* name; double ratio, index;
                    int indexEnv; double feedback; };
    const std::vector<Preset>& presets();
}
```

**The gaps the characterization found.** Two, both pinned as they are:

- **Two of the four Learn buttons are not wired.** `midiLearnInt.onClick` and
  `midiLearnScrub.onClick` are never assigned (only the master gain's at the
  gain row and the transport's at the transport row are), so pressing them does
  nothing today. The suite presses the two wired buttons and reaches the
  unwired rows through the hub, and the note records the gap. Wiring them is a
  behaviour change and belongs to its own phase.
- **The PM preset does not open an undo transaction.** `pmPresetBox.onChange`
  writes the selected PM arc directly, without `runEdit()`. R5.10 moves the
  words and does not change the commands.

The production code does not call a test-only door, the bodies are the old
ones, and the behaviour is unchanged where it should be - the golden render and
the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`midi-settings-edge.md`](midi-settings-edge.md),
[`sample-material-edge.md`](sample-material-edge.md),
[`live-input-edge.md`](live-input-edge.md) and
[`phase-modulation-edge.md`](phase-modulation-edge.md).

Gate: app selftest 3,663/3,663, the MIDI settings' own suite 28/28, the sample
material's own suite 26/26, the live input's own suite 31/31, the phase
modulation's own suite 26/26, the modulation controls' own suite 38/38, the
channel controls' own suite 26/26, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations
(73 source files).

### R5.11 record (2026-11-28)

The overlay card shell is written down once.

The characterization commit is `cb6595c`, the move `14a2c83`.

| Measure | Before | After |
|---|---|---|
| the card's rectangle | `getLocalBounds().reduced (10)` + `jmin` + `withCentre`, written in eight shells | one rule (`upic::overlay_card::cardFor`) |
| the card's maximum size | eight numbers, one in each shell | one table (`sizeFor`) |
| the window's margin | `reduced (10)` in eight shells | one margin (`kOuterMargin`) |
| the card's padding | `reduced (18, 12)` at fourteen call sites in six shells | one padding (`kPaddingX`, `kPaddingY`) |
| the performance view's card | a private rule of its own | the edge's rule, like the other seven |
| the backdrop dismissal | seven shells' own `mouseDown` | unchanged - the shells keep it, and the suite pins it |
| the overlay card's own suite | - | `Source/SelfTests/SelfTestOverlayCard.cpp`, 38 checks |
| the source files | 73 | 74 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestOverlayCard.cpp` (23 checks) was
written against the old code: it opens the app's panels, resizes the window
and reads the cards, and it presses the backdrop and the card.

It pins:

- the card of every shell at a 1280 x 800 window, at a 1024 x 700 window and
  at a 640 x 480 window - the last one is the window that is too small, where
  the card fills it;
- the MIDI + OSC settings' card, which is the audio settings' card;
- the performance view's card, which its close button shows;
- the group's content, which starts inside the card's padding;
- the dismissal rule of every shell: the backdrop closes it, the card keeps it
  - and the performance view, which has no backdrop dismissal at all.

The move added the checks that pin the edge against the app: every shell's
card is the edge's card, the performance view's card is the edge's card, the
content's padding is the edge's padding, the edge gives every shell a size,
and the dismissal rule is measured against the edge's card (the card's centre
comes from the edge).

**The edge.** The header is a description - geometry, no widgets, no document,
no JUCE:

```cpp
namespace upic::overlay_card
{
    enum class Shell { AudioSettings = 0, ClearPage, Group, Channel, Sequence,
                       AmpTables, FreqTable, Performance, count };

    struct Size { int maxWidth = 0; int maxHeight = 0; };
    Size sizeFor (Shell shell);

    constexpr int kOuterMargin = 10;
    constexpr int kPaddingX = 18;
    constexpr int kPaddingY = 12;

    Rect cardFor (Shell shell, int windowW, int windowH);
    Rect paddedFor (const Rect& card);
}
```

`Rect` is the project's own plain rectangle (`Source/LayoutRect.h`), so the
edge stays inside the layout group's vocabulary.

**The arithmetic is copied, not improved.** The old rule was `withCentre
(r.getCentre())`, and JUCE's centre is `pos + size / 2` with an integer
division that truncates. The edge copies that division, and the card stays in
the shell's own coordinates (the old `getLocalBounds()`), so every card lands
on the pixel it landed on before.

**The gap the characterization found.** The performance view has no backdrop
dismissal: the other seven shells close on a tap outside the card, the
performance view does not (it has a close button of its own). R5.11 moves the
geometry and does not change the dismissal; the suite records the gap. Giving
the performance view the same rule is a behaviour change and belongs to its
own phase.

The production code does not call a test-only door, the bodies are the old
ones, and the behaviour is unchanged where it should be - the golden render and
the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`overlay-card-edge.md`](overlay-card-edge.md).

Gate: app selftest 3,701/3,701, the overlay card's own suite 38/38, the
modulation controls' own suite 38/38, the channel controls' own suite 26/26,
golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (74 source files).

### R5.12 record (2026-11-28)

The card shell is drawn with one look.

The characterization commit is `4ba1c49`, the move `53f3ca0`.

| Measure | Before | After |
|---|---|---|
| the card's frame | five literals written in eight shells | one description (`Source/CardTheme.h`) |
| the backdrop | `fillAll (0xcc000000)` in eight shells | one value (`kBackdrop`) |
| the card's surface | `0xff1e1e26` in eight shells | one value (`kFill`) |
| the card's border | `0xff34343f` and a one-pixel pen in eight shells | one value and one width (`kBorder`, `kBorderWidth`) |
| the corner radius | `6.0f` in sixteen places (the fill and the stroke) | one radius (`kRadius`) |
| the border's inset | `reduced (0.5f)` in eight shells | one inset (`kBorderInset`) |
| the card theme's own suite | - | `Source/SelfTests/SelfTestCardTheme.cpp`, 26 checks |
| the source files | 74 | 75 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestCardTheme.cpp` (17 checks) was
written against the old code: it paints each shell off-screen and reads the
pixels. No window, no device and no message loop are needed.

It pins:

- the backdrop every shell paints behind the card (`0xcc000000`);
- the frame every shell paints - the card's surface, its border and its radius
  - read from a twelve-pixel block at the card's corner and compared with the
  frame the suite draws itself;
- the eight corners being pixel for pixel the same.

The move added the checks that pin the edge against the app: every shell's
frame is the theme's frame, and the theme holds the frame the shells have
always painted.

**The suite has teeth.** A seven-pixel radius instead of the six makes all
eight frame checks fail, at the corner's arc - the block holds the whole
corner, so a change of the radius cannot pass unnoticed.

**The edge.** The header is a description - five values, no widgets, no
document, no JUCE:

```cpp
namespace upic::card_theme
{
    constexpr std::uint32_t kBackdrop = 0xcc000000;
    constexpr std::uint32_t kFill = 0xff1e1e26;
    constexpr std::uint32_t kBorder = 0xff34343f;
    constexpr float kBorderWidth = 1.0f;
    constexpr float kRadius = 6.0f;
    constexpr float kBorderInset = kBorderWidth * 0.5f;
}
```

The colours are ARGB values in the edge and `juce::Colour` in the shell: the
edge does not decide the value type, the shell does. The plan defers replacing
the value types (the plan's section 2), and a theme is not domain data
anyway.

**The same value can be two roles.** `0xff1e1e26` is the card's surface here
and the score canvas's plot fill there; `0xff34343f` is the card's border here
and a button's colour there. R5.12 moved the *card frame's* role, and the
other roles keep their own literals until the theme registry says otherwise.

The production code does not call a test-only door, the bodies are the old
ones, and the behaviour is unchanged where it should be - the golden render and
the v0.29 fixture say so.

The boundary, the API and what stays in the shell are described in
[`card-theme-edge.md`](card-theme-edge.md).

Gate: app selftest 3,727/3,727, the card theme's own suite 26/26, the overlay
card's own suite 38/38, the modulation controls' own suite 38/38, the channel
controls' own suite 26/26, golden render `0x6d7571bdd80e3cd9` unchanged,
legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval
strictness 5 SUCCESS, boundaries 5 rules / 0 violations (75 source files).

### R5.13 record (2026-11-29)

The curve editors share one mapping.

The characterization commit is `167fa8e`, the move `d9e534d`.

| Measure | Before | After |
|---|---|---|
| the unit-square x | `plot.x + clamp01 (n) * plot.width` in the six editors | one function (`Source/CurvePlot.h`, `xFor`) |
| the unit-square y | `plot.bottom - clamp01 (v) * plot.height` in the amplitude tables, the mixer and the envelope | one function (`yFor`) |
| the inverse x | the pointer handlers of five editors | one function (`normX`) |
| the inverse y | the pointer handlers of the amplitude tables, the mixer and the envelope | one function (`normY`) |
| the top-based inverse | the frequency table's pointer handler | one function (`normYTop`) |
| the freehand rule | `3.0f / max (1, width)` in the amplitude tables and the frequency table | one rule (`kFreehandPx`, `freehandStep`, `shouldAppend`) |
| the drag delta | the envelope's two expressions | one pair (`deltaX`, `deltaY`) |
| the curve plot's own suite | - | `Source/SelfTests/SelfTestCurvePlot.cpp`, 24 checks |
| the source files | 75 | 76 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestCurvePlot.cpp` (18 checks) was
written against the old code: it paints each editor off-screen and reads the
pixels. No window, no device and no message loop are needed.

It takes each plot from the editor's own `plotRect()` where that is public -
the amplitude tables, the mixer, the frequency table and the sequence panel -
and reconstructs it from the layout rule where it is private: the envelope
inspector's six-pixel inset less its 26-pixel header, and the performance
view's card, title, footer, group list and eight-by-four inset.

It pins:

- the plot's frame at its corner;
- the curve passing through the unit square at the quarter and three-quarter
  positions;
- the amplitude tables' freehand count (one sample per three pixels) and the
  clamp past the plot's corner;
- the mixer adding the drag's points to the curve it started with;
- the envelope's pixel delta and its double-clicked point;
- the frequency table's line drag mapping back through the log axis;
- the sequence's points across the page and the performance trail across its
  plot.

The move added six checks that pin the edge against the old arithmetic: the
forward and inverse mappings over five plots (a real plot, the envelope's, a
one-pixel plot, a zero-sized plot and a fractional one), values outside the
unit square, the exact three-pixel boundary and the envelope's drag deltas.

**The suite has teeth.** A five-pixel vertical shift in the suite's reference
mapping makes all six curve checks fail, and a four-pixel freehand step makes
the amplitude sampling count fail (11 against 9). The first probe read a
square window and let a shallow line absorb the shift; it now reads one
column, because a curve is a function of x.

**The edge.** The header is arithmetic - no widget, no document, no JUCE:

```cpp
namespace upic::curve_plot
{
    struct Plot { float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f; };

    constexpr float kFreehandPx = 3.0f;

    inline float xFor (const Plot& p, float n)
    { return p.x + clamp01 (n) * p.width; }

    inline float yFor (const Plot& p, float v)
    { return p.y + p.height - clamp01 (v) * p.height; }

    inline float normX (const Plot& p, float px)
    { return clamp01 ((px - p.x) / std::max (1.0f, p.width)); }

    inline float normY (const Plot& p, float py)
    { return clamp01 ((p.y + p.height - py) / std::max (1.0f, p.height)); }
}
```

The editors convert their `juce::Rectangle<float>` into the edge's `Plot` at
the boundary (a four-field brace). The frequency table keeps its log-y
arithmetic and asks the edge for x and the freehand step; the sequence and
the performance view keep their page lanes and ask the edge for x; the mixer
keeps its decimation.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the curve plot to the
checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The plot rectangles themselves are the editors'
layout, not the edge's. R053's other slices - the point drag controller, the
curve canvas's look and the shared hit testing - are still with the editors.
The frequency table's log axis and the sequence's and the performance view's
page lanes are plotting domains, not the unit square, and stay where they are.

The boundary, the API and what stays in the editors are described in
[`curve-plot-edge.md`](curve-plot-edge.md).

Gate: app selftest 3,751/3,751, the curve plot's own suite 24/24, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (76 source files).

### R5.14 record (2026-11-29)

The canvases share one look.

The characterization commit is `4e73ff4`, the move `70ec20c`.

| Measure | Before | After |
|---|---|---|
| the overlay canvas's fill | `0xff14141a` in five surfaces | one role (`Source/CanvasTheme.h`, `kOverlay.fill`) |
| the overlay canvas's border | `0xff3a4a6a` in five surfaces | one role (`kOverlay.border`) |
| the inspector canvas's fill | `0xff1e1e26` in three surfaces | one role (`kInspector.fill`) |
| the inspector canvas's border | `0xff34343f` in three surfaces | one role (`kInspector.border`) |
| the border's width | `1`/`1.0f` in eight surfaces | one width (`kBorderWidth`) |
| the canvas theme's own suite | - | `Source/SelfTests/SelfTestCanvasTheme.cpp`, 28 checks |
| the source files | 76 | 77 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestCanvasTheme.cpp` (18 checks) was
written against the old code: it paints each surface off-screen and reads the
pixels. No window, no device and no message loop are needed.

It takes each plot from the surface's own accessor where that is public - the
amplitude tables, the mixer, the frequency table and the sequence panel - and
reconstructs it from the layout rule where it is private: the envelope
inspector's six-pixel inset less its 26-pixel header, the waveform editor's
six-pixel inset less its 18-pixel header, and the performance view's card,
title, footer, group list and eight-by-four inset. The score canvas's plot is
the mapper's six-pixel margins and four-pixel top.

It pins:

- the fill of each surface at a point away from the grid, the curve, the
  lanes and the labels;
- the frame at the plot's corner, exactly;
- the two roles being different.

The move added the checks that pin the edge against the app: each surface
paints the theme's role, the theme holds the values the surfaces have always
painted, and the theme keeps the two roles apart.

**The suite has teeth.** A one-step change to the overlay border
(`0xff3a4a6a` to `0xff3a4a6b`) makes all five overlay border checks fail, and
the theme's own values check with them. The first border probe allowed an
eight-step difference and let the change through; it is exact now, because
the one-pixel frame lands on the plot's corner exactly.

**The edge.** The header is a description - two roles and a width, no
widgets, no document, no JUCE:

```cpp
namespace upic::canvas_theme
{
    struct Look { std::uint32_t fill = 0; std::uint32_t border = 0; };

    constexpr Look kOverlay { 0xff14141a, 0xff3a4a6a };
    constexpr Look kInspector { 0xff1e1e26, 0xff34343f };

    constexpr float kBorderWidth = 1.0f;
}
```

The surfaces convert the role into a `juce::Colour` at the boundary. The
overlay surfaces ask for `kOverlay`; the score, the envelope and the waveform
ask for `kInspector`. The lists keep their own fill and border; they are not
canvases.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the canvas theme to the
checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The lists' fill and border, the grid's colour,
the text colours, the selected row and the playhead are still the surfaces'
own. The theme registry's remaining roles - the lists, the typography, the
spacing and the score palette - are still ahead. The canvas's *geometry* is
the surfaces' layout, not the theme's.

The boundary, the roles and what stays in the surfaces are described in
[`canvas-theme-edge.md`](canvas-theme-edge.md).

Gate: app selftest 3,779/3,779, the canvas theme's own suite 28/28, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (77 source files).

### R5.15 record (2026-11-29)

The lists share one look.

The characterization commit is `06413aa`, the move `8cd1a87`.

| Measure | Before | After |
|---|---|---|
| the list's surface | `0xff14141a` in three lists | one role (`Source/ListTheme.h`, `kFill`) |
| the list's border | `0xff34343f` in three lists | one role (`kBorder`) |
| the selected row | `0xff2c3e58` in three lists | one role (`kSelectedRow`) |
| the border's width | `1` in three lists | one width (`kBorderWidth`) |
| the list theme's own suite | - | `Source/SelfTests/SelfTestListTheme.cpp`, 24 checks |
| the source files | 77 | 78 (the suite) |

**The suite came first.** `Source/SelfTests/SelfTestListTheme.cpp` (13 checks) was
written against the old code: it paints each shell off-screen and reads the
pixels. No window, no device and no message loop are needed.

It takes each list from the panel's own `listRect()` - the amplitude tables'
bank, the mixer's channel list and the arc-group panel's list. It reads the
surface below the last row, the frame at the list's top-left corner, and the
selected row's fill at its right edge, past the chip and the text.

It pins:

- the surface, the border and the selected row of each list;
- the three lists agreeing on all three colours;
- the selected row being a third colour, not the surface or the frame.

The move added the checks that pin the edge against the app: each list paints
the theme's surface, border and selected row; the theme holds the values the
lists have always painted; and the theme keeps the selected row apart from the
surface and the frame.

**The suite has teeth.** A one-step change to the selected row
(`0xff2c3e58` to `0xff2c3e59`) makes the three selected-row checks fail, and
the theme's own values check with them - four failures, no others.

**The edge.** The header is a description - three colours and a width, no
widgets, no document, no JUCE:

```cpp
namespace upic::list_theme
{
    constexpr std::uint32_t kFill = 0xff14141a;
    constexpr std::uint32_t kBorder = 0xff34343f;
    constexpr std::uint32_t kSelectedRow = 0xff2c3e58;

    constexpr int kBorderWidth = 1;
}
```

The panels convert the role into a `juce::Colour` at the boundary. The
amplitude tables, the mixer and the arc-group panel ask for the same role.
The rows keep their height, their colour chip, their inset and their text;
the text's colour moves with the typography, and the mixer's scrollbar keeps
its own colours.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the list theme to the
checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The rows' geometry, the lists' text colour, the
mixer's scrollbar, the canvases and the card are still their own. The theme
registry's remaining roles - the typography, the spacing, the score palette
and the remaining colours - are still ahead.

The boundary, the roles and what stays in the panels are described in
[`list-theme-edge.md`](list-theme-edge.md).

Gate: app selftest 3,803/3,803, the list theme's own suite 24/24, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (78 source files).

### R5.16 record (2026-11-29)

The score's grid shares one look.

The characterization commit is `c375f08`, the move `fa16099`.

| Measure | Before | After |
|---|---|---|
| the time lines | `0xff2a2a35` in the renderer | one role (`Source/ScoreGridTheme.h`, `kGrid`) |
| the faint pitch lines | `0xff26262f` in three branches | one role (`kFaintLine`) |
| the strong pitch lines | `0xff3a3a4d` in three branches | one role (`kStrongLine`) |
| the reference line | `0xffff9f0a` in two branches | one role (`kReferenceLine`) |
| the labels | `0xff8a8a99` in four branches | one role (`kLabel`) |
| the score render's own suite | 18 checks | 28 checks |
| the source files | 78 | 78 (the edge is a header) |

**The suite came first.** Three checks joined the score render's suite
(`Source/SelfTests/SelfTestScoreRender.cpp`) before the move: the faint pitch lines are
drawn, a faint pitch line is faint at a known line, and the grid's labels are
drawn. The suite already owned the grid's rig - a page, an editor, the
mapping and the painted image - so the grid's checks joined it instead of
copying it.

The move added seven: the theme's grid, faint line, strong line, reference
line and label are each painted where the suite reads them; the theme holds
the values the renderer has always painted; and the theme keeps the five roles
apart.

**The suite has teeth.** A one-step change to the time grid
(`0xff2a2a35` to `0xff2a2a36`) makes the grid's own check fail - the count of
the old colour drops to zero - and the theme's own values check with it. Two
failures, no others.

**The edge.** The header is a description - five ARGB values, no widgets, no
document, no JUCE:

```cpp
namespace upic::score_grid_theme
{
    constexpr std::uint32_t kGrid = 0xff2a2a35;
    constexpr std::uint32_t kFaintLine = 0xff26262f;
    constexpr std::uint32_t kStrongLine = 0xff3a3a4d;
    constexpr std::uint32_t kReferenceLine = 0xffff9f0a;
    constexpr std::uint32_t kLabel = 0xff8a8a99;
}
```

The renderer asks for the role in each branch; the branches still choose which
role to paint. The thirteen uses - one time grid, three faint lines, three
strong lines, two reference lines and four labels - now name the role.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score grid to the
checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The grid's geometry - the time step, the pitch
range, the octave rule, the label text and the label positions - stays with
the renderer. The rest of the score's palette - the zones, the arcs'
selection, the sample layer's overlays, the playhead, the workspace's mark,
the gesture and the hints - is still the renderer's. The arc colours are the
waves' data. The typography is still the renderer's.

The boundary, the roles and what stays in the renderer are described in
[`score-grid-theme.md`](score-grid-theme.md).

Gate: app selftest 3,813/3,813, the score render's own suite 28/28, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (78 source files).

### R5.17 record (2026-11-29)

The sieve zones share one look.

The characterization commit is `23fe4e7`, the move `b00f58b`.

| Measure | Before | After |
|---|---|---|
| the zone's fill | `0x2a5ac8fa` in the renderer | one role (`Source/ScoreZoneTheme.h`, `kFill`) |
| the zone's border | `0x805ac8fa` in the renderer | one role (`kBorder`) |
| the selected zone's border | `0xff8ad4ff` in the renderer | one role (`kBorderSelected`) |
| the zone's label | `0xffb8e0ff` in the renderer | one role (`kLabel`) |
| the score render's own suite | 28 checks | 38 checks |
| the source files | 78 | 78 (the edge is a header) |

**The suite came first.** Four checks joined the score render's suite
(`Source/SelfTests/SelfTestScoreRender.cpp`) before the move: the zone's fill is
translucent, its border is drawn on the top edge and on the left edge, and its
label is drawn. The suite already owned the rig - a page, an editor, the
mapping and the painted image - so the zones' checks joined it instead of
copying it.

**The zone is placed on whole pixels.** A frame on a fractional edge is spread
over two rows, and those rows are blends of the border and of what is behind
it - not the border's colour. The first attempt read the border on the old
zone and found a blend (`FF3E7997`) that no role explained; the new zone's
edges land on whole pixels (the times are whole seconds, the frequencies come
from the editor's own `yToFreq` at whole rows), so the border's pixels are
the border's colour.

**The translucent blend is compared within one step.** The renderer blends a
translucent colour over the pixel and truncates; `juce::Colour::overlaidWith`
rounds. The two differ by one in a channel (`FF4181A1` against `FF4181A2`),
so the suite's new `near` helper compares the blend within one. The opaque
fill and the label are compared exactly.

The move added six: the theme's fill, border and label are painted where the
suite reads them; the theme holds the values the renderer has always painted;
and the theme keeps the four roles apart.

**The suite has teeth.** A one-step change to the fill
(`0x2a5ac8fa` to `0x2b5ac8fa`) makes the fill's two checks fail - R5.1's
translucent fill and R5.17's - and the theme's own values check with it. Three
failures, no others.

**The edge.** The header is a description - four ARGB values, no widgets, no
document, no JUCE:

```cpp
namespace upic::score_zone_theme
{
    constexpr std::uint32_t kFill = 0x2a5ac8fa;
    constexpr std::uint32_t kBorder = 0x805ac8fa;
    constexpr std::uint32_t kBorderSelected = 0xff8ad4ff;
    constexpr std::uint32_t kLabel = 0xffb8e0ff;
}
```

The renderer asks for the role; it still chooses which role to paint and how
thick the frame is.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score zones to the
checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The zones' geometry - the rectangle, the selection
rule, the label's text and position and the frame's thickness - stays with the
renderer. The rest of the score's palette - the arcs' selection, the sample
layer's overlays, the playhead, the workspace's mark, the gesture and the
hints - is still the renderer's. The selected zone's border is the one role no
check reads from a pixel: the editor has no public way to select a zone, so
the theme's own values check pins it. The arc colours are the waves' data.

The boundary, the roles and what stays in the renderer are described in
[`score-zone-theme.md`](score-zone-theme.md).

Gate: app selftest 3,823/3,823, the score render's own suite 38/38, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (78 source files).

### R5.18 record (2026-11-29)

The score's chrome shares one look.

The characterization commit is `b40f2f8`, the move `fdc20f0`.

| Measure | Before | After |
|---|---|---|
| the playhead | `0xffff375f` in the renderer | one role (`Source/ScoreChromeTheme.h`, `kPlayhead`) |
| the workspace's mark | `0xff30d158` in the renderer | one role (`kWorkspaceMark`) |
| the centre scrub line | `0x5042506a` in the renderer | one role (`kScrubGrip`) |
| the labels' plate | `0xcc0e0e14` in the renderer | one role (`kLabelPlate`) |
| the hint line | `0xff9a9aa5` in the renderer | one role (`kHint`) |
| the second hint line | `0xff6f7080` in the renderer | one role (`kHintSub`) |
| the score render's own suite | 38 checks | 53 checks |
| the source files | 78 | 78 (the edge is a header) |

**The suite came first.** Six checks joined the score render's suite
(`Source/SelfTests/SelfTestScoreRender.cpp`) before the move: the playhead's triangle,
the workspace's mark, the centre scrub line, the labels' plate, the hint line
and the second hint line. The suite already owned the rig - a page, an editor,
the mapping and the painted image - so the chrome's checks joined it instead of
copying it.

**The probes are where the renderer actually draws.** The playhead's triangle
is read one column to the left of the line: the triangle's own pixels, not the
line's, and not the antialiased edge between them. (JUCE's pixel grid is
offset by half a pixel, so the triangle's interior falls one column left of
the line's column; the first attempt read the column to the right and found
the edge's blend, `FFED355B`.) The scrub line is read clear of the note
labels' plates at the plot's left end, which sit on top of it. The plate and
the scrub line are translucent, so they are read as the blend they are -
within one step, because the renderer blends and truncates while
`juce::Colour::overlaidWith` rounds.

The move added nine: the theme's playhead (line and triangle), mark, grip,
plate, hint and sub-hint are painted where the suite reads them; the theme
holds the values the renderer has always painted; and the theme keeps the six
roles apart.

**The suite has teeth.** A one-step change to the playhead
(`0xffff375f` to `0xffff3760`) makes the playhead's two pixel checks fail -
R5.1's playhead and R5.18's triangle - and the theme's own values check with
it. Three failures, no others.

**The edge.** The header is a description - six ARGB values, no widgets, no
document, no JUCE:

```cpp
namespace upic::score_chrome_theme
{
    constexpr std::uint32_t kPlayhead = 0xffff375f;
    constexpr std::uint32_t kWorkspaceMark = 0xff30d158;
    constexpr std::uint32_t kScrubGrip = 0x5042506a;
    constexpr std::uint32_t kLabelPlate = 0xcc0e0e14;
    constexpr std::uint32_t kHint = 0xff9a9aa5;
    constexpr std::uint32_t kHintSub = 0xff6f7080;
}
```

The renderer asks for the role; the six uses now name it.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score chrome to the
checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The chrome's geometry - the playhead's position,
the triangle's shape, the grip's row, the plate's inset and the hints' text
and positions - stays with the renderer. The rest of the score's palette - the
sieve's pitch guides, the in-progress gesture and the marquee - is still the
renderer's. The arcs' colours are the waves' data. The typography is still
the renderer's.

The boundary, the roles and what stays in the renderer are described in
[`score-chrome-theme.md`](score-chrome-theme.md).

Gate: app selftest 3,838/3,838, the score render's own suite 53/53, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (78 source files).

### R5.19 record (2026-11-29)

The score's guides share one look.

The characterization commit is `c0938e5`, the move `5e126c4`.

| Measure | Before | After |
|---|---|---|
| the page's sieve's guides | `0x2438bdf8` in the renderer | one role (`Source/ScoreGuideTheme.h`, `kSieveGuide`) |
| a zone's sieve's guides | `0x3048e0a0` in the renderer | one role (`kZoneSieveGuide`) |
| a zone's time grid | `0x2848e0a0` in the renderer | one role (`kZoneTimeGrid`) |
| the score render's own suite | 53 checks | 61 checks |
| the source files | 78 | 78 (the edge is a header) |

**The suite came first.** Three checks joined the score render's suite
(`Source/SelfTests/SelfTestScoreRender.cpp`) before the move: the page's sieve's pitch
guides are drawn, a zone's sieve's pitch guides are drawn, and a zone's time
grid is drawn. The suite already owned the rig - a page, an editor, the
mapping and the painted image - so the guides' checks joined it instead of
copying it.

**The probes are where the renderer actually draws.** The page's guide is read
on a C pitch with the grid off, so the backdrop is the canvas. The zone's
guides are read inside the zone, over the zone's own fill, and they are read
apart: the first attempt read the zone's pitch guide on the same column as
the zone's time grid and found the blend of the two (`FF326E64`), which is
neither role - the time grid's lines are every half second, so the pitch
guide is read on a column between them, and the time grid on a row that is
not one of the pitch guides. All three are translucent, so they are read as
the blend they are - within one step, because the renderer blends and
truncates while `juce::Colour::overlaidWith` rounds.

The move added five: the theme's guide is the page's guide, the theme's guide
is the zone's guide, the theme's grid is the zone's time grid; the theme holds
the values the renderer has always painted; and the theme keeps the three
roles apart.

**The suite has teeth - and the translucent roles show why the values check
matters.** Two perturbations were tried:

- A one-step change to the page's guide (`0x2438bdf8` to `0x2438bdf9`) leaves
  the rendered blend untouched - the guide is drawn at 14% alpha, so one step
  of one channel is a fraction of a step of a pixel - and **only the theme's
  own values check fails**. One failure, no others.
- A larger step (the alpha from `0x24` to `0x30`) moves the blend and makes
  the guide's own pixel check fail with it. Two failures, no others.

That is why the theme's values check is part of the suite and not a comment:
for the translucent roles it is the check that sees a one-step change at all.

**The edge.** The header is a description - three ARGB values, no widgets, no
document, no JUCE:

```cpp
namespace upic::score_guide_theme
{
    constexpr std::uint32_t kSieveGuide = 0x2438bdf8;
    constexpr std::uint32_t kZoneSieveGuide = 0x3048e0a0;
    constexpr std::uint32_t kZoneTimeGrid = 0x2848e0a0;
}
```

The renderer asks for the role; the three uses now name it.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score guides to the
checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The guides' geometry - which pitches the sieve
lets through, the tuning's axis, the zone's clip, the time grid's step and the
guard on the number of lines - stays with the renderer. The in-progress
gesture and the marquee are still the renderer's. The arcs' colours are the
waves' data. The typography is still the renderer's.

The boundary, the roles and what stays in the renderer are described in
[`score-guide-theme.md`](score-guide-theme.md).

Gate: app selftest 3,846/3,846, the score render's own suite 61/61, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (78 source files).

### R5.20 record (2026-11-29)

The score's gesture shares one look - the score's palette is now whole.

The characterization commit is `72524c4`, the move `cfc5811`.

| Measure | Before | After |
|---|---|---|
| the gesture's ink | white at three opacities in the renderer | one role (`Source/ScoreGestureTheme.h`, `kInk`) |
| the marquee's fill | `0x30ffffff` in the renderer | one role (`kMarqueeFill`) |
| the marquee's frame | `0xff8ab0ff` in the renderer | one role (`kMarqueeBorder`) |
| the score render's own suite | 61 checks | 73 checks |
| the source files | 78 | 78 (the edge is a header) |

**The suite came first.** Five checks joined the score render's suite
(`Source/SelfTests/SelfTestScoreRender.cpp`) before the move: the freehand stroke in
progress, the line's rubber band, the zone's rubber rectangle, the selection
marquee's fill and its frame.

**The pointer drives the gesture.** The gesture is the one thing the canvas
draws that the pointer has to start, so the suite drives the pointer the way
the app's own UI tests do: a `juce::MouseEvent` down and a drag, through the
editor's own mouse handlers and the tools that own them (R5.4's
`Source/ScoreEditingTools.h`), with the gesture left in progress - no release,
so the canvas is painted mid-gesture. Each gesture is driven with its own tool
(Draw, Line, Zone, Select) and the grid is off, so the backdrop is the canvas.

**The probes are where the renderer actually draws.** The stroke and the band
are 1.5 px wide, so they are read on a half-pixel row (100.5), where the row
is fully covered instead of split over two. The rubber rectangle's frame is
read on its top edge, clear of the corners; the marquee's frame on its top
edge and its fill inside it. The three inks are translucent, so they are read
as the blend they are - within one step, because the renderer blends and
truncates while `juce::Colour::overlaidWith` rounds.

The move added seven: the theme's ink is the stroke's ink, the rubber band's
ink and the rubber rectangle's ink; the theme's fill and frame are the
marquee's; the theme holds the values the renderer has always painted; and
the theme keeps the three roles apart.

**The suite has teeth.** A one-step change to the marquee's frame
(`0xff8ab0ff` to `0xff8ab0fe`) makes the frame's own check fail and the
theme's own values check with it. Two failures, no others.

**The edge.** The header is a description - three ARGB values, no widgets, no
document, no JUCE:

```cpp
namespace upic::score_gesture_theme
{
    constexpr std::uint32_t kInk = 0xffffffff;
    constexpr std::uint32_t kMarqueeFill = 0x30ffffff;
    constexpr std::uint32_t kMarqueeBorder = 0xff8ab0ff;
}
```

**The opacities stay with the renderer.** The stroke is drawn at 90%, the
rubber band at 70% and the rubber rectangle at 50%. Those three numbers are
the gesture's own meaning - the strongest thing the pointer is doing, and two
progressively fainter echoes of it - and not a colour, so they stay where they
are:

```cpp
g.setColour (juce::Colour (upic::score_gesture_theme::kInk).withAlpha (0.9f));
```

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score gesture to
the checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The gesture's geometry - the stroke's path, the
band's anchor, the rubber rectangle's corners, the marquee's rectangle and
the three opacities - stays with the renderer. The arcs' colours are the
waves' data. The typography is still the renderer's.

**The score's palette is now whole.** The grid (R5.16), the zones (R5.17), the
chrome (R5.18), the guides (R5.19) and the gesture (R5.20) are the score's
five slices. What is left of the theme registry is the typography, the
spacing and the rest of the app's colours - the card, the canvas and the
lists are already there.

The boundary, the roles and what stays in the renderer are described in
[`score-gesture-theme.md`](score-gesture-theme.md).

Gate: app selftest 3,858/3,858, the score render's own suite 73/73, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS,
boundaries 5 rules / 0 violations (78 source files).

### R5.21 record (2026-11-29)

The app's look has one owner.

The characterization commit is `13e3998`, the move `c24fbc9`.

| Measure | Before | After |
|---|---|---|
| the app's named palette | eight headers, each with its own constants | one registry (`Source/ThemeRegistry.h`), one value set per theme |
| the card's surface | `0xff1e1e26` in `Source/CardTheme.h` | one role (`card.fill`) in the modern theme |
| the score's playhead | `0xffff375f` in `Source/ScoreChromeTheme.h` | one role (`chrome.playhead`) in the modern theme |
| the registry's own suite | 0 checks | 23 checks |
| the source files | 78 | 79 (the suite is a new translation unit) |

**The suite came first.** Nineteen checks joined a new suite
(`Source/SelfTests/SelfTestThemeRegistry.cpp`) before the move: the eight slices and
the values they hold, the three coincidences (the card's fill is the
inspector canvas's fill, the list's fill is the overlay canvas's fill, the
list's border is the card's border), the seven separations (the selected row
is neither the list's surface nor its border, the two canvases are different
surfaces, a zone's fill is not its border, and so on), and the arcs' colours
are the waves' data.

**The move.** The eight edges became doors: each keeps its role names and
hands back the active theme's slice. The values moved into the registry, one
value set per theme, and the app reads them at paint time - 284 call sites
across 24 files, each one a mechanical change from a constant to a role.

**The registry's table is one table.** The move's first run failed two
checks - "the registry's active theme is the modern theme's table" and "the
registry's lookup gives the modern theme". A namespace-scope `constexpr`
variable has internal linkage in C++, so every translation unit had its own
copy of the modern theme and the registry was handing out different tables.
The table is an `inline constexpr` variable now, so the whole program has
one.

**The suite has teeth.** A one-step change to the card's fill in the registry
(`0xff1e1e26` to `0xff1e1e27`) makes eleven checks fail: the eight card
shells' pixels, the card theme's own values check, the registry's table check
and the coincidence check. Nothing else.

**The edge.** The header is a description - the roles as value sets, the
themes as value sets and the lookup - with no widgets, no document and no
JUCE:

```cpp
namespace upic
{
    struct Theme
    {
        CardLook card;      CanvasLooks canvas;    ListLook list;
        ScoreGridLook grid; ScoreZoneLook zones;  ScoreChromeLook chrome;
        ScoreGuideLook guides; ScoreGestureLook gesture;
    };

    namespace theme_registry
    {
        enum class ThemeId { modern = 0 };

        inline constexpr Theme kModern { ... };

        inline const Theme& forId (ThemeId);
        inline ThemeId& activeId();
        inline void setTheme (ThemeId);
        inline const Theme& active();
    }
}
```

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the theme registry to
the checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The app's other colours are not in the registry:
the panels' text, the knobs, the buttons, the arc list's selected row and
the sample panel's signal line are roles without a name, and naming them is
the rest of R055. The typography is not here. The arcs' colours are the
waves' data. There is one theme: the historical theme (the review's R056) is
a second value set in the registry and a preference that sets the active
theme, and neither exists yet. The LookAndFeel is still nested in
`Source/MainComponent.h` at this phase - R5.22 moves it out.

The boundary, the roles and what stays with the surfaces are described in
[`theme-registry.md`](theme-registry.md).

Gate: app selftest 3,881/3,881, the registry's own suite 23/23, the score
render's own suite 73/73, golden render `0x6d7571bdd80e3cd9` unchanged, legacy
fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval
strictness 5 SUCCESS, boundaries 5 rules / 0 violations (79 source files).

### R5.22 record (2026-11-29)

The app's look and feel has an edge of its own.

The characterization commit is `2396674`, the move `dedc62c`.

| Measure | Before | After |
|---|---|---|
| the look and feel | a nested class in `Source/MainComponent.h` | `Source/UpicLookAndFeel.h`, at the app's namespace |
| `Source/MainComponent.h` | 3,251 lines | 2,994 lines |
| the look and feel's own suite | 0 checks | 13 checks |
| the source files | 79 | 80 (the suite is a new translation unit) |

**The suite came first.** Twelve checks joined a new suite
(`Source/SelfTests/SelfTestLookAndFeel.cpp`) before the move. The suite reads the look
and feel through the one door there is - the one the window has installed -
and it pins:

- that the window's look and feel is the app's own and not JUCE's default:
  the button's font does not follow the button's height (the app's is 12.46
  px for both a 20 px and a 40 px button; JUCE's default is 12 px and 16 px);
- the fonts: the button's, the combo box's (the same font) and the label's
  (its own height times the layout's scale);
- that the fonts follow the layout's scale, at every window size;
- the knob's fallback: the slider's area is the knob's own track reduced by
  the track's inset, the fallback has no text box, and an ordinary slider
  keeps JUCE's layout;
- the button's icon: it is drawn (54 pale pixels), the caption is still
  drawn beside it (49 green pixels), the icon sits to the left of the
  caption, and a button with no icon of its own draws none.

**The move.** The class left the shell: 258 lines out of
`Source/MainComponent.h`, into `Source/UpicLookAndFeel.h` at the app's
namespace, with the body moved verbatim. The window still installs it and
still owns it, and the layout still feeds it the scale. The move added the
check that pins the edge against the app: the window's look and feel is the
app's own class and not a copy of it.

**The suite has teeth.** Changing the app's design font size in the class
(from 16 to 12) makes two checks fail: "the button's font is the design
size" and "the fonts follow the layout's scale". Nothing else.

**Two facts the suite found.** The layout's scale at 1280x800 is 0.779, not
1.0 - the toolbar does not fit at that height - so the app's button font is
12.46 px there and the design size is only reached in a taller window. And
an image has to be read after the `Graphics` that drew into it has gone: a
pixel read while the graphics is still alive reads the image before the
draw, which is why the suite's first draft found no pixels at all.

**The edge.** The class is a JUCE class by nature, so the header is not one
of the gate's JUCE-free groups. The gate's five groups are the same five as
before this phase; adding the look and feel to the checker's list is R8's
business, and the suite pins the class instead.

**What is not covered yet.** The colours are not in the class: the theme
registry owns the named roles, and the app's other colours - the panels'
text, the knobs, the buttons - are still their own literals. The typography
is not a token: the fonts are sizes that scale, with no named family, weight
or size in the registry yet. There is one theme. `Source/UpicTheme.h` is
still small: it holds the arcs' palette and the window's background colour,
and the arcs' colours are the waves' data.

The boundary, the fonts and what stays with the window are described in
[`look-and-feel.md`](look-and-feel.md).

Gate: app selftest 3,894/3,894, the look and feel's own suite 13/13, the
registry's own suite 23/23, the score render's own suite 73/73, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5
rules / 0 violations (80 source files).

### R5.23 record (2026-11-29)

The controls' look has an owner in the theme.

The characterization commit is `f4ed294`, the move `f1de4fd`.

| Measure | Before | After |
|---|---|---|
| the sliders' look | four copies of the five colours (the main window and three panels) | one `SliderLook`, read by the four sites |
| the button's face | ten copies across seven panels | one `buttonFace` |
| the knob's disc and pill | six literals in `Source/Knob.h` | one `KnobLook` |
| the knob's value editor | four literals in `Source/Knob.h` | one `EditorLook` |
| the controls' own suite | 0 checks | 31 checks |
| the registry's own suite | 23 checks | 24 checks |
| the source files | 80 | 81 (the suite is a new translation unit) |

**The suite came first.** Twenty-seven checks joined a new suite
(`Source/SelfTests/SelfTestControlTheme.cpp`) before the move. It reads the controls
through the components that own them:

- six sliders, by their five colour ids: the mixer's gain, the group panel's
  gain and transpose, the performance view's tempo, the window's master and
  the settings overlay's OSC port;
- ten button faces across the seven panels that paint one;
- the knob's disc, by four pixels - the body's top and bottom, the rim and
  the track's arc;
- the knob's value pill, by two pixels - its fill and its frame;
- the knob's value editor, by its four colour ids.

It also pins the look's coincidences: the slider's groove and its frame are
the same colour, the knob's editor repeats the slider's text and accent, its
selection is that accent at `0x33` alpha, and the knob's body has two ends.

**The move.** `Source/ThemeRegistry.h` grew four structs - `SliderLook`,
`KnobLook`, `EditorLook` and `ControlLook` - and `Theme` grew a ninth slice,
`controls`. `Source/ControlTheme.h` is the door: `using Look = ControlLook;`
and `look()` returning the active theme's slice, JUCE-free. The four slider
blocks, the ten button faces and the knob's ten colours - four for the disc,
two for the pill, four for the editor - now read the door. The buttons' *on*
colours - the mute's red, the solo's green, the play's green, the stop's and
the record's reds - are the buttons' meaning, not the chrome, and stay with
the buttons. The move added four
checks that the theme's table holds the look the controls paint; the
registry's suite grew by one (the controls' table) and its doors check now
covers nine doors.

**The suite has teeth.** A one-step change to the slider's groove
(`0xff4a4a5c` to `0xff4a4a5d`) and to the knob's body top (`0xff313146` to
`0xff313147`) makes ten checks fail: the registry's table check, the slider's
and the knob's theme checks, all six slider probes, and the pre-existing "all
the numeric sliders wear the same colours" check over all 28 sliders. The
controls read the table, so the widgets move with it.

**A fact the suite found.** The knob's disc gradient is drawn by JUCE's
packed-byte tween, which biases the dark end by a few steps: the bottom pixel
reads a little darker than the role's value. The suite pins the top exactly
and the bottom with a tolerance of 4, and leaves the role's exact value to
the theme's table. The old `SelfTestUi.cpp` check over all 28 sliders stays
green, and now also proves the wiring beyond the suite's six named probes.

**The edge.** The header is a description - the roles as value sets, one set
per theme - with no widgets, no document and no JUCE:

```cpp
namespace upic
{
    struct SliderLook { std::uint32_t background, track, thumb, text, outline; };
    struct KnobLook   { std::uint32_t bodyTop, bodyBottom, rim, track, pill, pillBorder; };
    struct EditorLook { std::uint32_t background, text, outline, highlight; };
    struct ControlLook
    {
        SliderLook slider;
        std::uint32_t buttonFace;
        KnobLook knob;
        EditorLook editor;
    };
}
```

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the theme headers to
the checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The panels' text levels are the typography's
business. The plot surface (`0xff2a2a36`), the arc list's selected row
(`0x30ffffff`) and the sample panel's signal line (`0xff9a9aa5`) are other
surfaces' roles and are not in this slice. The buttons' on colours are
semantic and stay with their buttons. There is one theme: the historical
theme (the review's R056) was skipped by instruction. `Source/UpicTheme.h`
still holds the arcs' palette and the window's background colour, and the
arcs' colours are the waves' data.

The boundary, the roles and what stays with the widgets are described in
[`control-theme.md`](control-theme.md).

Gate: app selftest 3,926/3,926, the controls' own suite 31/31, the registry's
own suite 24/24, the look and feel's own suite 13/13, the score render's own
suite 73/73, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5
SUCCESS, boundaries 5 rules / 0 violations (81 source files).

### R5.24 record (2026-11-29)

The app's text has an owner in the theme.

The characterization commit is `545400d`, the move `c536d1d`.

| Measure | Before | After |
|---|---|---|
| the text's look | twenty-three label sites and four drawn-text sites | one `TextLook`, read by all of them |
| the labels' levels | white, `0xffc9c9d4`, `0xff7a7a86`, `0xff9a9aa5` as literals | `strong`, `secondary`, `dim`, `hint` |
| the lists' row text | `0xffd0d0d8` in three panels | one `row` level |
| the text's own suite | 0 checks | 18 checks |
| the registry's own suite | 24 checks | 25 checks |
| the source files | 81 | 82 (the suite is a new translation unit) |

**The suite came first.** Fifteen checks joined a new suite
(`Source/SelfTests/SelfTestTextTheme.cpp`) before the move. It reads the text through
the components that own it:

- 23 labels, by their colour id: the window's toolbar labels (the scrub
  row's four, the grain, the drag smoothing and the clock), the OSC and live
  rows, the score view bar's readout, the material's labels (the slot, the
  reference, the pitch and the gain), the voice label, the score view bar's
  point labels, the keyboard's and the material's hints, the status line and
  the sample panel's info label;
- the three lists' row text and the sample panel's empty message, by their
  pixels.

It also writes down the look's relationships: the levels are apart, and the
status line's hint is the score canvas's hint - the same colour today, and a
theme is free to let them differ.

**The move.** `Source/ThemeRegistry.h` grew `TextLook` and `Theme` grew a
tenth slice, `text`. `Source/TextTheme.h` is the door: `using Look =
TextLook;` and `look()` returning the active theme's slice, JUCE-free. The
twenty-three label sites and the four drawn-text sites now read the door. The
outliers stay where they are, each for a reason: the OSC status label's
`0xff9a9aa6` is one step from the hint level, the MIDI and OSC section
labels wear their own accents, the wave shape buttons' captions are white on
the wave's own colour, the score view bar's editors keep their own empty-text
colour, the arc list has a palette of its own, the plot axis labels are one
step from the dim level, and the sample panel's signal line is a line, not
text. The move added three checks that the theme holds the text and that its
levels stay apart; the registry's suite grew by one (the text's table) and
its doors check now covers ten doors.

**The suite has teeth.** A one-step change to the secondary level makes six
checks fail: the registry's table check, the theme's own table check and the
four label checks that read that level. A gross change to the row level - the
lists' text - makes the three list checks fail as well, because the lists
draw their rows' text in the level's colour.

**A fact the suite found.** A drawn glyph is read by its pixels, and a
glyph's core is the text's own colour while its edges are blends: the pixel
checks therefore carry a tolerance of three, and a one-step drift in a
drawn colour is caught by the theme's table rather than by the pixels. The
score view bar's editors keep their own empty-text colour, because an
editor's placeholder is drawn over its children and a headless render does
not draw it.

**The edge.** The header is a description - the levels as a value set, one
set per theme - with no widgets, no document and no JUCE:

```cpp
namespace upic
{
    struct TextLook
    {
        std::uint32_t strong = 0;
        std::uint32_t secondary = 0;
        std::uint32_t row = 0;
        std::uint32_t hint = 0;
        std::uint32_t dim = 0;
    };
}
```

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the theme headers to
the checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The fonts are not named: they are sizes that
scale, and the look and feel owns them for now. The arc list's palette, the
plot's guide lines and the wave and envelope editors' captions are other
surfaces' own. There is one theme: the historical theme (the review's R056)
was skipped by instruction.

The boundary, the levels and what stays with the text's owners are described
in [`text-theme.md`](text-theme.md).

Gate: app selftest 3,945/3,945, the text's own suite 18/18, the registry's
own suite 25/25, the controls' own suite 31/31, the look and feel's own suite
13/13, the score render's own suite 73/73, golden render `0x6d7571bdd80e3cd9`
unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke
22/22, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations (82
source files).

### R5.25 record (2026-11-30)

The arc list's palette has an owner in the theme.

The characterization commit is `70ffc34`, the move `90b5dfb`.

| Measure | Before | After |
|---|---|---|
| the arc list's palette | thirteen literal sites in one header | one `ArcListLook`, read by all of them |
| the panel's frame and header | `0xff24242c`, `0xff6a6a76` as literals | `frame`, `header` |
| the rows' titles and columns | `0xffd6d6e0`, white, `0xff9a9aa8`, `0xffe8e8f0` | `rowTitle`, `rowTitleSelected`, `rowColumn`, `rowColumnSelected` |
| the selected row's fill | `0x30ffffff` as a literal | `selectedRow` |
| the two per-arc controls | seven literals | `rev` (four roles), `mode` (three roles) |
| the arc list's own suite | 0 checks | 19 checks |
| the registry's own suite | 25 checks | 26 checks |
| the source files | 82 | 83 (the suite is a new translation unit) |

**The suite came first.** Eighteen checks joined a new suite
(`Source/SelfTests/SelfTestArcListTheme.cpp`) before the move. It paints the panel
off-screen and reads the palette by its pixels. The panel's scale is one when
it is 620 tall, so the rows land where the probes expect them: the column
header is 14 tall, a row is 20, a group header is 22, and the first row
starts at y = 20.

It reads the frame, the column header and the selected row's wash; the rows'
titles and their columns, plain and chosen; the Rev box's face when the arc
is reversed and when it is not, its frame and the ink of its "R"; the mode
box's face, its frame and its caption; and the group header's accent, to say
that the group's colour is the kind's own.

It also writes down the palette's relationships: the rows' two levels are
apart, the selected row's fill is a wash rather than a colour of its own, and
the two boxes wear different faces.

**The move.** `Source/ThemeRegistry.h` grew `RevLook`, `ModeLook` and
`ArcListLook`, and `Theme` grew an eleventh slice, `arcList`.
`Source/ArcListTheme.h` is the door: `using Look = ArcListLook;` and
`look()` returning the active theme's slice, JUCE-free. The thirteen literal
sites now read the door. What stays with the panel: the layout (the columns'
widths, the row heights, the header's titles and the padding), the group's
accent (the kinds' data, as the arcs' palette is the waves' data) and the
panel's background (the window's background). The move added one check - that
the theme holds the palette; the registry's suite grew by one (the arc list's
table) and its doors check now covers eleven doors.

**The suite has teeth.** A one-step change to the Rev box's face makes three
checks fail: the registry's table check, the theme's own table check and the
box's own face check, which reads the face exactly. A five-step change to the
rows' title makes the title's pixel check fail as well. Both were run: the
registry was perturbed, the suite was rebuilt, and four checks failed.

**Two facts the suite found.**

- **The panel did not include what it used.** `Source/ArcListPanel.h` called
  `upic::uiBackground()` without including `Source/UpicTheme.h`; it worked
  because every translation unit that included the panel had included
  `UpicTheme.h` first. The header now includes it.
- **A one-pixel frame is read where it is drawn.** A rounded box's frame is a
  stroke over its own face, at half coverage, so the frame's colour is read
  as the blend of the two - `face.overlaidWith (frame.withAlpha (0.5f))` -
  and the software renderer agrees with that arithmetic exactly. The filled
  faces are read exactly, and a drawn glyph's core carries its colour while
  its edges are blends, so the text is read with a tolerance of one.

**The edge.** The header is a description - the palette as a value set, one
set per theme - with no widgets, no document and no JUCE:

```cpp
namespace upic
{
    struct ArcListLook
    {
        std::uint32_t frame = 0;
        std::uint32_t header = 0;
        std::uint32_t selectedRow = 0;
        std::uint32_t rowTitle = 0;
        std::uint32_t rowTitleSelected = 0;
        std::uint32_t rowColumn = 0;
        std::uint32_t rowColumnSelected = 0;
        RevLook rev;
        ModeLook mode;
    };
}
```

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the theme headers to
the checker's list is R8's business, and the suite pins the header instead.

**What is not covered yet.** The fonts are not named: they are sizes that
scale, and the look and feel owns them for now. The plot's guide lines and
the wave and envelope editors' captions are other surfaces' own. There is one
theme: the historical theme (the review's R056) was skipped by instruction.

The boundary, the roles and what stays with the arc list are described in
[`arc-list-theme.md`](arc-list-theme.md).

Gate: app selftest 3,965/3,965, the arc list's own suite 19/19, the
registry's own suite 26/26, the controls' own suite 31/31, the text's own
suite 18/18, the look and feel's own suite 13/13, the score render's own
suite 73/73, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval strictness 5
SUCCESS, boundaries 5 rules / 0 violations (83 source files).

### R5.26 record (2026-11-30)

The app's type has an owner in the theme.

The characterization commit is `617992d`, the move `54d565d`.

| Measure | Before | After |
|---|---|---|
| the app's type | eighty-two type sites in eighteen files | one `TypeLook` of sixteen steps, read by all of them |
| the sizes written as literals | seventy-two | none |
| the panels' titles | 14 bold, at every site | `title` |
| the sections' labels | 12 bold, at every site | `section` |
| the rows' text | 12 plain, at every site | `body` |
| the hints | 12.5 bold, at every site | `hint` |
| the plots' captions | 10 plain, at every site | `caption` |
| the buttons' and the toggles' sizes | 16 and 15 in the look and feel | `button` and `control` |
| the type's own suite | 0 checks | 43 checks |
| the registry's own suite | 26 checks | 27 checks |
| the source files | 83 | 84 (the suite is a new translation unit) |

**The suite came first.** Thirty-four checks joined a new suite
(`Source/SelfTests/SelfTestTypeTheme.cpp`) before the move. It reads the type through
the fonts themselves, not through pixels: JUCE's `Graphics` takes a graphics
context and the context's `setFont` is virtual, so a context that writes
nothing and remembers the type it is given sees exactly what a panel draws
with. It reads the twelve panels and the score canvas (with and without its
grid), the window's and the panels' labels, the look and feel's four fonts and
the knob's caption, and it writes down the scale's relationships: no two steps
are alike, and five sizes carry both a plain and a bold step.

**The move.** `Source/ThemeRegistry.h` grew `TypeStep` and `TypeLook` and
`Theme` grew a twelfth slice, `type`. `Source/TypeTheme.h` is the door:
`using Look = TypeLook;`, `look()` returning the active theme's slice,
`options (step, scale)` and `font (step)`. The eighty-two type sites now read
the door, and the seventy-two literal sizes are gone from the production
code. The scales and the clamps stay with their owners: the button's font is
the button's design size scaled by the layout and clamped to 8..16 px, the
toggle's to 8..15 px, the score view bar's readout is the small bold step
scaled by the bar and floored at 9 px, the knob's caption is its design size
scaled by the knob and clamped to 7..13 px, and the sidebar's hints are
clamped to 8..12.5 px. The move added nine checks that pin the edge against
the app - the panels' recorded type is the theme's steps, step for step, the
labels wear the theme's steps, the look and feel's controls wear the theme's
design sizes and the theme's sixteen steps are all apart. The registry's
suite grew by one (the type's table) and its doors check now covers twelve
doors.

**The suite has teeth.** A one-step change to the rows' text (12 plain →
12.5 plain) makes seven checks fail: the registry's table check, the three
panels' type checks that wear that step, the arc list's type check, and the
two label checks that read that step. It was run: the registry was perturbed,
the suite was rebuilt, and seven checks failed.

**Three facts the suite found.**

- **A font is a JUCE type, so the door is not JUCE-free.** The registry holds
  a number and a flag, and the whole scale can be checked without a window;
  the door hands out `juce::Font`s, so it has to speak JUCE. It is the one
  door of the twelve that does.
- **`Graphics::setFont (float)` inherits.** It takes the font in force and
  changes its height, so the typeface, the flags and the metrics kind come
  from the font that was already there. The wave and the envelope editors set
  their captions' *size* only, and the weight they inherit is the weight the
  panel had before - the move had to keep that.
- **JUCE's default font is 14 pt plain.** The sample panel's "No material in
  this slot" message is drawn with it, because that panel sets no font of its
  own, and it stays that way.

**The edge.** The registry's slice is JUCE-free - a step is a size and a
weight, and nothing more:

```cpp
namespace upic
{
    struct TypeStep
    {
        float size = 0.0f;
        bool bold = false;
    };

    struct TypeLook
    {
        TypeStep title, warningTitle, warningCaption, heading, section,
                  body, hint, small, smallBold, caption, scoreLabel,
                  knobCaption, columnHeader, arcTag, control, button;
    };
}
```

The door is the exception, and it is the reason this phase's note says so:
`Source/TypeTheme.h` is **not** one of the gate's JUCE-free groups, because
it hands out `juce::FontOptions` and `juce::Font`. The gate's five groups are
the same five as before this phase; adding the theme headers to the checker's
list is R8's business, and the suite pins the header instead.

**What is not covered yet.** There is no named typeface: a step is a size and
a weight, and the family is the platform's default. There is no line height
and no letter spacing. The plot's guide lines are drawn, not typed, and the
wave and envelope editors' captions are the `small` and `caption` steps now.
There is one theme: the historical theme (the review's R056) was skipped by
instruction; with the values in one table per theme, it would be a second
value set.

The boundary, the roles and what stays with the type's owners are described
in [`type-theme.md`](type-theme.md).

Gate: app selftest 4,009/4,009, the type's own suite 43/43, the registry's
own suite 27/27, the arc list's own suite 19/19, the controls' own suite
31/31, the text's own suite 18/18, the look and feel's own suite 13/13, the
score render's own suite 73/73, golden render `0x6d7571bdd80e3cd9` unchanged,
legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 22/22, pluginval
strictness 5 SUCCESS, boundaries 5 rules / 0 violations (84 source files).

### R6.1 record (2026-11-30)

The transport's state has an owner.

The characterization commit is `aca31d9`, the move `b6e1662`.

| Measure | Before | After |
|---|---|---|
| the transport's state | one atomic in `MainComponent` | one atomic in `TransportStateMachine` |
| the table that moves it | six places in the shell | one place: `Source/TransportStateMachine.h` |
| the Play column | `MainComponent::startPlayback()` | `TransportStateMachine::play()` |
| the Stop column | `MainComponent::stopPlayback()` | `TransportStateMachine::stop()` |
| the fade edges | two compare-exchanges in `applyTransportGain()` | `startCompleted()`, `stopCompleted()` |
| the device-restart edge | `MainComponent::prepareToPlay()` | `TransportStateMachine::prepare()` |
| the run-ended edge | five stores in `MainComponentAudio.cpp` | `TransportStateMachine::runEnded()` |
| the piece-replaced edge | a store in `MainComponentPiece.cpp` | `TransportStateMachine::reset()` |
| the transport's own suite | 0 checks | 68 checks |
| the source files | 84 | 85 (the suite is a new translation unit) |

**The suite came first.** Forty-one checks joined a new suite
(`Source/SelfTests/SelfTestTransportMachine.cpp`) before the move. They write the
machine's facts down at the level the machine will own them: the four states
and the three questions the rest of the code asks of them; the two fades'
lengths (the 30 ms ramp completes on the third 512-sample block at 44.1 kHz
and on the first at 8 kHz); the device-restart edge; the run-ended edge; the
piece-replaced edge; and the idle Stop, which is a no-op for the state *and*
for the message playhead.

**The move.** `Source/TransportStateMachine.h` is a new, JUCE-free header: the
four states, the two requests, the two fade edges and the three edges that are
not fades, around one atomic. `MainComponent` holds the machine and asks it.
The shell keeps the gain envelope (the ramp, its 30 ms length and its
continuity), the engine reset, the playhead, the button, the score and the
mailbox.

**The suite has teeth.** Two perturbations of the machine - Play from Stopping
storing `Starting` instead of `Playing`, and a preparation settling `Starting`
to `Stopped` instead of `Playing` - make 11 of the 4,077 checks fail: R0's
table, the F1 fade check, the characterization's cancel and preparation
checks, the machine's table and edge checks, and the app's walk. It was run:
the machine was perturbed, the suite was rebuilt, and eleven checks failed.

**Three facts the suite found.**

- **The side effects have to come before the state.** A Play rewinds the
  playhead and re-anchors the voices; if the audio thread could see `Starting`
  first, it would render a block of the old run under the new state - at the
  end of a page, that ends the page again. So `play()` takes a preparation
  callback, runs it first and tells it what the request does.
- **The page's end is not a fade.** The run-ended edge stops the transport at
  once: the suite watches every block and never sees `Stopping`, and the page
  ends inside its own blocks. A fade would have spent three more blocks in
  `Stopping`.
- **The idle Stop does not sync the playhead.** A plain Stop click while the
  transport is stopped is a no-op for the state *and* for the message
  playhead; only the stop the audio thread posts knows where the run landed.
  Syncing on a plain click would overwrite a scrub with the last playback
  position.

**The edge.** The machine is JUCE-free - four states, five outcomes and one
atomic, and nothing else:

```cpp
namespace upic
{
    enum class TransportState : int
    {
        stopped = 0, starting = 1, playing = 2, stopping = 3
    };

    enum class TransportOutcome
    {
        ignored, started, resumed, fading, idle
    };

    class TransportStateMachine
    {
    public:
        TransportState state() const noexcept;
        bool active() const noexcept;
        bool stopping() const noexcept;

        template <typename Prepare>
        TransportOutcome play (Prepare&& prepare);
        TransportOutcome stop() noexcept;

        bool startCompleted() noexcept;
        bool stopCompleted() noexcept;

        TransportState prepare() noexcept;
        void runEnded() noexcept;
        void reset() noexcept;

    private:
        std::atomic<int> state_ { (int) TransportState::stopped };
    };
}
```

The machine is **not** one of the gate's JUCE-free groups: the gate's five
groups are the same five as before this phase, and adding this header to the
checker's list is R8's business. The suite pins the header instead.

**What is not covered yet.** The gain envelope is still the shell's: the
machine knows the fades' *edges*, not the ramp. The sequence transport is a
different transport, with its own clock and its own words. There is no session
id: the machine's compare-exchanges reject the stale *fade* completion, but a
session number is not there yet. The preparation state and the callback gate
are separate owners, and R6 has not reached them.

The boundary, the table and what stays with the shell are described in
[`transport-state-machine.md`](transport-state-machine.md).

Gate: app selftest 4,077/4,077, the transport's own suite 68/68, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin
0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5 rules /
0 violations (85 source files).

### R6.2 record (2026-11-30)

The snapshot publication has an owner.

The characterization commit is `94c03eb`, the move `7d0960b`.

| Measure | Before | After |
|---|---|---|
| the handover | `SnapshotHandover<ModelSnapshot> snapshots` in the shell | `SnapshotPublisher::handover_` |
| the reader's live pointer | `ModelSnapshot* liveSnapshot` in the shell | `SnapshotPublisher::liveSnapshot_` |
| the policy's epoch | `uint64_t lastPublishedEpoch` in the shell | `SnapshotPublisher::lastEpoch_` |
| the policy's clock | `uint64_t lastModelPublishMs` in the shell | `SnapshotPublisher::lastPublishedMs_` |
| the count | `std::atomic<int> snapshotPublishCount` in the shell | `SnapshotPublisher::publishCount_` |
| the publisher's table | four files in the shell | one place: `Source/SnapshotPublisher.h` |
| the reader's take | `snapshots.take(liveSnapshot)` | `snapshotPublisher.take()` |
| the reader's retirement | `snapshots.retireReader(liveSnapshot)` | `snapshotPublisher.retireReader()` |
| the publisher's own suite | 0 checks | 45 checks |
| the source files | 85 | 86 (the suite is a new translation unit) |

**The suite came first.** Twenty checks joined a new suite
(`Source/SelfTests/SelfTestSnapshotPublisher.cpp`) before the move. They write the
publication's facts down at the level the owner will own them: the handover
(the reader takes the newest snapshot, keeps the last one when nothing new
came, and the writer - never the reader - frees what the reader retired), the
policy (the epoch signal and the 2 s safety net), the count, the load that
publishes at once, and the real-time invariant - the reader's path neither
allocates nor frees.

**The move.** `Source/SnapshotPublisher.h` is a new header that carries JUCE
with it: the handover, the policy, the count and the reader's three doors.
`MainComponent` holds the publisher and asks it - the timer asks whether the
model is due, the audio thread takes the newest snapshot, the shutdown retires
the reader and clears the handover. The shell keeps the snapshot's content and
builds it exactly as before.

**The suite has teeth.** Two perturbations of the publisher - the policy losing
the epoch signal (only the 2 s safety net speaks), and the shell publishing
unconditionally instead of asking the publisher - make 6 and 4 of the 4,122
checks fail. It was run: the publisher was perturbed, the suite was rebuilt, and
six checks failed; then the shell was perturbed, the suite was rebuilt, and
four checks failed.

**Three facts the suite found.**

- **The publication needs the epoch and the clock together.** The epoch says
  which model the snapshot was built from and the clock starts the safety net's
  2 s. They are the publication's own facts, so `publish()` takes both: the
  shell cannot publish a snapshot without saying which model it came from.
- **The reader's pointer belongs with the handover.** The reader's live pointer
  and the writer's handover are one contract - the pointer is the handover's
  other half - and the publisher now holds both.
- **The app's tick must follow the publisher's answer, not its own.** The timer
  used to compare the epoch and the clock itself. It now asks, and the suite
  pins that the app publishes exactly when the publisher says the model is due
  - and the check is written as an implication, so it does not depend on how
  long the machine took to get there.

**The edge.** The publisher is a door, not a leaf - it speaks the model's
snapshot type, so it carries JUCE with it:

```cpp
namespace upic
{
    class SnapshotPublisher
    {
    public:
        static constexpr std::uint64_t kSafetyNetMs = 2000;

        // the writer: the message thread
        void publish (ModelSnapshot* snapshot, std::uint64_t epoch,
                      std::uint64_t nowMs);
        bool shouldPublish (std::uint64_t epoch, std::uint64_t nowMs) const;
        int publishCount() const;

        // the reader: the audio thread
        ModelSnapshot* take();
        void retireReader();
        void clear();

    private:
        SnapshotHandover<ModelSnapshot> handover_;
        ModelSnapshot* liveSnapshot_ = nullptr;   // audio thread only
        std::uint64_t lastEpoch_ = 0;             // message thread
        std::uint64_t lastPublishedMs_ = 0;       // message thread
        std::atomic<int> publishCount_ { 0 };
    };
}
```

The publisher is **not** one of the gate's JUCE-free groups: the gate's five
groups are the same five as before this phase, and adding this header to the
checker's list is R8's business. The suite pins the header instead.

**What is not covered yet.** The ordinary preview's own handover and the
extraction preview's generation are still the shell's, and so are the preview
routes - they are the preview router's business (R6.3). The audio thread's own
orchestration is the last of R6's four steps. There is no publication id: the
publisher does not number its publications.

The boundary, the policy and what stays with the shell are described in
[`snapshot-publisher.md`](snapshot-publisher.md).

Gate: app selftest 4,122/4,122, the publisher's own suite 45/45, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin
0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5 rules /
0 violations (86 source files).

### Audit F1 + F3 record (2026-12-01)

The Android build links again, and the next drift is a red check.

**The problem.** `Builds/Android/app/CMakeLists.txt` is Projucer-generated
and committed, so it carried a snapshot of the project's file list from
`b5368b1` (2026-11-26), when the repository held exactly 27 `.cpp` files and
the list was complete. The next commit that added a `.cpp` - `0003f33` -
took the repository to 28 and broke the Android build: the link failed with
21 undefined symbols, the four extracted engines' and the split self-tests'
among them. Every `.cpp` added by R0 through R8 was invisible to the Android
build, and 25 CI runs were red.

**The fix.** The list is not read out of the generated file - it is derived
from `UPICuitous.jucer`, which is the source of truth:

| Piece | What it does |
|---|---|
| `scripts/android_sources.ps1` | reads the `.jucer's` `Source/` files and writes them into the generated file's two lists (the compile units and the `HEADER_FILE_ONLY` ones) - idempotent, and it leaves the JUCE entries alone |
| `scripts/fix_android.ps1 -SyncSources` | rebuilds the list and changes nothing else; the full repair does it too |
| `scripts/check-boundaries.ps1` (B6) | asks whether every `.cpp` on disk is in the list the Android build uses; the checker's own tests grew from 20 to 28 |
| the workflows | the Android job and the release job sync the list before they build; a new `boundaries` job runs the check, and the Windows job runs it too |

The generated file is never edited by hand - the script writes it, the same
way the Projucer does. The snapshot in the repository may lag; the build
never uses a lagging list, and the rule that matters is B6's: every `.cpp`
on disk is in the list the build uses.

**The proof.** The debug APK builds and links again from a clean tree: the
sync takes the list from 69 entries (27 `.cpp` and 42 headers) to 220 (90
`.cpp` and 130 headers), `assembleDebug` finishes in 2 m 8 s (x86_64 only -
the CI builds four ABIs), the APK is 46.4 MB, and the 21 symbols the link
was missing are defined in `libjuce_jni.so`: `upic::layout::layoutCards`,
`upic::layout::layoutTabStrip`, `upic::score_render::paint`,
`upic::runArcChecks`, `upic::runDomainChecks` and the rest.

The gate is unchanged otherwise: app selftest 4,267/4,267, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries
6 rules / 0 violations (90 source files).

### UPIC-278 record (2026-12-01)

A restart no longer costs two device choices.

**The problem.** The app kept no settings file at all: the audio device and
the MIDI input were chosen fresh on every launch. The Kanso card (UPIC-278)
asked for one small store - `juce::ApplicationProperties`, the same file the
session settings already use - to remember the audio device's type, output
and input, and the MIDI input's device.

**The shape.** The choice is data, and the data lives at an edge of its own
(`Source/DeviceSettings.h`): the four names, the codec the store speaks
(`choiceToVar` / `choiceFromVar`, tolerant of anything that is not an
object), and the decision about what can still be used (`resolve`, a pure
function of the saved choice and what is plugged in now).

| what is gone | what happens |
|---|---|
| the device *type* | the whole audio choice goes with it - the platform's default device opens |
| the output device | the type stays, that type's default output takes its place |
| the input device | the type stays, that type's default input takes its place |
| the MIDI device | nothing - the MIDI choice is independent of the audio one |

The audio half travels as the **platform's own state** - JUCE's `DEVICESETUP`
XML (`deviceType`, `audioOutputDeviceName`, `audioInputDeviceName`), which
`initialise(..., savedState, true)` already reads. The app therefore does not
invent a second format for the audio device. The MIDI half is stored by
**identifier** and reopened through `MidiHub::open`, because that is the only
identifier the hub has ever used (two MIDI devices can share a name).

**The restore happens before the first open.** The saved choice is turned
into the platform's state while the shell is still being built, and the state
waits for the device: the saved device is the one that opens, not the default
one first and the saved one afterwards. The choices are saved at the three
points where they can change - the audio overlay's OK button, the MIDI list's
change, and the app's destructor (which runs before the device is closed, so
the names are still there).

**The bug the phase found.** Enabling the live input re-opens the device with
two input channels, and the old call (`initialise(2, 2, nullptr, true)`)
resets the device *within the current type* to that type's default - so the
user's chosen output was silently replaced. This was measured, not assumed
(a scratch JUCE probe on the development machine, which has four Windows
Audio outputs):

| the call | the device that is open afterwards |
|---|---|
| the user picks "Steam Streaming Microphone" | Steam Streaming Microphone |
| `initialise(2, 2, nullptr, true)` (the old re-open) | **Realtek speakers - the choice is lost** |
| `initialise(2, 2, nullptr, true, "", &currentSetup)` (the new one) | Steam Streaming Microphone - the choice is kept |
| `initialise(0, 2, state.get(), true)` (the restore) | Steam Streaming Microphone |

The adapter therefore re-opens with the setup of the device that is open now
(`preferredSetupOptions`), and falls back to the platform's default device
when that device is gone.

**The selftest never opens a saved device.** The store is read and written
only when the persistence is on; the app turns it on (`Source/Main.cpp`), the
selftest and the plugin never do. Two of the new checks say so out loud
(`the selftest does not persist the session settings`,
`the selftest never opens a device from the store`), and the MIDI half is
watched through the hub's own seams, so no MIDI device is needed either.

**The proof.** 14 new checks (8 for the shape and the decision, 6 for the
app's own use of it): the choice survives the store's round trip; a value
that is not an object is an empty choice; a choice that still fits is kept; a
gone output, a gone input and a gone type each fall back as the table says;
the MIDI choice is independent; the selftest's store is untouched; the saved
MIDI device is opened by its identifier; a gone device type opens no device;
and the remembered choice carries the type, the output, the input and the
MIDI device.

Gate: app selftest 4,281/4,281, golden render `0x6d7571bdd80e3cd9` unchanged,
legacy fixture `8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39,
pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations (90 source
files). The design note is [`device-settings-edge.md`](device-settings-edge.md).

### The bank cards' buttons record (2026-12-01)

New no longer puts the new row underneath the buttons.

**The problem.** The amplitude-table bank (`AmpTableEditor`) and the arc
groups (`GroupPanel`) painted their list over the whole column and placed the
New / Dup / Del row after the last painted row: `resized()` took
`bank.size() * rowH + 4` off the top of the column and put the buttons at
that edge. The two halves only agreed while the bank was empty. `setBank()`
only repaints - it does not call `resized()` - so after New the fresh row was
painted at the same y as the buttons and, because buttons are child
components, the row disappeared behind them. The opposite case was worse: a
bank that filled the column (16 amplitude tables, 64 groups) made the button
row take the leftover height, which is zero, so New, Dup and Del were still
"inside" the card but had no height and could not be clicked or seen.

**The fix.** The row no longer depends on the bank size, and the list no
longer owns the whole column. Both headers now say it the way
`ChannelPanel` does since L3:

| piece | meaning |
|---|---|
| `listColumn()` | the bank's whole column - the content edge the card padding leaves |
| `listRect()` | the column without `listButtonH + 4` (28 px + gap) - the rows' area, and nothing else |
| `resized()` | `listColumn().removeFromBottom (listButtonH)` and the three (two) buttons share it |
| `setBank()` | still only repaints; the geometry it paints into no longer moves when the bank grows |

The painted list and the hit rectangles both read `listRect()`, so a row can
no longer land in the strip the buttons own, and a full bank scrolls past the
last row that fits instead of eating the buttons.

**The checks.** `runOverlayListChecks` lives in
`Source/SelfTests/SelfTestControlTheme.cpp` - the Android source list is frozen, so the
suite goes into an existing compile unit rather than a new `.cpp` - and adds
12 checks. For each bank: the list of 3 rows stays clear of the buttons; New
grows it to 4 and the fourth row still stays clear; the buttons are exactly
28 px and inside `cardRect()`; the list's bottom is at or above the buttons'
top. A full bank in a small window (16 tables at 500x360, 64 groups at
840x600) must keep the buttons 28 px and the painted rows clear of them. The
R5.11 padding check in `SelfTestOverlayCard.cpp` now reads `listColumn()`
(the content edge) instead of `listRect()`, which from today means the rows'
area only.

**The proof.** The suite was run against the old layout first (the two panel
headers and `SelfTestOverlayCard.cpp` stashed, everything else in place):
6 of the 12 new checks failed, and the failures are the defect itself - "a
new amplitude table does not land under the buttons", "the amplitude tables'
list stops above the buttons" (`list bottom 514, buttons 146`), "the
amplitude tables' buttons survive a small window", "a new group does not
land under the buttons", "the group panel's list stops above the buttons"
(`list bottom 544, buttons 118`) and "the group panel's buttons survive a
full page". With the fix all 12 pass.

Gate: app selftest 4,293/4,293 (4,281 + the 12 checks), golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries
6 rules / 0 violations (90 source files).

### The toolbar bands record (2026-12-01)

The toolbar's cards are four bands, each starting at the left edge.

**The problem.** The cards were one continuous flow: v1.34.2 gave them an
order, but a row could carry the end of one group and the start of the next.
The user asked for four bands with the first card of each snapped to the
left side of the screen: (1) Transport, seq, Pages, Voice; (2) amp, mod, ch,
Sieve, Generator; (3) Tempo, Acceleration, Levels, Material, Magnets, Scrub
settings, Drag, Pitch; (4) Page, Clock, Status. File (Settings / Clear) is
not in the list; the user put it in band 1 before Transport.

**The fix.** `CardSpecification` carries a `band` index. `layoutCards()`
starts a new row whenever the band changes, so the band's first card lands
on the layout's left edge - the same x as the permanent strip - and the
remaining cards pack to its right, wrapping inside the band when the window
is narrow. `MainComponentLayout.cpp` owns the four band tables and uses them
for both the rank sort and each card's band; File is the first name in band
0. `SelfTestLayout.cpp` pins the order and the band edges.

**The taller toolbar.** Four bands need more rows than one flow. The fit
loop's minimum height only counted one editor height; in a narrow portrait
window the editors stack and share that height budget, so the first build
stopped shrinking while the wave editor had zero height. The loop now sees
the stack (the voice column and the 460 dp rule) and reserves two minimum
editor heights before it stops.

**The checks.** Ten new checks at the five viewports: each band's first card
is at `toolbarBounds.x`, and every band after the first starts below the
previous band's last card. The order tables in `SelfTestUi.cpp` and
`SelfTestSnapshot.cpp` follow the new order; the snapshot's same-row check
now pairs File and Transport.

**The proof.** The first run failed the tall-portrait wave-editor check
(`[10 1341 313 0]`, toolbar 1101 px at scale 0.846). With the stack-aware
fit check the wave editor is non-empty and the layout checks are green. The
app selftest is 4,301/4,303 in the loaded session: the two absolute
realtime-budget checks missed (96x and 98x of the 60x budget) while the
game in the foreground took the CPU; the benchmark's per-arc ratio check
passed, and so did the 500 ms Live-tab stopwatch on the later run. Re-run
the gate on an idle machine before release.

Gate: app selftest 4,301/4,303 (the two absolute realtime-budget checks
above), legacy fixture `8BF28ABA7975` unchanged, golden render
`0x6d7571bdd80e3cd9` unchanged (the toolbar only), plugin 0.38.0, smoke
39/39, pluginval strictness 5 SUCCESS, boundaries 6 rules / 0 violations
(90 source files). The engine note is
[`card-layout-engine.md`](card-layout-engine.md).

### The Sample card's two rows record (2026-12-01)

The Sample card follows the Pitch card: the slot row, then the edits row.

**The problem.** The Sample card was one flow of fifteen cells. The width
decided where the edits began, so the slot, its buttons, the pitch mode and
the four knobs shared the row and the edits (Norm, Fade, Reset, Mon,
Capture, Slot -> Wave, Extract) trailed wherever the wrap left them. The
user asked for the Pitch card's split: row 1 Slot, Load sample, Rev, Pitch;
row 2 Norm, Fade, Reset, Mon, Capture, Slot -> Wave, Extract.

**The fix.** The break is data, not code. `material_inspector::Cell`
already carries `newLine` (the Pitch card's break is the same field in
`frequency_inspector`), so the Sample description marks `Normalise` with
it; `MainComponentLayout.cpp` passes the flag on and the card engine
starts a row there. The engine's `std::stable_partition` puts the plain
cells before the knobs, so the knobs (Ref, level, grain, input) collect at
the end of the second row. No app code names the Sample tab: the edge says
where the row breaks and the engine obeys.

**The check.** `SelfTestMaterialInspector.cpp` adds "v1.35 the Sample card
is the slot row and the edits row". It clicks the Sample tab, reads the
cells of the card the layout built, groups them by their bottom edge and
compares the two rows cell by cell; a break in the wrong place fails with
the rows in the detail. The suite is 51 checks.

**The proof.** The gate's app selftest is 4,301/4,304: the new check
passes, and the three misses are timing checks under the foreground game -
"Live tab click does not open the audio device" (756 ms; the check allows
500 ms) and the two absolute realtime-budget checks (210x and 223x of the
60x budget), while the benchmark's two per-arc ratio checks passed (9.72x
and 10.21x, allowed 13x). The golden render `0x6d7571bdd80e3cd9` and the
legacy fixture `8BF28ABA7975` are unchanged. Re-run the gate on an idle
machine before release.

The plugin leg needed one compile job at a time: four parallel compilers
ran out of heap (C1060) on the loaded machine - not a code fault - so the
plugin was rebuilt with `--parallel 1`, the smoke test passed 39/39 and
pluginval strictness 5 was SUCCESS.

Gate: app selftest 4,301/4,304 (the three timing checks above), legacy
fixture `8BF28ABA7975` unchanged, golden render `0x6d7571bdd80e3cd9`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 6 rules / 0 violations (90 source files). The edge note is
[`material-inspector-edge.md`](material-inspector-edge.md).

### The Sample card's knob column record (2026-12-02)

The Sample card's four knobs stand in the card's right column, and the two
rows of buttons sit next to them.

**The problem.** The v1.35 card had the slot row and the edits row, and the
four knobs (Ref, level, grain, input) shared the edits row. A knob cell is
90 dp tall and a button is 26 dp, so the buttons were bottom-aligned in a
90 dp row: the card showed a band of nothing between the two rows (68 px at
the desktop size), and the space above the knob column was empty too. The
user saw the gap and asked for it to go.

**The fix.** The Pitch card already has the answer: a knob that spans the
card's rows takes the right column, and the rows beside it share the left
one. The card engine's span grew from one knob to a *group*: the cells that
carry `spansRows` and follow each other share the right column, each one as
tall as the column. The material description says so - the Sample card's
four knob cells carry `spansRows` - and the app passes the flag on. The
engine places the group; the app names no cell.

**The checks.** `SelfTestMaterialInspector.cpp` has two checks for the card:
"v1.35 the Sample card is the slot row and the edits row" (the two rows and
the knob column, read out of the built card) and "v1.36 the Sample card's
knobs are a column that spans the rows" (the knobs share a top and a
bottom, they stand side by side, the column starts at or above the slot row
and ends at or below the edits row, and the gap between the two rows is
smaller than a button). The suite is 52 checks.

**The proof.** The card engine is JUCE-free, so the geometry was checked
first with a throwaway harness that runs `layoutCards()` on the Sample
card's specification: the old engine and the new one place the Pitch card
identically, and they place the Sample card identically when no cell asks
to span. With the span, the card is 820x116 dp (it was 820x160), the slot
row ends 12 px above the edits row (it was 68 px), and the knobs stand at
the right from the body's top to its bottom.

The first run of the gate found the two rows on different baselines: the
spanner path centres a row's cells, and the slot row mixes captioned combos
with plain buttons, so the combos and the buttons ended 9 px apart. The
engine now centres a row whose cells have the same height (the Pitch card's
buttons) and shares the baseline of a row whose cells differ (the Sample
card's slot row) - the same rule the non-spanning path already follows.

Gate: app selftest 4,302/4,305 - the new v1.36 check and the rewritten
v1.35 check pass, and the three misses are the timing checks under the
foreground game: "Live tab click does not open the audio device" (677 ms;
the check allows 500 ms) and the two absolute realtime-budget checks (195x
and 206x of the 60x budget). The golden render `0x6d7571bdd80e3cd9` and the
legacy fixture `8BF28ABA7975` are unchanged. Re-run the gate on an idle
machine before release.

### The README screenshots record (2026-12-02)

The README's three app images show the shipped layout: the four toolbar
bands, and the Sample card's two rows with the knob column.

**The problem.** The images were captured before v1.35. The overview still
showed the old continuous flow of cards, and both Sample images still
showed the one-row Sample card. Re-capturing a live window would take the
focus from whatever is running in front - the user plays full-screen and
asked that the work never steal focus.

**The fix.** The app can render its own window offscreen.
`Source/Main.cpp` grew
`--screenshot <piece> <out.png> [tab] [scale] [hints] [playhead]`: it
creates `MainComponent`, sizes it to the 1280x800 desktop, loads the piece
through `loadFromURLForTest`, opens the named material tab and the hints
sidebar, and writes `createComponentSnapshot (bounds, true, scale)`.
Nothing is shown and nothing is captured; `setRecoveryAllowed (false)`
keeps the loaded piece from offering a recovery snapshot at the next start.
Two details were found in the first images: the Clock and Status cards were
blank because their labels are published by the app's timer and the mode has
no message loop - the mode now ticks `timerCallback()` once and re-flows;
and the scrub image needs the material time bar, so a playhead also calls
the existing `sampleExtractScrubForTest` hook.

`Tools/make_readme_screenshots.py` is the reproducible driver. It
synthesizes the demo piece - one 30 s page, a 1.6 s plucked string at
44.1 kHz whose Ref is middle C, 6 oscillator arcs, 4 sample arcs
(0.25x-4x, with curves so the ratio grid reads), 2 live arcs and 2 PM arcs
- and runs the app once per image: overview (Osc, hints off), sample arcs
(Sample, hints off), scrub audition (Sample, playhead 18 s). The images are
1600x1000 px: the old files' 1600 px width at the 1.25 display scale.

**The images.** The overview now shows the four bands with each band's first
card at the left edge (Voice and Generator wrap to their bands' next rows at
1280 dp), the Sample card's slot row, edits row and knob column, and the
clock/status text. The sample-arcs image shows four curved ratio arcs on the
0.125x-32x grid. The scrub image shows the playhead at 18.0 s and the
material time bar marker.

**The README.** The toolbar paragraph now describes the four bands instead
of the old continuous flow; the overview and sample-arcs captions mention
the bands, the wraps and the Sample card's rows/knob column; and a note says
the app images are rendered offscreen by the script.

**The gate.** App selftest 4,305/4,305, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
boundaries 6 rules / 0 violations (90 source files). The plugin is untouched
- `Source/Main.cpp` is not part of its target list - so the plugin
smoke/pluginval leg was not re-run for this phase.

### The Sample selftest's Android text record (2026-12-02)

The two new Sample-card checks build on Android again.

**The problem.** Both checks write their failure detail through
`juce::String::operator<<`, and both streamed a `size_t` into it:
`rows.size()` in v1.35, and `slotRow.size()`, `editsRow.size()` and
`knobCells.size()` in v1.36. MSVC, macOS clang and gcc accept the insertion;
Android's clang finds it ambiguous between the integer and `double`
overloads and stopped the Android job at
`SelfTestMaterialInspector.cpp:426` and `:504` on the run for `bf41587`.
The two-rows commit `d174356` had introduced the first; `b9763ab` copied it
into the second.

**The fix.** The counts are cast to `int` before the insertion. Nothing else
changes: the same cells are read, the same rows are compared and the PASS
names are the same. The app gate is green after the cast - app selftest
4,305/4,305, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, boundaries 6 rules / 0 violations (90 source
files).

**The other jobs.** The same run was red on macOS and Linux, but those
failures predate the Sample-card work: the R6.2 baseline run (`efc5e34`)
already fails the same R4.4 temp-file permission checks, the R5.1 off-by-one
zone fill (`FF283A48` vs `FF283A49`), the Linux image-font pixel checks and
the host-prepare timing checks. The Android compile error was the only
failure this work introduced.

### The Unix selftest record (2026-12-02)

The macOS and Linux jobs run the same app and the same checks as Windows.
They were red since the R6.2 baseline (`efc5e34`) - they had never been
green - and the failures were six unrelated kinds of test assumption about
a platform the suite had never run on.

**The message queue was never pumped.** The selftest runs on the message
thread before JUCE's dispatch loop starts, so a callback queued from a host
thread has to be dispatched by hand. Windows pumps JUCE's hidden message
window; macOS and Linux have no such window, so the queued host preparation
never reached the message thread: the R6.4 checks saw preparation `[0]` and
the WP7 host-prepare check failed with the same shape.

**A phantom "Slot level" command.** `buildSampleControls()` gave the level
slider its construction-time value with `levelSlider.setValue
(sm::kDefaultLevel)`. JUCE's default is `sendNotificationAsync`, so the
value queued a notification that fired later - on the message thread, after
the construction - as a user command: it ran the level handler and called
`invalidateSampleExtractSource()`, which dropped the panel's captured
material. The WP7 check "an old deferred cancellation preserves a newer
extraction" then failed: the newer preview had no material to arm, so the
route was `none`. The same latent pattern was in every other
construction-time `setValue` - the modulation rate and depth, the step
divider, the warp, the reference, the tempo, the three phase-modulation
knobs, the duration, the master and the intensity, the input gain.

**The WP7 check measured the wrong thing.** The check drains the real
message queue, so the app's pending work - the timer ticks - ran in the
middle of the scenario, and the check measured that work instead of the
deferred cancellation.

**A read-only file is not a block on POSIX.** The R4.2, R4.3 and R4.4
checks refused a write by putting a read-only file (or an empty directory)
in the way. POSIX unlinks a read-only file regardless of its mode, and it
removes an empty directory before the rename; Windows does neither. The
same refusal therefore had two different answers per platform.

**A translucent fill is rounded one way and truncated the other.** The
renderer blends and truncates where `overlaidWith` rounds, so the zone
fill read `FF283A48` against an expected `FF283A49`. The grid-off check
asked for a strict zero of the grid colour, which one antialiased pixel
can break.

**A glyph has no fully covered core at this size on every rasteriser.**
Linux's font leaves the small row text as blends only, so the R5.24 and
R5.25 pixel checks found no text at all.

**The fix.**

- `CMakeLists.txt` compiles the app with `JUCE_MODAL_LOOPS_PERMITTED=1` on
  `UNIX AND NOT ANDROID`, and the two selftest drains
  (`Source/SelfTests/SelfTestAudioRuntime.cpp`, `Source/SelfTests/SelfTestWP7Shared.h`) use
  `MessageManager::runDispatchLoopUntil (5)` there - one dispatch turn, the
  same queued callback. The turn is a moment, not zero: macOS hands the
  message over from the main run loop's source, and a dispatch loop with no
  time left returns before it has run the loop at all. The app itself never
  opens a modal loop: the define is on the app target only, and the app's
  own code has no modal loop.
- Every construction-time slider value is set with
  `juce::dontSendNotification` - the convention the codebase already used
  for the ref and the level test doors, for the scrub sliders and for the
  live-grain slider. A value the code sets itself is not a user command:
  it must not open an undo transaction, and it must not invalidate a
  preview.
- The WP7 route check flushes the pending queue before its scenario, so
  the only deferred work it measures is the old cancellation it is about.
- The write-refusal checks block the path with a non-empty directory - a
  child file keeps the directory in place on every platform - and the
  directory's child is asserted to be untouched.
- The zone fills are compared with the file's own `near()` helper (a
  tolerance of one), the grid-off check compares the pixel counts instead
  of demanding a strict zero, the list panels are rendered at 2x so the
  small row text keeps a core, and the arc-list rows are read with a
  tolerance of 64.
- The golden render keeps its Windows/macOS reference `0x6d7571bdd80e3cd9`;
  Linux keeps its own `0xd84b9e6ed177b385`, because Linux's libm and code
  generation round some operations a ULP differently. The check still guards
  the engine: any change to the piece's samples changes the hash.

**The gate.** Windows is unchanged: app selftest 4,305/4,305, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged,
plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS, boundaries
6 rules / 0 violations (90 source files). Linux under `xvfb`: app selftest
4,303/4,303 (the two missing checks are the Windows-only working-set
checks), golden render `0xd84b9e6ed177b385`, the legacy fixture's checks
pass, no FAIL line. There is no macOS runner on this machine, so the CI job
is the verdict for that platform - and the run for `a80bdbe` is green on all
six jobs: Android, Windows, macOS, Linux, the boundaries and the security
scan. The macOS job says "the selftest passed".

### The README's consistency record (2026-12-03)

The README described a repository that no longer exists.

**The problem.** The "Builds in this repo" table listed the Python and the
WebAudio prototypes with the commands that run them, but both were
untracked in `24a6830` ("Ignore Python and web prototypes", 2026-10-31) and
are kept outside the repository - `.gitignore` ignores both directories, so
a fresh clone has neither. The table's own heading is "Builds in this
repo". The version in that table, and in the two commands that name it,
was v0.28.1 - ten minor versions behind the project's 0.38.0. The
Requirements named JUCE 8.0.6 where the tree holds 8.0.16 and the build
pins the `8.0.16-security` release. The Tests section counted 730 headless
checks and a 22-check plugin smoke test where the gate runs 4,305 and 39.
The Layout block still named the pre-split selftest areas, claimed the
allocation counter was part of `SelfTest.*` (it is `AllocCounter.h`),
omitted `MainComponentSampleExtract.cpp` and `scripts/android_sources.ps1`,
and listed the two prototype directories. The MobMuPlat paragraph promised
a patch file in `docs/mobmuplat/` that the repository does not carry -
only the instructions are there.

**The fix.** The table names the one build that is in the repository and
says plainly that the two prototypes are not part of it any more; the
version, the JUCE release, the check counts, the layout and the MobMuPlat
sentence now match the tree. Every claim was checked against the files:
the version in `UPICuitous.jucer` and `CMakeLists.txt`, the JUCE release
in `Tools/fetch_juce.py` and `JUCE/modules/juce_core`, the check counts
in the gate's own output, and every file the Layout block names.

**The gate.** No code changed - the README and the MobMuPlat instructions
are the only files touched - so the app gate is untouched: app selftest
4,305/4,305, golden render `0x6d7571bdd80e3cd9` unchanged, legacy fixture
`8BF28ABA7975` unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness
5 SUCCESS, boundaries 6 rules / 0 violations (90 source files). The CI run
for this commit is the check that the docs did not break the build.

### The Android bars flicker record (2026-12-04)

The tablet's status and navigation bars flickered, and the app never settled
into fullscreen.

**The problem.** `WindowRefitter` called `hideSystemBars()` every 200 ms. On
Android 15 every `WindowInsetsController.hide()` request restarts the hide
animation and gives the window a fresh layout pass, so the bars never
settled: `dumpsys window` kept both insets sources `visible=true`, the
window's `mLayoutSeq` climbed on every sample, and `DecorViewDelegate` logged
in 200 ms bursts. The window was also not JUCE's kiosk component, so every
display-inset change made `AndroidComponentPeer::handleScreenSizeChange()`
call `setFullScreen(true)`, whose non-kiosk path calls `show(systemBars())` -
JUCE actively undid the hide. The 5 Hz request had been in the tree since
`2193f47` (v0.35.0), so the flicker was pre-existing, not a 0.38.0
regression.

**The fix.** `MainWindow` now makes itself the kiosk component
(`Desktop::setKioskModeComponent(this)`), which on Android enters fullscreen
through `setKioskComponent()` and makes `shouldNavBarsBeHidden()` true. JUCE
now re-applies the hide on focus, display and resume changes instead of
showing the bars. The per-tick `hideSystemBars()` is gone. `AndroidBars.h`
keeps the explicit startup request and makes it safe to repeat: it asks
`WindowInsets.isVisible()` first, skips the request while both bars are
hidden, and keeps real requests a second apart; the pre-30 path checks the
system-UI visibility flags.

**The gate.** The Windows job stayed green: app selftest 4,305/4,305, golden
render `0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 6 rules / 0 violations (90 source files). On the tablet (Lenovo
TB330FU, Android 15): the release-signed APK installed over 0.38.0 with data
kept; a 10 s idle logcat window had 0 `DecorViewDelegate` lines and 0
`VRI[StatusBar]` lines; `mLayoutSeq` stayed at 38328 over five one-second
samples; both insets sources reported `visible=false`; a screenshot showed
the bars hidden. A bottom-edge swipe revealed both bars transiently and they
were `visible=false` again three seconds later.

### The selftest tree record (2026-12-08)

**The problem.** `Source/` held the app and its tests in one flat directory:
90 `.cpp` files, 69 of them `SelfTest*.cpp`, and 26 `SelfTest*.h` headers.
The Projucer project had one `Source` group, so the IDE and the directory
both made the production tree the minority. The naming was the only
boundary; the VST3 target was clean, the app target was not.

**The move.** The 95 `SelfTest*` files moved to `Source/SelfTests/`, and the
`.jucer` gained a `SelfTests` group inside `Source`. The WP7 block, which
sat after the MainComponent files, moved into the group so the suite is
contiguous. The file ids, the `compile` flags, the check bodies, their
names and their order are unchanged. `Source/Main.cpp` now includes
`SelfTests/SelfTest.h`.

**The includes.** A moved file reaches a production header with `../`; a
check header in the same directory stays `"SelfTestX.h"`. No build system
gained an include path: the generated Android CMakeLists cannot be edited
in this phase, and `../` is resolved relative to the including file in the
Projucer project, the root CMake build and the Android build alike.

**The build machinery.** The root CMake glob is recursive and already
picked up the files. The plugin's explicit list never named a test. The
Android sync now carries the path under `Source/` (`SelfTests/...`) while
the committed generated snapshot stays untouched - the Android CI rebuilds
it with `fix_android.ps1 -SyncSources`. The boundary checker recurses into
the new directory, reads a Visual Studio entry with a subdirectory, and
compares the manifests by leaf name, so B3/B5/B6 still count 90 `.cpp`
files. The app still links the checks; `--selftest` is still its mode.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 31/31 checker tests and 6 rules / 0 violations (90 source
files). The Windows gate builds the Projucer-generated project; the local
project was brought to the `.jucer`'s new paths for the run, and a resave
reproduces them.

### The self-test hooks record (2026-12-08)

**The problem.** The move put the test translation units in
`Source/SelfTests/`, but the test *hooks* stayed inside production classes:
638 `ForTest` matches in the production tree, 522 with a body across 21
files, 392 of them in `MainComponent.h`. They are public and unguarded, so
the production header is also a test surface - a mirror of the model, the
selection, the history and the panels. Rule 7 ("no production code calls a
`*ForTest` accessor") was documented but had no mechanical check.

**The inventory.** A brace-aware parse classified the bodies: 18 document
forwards, 157 member reads, 45 control setters, 44 callback drivers, 6 member
writes, and 252 delegation bridges or small accessors.

**The pilot.** The fourteen pure `DocumentSession` mirrors - the revision,
the epoch, the command state, the undo limits and nine selection fields -
collapsed into one `documentForTest()` accessor, const and mutable. The 120
call sites in 13 test files now read the session itself, so a method the
session grows is visible without a new hook. The four document hooks that
also re-bind an editor stay as drivers; a later phase can split the write
from the shell work. No check changed - the suite reads the same values
through the real owner.

**The next cohorts.** The snapshot publisher, then the member reads, then the
UI drivers and the delegation bridges. Rule 7 stays, and the record below
makes it mechanical.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 31/31 checker tests and 6 rules / 0 violations.

### The test-hook boundary record (2026-12-08)

**The rule.** Working rule 7 ("no production code calls a `*ForTest`
accessor") was a sentence; the pilot left it unenforced. The boundary check
gained a seventh rule, **B7**: a production translation unit that calls a
`*ForTest` accessor fails the gate before the build.

**The scan.** B7 reads the production `.cpp` files the manifest lists and
matches a call - a `.` or `->` access to a name ending in `ForTest`. A
definition (`Class::name`) and a hook named in a comment are not calls.
Header bodies are not scanned: while the seam shrinks, a hook that delegates
to another hook is the seam itself.

**The one entry point.** `Source/Main.cpp` keeps four calls - load a piece,
read the page duration, seek the playhead, scrub the extract - because the
offscreen screenshot harness has no message loop and those are the only
public doors. It is the sanctioned caller; every other production `.cpp` was
already clean, which the scan confirmed before the rule was switched on.

**The checker's own tests.** Six cases cover B7: a clean file, a call through
`.` and through `->`, a definition, a comment and the sanctioned file; the
checker grew from 31 to 37 self-tests.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The page-mirror record (2026-12-08)

**The problem.** The first slice of the member-read cohort was the page's
field mirrors: 20 hooks that aped a field of `upic::Page` - the duration, the
four spaces, the space definitions' editable flag and point count, the
group's id, member count, mute, solo, gain, transpose and channel override,
the tempo, the warp, the arc and zone counts, the next arc id and the arc's
space. Each paid a public `*ForTest` name in the shell's header for one
field read. `arcSpaceForTest` had no caller left, so it went with them.

**The door.** `pageForTest (int index = -1)` returns the real page: index -1
is `curPage()`, any other index is `pages[index]`. It is the page counterpart
of `documentForTest()`, and the suites read the page the shell really holds.

**The rewrite.** 131 call sites in 15 suite files read the page directly.
The check bodies, the names and their order are unchanged; only the route
moved. The offscreen screenshot harness in `Source/Main.cpp` reads the door
for the playhead's clamp (`pageForTest().durationSec`) instead of a hook of
its own.

**What stays a hook.** `currentPageForTest` and `pageCountForTest` stay: they
read the shell's page list and index, which the page door does not carry. The
id lookups left the header in the next record.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The page-lookup record (2026-12-08)

**The problem.** The page's field mirrors were gone, but 14 hooks still
searched the page for an arc: `arcChannelForTest`, `arcWaveformIdForTest`,
the three `pageArc*` variants, `arcPointsForTest`, `spaceTableForTest`,
`arcAmpTableIdForTest`, `arcGroupIdForTest` and the modulation trio - 95
call sites. They are queries, not fields: a direct read needs a loop, and
each returned a fallback (-1, -2, an empty vector) when the arc was missing.

**Where the loop went.** Into the suite.
`Source/SelfTests/SelfTestPageAccess.h` names a small `upic::selftest` set -
`arcById`, the per-field wrappers, the flattened points and the space table -
built on `pageForTest()`. The shell's header keeps no name for a query, the
fallbacks stay exactly as they were, and a missing arc still fails a check
with the hook's own value instead of crashing the suite.

**The rewrite.** 95 call sites in 9 suite files, e.g.
`mc.arcWaveformIdForTest (1)` became
`upic::selftest::arcWaveformId (mc, 1)`. The `.jucer` gained the header in
the `SelfTests` group; the check bodies, their names and their order are
unchanged.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The bank record (2026-12-08)

**The problem.** The member-read cohort's model half was the banks: 23 hooks
that aped a field of `waveforms`, `envelopes`, `channels`, `sequences` or
`ampTables` - their counts, ids, names, gain, mute, loop, the envelope's
point count, the sequence points' time, page and position, the amplitude
table's value - and 278 call sites. `channelSoloAtForTest` had no caller
left, so 22 remained to rewrite.

**The doors.** One per bank: `waveformsForTest()`, `envelopesForTest()`,
`channelsForTest()`, `sequencesForTest()` and `ampTablesForTest()`, each
returning the real `const std::vector<T>&`. Five doors replace 22 hooks.

**The rewrite.** 278 call sites in 12 suite files read the bank rows
directly - e.g. `mc.waveformCountForTest()` became
`(int) mc.waveformsForTest().size()` and
`mc.seqPointTAtForTest (0, 1)` became
`mc.sequencesForTest()[0].points[1].t`. The index guards the hooks carried
are gone: every site indexes a row it has just counted or asserted. The
check bodies, their names and their order are unchanged.

**What remains of the cohort.** UI state, not the model: the panels' open
flags, the combo boxes' selection, the editors' fields, the library managers
and the runtime's counters.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The UI-state record (2026-12-08)

**The problem.** The member-read cohort's last holdouts read UI state, not the
model: 18 hooks for a panel's open flag, an editor's visibility or a combo
box's selection - `channelPanelOpenForTest`, `freqTableOpenForTest`,
`waveEditorVisibleForTest`, `channelBoxSelectionForTest` and their kin - and
65 call sites. Their bodies are one `isVisible()` or `getSelectedId()` on a
member the shell owns, so no shared sub-object could carry them the way
`pageForTest()` and the bank doors did.

**The friend.** `MainComponent` now declares `friend struct SelfTestAccess;`,
and `Source/SelfTests/SelfTestAccess.h` defines it. Its static helpers take a
`const MainComponent&` and read the member directly. The production header
names no mirror for this state; it names the friend and nothing else test-only.
This is the seam the setter and callback cohorts will join.

**The rewrite.** 65 call sites in 10 suite files, e.g.
`mc.waveEditorVisibleForTest()` became
`SelfTestAccess::waveEditorVisible (mc)`. `settingsVisibleForTest` had no
caller and was dropped, so 18 hooks became none. The check bodies, their names
and their order are unchanged.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The UI-driver record (2026-12-09)

**The problem.** The friend existed for reads; the shell's own drivers were
the next half: 19 hooks that click a button, move a slider, fire an editor's
callback or set a toggle - `clickPlayForTest`, `clickStopForTest`,
`sampleReverseForTest`, `sampleRefForTest`, `sampleLevelForTest`,
`sampleExtractDetectForTest`, `sampleExtractAlignForTest`, the four freeze
callbacks, `workspaceSplitDragForTest`, `arcListReverseForTest`,
`arcListModeForTest`, `setEditorsVisibleForTest`, `setArcListVisibleForTest`
and the modulation/phase-modulation bindings - and 93 call sites.

**The workers.** `SelfTestAccess` gained one static worker per hook, taking a
non-const `MainComponent&` and driving the member directly. The binding
lookups compute the array size themselves (`arrayCount`) rather than calling
the count hooks, so they do not depend on a mirror that a later read cohort
will remove. `phaseModulationControlLabelForTest` had no caller and was
dropped, so 19 hooks became none.

**The one holdout.** `sampleExtractScrubForTest` stays: the offscreen
screenshot harness in `Source/Main.cpp` moves the playhead through it, and
B7 names that file as the one sanctioned production caller.

**The rewrite.** 93 call sites in 13 suite files, e.g.
`mc.clickPlayForTest()` became `SelfTestAccess::clickPlay (mc)` and
`mc.setEditorsVisibleForTest (true, false)` became
`SelfTestAccess::setEditorsVisible (mc, true, false)`. The check bodies, their
names and their order are unchanged.

**What is left.** The panels' own setters and drivers, and the shell's
delegation bridges to them.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The panel-driver record: channels and groups (2026-12-09)

**The problem.** The shell's re-exports were the third copy of the same seam:
a test called `mc.channelNewForTest()`, which called
`channelPanel->newForTest()`, which fired `onNew`. The mixer had 14 such
re-exports, the group panel 11, and between them 13 + 12 panel hooks - 25
shell hooks and 25 panel hooks in all, 47 call sites. `channelSoloForTest`,
`groupSoloForTest` and `GroupPanel::selectRowForTest` had no caller.

**The friends.** `ChannelPanel` and `GroupPanel` now name
`friend struct SelfTestAccess;` as `MainComponent` does. The test header
reproduces each hook's body against the panel's own members - the selection,
the buttons, the sliders, the rename field, the scroll position - so no
`*ForTest` name is left on either panel or on the shell.

**The rewrite.** 47 call sites in three suites, e.g.
`mc.channelMuteForTest (true)` became `SelfTestAccess::channelMute (mc, true)`
and `mc.groupOverrideForTest (2, id)` became
`SelfTestAccess::groupOverride (mc, 2, id)`. The two `channelListScrollForTest`
overloads became the matching `SelfTestAccess::channelListScroll` overloads.
The check bodies, their names and their order are unchanged.

**The dead ones.** `channelSoloForTest`, `groupSoloForTest` and
`GroupPanel::selectRowForTest` had no caller and were dropped with the rest.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).



### The panel-driver record: sequence and performance (2026-12-10)

**The problem.** The same three-layer seam on the transport side: a test called
`mc.seqRecordToggleForTest()`, which called `seqPanel.recordForTest()`, which
fired `onRecordToggle` - and the performance view mirrored it with
`perfSetPageForTest` over `perfView.setPageForTest` over the combo box. The
sequence panel had 9 shell re-exports, the performance view 15, and between
them 9 + 13 panel hooks - 24 shell hooks and 22 panel hooks in all, 57 call
sites. `perfPlayForTest` and `perfLoopForTest` had no caller; neither did
`SequencePanel::dragPointsForTest`.

**The friends.** `SequencePanel` and `PerformanceView` now name
`friend struct SelfTestAccess;` as the mixer and group panels do. The test
header reproduces each hook's body against the panel's own members - the
record/play/clear/loop switches, the selected point and the dragged points with
their page/position clamps, the page combo, the scrub/reverse/loop toggles, the
tempo slider and the four group widgets.

**The rewrite.** 57 call sites in three suites, e.g.
`mc.seqRecordToggleForTest()` became `SelfTestAccess::seqRecordToggle (mc)` and
`mc.perfAddTrajectoryPointForTest (0, 1.0, 0.0)` became
`SelfTestAccess::perfAddTrajectoryPoint (mc, 0, 1.0, 0.0)`. The check bodies,
their names and their order are unchanged.

**The dead ones.** `perfPlayForTest`, `perfLoopForTest` and
`SequencePanel::dragPointsForTest` had no caller and were dropped with the
rest. `seqRecordingForTest` and `seqPlayActiveForTest` stay for the read
cohort: they read shell members, not the panel.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The panel-driver record: sample extraction (2026-12-10)

**The problem.** The extraction panel kept the same re-export stack: a test
called `mc.sampleExtractCycleLengthForTest()`, which called
`sampleExtractPanel->cycleLengthForTest()`, which read the panel's cycle info.
The panel had 13 hooks, the shell 16 re-exports (two of them dead), and 47 call
sites.

**The friends.** `SampleExtractPanel` now names
`friend struct SelfTestAccess;`. The test header reproduces each hook against
the panel's members - the cycle, the source slot and channel, the envelope
points and mode, and the preview waveform - and the shell's re-exports are
gone.

**The rewrite.** 47 call sites in four suites, e.g.
`mc.sampleExtractCycleLengthForTest()` became
`SelfTestAccess::sampleExtractCycleLength (mc)` and
`mc.sampleExtractSetEnvelopeModeForTest (upic::EnvelopeMode::Peak)` became
`SelfTestAccess::sampleExtractSetEnvelopeMode (mc, upic::EnvelopeMode::Peak)`.
The check bodies, their names and their order are unchanged.

**The dead ones.** `previewForTest`, `materialFramesForTest` and
`materialRateForTest` on the panel, and `sampleExtractPreviewWaveSizeForTest`
and `sampleExtractPreviewWaveSampleForTest` on the shell, had no caller and
were dropped.

**What stays.** `sampleExtractScrubForTest` is the offscreen screenshot
harness's door (B7), and the preview-state and route hooks
(`sampleExtractPreviewActiveForTest`, `sampleExtractPreviewRouteForTest`,
`sampleExtractPreviewGenerationForTest`, the `audioPreview*` family) read shell
state; they belong to the read cohort.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The editor-driver record: the waveform trim (2026-12-10)

**The problem.** The waveform editor kept four hooks - the trim region, the
trim-through-the-callbacks path, and the region's two read-backs - plus three
shell doors (`sampleTrimForTest`, `waveEditorBoundsForTest`,
`envelopeEditorBoundsForTest`), eleven call sites in all.

**The friends.** `WaveformEditor` now names `friend struct SelfTestAccess;`.
The header reproduces the region setter and the trim with its
`onSampleEditStart` / `onSampleChanged` / `onSampleEditEnd` callbacks, and the
shell's bounds doors read `waveEd` / `envEd` directly.

**The rewrite.** 11 call sites in three suites. One check reached the editor
object by name, so `waveEd->setSampleRegionForTest (1000, 20000)` became
`SelfTestAccess::setSampleRegion (*waveEd, 1000, 20000)`; the shell doors
became `SelfTestAccess::trimSample (mc, ...)`, `waveEditorBounds (mc)` and
`envelopeEditorBounds (mc)`. The check bodies, their names and their order are
unchanged.

**The dead ones.** `sampleRegionStartForTest` and `sampleRegionEndForTest` had
no caller and were dropped.

**What stays.** `EnvelopeEditor` names no `*ForTest` hook; only the shell's
bounds door touched it. `selectWaveformForTest` and `selectEnvelopeForTest`
stay as the document/editor drivers the pilot note defers.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The editor-driver record: the amplitude and frequency tables (2026-12-10)

**The problem.** The two table editors kept the same re-export stack: tests
called `mc.ampTableSelectForTest (i)` / `mc.commitFreqTableCurveForTest (pts)`,
which forwarded to `ampTableEd.selectRowForTest (i)` and
`freqTableEd.commitCurveForTest (pts)`. The amplitude editor had 6 hooks, the
frequency editor 2, and the shell 9 re-exports (one dead) - 14 call sites.

**The friends.** `AmpTableEditor` and `FreqTableEditor` now name
`friend struct SelfTestAccess;`. The header reproduces the row selection (the
name field, the library asset, the index callback), the curve draw, the
New/Duplicate/Delete callbacks, and the frequency editor's commit paths.

**The rewrite.** 14 call sites in two suites, e.g.
`mc.ampTableSelectForTest (i)` became `SelfTestAccess::ampTableSelect (mc, i)`
and `mc.commitFreqTableCurveForTest (pts)` became
`SelfTestAccess::freqTableCommitCurve (mc, pts)`. The check bodies, their
names and their order are unchanged.

**The dead ones.** `AmpTableEditor::renameForTest` and the shell's
`ampTableRenameForTest` had no caller and were dropped.

**What stays.** `openAmpTableEditorForTest` and `openFreqTableForTest` remain
the open doors, like the other panels' open/close hooks.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The library-manager record: the managers and the shell doors (2026-12-10)

**The problem.** The user library kept three layers of test-only surface. The
managers (`LibraryManager`, twelve hooks) exposed their private list, selection,
mode and source counters. The repository (`upic::library_repository`, three
hooks) exposed its root redirect. The shell re-exported fifty-two of those as
`libraryWaveItemCountForTest`, `waveLibraryRenameModeForTest`,
`libraryImportWaveTransactionForTest`, `refreshUserLibraryForTest` and so on -
145 call sites in all.

**The friend.** `LibraryManager` now names `friend struct SelfTestAccess;`, so
the suite reads `activeItems()`, `selected`, `mode`, `currentSource`,
`sourceChangeCount`, `userItems` and `pieceItems` through the header. The
repository is a namespace, so it needs no friend: its root redirect is already
a free function (`rootOverride()`) and the suite's `setLibraryRoot`,
`clearLibraryRoot` and `libraryRootIsOverridden` call it from the test header.

**The rewrite.** The shell's fifty-two doors are gone. The suite names a
manager the way the library names asset kinds - `SelfTestAccess::libraryItemCount
(mc, upic::UserAssetKind::Wave)` - and one `libraryManager (mc, kind)` switch
maps the kind to `waveLib`, `envLib`, `ampTableEd.library`,
`freqTableEd.library` or `seqPanel.library`. The transaction-exact imports keep
the one `beginEdit` / `endEdit` boundary inside the helper
(`libraryImportWaveTransaction (mc)` and its four siblings), and the publish
doors call `mc.libraryPublishWave()` and friends. The filename, selection,
source and mode reads moved to the manager-level helpers; the check bodies,
their names and their order are unchanged.

**The dead ones.** Thirteen had no caller and were dropped: the manager's
`selectedIndexForTest`, `isUserSourceForTest`, `sourceChangeCountForTest` and
`pieceItemCountForTest`; the shell's four `*UserItemCountForTest` reads (only
the wave manager's user count was ever read) and the five plain
`libraryImport*ForTest` doors (the suites use the transaction variants).

**What stays.** `selectWaveformForTest` and `selectEnvelopeForTest` remain the
document/editor drivers the pilot note defers, and the panels' open/close doors
are untouched.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The score-canvas record: the geometry and the hit testing (2026-12-10)

**The problem.** `ScoreEditor` still carried twenty-one test-only hooks. The
canvas's geometry (`timeStripHitRect`, `zoneRect`, `zoneTime`, the zone drag),
the drawing paths (`commitLine`, `commitStroke`, the last arc's points,
staircase, frequencies and count), the zone menu and its sieve settings
(`applyZoneMenu`, `remaindersText`, `zoneSieveM`, `zoneSieveR`, `zoneTimeGrid`,
`zoneStickiness`), and the hit testing's four doors (`arcsNear`, `pickArc`,
`pickZone`, `zoneHandleAt`) - 114 call sites.

**The friend.** `ScoreEditor` now names `friend struct SelfTestAccess;` beside
the five editing-tool friends. The header reproduces each body against the
canvas's private `page`, `strokePts`, `commitLine`, `commitStroke`,
`beginZoneDrag`, `dragZoneTo`, `applyZoneMenu` and `remaindersText`, and reads
the zones' `t0`/`t1`, `m`, `remainders`, `timeGrid` and `stickiness` directly.
The four hit-testing doors go through the public `hitTester()` seam, so they
stay the hit tester's own contract (R045).

**The rewrite.** 114 call sites in eight suites. `sc->zoneRectForTest (id)`
became `SelfTestAccess::zoneRect (*sc, id)`, `rig.ed.arcsNearForTest (p)` became
`SelfTestAccess::arcsNear (rig.ed, p)`, and the static
`ScoreEditor::remaindersTextForTest (r)` became
`SelfTestAccess::remaindersText (r)`. The few comment lines that named the old
doors were reworded to the helpers; the check bodies, their names and their
order are unchanged.

**What stays.** `hitTester()` remains the editor's public seam, the deferred
`selectWaveformForTest` / `selectEnvelopeForTest` drivers stay, and the panels'
open/close doors are untouched.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations (90 source files).

### The engine-and-host record: the transport, the guard and the hub (2026-12-10)

**The problem.** The engine, the stand-alone audio adapter and the MIDI hub
still carried nine test-only doors. `StandaloneAudioHost` exposed
`prepareSourceForTest` and the three readings a check makes after it
(`sourceForTest`, `preparedSampleRateForTest`, `preparedBlockSizeForTest`);
`UpicEngine` exposed `setGuardLimitForTest`, `guardGainForTest` and
`activeVoiceCountForTest`, the last re-exported by the shell; `MidiHub` exposed
`injectForTest` and `setSeamsForTest`. Forty-six call sites in five suites.

**The friends.** `UpicEngine` and `MidiHub` live at global scope, so they name
`friend struct SelfTestAccess;` directly. `StandaloneAudioHost` sits in
`namespace upic`, so its header forward-declares `struct SelfTestAccess;` at
global scope and befriends `::SelfTestAccess`.

**The helpers.** `prepareSource (host, rate, block)` calls the private
`prepareSource (rate, block, 0, 2)`; `source`, `preparedSampleRate` and
`preparedBlockSize` read `source_`, `sampleRate_` and `blockSize_`.
`setGuardLimit (engine, limit)` sets `guardMaxArcs` and clears `guardAdaptive`
(the comment on the member now says "false after the guard limit is fixed"
instead of naming the hook); `guardGain` reads `guardGainOf`; `activeVoiceCount`
walks the three voice pools - sample, PM and live - exactly as the hook did, and
is overloaded for `MainComponent` so `mc.activeVoiceCountForTest()` became
`SelfTestAccess::activeVoiceCount (mc)`. `injectRaw` publishes through
`publishRaw`, and `setHubSeams` moves the list and the opener into the private
seams. `MidiHub`'s `DeviceList` / `Opener` typedefs stay: the private members
are declared with them, and the friend may name them.

**The rewrite.** 46 sites: `SelfTestAudioTransport.h` 16, `SelfTestMidi.cpp` 12,
`SelfTestModelFormat.h` 7, `SelfTestStandaloneAudio.cpp` 6,
`SelfTestMidiSettings.cpp` 5. `e.setGuardLimitForTest (0)` became
`SelfTestAccess::setGuardLimit (e, 0)`; `mc.midiHub().injectForTest (...)` became
`SelfTestAccess::injectRaw (mc.midiHub(), ...)`; the device seam got the fake
list and opener as the helper's last two arguments. `&host->sourceForTest()`
became `&SelfTestAccess::source (*host)`.

**What stays.** `MidiHub::injectMessage` remains the public production path (the
plugin host uses it), and `Source/Main.cpp`'s four `*ForTest` calls stay under
B7's sanction.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations.

### The shell's reading doors leave the header (2026-12-10)

**The problem.** The shell's 187 hook occurrences were mostly one-line reads:
`waveformsForTest()`, `isPlayingForTest()`, `playheadForTest()`,
`documentForTest()`. Seventy-eight of them (seventy-six distinct bodies, two of
them overloads of `documentForTest`, two dead) were the reads - 1,069 call
sites in thirty-nine suites.

**What moved.** `SelfTestAccess` now reads the shell the way the headers did:
`document` (both the const and the non-const overload), the five banks, the
publisher, the OSC receiver's four readings, the audio runtime's three
generations and its own reference, the preview router's route, its ordinary
generation, its coherence count and its six scrub/freeze snapshot fields, the
extraction route and generation, the freeze window, the frequency table's page
and space, the sequences' two flags, the scrub, the page and the score editor,
the flash message, the two library use counts, the transform and convert-as
commands, the workspace's seven readings, the two pitch modes, the playhead,
the three transport readings and the machine's state, the drained-message
count, the score timer's counter, and the ten layout readings (the permanent
strip, the toolbar's rows and bounds, the score, the view bar, the voice label,
the arc list, the workspace and its splitter, the focus panel, the UI scale).

Two hooks were dead and went without a helper: `externalScrubActiveForTest` (the
member is still read by the MIDI path) and `transformGroupForTest`.
`loadFromURLForTest` stays: the screenshot harness in `Source/Main.cpp` calls
it, under B7's one sanction.

**The rewrite.** 1,069 sites, `mc.waveformsForTest()` to
`SelfTestAccess::waveforms (mc)`, `mc.waveformUseCountForTest (id)` to
`SelfTestAccess::waveformUseCount (mc, id)`. `TransportState` and `FocusPanel`
are the shell's own nested types, so the two helpers return
`MainComponent::TransportState` and `MainComponent::FocusPanel`.

**The comments.** The doc comments that described only a moved door went with
it (the document door, the banks, the publisher's own view, the preparation
generations, the two `R6.3`/`R6.4` "the owner itself" notes). The rest of the
shell's comments describe production members and stayed.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations.

### The shell's drive/write hooks leave the header (2026-12-10)

**The problem.** After the reading doors left, `MainComponent.h` still carried
the setters and the drivers: the panel and editor openers, the page and
selection setters, the sample-slot install and the extraction's two render
checks, the preview-route arbitration seams, the overlay cards, the transport
and MIDI scrub drivers, the audio mailbox, the toolbar cards and the role
bindings. Eighty-eight declarations, nine bodies in the three implementation
files, the file picker's two launcher seams and the OSC receiver's one dead
hook.

**What moved.** All bodies moved to `SelfTestAccess` unchanged: the panel and
editor openers (frequency table, amp table, channel, group, sequence,
performance, sample extraction); the page and selection drivers
(`setCurrentPage`, `pageCount`, `pageArcCount`, `waveformSample`,
`selectWaveform`, `selectEnvelope`, `selectArcs`, `selectArcsAndSync`,
`selectedArcCount`, `setTransformScope`, `modApply`, `envelopePoints`,
`setWorkspaceSplit`); `setSampleSlot` with the loader's channel, length, rate,
finiteness and total-byte limits; the extraction's cycle/active/route checks
and `sampleExtractSnapshotUsesSourceChannel` /
`sampleExtractRenderedMatchesIsolatedWave`; the preview-route seams (the
override token, the skip-snapshot flag, the claim pause/resume, the seen route
and generation, the published-route test and the gate's aliasing observer);
the device manager and current device; the three overlays and their card
rects; the transport's published playhead and the two serials; the MIDI poll
and scrub; the mailbox drain and count; the toolbar cards; the material,
sieve, frequency, sequence, channel, modulation, sample-material, live-input
and phase-modulation role bindings; `voiceButtonBounds`; `focusActive`; and the
file picker's `setFileLauncher`/`clearFileLauncher`.

**The dead.** `transformScopeForTest` had no caller and went without a helper;
`handleMessageForTest` on the OSC receiver was dead too. The file picker's
launcher seam stays in `detail::launcherOverride()` - the helper is the only
writer.

**The rewrite.** 452 sites in thirty-eight suites, `mc.setCurrentPageForTest
(2)` to `SelfTestAccess::setCurrentPage (mc, 2)`, `mc.overlayForTest ("audio")`
to `SelfTestAccess::overlay (mc, "audio")`, `mc->deviceManagerForTest()` to
`SelfTestAccess::deviceManager (*mc)`. `SampleExtractRoute` and
`AudioPreviewRoute` are global enums; `MainComponent::TransformScope`,
`MainComponent::FocusPanel` and `MainComponent::kAudioMessageSlots` need the
shell's qualification inside the helpers. Six of the 452 are the file picker's
free functions (`upic::file_picker::setLauncherForTest (l)` became
`SelfTestAccess::setFileLauncher (l)`).

**The comments.** The doc comments that described only a moved mirror went with
it (the overlay hooks' `R1.3` banner, the WP6.4/WP8/WP9 test-accessor banners,
the toolbar and role-binding notes, the mailbox notes). The comments that
describe production members stayed.

**What stays.** `MainComponent.h` now names seven hooks, and each is a
sanctioned door rather than a mirror of a production method: `pageForTest` and
`sampleExtractScrubForTest` for the screenshot harness in `Source/Main.cpp`,
`startPlaybackForTest`, `stopPlaybackForTest` and `inputTapPeakForTest` for the
plugin smoke test, `seekPlayheadForTest` for the screenshot harness, and
`loadFromURLForTest` for its piece load. The smoke test's three calls stay
because its project compiles only `Plugin/*.cpp` and
`Source/MainComponent*.cpp` - not `Source/SelfTests`; moving them would mean
compiling the suites into the smoke project.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations.

### The smoke test's doors leave the header (2026-12-10)

**The problem.** Three hooks still existed for the plugin smoke test:
`startPlaybackForTest`, `stopPlaybackForTest` and `inputTapPeakForTest`. The
prior phase kept them because `UPICuitousPluginSmokeTest.vcxproj` compiles
only `Plugin/*.cpp` and `Source/MainComponent*.cpp` - no suites' translation
units - so the smoke test could not call the friend.

**What moved.** `SelfTestAccess` gained `startPlayback`, `stopPlayback` and
`inputTapPeak`; the peak body moved verbatim from `MainComponentInput.cpp`,
with its comment about the last block's samples. `PluginSmokeTest.cpp` now
includes `../Source/SelfTests/SelfTestAccess.h`: the header is self-contained
(it includes the production headers it names), so no source list or project
file changed. The smoke test's `mainComponentForTest()` door on `PluginSession`
stays - that is the session's own accessor, not a shell hook.

**The rewrite.** Forty-four suite sites for the two transport drivers
(`mc.startPlaybackForTest()` to `SelfTestAccess::startPlayback (mc)`), and
fourteen smoke sites: ten transport calls, including the four chained
`p1.getSession().mainComponentForTest().startPlaybackForTest()` receivers, and
the four `inputTapPeakForTest` reads.

**What stays.** `MainComponent.h` now names four hooks, all the screenshot
harness's doors: `pageForTest`, `sampleExtractScrubForTest`,
`seekPlayheadForTest` and `loadFromURLForTest`. `Source/Main.cpp` remains B7's
one sanctioned caller; the suites call the same four doors directly.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39 (the smoke test now compiles the test
header), pluginval strictness 5 SUCCESS, boundaries 37/37 checker tests and
7 rules / 0 violations.

### The plugin session's door leaves the header (2026-12-10)

**The problem.** `PluginSession::mainComponentForTest()` was the last test-only
accessor outside `MainComponent.h`: the smoke test reached the app component
through it at eleven sites. It was the session's own door rather than a shell
hook, so the previous phase left it in place.

**What moved.** `SelfTestAccess` gained `mainComponent (upic::PluginSession&)`,
which casts the session's production `component()` face to the app component;
the test header includes `../../Plugin/PluginSession.h` for the session's
complete type. The public declaration and its definition in `PluginSession.cpp`
are gone. No friend was needed: the session already exposes the component the
editor attaches, so the test-side helper uses that production accessor.

**The rewrite.** Eleven smoke sites: the seven session reads (`main`, `safe`,
`main2`, `m` twice and the two state loads) and the four chained `p1`/`p2`
playback receivers now go through the helper.

**What stays.** The four `*ForTest` methods in `MainComponent.h` are the
screenshot harness's doors, called from `Source/Main.cpp` and the suites. The
preview-route atomics beside them stay too: the audio thread polls them, so
they cannot move to the test side. `PluginSession::component()` remains the
production face the editor attaches; no test-only accessor remains in the
session.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations.

### The leftover audit (2026-12-10)

**The question.** After the last door left, the tree was scanned for anything
test-only the hook phases had missed: `*ForTest` names, unreachable helpers,
unused friends, stale test-facing comments and the teardown regression's
observer.

**The hook surface.** `Source/` and `Plugin/` name nine live `*ForTest`
identifiers outside `Source/SelfTests/`, and all nine are the sanctioned
surface: the four `MainComponent.h` doors (`pageForTest`,
`sampleExtractScrubForTest`, `seekPlayheadForTest`, `loadFromURLForTest`) and
the five `*ForTest`-named preview-route atomics the audio thread reads and
writes; `audioPreviewRouteTestOverride` sits beside them for the same
audio-thread reason. The only production callers are `Source/Main.cpp`'s four door calls
and the six atomic uses in `MainComponentAudio.cpp`; B7 still passes. The
test side's 176 `ForTest` mentions all resolve to those doors and atomics -
two comments still named `setGuardLimitForTest` and `setCurrentPageForTest`,
and now name the `SelfTestAccess` helpers instead.

**The dead helper sweep.** `SelfTestAccess.h` defines 340 helpers under 327
names; a call-graph closure from every external use and address-taken
reference left none unreachable. Three helpers had no call sites at all -
`sampleMaterialControlLabel`, `liveInputControlLabel` and `transformGroup` -
and were removed (11 lines).

**The friend audit.** All fourteen `friend struct SelfTestAccess`
declarations are exercised through private members, so none is an unused
grant. Thirteen headers name the friend directly; `StandaloneAudioHost.h`
uses the global `::` form beside its forward declaration, the form MSVC needs
there.

**The observer field.** `AudioRuntime::Gate::closed` was the one remaining
test-only field in production code: its release store was read only by the
teardown regression. `closeGate()` already publishes the same instant through
the gate's production `alive` flag, set false under the same lock, so the
field and its store went. `SelfTestAccess` now aliases `alive` through
`audioPreviewCallbackGateAliveFlag`, and the shutdown checks assert the same
transitions against it.

**The stale sweep.** No `*ForTest` files, `.orig`, `.bak`, `.rej` or `.tmp`
files remain outside `Builds/`. The architecture note's future-tense cohorts
(the four document drivers, the snapshot publisher, the panels' drivers and
the header-side half of B7) were brought up to date.

**The gate.** App selftest 4,305/4,305, legacy fixture `8BF28ABA7975`
unchanged, plugin 0.38.0, smoke 39/39, pluginval strictness 5 SUCCESS,
boundaries 37/37 checker tests and 7 rules / 0 violations.
