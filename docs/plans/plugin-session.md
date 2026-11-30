# The plugin's session

The architecture note for R7.1. It describes the boundary R7.1 introduced - the
plugin's session - as it is after that phase, not as it is meant to be at the
end of the refactoring.

> **R7.1 gave the plugin's lifetime one owner.** The processor still owns the
> application component and the editor still attaches it; what moved is the
> *plugin's face to the application* - the preparation, the host block, the
> state, the latency and the component - out of the processor, into one session.

## The boundary

```
Plugin/PluginSession.h          the plugin's face to the application
         ^
         |  prepareToPlay(), releaseResources(), processBlock(),
         |  getStateInformation(), setStateInformation(),
         |  component(), setLatencyCallback()
         |
Plugin/PluginProcessor.h/.cpp   the JUCE host adapter: the bus layout, the
Plugin/PluginEditor.h/.cpp      playhead, the bus views, createEditor; the
                                editor attaches the session's component

Plugin/PluginSession.cpp        the one production translation unit that
                                includes MainComponent.h and owns the component
```

The review's R075 (§44) is the reason: `PluginProcessor.cpp` included
`MainComponent.h`, so the host-facing code and the desktop UI were one
dependency, and "a plugin processor must be capable of operating without an
instantiated editor." The review asks for the processor to own or safely
reference the session and for the editor to attach only while it exists. That is
what this step does. Extracting an application core *out of* `MainComponent` is
later (the review's `upic_application` target, R080); R7.1 moves the plugin's
boundary, not the application's.

## What the processor keeps

The processor is now only the JUCE host adapter:

- `isBusesLayoutSupported()` - mono/stereo out, disabled/mono/stereo in;
- the playhead read in `processBlock`, turned into `PluginHostTransport`
  (plain numbers: known / playing / position);
- the in-place bus convention: `getBusBuffer (buffer, true, 0)` and
  `getBusBuffer (buffer, false, 0)`;
- `createEditor()`;
- the `alive` flag that guards the latency callback while the processor is
  torn down.

Everything after the playhead read is the session's. The processor owns the
session (`std::unique_ptr<upic::PluginSession>`), so the session is constructed
before any editor can exist and destroyed with the processor.

## What the session owns

`PluginSession` owns the application component (`std::unique_ptr<MainComponent>`,
constructed with `true` - plugin mode, no device) and the plugin's use of it:

- **Preparation.** `prepareToPlay()` forwards the host's rate and block size;
  `releaseResources()` forwards the release. The component's audio runtime
  (R6.4) keeps the generations and the callback admission; the session only
  delivers the host's lifecycle.
- **One host block.** `processBlock()`:
  1. injects the host's MIDI into the component's handler
     (`injectMidiMessage`) - the same handler the stand-alone app uses;
  2. hands the host transport to the component as plain numbers
     (`setHostTransport`);
  3. publishes the input and output channel counts (the input capped at two -
     the tap reads at most two; the output tells the component which channels
     it may write);
  4. builds a view over the first `max(input, output)` channels of the host
     buffer - JUCE's in-place convention - and calls `getNextAudioBlock`.
- **The host state.** `getStateInformation()` writes `pieceStateText()`, the
  same JSON text as a saved `.upic.json` file. `setStateInformation()` refuses
  a null pointer, a non-positive size and a blob over `kMaxPieceBytes`; parses
  on the caller's thread so a malformed blob cannot throw into the host; and
  loads on the message thread through a `SafePointer` handle, so a late blob is
  skipped instead of dereferencing a dead component. The `applyState()` template
  stays public because the smoke test pins that late-blob behaviour; production
  reaches it only through `setStateInformation()`.
- **The latency callback.** The component publishes the current page's latency
  (`onLatencyChanged`); the session forwards it to the callback the processor
  installed in its constructor, which calls `setLatencySamples()`. The callback
  is declared before the component member, so it outlives the component's
  teardown; the processor's `alive` flag keeps a teardown tick from calling into
  the processor after its destructor.

## The editor

The editor is a view, not an owner:

```cpp
UpicuitousAudioProcessorEditor::UpicuitousAudioProcessorEditor (UpicuitousAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), processor (p), main (p.getSession().component())
{
    addAndMakeVisible (main);
    ...
}

UpicuitousAudioProcessorEditor::~UpicuitousAudioProcessorEditor()
{
    removeChildComponent (&main);
}
```

It keeps a `juce::Component&`, not a `MainComponent&`, and it does not include
the shell's header. Closing the editor detaches the component; the component
and the audio keep running. Reopening attaches the same component - the smoke
test checks both, and that the piece is unchanged by the round trip.

## The state is still the file

The host state remains the piece's JSON text, not a plugin-only blob: the smoke
test checks that the saved state contains the piece's markers (`UPICuitous`,
`pages`), that it is the text a save produces, and that save/load round-trips.
The untrusted-input rules are the ones R4 pinned: null, non-positive and
oversized blobs are refused before parsing; a non-piece is refused and the
current piece kept.

