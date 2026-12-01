# The device settings edge

The architecture note for UPIC-278. It describes the boundary UPIC-278
introduced - the app's *device choices* - as it is after that phase, not as it
is meant to be at the end of the refactoring.

> **UPIC-278 gave the device choices a shape of their own.** The app used to
> keep no settings file at all: the audio device and the MIDI input were
> chosen fresh on every launch, so a restart cost two choices. They are
> remembered now, in the app's own store, under their own key.

## The boundary

```
Source/DeviceSettings.h   the choice: the audio device's type, its output,
                           its input and the MIDI input's identifier; the
                           codec the store speaks; and the decision about
                           what can still be used
        |
        |  the shell reads and writes the choice through the codec, and asks
        |  the edge what can still be used
        v
Source/StandaloneAudioHost.h   the audio adapter: the manager, the open, the
                                close, and the platform's own device state
Source/MainComponentLayout.cpp the shell: the store (the "devices" key), the
Source/MainComponent.h          restore before the first open, the save hooks
```

The header holds no widget, no device manager and no file: the description is
data, and the data can be checked without a sound card.

## The choice

```cpp
namespace upic::device_settings
{
    /** The two choices a restart used to throw away. */
    struct Choice
    {
        juce::String type;        // the audio device type ("Windows Audio", "ASIO", ...)
        juce::String output;      // the output device's name
        juce::String input;       // the input device's name
        juce::String midiInput;   // the MIDI input's identifier
    };

    /** What is plugged in now. */
    struct Available
    {
        juce::StringArray types;
        juce::StringArray outputs;
        juce::StringArray inputs;
        juce::String defaultOutput;
        juce::String defaultInput;
    };

    juce::var choiceToVar (const Choice& choice);
    Choice choiceFromVar (const juce::var& value);
    bool isEmpty (const Choice& choice);
    Choice resolve (const Choice& saved, const Available& available);
}
```

The names are the platform's own: the device type's name ("Windows Audio",
"ASIO"), the device's name, and the MIDI device's *identifier* (two MIDI
devices can share a name, and a name can change - the MIDI hub has used the
identifier since v1.33.4).

## The contract

**The store's codec is tolerant.** A value that is not an object is an empty
choice; an object without the choice's properties is an empty choice. A store
that was written by another version, or a file that was cut short, must not
take the app down.

**The choice is resolved against what is plugged in now.**

| what is gone | what happens |
|---|---|
| the device *type* | the whole audio choice goes with it - the app opens the platform's default device |
| the output device | the type stays, that type's default output takes its place |
| the input device | the type stays, that type's default input takes its place |
| the MIDI device | nothing at all - the MIDI choice does not depend on the audio one, and a MIDI device that is gone is simply not opened |

**The audio half travels as the platform's own state.** JUCE's
`AudioDeviceManager` already speaks a `DEVICESETUP` XML (`deviceType`,
`audioOutputDeviceName`, `audioInputDeviceName`, and the rate and the block
size), and `initialise(..., savedState, true)` reads it: it sets the type
without a prior open and falls back to the default device when the saved
device is gone. The app therefore does not invent a second format for the
audio device - it writes the platform's names and reads them back through the
platform's own route. The MIDI half is stored by identifier and reopened
through `MidiHub::open`, because that is the only identifier the hub has ever
used.

## The live-input re-open

Enabling the live input re-opens the device with two input channels. Before
UPIC-278 that re-open called `initialise(2, 2, nullptr, true)`, which resets
the device *within the current type* to that type's default - so the user's
chosen output was silently replaced.

This was measured, not assumed (a scratch JUCE probe on the development
machine, which has four Windows Audio outputs - the Realtek speakers, the
Steam Streaming microphone and speakers, and so on):

| the call | the device that is open afterwards |
|---|---|
| the user picks "Steam Streaming Microphone" | Steam Streaming Microphone |
| `initialise(2, 2, nullptr, true)` (the old re-open) | **Realtek speakers - the choice is lost** |
| `initialise(2, 2, nullptr, true, "", &currentSetup)` (the new one) | Steam Streaming Microphone - the choice is kept |
| `initialise(0, 2, state.get(), true)` (the restore) | Steam Streaming Microphone |

The adapter therefore re-opens with the setup of the device that is open now
(`preferredSetupOptions`), and falls back to the platform's default device
when that device is gone.

## The store

The choices live in the store the session settings already use -
`juce::ApplicationProperties`, the "UPICuitous" application's "settings"
file - under their own key, **"devices"**:

```json
{ "type": "Windows Audio", "output": "Speakers (Realtek)",
  "input": "Microphone (Realtek)", "midi": "midi-identifier-1" }
```

One file, one place to look.

**The store is only read and written when the persistence is on.** The app
turns it on (`Source/Main.cpp`); the selftest and the plugin never do. A
saved device is therefore never opened by the checks - the suite proves it
(`the selftest does not persist the session settings`,
`the selftest never opens a device from the store`).

**The restore happens before the first open.** The saved choice is turned
into the platform's state while the shell is still being built, and the state
waits for the device: the saved device is the one that opens, not the default
one first and the saved one afterwards.

**The choice is saved at the three points where it can change**: the audio
settings overlay's OK button, the MIDI device list's change, and the app's
destructor (which runs before the device is closed, so the names are still
there).
