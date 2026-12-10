# The self-test hooks

The architecture note for separating the **test hooks that live inside
production classes** - the `*ForTest` members - from the production code.
It is the companion to `selftest-tree.md`, which moved the test *translation
units*: that phase changed where the tests live, this one changes what the
production classes expose for them.

> The move put the 95 `SelfTest*` files in `Source/SelfTests/`. It did not
> touch the ~500 `*ForTest` members inside the production headers. Those are
> the other half of "keep the tests apart from the code", and this note is
> the inventory and the first phase of removing them.

## The two axes

| Axis | What it is | Where it stands |
|---|---|---|
| Files | the `SelfTest*.cpp/.h` translation units | moved to `Source/SelfTests/` (`selftest-tree.md`) |
| Hooks | the `*ForTest` members of production classes | all but four screenshot-harness doors removed; the inventory and the phases are below |

## The problem

- **638** `ForTest` matches in the production `Source/` tree, excluding
  `Source/SelfTests/`.
- A brace-aware parse finds **522** declarations or definitions with a body,
  across **21** files; **392** of them are in `MainComponent.h`.
- They are **public** and **unguarded**: no `#if JUCE_DEBUG`, no
  `UPIC_SELFTEST`, no friend - every consumer of the header, and the shipped
  binary, carries them.
- The plan already states the rule - `docs/plans/refactoring-plan.md:104`,
  "No production code calls a `*ForTest` accessor" - but **no script
  enforces it**. It is a convention, not a gate.

So the production header is, in part, a test surface: a mirror of the model,
the selection, the history, the panels and their controls.

## The inventory

The parse classifies each hook by what its body does:

| Category | Count | Example | What it is |
|---|---:|---|---|
| `document_forward` | 18 | `modelRevisionForTest()` | a mirror of an owned `DocumentSession` call |
| `member_read` | 157 | `channelGainAtForTest (i)` | reads a private member or `curPage()` |
| `control_setter` | 45 | `muteForTest (on)` | drives a JUCE control (`setToggleState`, `setValue`) |
| `callback_driver` | 44 | `newForTest()` | fires an `onNew` / `onDelete` style callback |
| `member_write` | 6 | `setSourceForTest` | writes a private member |
| delegation / other | 252 | `channelPanel->newForTest()` | re-exports a sub-component's hook, or a small accessor |

The last row is the hidden cost: many `MainComponent` hooks only forward to a
panel's own `*ForTest` hook, so the same seam exists twice - once on the panel
and once on the shell that owns it.

## The pilot: the document forwarders

The cleanest cohort is the 18 hooks that reach the shell's `DocumentSession`.
Four of them also do shell work (they re-bind an editor, refresh a box); the
other fourteen are pure mirrors:

```
modelRevisionForTest   modelEpochForTest      commandOpenForTest
setUndoLimitsForTest   undoStepBytesForTest
selectedGroupIdForTest selectedAmpTableIdForTest selectedSampleSlotForTest
selectedChannelIdForTest selectedArcIdForTest selectedArcIdsCountForTest
selectedSeqIdForTest   selectedWaveformIdForTest selectedEnvelopeIdForTest
```

Every one of them duplicates an API `DocumentSession` already publishes:
`revision()`, `epoch()`, `isCommandOpen()`, `setLimits()`, `undoStepBytes()`
and `selection()` (whose `SelectionModel` is plain public data). The mirror
added nothing except a second name to keep in step.

The pilot replaces the fourteen with **one** accessor:

```cpp
// MainComponent.h
const upic::DocumentSession& documentForTest() const noexcept { return document; }
upic::DocumentSession&       documentForTest()       noexcept { return document; }
```

and rewrites the **120** call sites in 13 test files to read the session:

```cpp
mc.documentForTest().revision()
mc.documentForTest().selection().wave
mc.documentForTest().setLimits ({ 50, stepBytes * 2 })
```

The property that makes this a good pilot is the same one that makes it safe:
the test now reaches the **real owner** of the state, not a copy of its
interface. When `DocumentSession` grows a method, the suite sees it without a
new `*ForTest` hook.

The four remaining document-touching hooks (`selectWaveformForTest`,
`selectEnvelopeForTest`, `selectArcsAndSyncForTest`, `setSampleSlotForTest`)
were **not** mirrors - they also re-bind an editor and refresh the shell - so
they stayed drivers instead of being split. They moved to `SelfTestAccess`
with the rest of the shell's drivers, as `selectWaveform`, `selectEnvelope`,
`selectArcsAndSync` and `setSampleSlot`.

## The remaining cohorts

1. **Snapshot publisher.** `snapshotPublisherForTest()` returned an object the
   shell already owns; it went with the shell's reading doors, and the suite
   reads the production member through `SelfTestAccess::snapshotPublisher (mc)`.
