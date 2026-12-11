# The stand-alone audio host

The architecture note for R7.2. It describes the boundary R7.2 introduced -
the stand-alone app's audio device - as it is after that phase, not as it is
meant to be at the end of the refactoring.

> **R7.2 gave the stand-alone app's audio device one owner.** The app is still
> the audio source, and the plugin still drives it; what moved is the *device
> wiring* - the manager, the open and the close, the callback and the
> prepare/release - out of the component, into one adapter.

## The boundary

```
Source/StandaloneAudioHost.h     the device's adapter: the manager, the open and
                                 the close, the callback, the prepare/release
         ^
         |  open(), close(), deviceManager(), currentDevice()
         |  audioDeviceAboutToStart(), audioDeviceIOCallbackWithContext(),
         |  audioDeviceStopped()
         |
Source/MainComponent.h/.cpp      the app is a juce::AudioSource; the host drives
                                 it. The plugin drives the same source through
                                 Plugin/PluginSession.cpp.
```

The review's R076 (the platform table) is the reason: `MainComponent` inherited
`juce::AudioAppComponent`, so the app's device wiring was JUCE's base class -
`setAudioChannels()`, `shutdownAudio()`, a public `deviceManager` and JUCE's
`AudioSourcePlayer` - and the platform difference was implicit. R7.2 makes it
explicit and local.

## What the host owns

- the `juce::AudioDeviceManager` - the one the settings overlay edits;
- the open and the re-open (`AudioDeviceManager::initialise`) and the close
  (`removeAudioCallback` and `closeAudioDevice`);
- the device callback: prepare on start, the in-place block on each callback,
  release on stop;
- the source lock that keeps a release from racing a block in flight.

## What the app keeps

- `MainComponent` is a `juce::AudioSource`: `prepareToPlay()`,
  `releaseResources()` and `getNextAudioBlock()` are unchanged, and the
  plugin's session still calls them directly;
- the audio runtime's generations and gate (R6.4) still decide whether a block
  renders;
- the settings overlay still edits the device, now through
  `host.deviceManager()`;
- the 30 Hz timer still reads the active input count, now through
  `host.currentDevice()`;
- the live-input enable/revert still asks for 2 in / 2 out, checks the device,
  and falls back to 0 in / 2 out.

## The callback contract

The adapter is a drop-in for `juce::AudioSourcePlayer` (JUCE 8):

- the non-null device channels are compacted; output channel k receives input
  channel k and takes the render; an output without an input is zeroed first;
- when the device reports more inputs than outputs, the extra inputs go to a
  spare buffer sized at device start, so the callback never allocates (the app
  never asks for that shape);
- a block that arrives after the release is silent - the old player's
  null-source path;
- the source lock is held across the block, as the player's `readLock` was;
- no gain is applied: the app never changed the player's gain, so its 1 -> 1
  ramp was a no-op.

## The lifetime

The host is constructed in `MainComponent`'s constructor, before the device
opens, and declared last in the class, so it is destroyed first. The destructor
body closes it before the snapshots are retired; `close()` is idempotent and
releases the source once. In plugin mode the host exists - the settings card
needs a manager to show - but it never opens a device.

The callback is registered before the first `initialise()`, so the first open
prepares the source exactly once. The old sequence - `initialise()`,
`addAudioCallback()`, `setSource()` - also prepared once, because the player
had no source during the first start and `setSource()` prepared it afterwards.
On a re-open the callback is already registered: `initialise()` stops the
device (release) and starts it (prepare).

## The suite

`Source/SelfTests/SelfTestStandaloneAudio.cpp` grew from 0 to 7 checks at the
characterization and to 16 with the move (4,229 -> 4,236 -> 4,245).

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

## The suite has teeth

Two perturbations of the adapter make 1 and 2 of the 4,245 checks fail:
dropping the input copy fails "the adapter hands the device's input to the
source in place"; a close that does not release the source fails "closing the
adapter releases the prepared source once" and "a block after the release is
silent". Both were run, then reverted.

## What is not covered yet

The real selector's device changes are JUCE's; the suite pins the manager
identity and the default request, not a hardware change. The input
enable/revert path is rewritten to the host's open, but the suite does not open
a microphone: it checks the default request and the adapter's contract, not a
live capture. The application target and the header-dependency split are R8's
business.

## Files

- `Source/StandaloneAudioHost.h` - the adapter (header-only: the Android CMake
  list cannot be edited, so the `.jucer` lists it as a header and every build
  system sees it).
- `Source/SelfTests/SelfTestStandaloneAudio.cpp` - the suite.