## The suite

The smoke test (`Plugin/PluginSmokeTest.cpp`) grew from 22 checks to 37 at the
characterization and to 39 with the move. The review asks that the existing
smoke test be extended rather than discarded; it was.

The characterization wrote down the plugin's life without an editor:

- a fresh processor has no editor, and a state load needs no editor;
- a processor renders with no editor, a released processor is silent, and a
  re-prepared one renders again;
- the editor opens at 1280x800, hosts the session's component, renders while
  open, detaches cleanly, and the audio keeps rendering after it is gone; a
  second editor reattaches the same session; opening and closing it does not
  change the piece;
- a 48 kHz / 1024-sample preparation publishes its rate and renders; a 96 kHz /
  256-sample preparation does the same;
- two processors keep separate pieces and each renders its own.

The move added the two boundary checks: the session's `component()` is the
application component, and the editor's child is the session's component.

**The suite has teeth.** Two perturbations of the session - a no-op
`releaseResources()` and a latency callback that is not forwarded - make one
check each of the 39 fail: "a released processor is silent with no editor" and
"host latency reported for a live-only page" (0 samples instead of 9,702). Both
were run, then reverted; the suite is 39/39.

## What stays with the application

- **The component is still the desktop shell.** `MainComponent` owns the piece,
  the engine, the transport and the panels; the session hands it the host's
  lifecycle, block and state. Extracting an application core is R080's target,
  not this step.
- **The plugin still compiles the whole `Source/` tree.** The CMake target
  split (R079-R082) does not exist yet; `PluginSession.cpp` is added to both
  plugin source lists (the VST3 and the smoke test), and B4 keeps them equal.
- **The editor is still the whole UI.** It attaches the 1280x800 component and
  scales it; there is no plugin-specific UI split.

## What is not covered yet

- **Host transport discontinuities and offline bounce.** The smoke test covers
  a host playhead through `setHostTransport`, but not a jump or loop
  discontinuity, nor an offline bounce pass; the review's R075 lists both.
- **Render equality with the editor open and closed.** The test checks that
  both render (peak > 0.05) and that the piece text is unchanged, not that the
  two renders are sample-identical.
- **The include boundary is not enforced by the gate.** The processor and the
  editor no longer include `MainComponent.h`, but the checker has no rule for
  the plugin; adding one is R8's business.
- **A headless plugin session.** The session still constructs the whole JUCE
  component, so the plugin can run without an *editor*, but not without the GUI
  classes.

The boundary and the lifetime are recorded in §6.57 of
[`refactoring-plan.md`](refactoring-plan.md).

Gate: app selftest 4,229/4,229, smoke 39/39, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin
0.38.0, pluginval strictness 5 SUCCESS, boundaries 5 rules / 0 violations
(88 source files).