2. **The 157 `member_read` hooks.** These read `curPage()`, `channels`,
   `waveforms`, `sequences` and so on. The page's field mirrors - the
   duration, the spaces, the space definitions, the group fields, the group
   override and the arc/zone counts, 20 hooks - are gone:
   `pageForTest (index = -1)` is one door to the real page, and the 131 call
   sites read the page itself. The 14 id lookups (`arcChannelForTest`,
   `arcWaveformIdForTest`, ...) went next, into `SelfTestPageAccess.h` under
   `Source/SelfTests/`: they walk `pageForTest()` and keep the hooks' -1 / -2
   fallbacks, so the shell's header names none of them. The banks went last:
   five doors (`waveformsForTest()`, `envelopesForTest()`,
   `channelsForTest()`, `sequencesForTest()`, `ampTablesForTest()`) return
   the real vectors, and 278 call sites read their rows. The UI-state reads -
   the panels' open flags, the combo boxes' selection, the editors' visibility,
   18 hooks and 65 call sites - went last, into `SelfTestAccess.h` through one
   `friend struct SelfTestAccess`: `settingsVisibleForTest` had no caller and
   was dropped.
3. **The 45 `control_setter` + 44 `callback_driver` hooks.** These are the
   genuine UI seam: they click a button, drag a slider, fire a callback. They
   are the hardest to remove without a test target. The friend
   `SelfTestAccess` now exists for them: its definition lives in
   `Source/SelfTests/SelfTestAccess.h`, and the UI-state reads were its first
   cohort. The shell's own 19 drivers and setters are in it too - the
   transport clicks, the sample material, the extraction's preview callbacks,
   the workspace drag, the arc-list callbacks and the two editor toggles - so
   the production header names nothing test-only but the one `friend`
   declaration. `sampleExtractScrubForTest` stays: the screenshot harness in
   `Source/Main.cpp` drives it. The panels' own setters and drivers followed
   into the same friend.
4. **The 252 delegation bridges.** The shell re-exports a panel's hook. The
   panels now name `friend struct SelfTestAccess;` too: the mixer, group,
   sequence, performance and sample-extraction panels are done - their drivers
   live in `SelfTestAccess` and the shell's re-exports and the panel hooks are
   gone. The waveform editor and the two table editors followed, and then the
   library managers (`LibraryManager`, and the `LibraryRepository` redirect,
   which needs no friend because its root is already a free function) and the
   shell's fifty-two library doors. The score canvas followed, and then the
   engine and the audio host (`UpicEngine`, `upic::StandaloneAudioHost`, and
   `MidiHub`'s message and seam doors; the typedefs stay because the private
   seams need them). The shell's reading doors followed - the document and the
   banks, the router's and the runtime's state, the transport, the workspace and
   the layout readings - so `MainComponent.h` carried only the drivers and the
   setters. Those followed: the panel and editor openers, the page and
   selection drivers, the sample-slot install and the extraction's checks, the
   preview-route seams, the overlay cards, the transport and MIDI scrub
   drivers, the audio mailbox, the toolbar cards and the role bindings. The
   file picker's two launcher seams and the OSC receiver's dead hook went with
   them. The plugin smoke test's three doors followed: it includes
   `Source/SelfTests/SelfTestAccess.h` and drives `startPlayback`, `stopPlayback`
   and `inputTapPeak` through the friend - the header is self-contained, so the
   smoke project still compiles no suites' translation units. The session's own
   door followed too: `PluginSession::mainComponentForTest()` left
   `Plugin/PluginSession.h` and `PluginSession.cpp`, `PluginSession` names the
   same friend, and the smoke test's eleven session reads go through
   `SelfTestAccess::mainComponent`. `MainComponent.h` now names four hooks only,
   and each is a door the screenshot harness needs: the page, the sample-extract
   scrub, the playhead seek and the URL load. Those four methods, called from
   `Source/Main.cpp` and the suites, are the only `*ForTest` methods left in
   production headers; the preview-route atomics in the same header stay,
   because the audio thread polls them and they cannot move to the test side.

## The guardrails

- **Rule 7** is now mechanical: boundary rule **B7** in
  `scripts/check-boundaries.ps1` fails the gate when a production translation
  unit calls a `*ForTest` accessor. The offscreen screenshot harness in
  `Source/Main.cpp` is the one sanctioned caller - documentation tooling, and
  the doors it uses are the only public way to load a piece and move the
  playhead without a message loop.
- B7 reads the production `.cpp` files the manifest lists, not header bodies:
  a hook that delegates to another hook is the seam itself, not production
  behaviour. The rule's other half - a `*ForTest` declaration outside a
  designated test-access header - has its header now
  (`Source/SelfTests/SelfTestAccess.h`, plus the read helpers in
  `SelfTestPageAccess.h`); the panels' hooks and the shell's delegation
  bridges have moved in, so a header-side check now needs only two
  exemptions: the four harness doors and the preview-route atomics the audio
  thread polls.
- Every cohort is a gated phase: the app selftest, the legacy fixture, the
  plugin, the smoke test and pluginval must stay green, and no check may
  change its meaning.

## What did not change

- The 4,305 checks, their names and their order.
- The values the checks read: the pilot swapped the route, not the data.
- `--selftest`, the app and plugin targets, `.upic.json` compatibility, the
  golden render and the legacy fixture.
- The production behaviour: this is an interface cleanup, not a feature.

## The gate (after the pilot and B7)

- App selftest: 4,305 / 4,305.
- Legacy v0.29 fixture: `8BF28ABA7975`.
- Plugin: 0.38.0. Smoke: 39 / 39. pluginval, strictness 5: SUCCESS.
- Dependency boundaries: 37 / 37 checker self-tests, 7 rules / 0 violations,
  90 source files.
