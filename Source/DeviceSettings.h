#pragma once

//==============================================================================
// UPIC-278: the app's device choices.
//
// The app used to keep no settings file at all: the audio device and the
// MIDI input were chosen fresh on every launch, so a restart cost two
// choices. They are remembered now - in the app's own store (the same file
// the session settings live in), under their own key.
//
// This header is the choice itself: the data, the codec the store speaks and
// the decision about what can still be used. It holds no widget, no device
// manager and no file - the shell owns the store, the audio adapter owns the
// device manager, and the MIDI hub owns the MIDI device.
//
// The names are the platform's own: the device type's name ("Windows Audio",
// "ASIO"), the device's name, and the MIDI device's *identifier* (two MIDI
// devices can share a name, and a name can change - the MIDI hub has used
// the identifier since v1.33.4).
//
// The choice is resolved against what is plugged in now, so a device that is
// gone falls back to the type's default instead of leaving the app silent.
//
// The header is free of widgets on purpose: the description is data, and the
// data can be checked without a sound card.

#include <JuceHeader.h>

namespace upic::device_settings
{
    //==============================================================================
    /** The two choices a restart used to throw away. */
    struct Choice
    {
        juce::String type;        // the audio device type ("Windows Audio", "ASIO", ...)
        juce::String output;      // the output device's name
        juce::String input;       // the input device's name
        juce::String midiInput;   // the MIDI input's identifier
    };

    /** What is plugged in now.

        The outputs and the inputs are the ones of the type that is being
        looked at (the adapter asks the platform for them), and the defaults
        are that type's own default devices - the ones the platform picks
        when nothing is chosen. */
    struct Available
    {
        juce::StringArray types;
        juce::StringArray outputs;
        juce::StringArray inputs;
        juce::String defaultOutput;
        juce::String defaultInput;
    };

    //==============================================================================
    // The codec: the choice as the store's value.

    /** The choice as a value (the store's own format). */
    inline juce::var choiceToVar (const Choice& choice)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", choice.type);
        o->setProperty ("output", choice.output);
        o->setProperty ("input", choice.input);
        o->setProperty ("midi", choice.midiInput);
        return juce::var (o);
    }

    /** The choice out of a value. Anything that is not an object is an empty
        choice - a store that was written by another version, or a file that
        was cut short, must not take the app down. */
    inline Choice choiceFromVar (const juce::var& value)
    {
        Choice choice;
        if (! value.isObject()) return choice;

        choice.type      = value.getProperty ("type", "").toString();
        choice.output    = value.getProperty ("output", "").toString();
        choice.input     = value.getProperty ("input", "").toString();
        choice.midiInput = value.getProperty ("midi", "").toString();
        return choice;
    }

    /** True when the choice says nothing at all - nothing worth writing. */
    inline bool isEmpty (const Choice& choice)
    {
        return choice.type.isEmpty()
            && choice.output.isEmpty()
            && choice.input.isEmpty()
            && choice.midiInput.isEmpty();
    }

    //==============================================================================
    // The decision: which parts of the saved choice can still be used.

    /** The saved choice, seen against what is plugged in now.

        - A device type that is gone takes the whole audio choice with it:
          the app opens the platform's default device instead.
        - A device that is gone leaves the type alone and falls back to that
          type's default device - the user chose the type, and the type is
          still there.
        - The MIDI choice does not depend on the audio one at all: a MIDI
          device is not an audio device, and it is opened by its identifier. */
    inline Choice resolve (const Choice& saved, const Available& available)
    {
        Choice out = saved;   // the MIDI half is independent

        if (saved.type.isEmpty() || ! available.types.contains (saved.type))
        {
            out.type.clear();
            out.output.clear();
            out.input.clear();
            return out;
        }

        if (! available.outputs.contains (saved.output))
            out.output = available.defaultOutput;

        if (! available.inputs.contains (saved.input))
            out.input = available.defaultInput;

        return out;
    }
}
